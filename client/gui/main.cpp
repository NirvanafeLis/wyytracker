#include <winsock2.h>
#include <ws2tcpip.h>
#include <fstream>
#include <iterator>
#include <algorithm>
#include <cctype>
#include <cwctype>
#include "wt_core.h"
#include "wt_config.h"
#include "wt_events.h"
#include "wt_json.h"
#include "wt_logger.h"
#include "wt_types.h"

#include "netease_bridge.h"
#include "wt_lyrics.h"
#include "wt_network.h"

#include "resource.h"
#include "startup_mode.h"
#include "network_notice.h"

#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <winreg.h>
#include <wrl.h>

#include "WebView2.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>
#include <future>

using namespace Microsoft::WRL;

#define WM_TRAYICON (WM_APP + 1)
#define IDM_SHOW 1001
#define IDM_SETTINGS 1002
#define IDM_OPENWEB 1003
#define IDM_EXIT 1004
#define IDM_RELOAD 1005

static HINSTANCE g_inst = nullptr;
static HWND g_hwnd = nullptr;
static HMENU g_menu = nullptr;
static bool g_close_requested = false;
static std::wstring g_instance_key;

static ICoreWebView2Environment *g_env = nullptr;
static ICoreWebView2Controller *g_controller = nullptr;
static ICoreWebView2 *g_webview = nullptr;

static WT_Config g_cfg;

static std::mutex g_lyrics_mutex;
static std::string g_lyrics_json;
static std::future<void> g_lyrics_task;
static bool g_lyrics_pending = false;
static std::atomic<int> g_lyrics_generation{0};
static std::string g_cur_song_id;

static NetworkNoticeGate g_network_notice;

/* ---- helpers ------------------------------------------------------------ */

static std::wstring exe_dir() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring path(buf);
    size_t pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : path.substr(0, pos);
}

static std::string appdata_path(const char *sub) {
    const char *appdata = std::getenv("APPDATA");
    std::string base = appdata ? appdata : ".";
    return base + "\\wyytracker\\" + sub;
}

static std::wstring to_wide(const std::string &s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    if (n > 0) w.resize(n - 1);
    return w;
}

static std::string to_utf8(const std::wstring &w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr);
    if (n > 0) s.resize(n - 1);
    return s;
}

static std::string config_path() {
    return to_utf8(exe_dir()) + "\\config.ini";
}

static std::string percent_encode(const std::string &s) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0xF];
        }
    }
    return out;
}

static std::wstring web_dir() {
    std::wstring dir = exe_dir();
    /* Prefer "web" next to the exe (deployed layout); fall back to the
       source layout "<exe_dir>\wyytracker\web". */
    std::wstring web = dir + L"\\web";
    DWORD attr = GetFileAttributesW(web.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        return web;
    }
    return dir + L"\\wyytracker\\web";
}

static std::wstring page_url(const char *page) {
    return L"https://app.wyytracker.local/" + to_wide(page);
}
static std::wstring file_url() {
    return page_url("index.html");
}

static void navigate_settings() {
    if (g_webview) {
        g_webview->Navigate(page_url("floating.html").c_str());
    }
}

static bool apply_autostart(WT_StartupMode mode) {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return write_startup_mode(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"wyytracker", exe, mode) == ERROR_SUCCESS;
}

static void apply_settings_json(const std::string &utf8) {
    WT_Json *root = wt_json_parse(utf8.c_str());
    if (!root) {
        return;
    }
    WT_Config candidate = g_cfg;
    const char *keys[] = {"worker_url", "device_token", "device_id", "device_name", "proxy"};
    char *values[] = {candidate.worker_url, candidate.device_token, candidate.device_id, candidate.device_name, candidate.proxy};
    const size_t sizes[] = {sizeof(candidate.worker_url), sizeof(candidate.device_token), sizeof(candidate.device_id), sizeof(candidate.device_name), sizeof(candidate.proxy)};
    bool valid = wt_json_type(root) == WT_JSON_OBJ;
    for (int i = 0; i < 5; ++i) {
        const WT_Json *field = wt_json_get(root, keys[i]);
        if (!field) continue;
        const char *value = wt_json_str(field);
        if (!value || strlen(value) >= sizes[i] || strpbrk(value, "\r\n")) { valid = false; break; }
        strcpy(values[i], value);
    }
    const WT_Json *startup = wt_json_get(root, "startup_mode");
    if (startup) {
        const char *mode = wt_json_str(startup);
        if (!mode) valid = false;
        else if (strcmp(mode, "off") == 0) candidate.startup_mode = WT_STARTUP_OFF;
        else if (strcmp(mode, "foreground") == 0) candidate.startup_mode = WT_STARTUP_FOREGROUND;
        else if (strcmp(mode, "background") == 0) candidate.startup_mode = WT_STARTUP_BACKGROUND;
        else valid = false;
    }
    if (candidate.worker_url[0] && strncmp(candidate.worker_url, "https://", 8) != 0) valid = false;
    bool saved = valid && wt_config_save(&candidate, config_path().c_str()) == WT_OK;
    if (saved && candidate.startup_mode != g_cfg.startup_mode && !apply_autostart(candidate.startup_mode)) {
        wt_config_save(&g_cfg, config_path().c_str());
        saved = false;
    }
    if (saved) {
        g_cfg = candidate;
        wt_network_init(g_cfg.worker_url, g_cfg.device_token, g_cfg.device_id);
        wt_network_set_proxy(g_cfg.proxy);
        wt_network_set_interval(g_cfg.upload_interval_sec);
        g_network_notice.reset();
        wt_network_retry();
        WT_LOG_I("settings saved and applied");
    }
    if (g_webview) g_webview->PostWebMessageAsJson(saved ? L"{\"type\":\"settings_saved\",\"ok\":true}" : L"{\"type\":\"settings_saved\",\"ok\":false}");
    wt_json_free(root);
}

static void on_netease(const WT_PlaybackState *state, void *) {
    wt_core_update_state(state);
}

static void json_escape_to(std::string &out, const char *s) {
    static const char hex[] = "0123456789abcdef";
    out += '"';
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(s); *p; ++p) {
        if (*p == '"' || *p == '\\') { out += '\\'; out += static_cast<char>(*p); }
        else if (*p < 0x20) { out += "\\u00"; out += hex[*p >> 4]; out += hex[*p & 15]; }
        else out += static_cast<char>(*p);
    }
    out += '"';
}
static const char *status_str(WT_PlaybackStatus s) {
    switch (s) {
    case WT_STATUS_PLAYING: return "playing";
    case WT_STATUS_PAUSED:  return "paused";
    case WT_STATUS_STOPPED: return "stopped";
    default:                return "unknown";
    }
}

#include "obs_support.h"

/* Push the local core state into the webview so the window shows the current
   track even before the cloud worker is deployed. */
static void post_state_to_webview() {
    if (!g_webview) {
        return;
    }
    WT_PlaybackState st;
    if (wt_core_get_state(&st) != WT_OK) {
        return;
    }

    WT_NetworkStatus net = wt_network_status();
    const char *cloud = net == WT_NET_CONNECTED      ? "connected"
                        : net == WT_NET_DISCONNECTED ? "disconnected"
                                                     : "not_configured";

    std::string json = "{\"type\":\"state\",\"title\":";
    json_escape_to(json, st.title);
    json += ",\"song_id\":";
    json_escape_to(json, st.song_id);
    json += ",\"artist\":";
    json_escape_to(json, st.artist);
    json += ",\"album\":";
    json_escape_to(json, st.album);
    json += ",\"cover_url\":";
    json_escape_to(json, st.cover_url);
    json += ",\"status\":\"";
    json += status_str(st.status);
    json += "\",\"position_ms\":";
    json += std::to_string(st.position_ms);
    json += ",\"duration_ms\":";
    json += std::to_string(st.duration_ms);
    json += ",\"updated_at\":";
    json += std::to_string(st.updated_at);
    json += ",\"source\":";
    json_escape_to(json, st.source);
    json += ",\"received_at\":";
    json += std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
    json += ",\"cloud\":\"";
    json += cloud;
    json += "\",\"cloud_error\":";
    json_escape_to(json, wt_network_last_error());
    json += "}";

    std::string floatingLyrics;
    {
        std::lock_guard<std::mutex> lock(g_lyrics_mutex);
        json.pop_back();
        bool current = st.status != WT_STATUS_STOPPED && g_cur_song_id == st.song_id;
        floatingLyrics = !current || g_lyrics_json.empty() ? "[]" : g_lyrics_json;
        json += ",\"lyrics\":" + floatingLyrics + "}";
    }
    { std::lock_guard<std::mutex> lock(g_obs_mutex); g_obs_state = json; }
    post_both(json);
    update_floating(st, floatingLyrics);
}

static void fetch_lyrics_worker(std::string song_id, int generation) {
    WT_Lyrics ly = {};
    bool fetched = false;

    for (int attempt = 0; attempt < 3 && !fetched; ++attempt) {
        if (generation != g_lyrics_generation.load()) {
            break;
        }
        if (attempt > 0) {
            for (int i = 0; i < 20; ++i) {
                if (generation != g_lyrics_generation.load()) {
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (generation != g_lyrics_generation.load()) {
                break;
            }
        }

        WT_Result r = wt_lyrics_fetch_netease(song_id.c_str(), &ly);
        if (r == WT_OK) {
            if (generation != g_lyrics_generation.load()) { wt_lyrics_free(&ly); return; }
            fetched = true;
            break;
        }
        wt_lyrics_free(&ly);
        WT_LOG_W("lyrics: attempt %d failed for song %s (retrying)", attempt + 1,
                 song_id.c_str());
    }

    if (fetched) {
        std::string json = "[";
        for (size_t i = 0; i < ly.count; ++i) {
            if (i) json += ",";
            json += "{\"t\":";
            json_escape_to(json, ly.lines[i].text);
            json += ",\"tr\":";
            json_escape_to(json, ly.lines[i].translation ? ly.lines[i].translation : "");
            json += ",\"time\":";
            json += std::to_string(ly.lines[i].time_ms);
            json += "}";
        }
        json += "]";
        {
            std::lock_guard<std::mutex> lock(g_lyrics_mutex);
            if (generation == g_lyrics_generation.load()) {
                g_lyrics_json = json;
            }
        }
        WT_LOG_I("lyrics: fetched %zu lines for song %s", ly.count, song_id.c_str());
        wt_lyrics_free(&ly);
    } else {
        WT_LOG_W("lyrics: gave up for song %s", song_id.c_str());
    }
}

/* Fetch lyrics when the track changes and push them to the webview. */
static void handle_lyrics() {
    WT_PlaybackState st;
    if (wt_core_get_state(&st) != WT_OK) {
        return;
    }
    std::string sid = st.status == WT_STATUS_STOPPED ? "" : st.song_id;
    {
        std::lock_guard<std::mutex> lock(g_lyrics_mutex);
        if (sid != g_cur_song_id) {
            g_cur_song_id = sid;
            g_lyrics_json = "[]";
            ++g_lyrics_generation;
            g_lyrics_pending = !sid.empty();
        }
    }
    if (g_lyrics_task.valid() && g_lyrics_task.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        g_lyrics_task.get();
    }
    if (g_lyrics_pending && !g_lyrics_task.valid()) {
        g_lyrics_pending = false;
        g_lyrics_task = std::async(std::launch::async, fetch_lyrics_worker, sid, g_lyrics_generation.load());
    }
}

/* ---- tray --------------------------------------------------------------- */

static void tray_add() {
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = LoadIcon(g_inst, MAKEINTRESOURCE(IDI_APP));
    wcscpy_s(nid.szTip, L"wyytracker");
    Shell_NotifyIconW(NIM_ADD, &nid);
}

static void tray_remove() {
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

static void tray_menu() {
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    TrackPopupMenu(g_menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, g_hwnd, nullptr);
    PostMessage(g_hwnd, WM_NULL, 0, 0);
}

static void open_web() {
    if (g_cfg.worker_url[0]) {
        ShellExecuteA(nullptr, "open", g_cfg.worker_url, nullptr, nullptr, SW_SHOWNORMAL);
    }
}

/* ---- webview ------------------------------------------------------------ */

static void resize_webview() {
    if (!g_controller) {
        return;
    }
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    g_controller->put_Bounds(rc);
}

static void start_webview() {
    std::wstring user_data = L"";
    {
        char buf[MAX_PATH];
        DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", buf, MAX_PATH);
        if (n > 0) {
            user_data = std::wstring(buf, buf + n) + L"\\wyytracker\\WebView2";
        }
    }

    auto env_handler = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
        [](HRESULT result, ICoreWebView2Environment *env) -> HRESULT {
            if (FAILED(result) || !env) {
                MessageBoxW(g_hwnd, L"无法启动 WebView2。请安装 Microsoft Edge WebView2 Runtime 后重试。", L"需要 WebView2 Runtime", MB_OK | MB_ICONERROR);
                WT_LOG_E("webview: environment create failed 0x%08x", (unsigned)result);
                return result;
            }
            env->AddRef();
            g_env = env;
            WT_LOG_I("webview: environment created");

            HRESULT hrc = env->CreateCoreWebView2Controller(
                g_hwnd,
                Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                    [](HRESULT r, ICoreWebView2Controller *ctrl) -> HRESULT {
                        if (FAILED(r) || !ctrl) {
                            WT_LOG_E("webview: controller create failed 0x%08x", (unsigned)r);
                            return r;
                        }
                        ctrl->AddRef();
                        g_controller = ctrl;
                        ctrl->get_CoreWebView2(&g_webview);
                        WT_LOG_I("webview: controller created, navigating");

                        ICoreWebView2Settings *settings = nullptr;
                        g_webview->get_Settings(&settings);
                        if (settings) {
                            settings->put_AreDevToolsEnabled(FALSE);
                            settings->put_AreDefaultContextMenusEnabled(FALSE);
                            settings->put_IsStatusBarEnabled(FALSE);
                            settings->put_IsZoomControlEnabled(FALSE);
                        }

                        /* Block DevTools / view-source / print shortcuts. */
                        EventRegistrationToken accel_token;
                        g_controller->add_AcceleratorKeyPressed(
                            Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
                                [](ICoreWebView2Controller *,
                                   ICoreWebView2AcceleratorKeyPressedEventArgs *args) -> HRESULT {
                                    UINT key = 0;
                                    args->get_VirtualKey(&key);
                                    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                                    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                                    bool block = key == VK_F12;
                                    if (ctrl && shift && (key == 'I' || key == 'J' || key == 'C')) {
                                        block = true;
                                    }
                                    if (ctrl && (key == 'U' || key == 'P')) {
                                        block = true;
                                    }
                                    if (block) {
                                        args->put_Handled(TRUE);
                                    }
                                    return S_OK;
                                })
                                .Get(),
                            &accel_token);

                        configure_view(g_webview);

                        g_webview->Navigate(file_url().c_str());
                        resize_webview();
                        return S_OK;
                    })
                    .Get());
            WT_LOG_I("webview: CreateCoreWebView2Controller returned 0x%08x", (unsigned)hrc);
            return hrc;
        });

    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, user_data.c_str(), nullptr,
                                                          env_handler.Get());
    if (FAILED(hr)) {
        WT_LOG_E("webview: CreateCoreWebView2EnvironmentWithOptions failed 0x%08x",
                 (unsigned)hr);
    }
}

/* ---- window proc -------------------------------------------------------- */

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_APP + 6: {
        auto result = reinterpret_cast<WT_NetworkEvent *>(lp);
        if (!result) break;
        record_connection_event(*result);
        if (g_network_notice.accept(*result)) {
            NOTIFYICONDATAW notice = {};
            notice.cbSize = sizeof(notice); notice.hWnd = hwnd; notice.uID = 1;
            notice.uFlags = NIF_INFO; notice.dwInfoFlags = NIIF_WARNING;
            wcscpy_s(notice.szInfoTitle, L"wyytracker");
            wcsncpy_s(notice.szInfo, to_wide(result->error).c_str(), _TRUNCATE);
            Shell_NotifyIconW(NIM_MODIFY, &notice);
            std::string json = "{\"type\":\"error\",\"message\":";
            json_escape_to(json, result->error); json += "}"; post_json(g_webview, json);
        }
        delete result;
        break;
    }
    case WM_CREATE:
        g_hwnd = hwnd;
        g_menu = CreatePopupMenu();
        AppendMenuW(g_menu, MF_STRING, IDM_SHOW, L"显示窗口");
        AppendMenuW(g_menu, MF_STRING, IDM_SETTINGS, L"设置");
        AppendMenuW(g_menu, MF_STRING, IDM_RELOAD, L"刷新");
        AppendMenuW(g_menu, MF_STRING, IDM_OPENWEB, L"打开网页");
        AppendMenuW(g_menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(g_menu, MF_STRING, IDM_EXIT, L"退出");
        tray_add();
        start_webview();
        SetTimer(hwnd, 1, 250, nullptr);
        apply_floating();
        break;

    case WM_TIMER:
        if (wp == 1) {
            handle_lyrics();
            post_state_to_webview();

        }
        break;

    case WM_GETMINMAXINFO: {
        DefWindowProcW(hwnd, msg, wp, lp);
        minimum_client_size(hwnd, reinterpret_cast<MINMAXINFO *>(lp), 640, 480);
        break;
    }
    case WM_DPICHANGED:
        apply_dpi_bounds(hwnd, lp);
        break;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) resize_webview();
        break;

    case WM_TRAYICON:
        if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) {
            tray_menu();
        } else if (LOWORD(lp) == WM_LBUTTONDBLCLK) {
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
        }
        break;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDM_SHOW:
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            break;
        case IDM_SETTINGS:
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            navigate_settings();
            break;
        case IDM_RELOAD:
            if (g_webview) {
                g_webview->Reload();
            }
            break;
        case IDM_OPENWEB:
            open_web();
            break;
        case IDM_EXIT:
            DestroyWindow(hwnd);
            break;
        }
        break;

    case WM_CLOSE: {
        g_close_requested = true;
        ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(hwnd);
        post_json(g_webview, "{\"type\":\"close_requested\"}");
        break;
    }

    case WM_DESTROY:
        RemovePropW(hwnd, g_instance_key.c_str());
        if (g_overlay_hwnd) DestroyWindow(g_overlay_hwnd);
        stop_floating();
        tray_remove();
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return 0;
}

/* ---- startup ------------------------------------------------------------ */

static void on_network_event(WT_EventType type, const void *data, void *) {
    if (type != WT_EVENT_NETWORK_STATE_CHANGED || !data || !g_hwnd) return;
    auto result = new WT_NetworkEvent(*static_cast<const WT_NetworkEvent *>(data));
    if (!PostMessageW(g_hwnd, WM_APP + 6, 0, reinterpret_cast<LPARAM>(result))) delete result;
}

static void init_app() {
    std::string cfgpath = config_path();
    wt_config_defaults(&g_cfg);
    if (wt_config_load(&g_cfg, cfgpath.c_str()) != WT_OK) {
        wt_config_save(&g_cfg, cfgpath.c_str()); /* generate a template */
        WT_LOG_I("generated config template at %s", cfgpath.c_str());
    }

    /* Sync the Run key with the configured autostart flag. */
    if (g_cfg.startup_mode != WT_STARTUP_OFF) apply_autostart(g_cfg.startup_mode);

    std::string logdir = appdata_path("logs");
    CreateDirectoryA(appdata_path("").c_str(), nullptr);
    CreateDirectoryA(logdir.c_str(), nullptr);
    wt_log_set_file((logdir + "\\latest.log").c_str());
    wt_event_subscribe(on_network_event, nullptr);

    load_obs_style();
    load_floating();
    start_obs_server();
    wt_core_init(&g_cfg);
    wt_core_start();
    wt_netease_init(on_netease, nullptr);
    wt_network_init(g_cfg.worker_url, g_cfg.device_token, g_cfg.device_id);
    wt_network_set_proxy(g_cfg.proxy);
    wt_network_set_interval(g_cfg.upload_interval_sec);
}

static void shutdown_app() {
    ++g_lyrics_generation;
    wt_netease_stop();
    wt_network_stop();
    if (g_lyrics_task.valid()) g_lyrics_task.get();
    wt_event_unsubscribe(on_network_event);
    stop_obs_server();
    /* Push a "stopped" state so the website shows "no song playing". */
    WT_PlaybackState stopped;
    std::memset(&stopped, 0, sizeof(stopped));
    stopped.struct_version = WT_STRUCT_VERSION;
    stopped.status = WT_STATUS_STOPPED;
    stopped.updated_at = (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    wt_network_upload_now(&stopped);

    wt_core_stop();
    wt_core_shutdown();
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdline, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t profile[32768] = {};
    GetEnvironmentVariableW(L"LOCALAPPDATA", profile, 32768);
    unsigned long long hash = 14695981039346656037ULL;
    for (wchar_t c : std::wstring(profile)) { hash ^= towlower(c); hash *= 1099511628211ULL; }
    g_instance_key = L"Local\\wyytracker-" + std::to_wstring(hash);
    HANDLE instance = CreateMutexW(nullptr, FALSE, g_instance_key.c_str());
    if (!instance) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        EnumWindows([](HWND hwnd, LPARAM) -> BOOL {
            if (GetPropW(hwnd, g_instance_key.c_str())) {
                ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
                SetForegroundWindow(hwnd);
                return FALSE;
            }
            return TRUE;
        }, 0);
        CloseHandle(instance);
        return 0;
    }
    g_inst = inst;
    bool start_minimized = cmdline && wcsstr(cmdline, L"--minimized") != nullptr;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    init_app();

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"wyytrackerWindow";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(IDI_APP));
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassExW(&wc);

    const UINT dpi = GetDpiForSystem();
    RECT initial = {0, 0, MulDiv(1040, dpi, 96), MulDiv(720, dpi, 96)};
    AdjustWindowRectExForDpi(&initial, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    RECT work_area = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work_area, 0);
    const int width = (std::min)(initial.right-initial.left, work_area.right-work_area.left);
    const int height = (std::min)(initial.bottom-initial.top, work_area.bottom-work_area.top);
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"wyytracker",
                             WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                             width, height, nullptr, nullptr, inst, nullptr);
    if (g_hwnd) {
        wt_network_start();
        if (g_cfg.worker_url[0]) wt_network_retry();
        wt_netease_start();
    }
    if (g_hwnd) SetPropW(g_hwnd, g_instance_key.c_str(), reinterpret_cast<HANDLE>(1));
    if (start_minimized) {
        ShowWindow(g_hwnd, SW_HIDE);
    } else {
        ShowWindow(g_hwnd, SW_SHOW);
        UpdateWindow(g_hwnd);
    }

    MSG msg;
    while (g_hwnd && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_controller) g_controller->Release();
    if (g_webview) g_webview->Release();
    if (g_env) g_env->Release();
    if (g_menu) DestroyMenu(g_menu);

    shutdown_app();
    CoUninitialize();
    CloseHandle(instance);
    return 0;
}
