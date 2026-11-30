#include "netease_bridge.h"
#include "playback_motion.h"

#include "wt_json.h"
#include "wt_logger.h"

#include <windows.h>
#include <tlhelp32.h>
#include <uiautomation.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <ctime>
#include <string>
#include <thread>
#include <vector>

namespace {

static int64_t now_ms(void) {
    return (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

WT_NETEASE_Callback g_cb = nullptr;
void *g_userdata = nullptr;
std::atomic<bool> g_running{false};
std::thread g_thread;

/* ------------------------------------------------------------------ */
/* Memory reading: the audio scheduler pointer (real position).        */
/* ------------------------------------------------------------------ */

static const uint8_t kSchedulePattern[] = {
    0x66, 0x0F, 0x2E, 0x0D, 0xFF, 0xFF, 0xFF, 0xFF,
    0x7A, 0xFF, 0x75, 0xFF, 0x66, 0x0F, 0x2E, 0x15
};
static const bool kScheduleMask[] = {
    true, true, true, true, false, false, false, false,
    true, false, true, false, true, true, true, true
};

static bool match_pattern(const uint8_t *data, const uint8_t *pat,
                          const bool *mask, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (mask[i] && data[i] != pat[i]) {
            return false;
        }
    }
    return true;
}

static uintptr_t scan_pattern(const uint8_t *buf, size_t len,
                              const uint8_t *pat, const bool *mask, size_t n) {
    if (len < n) {
        return SIZE_MAX;
    }
    for (size_t i = 0; i + n <= len; ++i) {
        if (match_pattern(buf + i, pat, mask, n)) {
            return i;
        }
    }
    return SIZE_MAX;
}

struct NetEaseMem {
    DWORD pid = 0;
    HANDLE hProcess = nullptr;
    uintptr_t schedule_ptr = 0;
};

static void mem_close(NetEaseMem &m) {
    if (m.hProcess) {
        CloseHandle(m.hProcess);
        m.hProcess = nullptr;
    }
    m.pid = 0;
    m.schedule_ptr = 0;
}

static bool mem_find_schedule(NetEaseMem &m, DWORD preferred_pid = 0) {
    mem_close(m);

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return false;
    }
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    bool ok = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"cloudmusic.exe") != 0) {
                continue;
            }
            DWORD pid = pe.th32ProcessID;
            if (preferred_pid && pid != preferred_pid) continue;
            HANDLE msnap = CreateToolhelp32Snapshot(
                TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
            MODULEENTRY32W me;
            me.dwSize = sizeof(me);
            if (Module32FirstW(msnap, &me)) {
                do {
                    if (_wcsicmp(me.szModule, L"cloudmusic.dll") != 0) {
                        continue;
                    }
                    uintptr_t base = (uintptr_t)me.modBaseAddr;
                    HANDLE h = OpenProcess(
                        PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
                    if (!h) {
                        break;
                    }

                    uint8_t dos[0x40] = {};
                    SIZE_T rd = 0;
                    if (!ReadProcessMemory(h, (LPCVOID)base, dos, sizeof(dos), &rd) || rd != sizeof(dos) || dos[0] != 'M' || dos[1] != 'Z') { CloseHandle(h); break; }
                    int32_t ntOff = *(int32_t *)(dos + 0x3C);
                    if (ntOff < 0 || (size_t)ntOff + 0x100 > me.modBaseSize) { CloseHandle(h); break; }
                    uint8_t nt[0x100] = {};
                    if (!ReadProcessMemory(h, (LPCVOID)(base + ntOff), nt, sizeof(nt), &rd) || rd != sizeof(nt) || memcmp(nt, "PE\0\0", 4) != 0) { CloseHandle(h); break; }
                    uint16_t numSec = *(uint16_t *)(nt + 6);
                    uint16_t optSize = *(uint16_t *)(nt + 4 + 16);
                    if (numSec > 96) { CloseHandle(h); break; }

                    uintptr_t textStart = 0;
                    size_t textSize = 0;
                    for (int i = 0; i < numSec; ++i) {
                        uintptr_t secOff = ntOff + 4 + 20 + optSize + (uintptr_t)i * 40;
                        uint8_t sec[40] = {};
                        if (secOff + sizeof(sec) > me.modBaseSize || !ReadProcessMemory(h, (LPCVOID)(base + secOff), sec, sizeof(sec), &rd) || rd != sizeof(sec)) break;
                        if (memcmp(sec, ".text", 5) == 0) {
                            textStart = base + *(uint32_t *)(sec + 12);
                            textSize = *(uint32_t *)(sec + 8);
                            break;
                        }
                    }

                    uintptr_t sched = 0;
                    if (textStart && textSize > 0 && textSize < 0x2000000) {
                        uint8_t *buf = (uint8_t *)malloc(textSize);
                        if (buf) {
                            bool readable = ReadProcessMemory(h, (LPCVOID)textStart, buf, textSize, &rd) && rd == textSize;
                            size_t off = readable ? scan_pattern(buf, textSize, kSchedulePattern,
                                                      kScheduleMask, sizeof(kSchedulePattern)) : SIZE_MAX;
                            if (off != SIZE_MAX) {
                                uintptr_t instr = textStart + off;
                                int32_t disp = *(int32_t *)(buf + off + 4);
                                sched = instr + 4 + 4 + disp;
                            }
                            free(buf);
                        }
                    }

                    if (sched) {
                        m.pid = pid;
                        m.hProcess = h;
                        m.schedule_ptr = sched;
                        ok = true;
                    } else {
                        CloseHandle(h);
                    }
                    break;
                } while (Module32NextW(msnap, &me));
            }
            CloseHandle(msnap);
            if (ok) {
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return ok;
}

static double mem_read_position(NetEaseMem &m) {
    if (!m.hProcess || !m.schedule_ptr) {
        return -1.0;
    }
    double v = 0;
    SIZE_T rd = 0;
    if (ReadProcessMemory(m.hProcess, (LPCVOID)m.schedule_ptr, &v, 8, &rd) && rd == 8) {
        return v;
    }
    return -1.0;
}

static bool process_alive(HANDLE h) {
    if (!h) {
        return false;
    }
    DWORD code = 0;
    return GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
}

/* ------------------------------------------------------------------ */
/* UIA window title: NetEase's real Win32 title is obfuscated, but the  */
/* accessibility (UIA) name is the current "song - artist" string.     */
/* ------------------------------------------------------------------ */

static IUIAutomation *g_uia = nullptr;

static std::string to_utf8(const wchar_t *w) {
    if (!w) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    if (n > 0) s.resize(n - 1);
    return s;
}

static bool uia_init() {
    if (g_uia) {
        return true;
    }
    HRESULT hr = CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&g_uia));
    return SUCCEEDED(hr) && g_uia != nullptr;
}

static std::string uia_window_title(DWORD pid) {
    if (!uia_init()) {
        return "";
    }
    IUIAutomationElement *root = nullptr;
    g_uia->GetRootElement(&root);
    if (!root) {
        return "";
    }

    VARIANT var;
    VariantInit(&var);
    var.vt = VT_I4;
    var.lVal = (LONG)pid;

    IUIAutomationCondition *cond = nullptr;
    IUIAutomationElementArray *arr = nullptr;
    std::string result;

    if (SUCCEEDED(g_uia->CreatePropertyCondition(UIA_ProcessIdPropertyId, var, &cond)) &&
        SUCCEEDED(root->FindAll(TreeScope_Children, cond, &arr))) {
        int count = 0;
        arr->get_Length(&count);
        for (int i = 0; i < count; ++i) {
            IUIAutomationElement *el = nullptr;
            if (FAILED(arr->GetElement(i, &el))) {
                continue;
            }
            BSTR name = nullptr;
            el->get_CurrentName(&name);
            if (name) {
                std::string s = to_utf8(name);
                SysFreeString(name);
                if (s.find(" - ") != std::string::npos) {
                    result = s;
                    el->Release();
                    break;
                }
            }
            el->Release();
        }
    }
    if (arr) arr->Release();
    if (cond) cond->Release();
    root->Release();
    return result;
}

/* ------------------------------------------------------------------ */

DWORD process_id(const wchar_t *name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return false;
    }
    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(pe);
    DWORD found = 0;
    if (Process32First(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, name) == 0) {
                found = pe.th32ProcessID;
                break;
            }
        } while (Process32Next(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

static std::wstring wide_path(const std::string &path) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
    if (!n) return {};
    std::wstring result(n, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, &result[0], n);
    result.resize(n - 1);
    return result;
}

static std::string netease_file(const wchar_t *name) {
    wchar_t appdata[32768] = {};
    DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, 32768);
    std::wstring path = length && length < 32768 ? appdata : L".";
    path += L"\\Netease\\CloudMusic\\webdata\\file\\";
    path += name;
    return to_utf8(path.c_str());
}

std::string playing_list_path() { return netease_file(L"playingList"); }
std::string fm_play_path() { return netease_file(L"fmPlay"); }

bool read_file(const std::string &path, std::string &out) {
    FILE *f = nullptr;
    if (_wfopen_s(&f, wide_path(path).c_str(), L"rb") != 0 || !f) return false;
    bool ok = fseek(f, 0, SEEK_END) == 0;
    long size = ok ? ftell(f) : -1;
    if (size <= 0 || size > 32 * 1024 * 1024 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }
    std::string text((size_t)size, '\0');
    size_t count = fread(&text[0], 1, text.size(), f);
    ok = count == text.size() && !ferror(f);
    fclose(f);
    if (ok) out.swap(text);
    return ok;
}

struct QueueStamp {
    FILETIME modified = {};
    DWORD high = 0, low = 0;
    bool loaded = false;
};

template<typename Parse>
static bool refresh_queue(const std::string &path, QueueStamp &stamp, Parse parse) {
    WIN32_FILE_ATTRIBUTE_DATA info = {};
    if (!GetFileAttributesExW(wide_path(path).c_str(), GetFileExInfoStandard, &info)) return false;
    if (stamp.loaded && CompareFileTime(&stamp.modified, &info.ftLastWriteTime) == 0 &&
        stamp.high == info.nFileSizeHigh && stamp.low == info.nFileSizeLow) return false;
    std::string text;
    if (!read_file(path, text) || !parse(text)) return false;
    stamp.modified = info.ftLastWriteTime;
    stamp.high = info.nFileSizeHigh;
    stamp.low = info.nFileSizeLow;
    stamp.loaded = true;
    return true;
}

void copy_utf8(const char *src, char *dst, size_t dstsz) {
    if (!src || dstsz == 0) {
        if (dstsz > 0) dst[0] = '\0';
        return;
    }
    size_t length = (std::min)(strlen(src), dstsz - 1);
    if (src[length]) {
        while (length && (static_cast<unsigned char>(src[length]) & 0xC0) == 0x80) --length;
    }
    memcpy(dst, src, length);
    dst[length] = '\0';
}

void httpsify(char *s, size_t capacity) {
    if (strncmp(s, "http://", 7) == 0) {
        size_t len = strlen(s);
        if (len + 1 >= capacity) return;
        memmove(s + 8, s + 7, len - 7 + 1);
        memcpy(s, "https://", 8);
    }
}

struct TrackInfo {
    std::string id;
    std::string title;
    std::string artist;
    std::vector<std::string> artists;
    std::string album;
    std::string cover;
    std::string source;
    int64_t duration_ms = 0;
};

static void fill_track(const WT_Json *track, TrackInfo &ti) {
    const WT_Json *v = wt_json_get(track, "id");
    if (v && wt_json_str(v)) ti.id = wt_json_str(v);
    else if (v && wt_json_type(v) == WT_JSON_NUM) ti.id = std::to_string((int64_t)wt_json_num(v));
    v = wt_json_get(track, "name");
    if (v && wt_json_str(v)) ti.title = wt_json_str(v);
    v = wt_json_get(track, "duration");
    if (v && wt_json_type(v) == WT_JSON_NUM) ti.duration_ms = (int64_t)wt_json_num(v);

    const WT_Json *artists = wt_json_get(track, "artists");
    const WT_Json *a0 = wt_json_at(artists, 0);
    if (a0) {
        v = wt_json_get(a0, "name");
        if (v && wt_json_str(v)) ti.artist = wt_json_str(v);
    }
    for (size_t i = 0; i < wt_json_len(artists); ++i) {
        const char *name = wt_json_str(wt_json_get(wt_json_at(artists, i), "name"));
        if (name && name[0]) ti.artists.emplace_back(name);
    }
    const WT_Json *album = wt_json_get(track, "album");
    if (album) {
        v = wt_json_get(album, "name");
        if (v && wt_json_str(v)) ti.album = wt_json_str(v);
        v = wt_json_get(album, "picUrl");
        if (v && wt_json_str(v)) ti.cover = wt_json_str(v);
    }
}

static std::vector<TrackInfo> parse_track_list(const std::string &text, bool *valid = nullptr) {
    if (valid) *valid = false;
    std::vector<TrackInfo> result;
    WT_Json *root = wt_json_parse(text.c_str());
    if (!root) {
        return result;
    }
    const WT_Json *list = wt_json_get(root, "list");
    if (wt_json_type(list) != WT_JSON_ARR) { wt_json_free(root); return result; }
    if (valid) *valid = true;
    size_t n = wt_json_len(list);
    for (size_t i = 0; i < n; ++i) {
        const WT_Json *item = wt_json_at(list, i);
        if (!item) continue;
        const WT_Json *track = wt_json_get(item, "track");
        if (!track) continue;
        TrackInfo ti;
        fill_track(track, ti);
        const WT_Json *scene = wt_json_get(item, "scene");
        if (scene && wt_json_str(scene)) {
            ti.source = wt_json_str(scene);
        }
        result.push_back(ti);
    }
    wt_json_free(root);
    return result;
}

/* FM mode stores the current song in fmPlay as { currentIndex, queue[] }. */
static bool parse_fm_current(const std::string &text, TrackInfo &out) {
    WT_Json *root = wt_json_parse(text.c_str());
    if (!root) {
        return false;
    }
    bool ok = false;
    const WT_Json *idx = wt_json_get(root, "currentIndex");
    const WT_Json *queue = wt_json_get(root, "queue");
    if (idx && wt_json_type(idx) == WT_JSON_NUM && wt_json_num(idx) >= 0 &&
        wt_json_num(idx) < (double)wt_json_len(queue) && floor(wt_json_num(idx)) == wt_json_num(idx)) {
        size_t i = (size_t)wt_json_num(idx);
        const WT_Json *track = wt_json_at(queue, i);
        if (track) {
            fill_track(track, out);
            out.source = "fm";
            ok = !out.title.empty();
        }
    }
    wt_json_free(root);
    return ok;
}

static bool starts_with(const std::string &s, const std::string &prefix) {
    return !prefix.empty() && s.size() >= prefix.size() &&
           s.compare(0, prefix.size(), prefix) == 0;
}

static bool title_matches(const std::string &title, const std::string &candidate) {
    if (title == candidate) return true;
    if (!starts_with(title, candidate)) return false;
    const std::string suffix = title.substr(candidate.size());
    for (const char *boundary : {" [", " (", "（", "【", "[", "("}) {
        if (starts_with(suffix, boundary)) return true;
    }
    return false;
}

static bool artist_matches(const TrackInfo &track, const std::string &artist) {
    if (artist.empty() || track.artist == artist) return true;
    for (const char *separator : {"/", " / ", " & ", ", ", "、"}) {
        std::string joined;
        for (const auto &name : track.artists) {
            if (!joined.empty()) joined += separator;
            joined += name;
        }
        if (joined == artist) return true;
    }
    return false;
}

static const TrackInfo *find_track(const std::vector<TrackInfo> &tracks, const std::string &title, const std::string &artist) {
    const TrackInfo *best = nullptr;
    bool ambiguous = false;
    for (const auto &track : tracks) {
        if (!title_matches(title, track.title) || !artist_matches(track, artist)) continue;
        if (!best || track.title.size() > best->title.size()) { best = &track; ambiguous = false; }
        else if (track.title.size() == best->title.size() && track.id != best->id) ambiguous = true;
    }
    return ambiguous ? nullptr : best;
}

static void set_track(WT_PlaybackState &state, const TrackInfo *track, const std::string &title, const std::string &artist) {
    state = {};
    state.struct_version = WT_STRUCT_VERSION;
    state.status = WT_STATUS_PLAYING;
    copy_utf8(track ? track->title.c_str() : title.c_str(), state.title, sizeof(state.title));
    copy_utf8(track ? track->artist.c_str() : artist.c_str(), state.artist, sizeof(state.artist));
    if (!track) return;
    copy_utf8(track->album.c_str(), state.album, sizeof(state.album));
    copy_utf8(track->cover.c_str(), state.cover_url, sizeof(state.cover_url));
    httpsify(state.cover_url, sizeof(state.cover_url));
    state.duration_ms = track->duration_ms;
    copy_utf8(track->id.c_str(), state.song_id, sizeof(state.song_id));
    copy_utf8(track->source.c_str(), state.source, sizeof(state.source));
}

void run() {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const std::string path = playing_list_path();
    WT_LOG_I("netease: watching %s", path.c_str());

    NetEaseMem mem;
    if (mem_find_schedule(mem)) {
        WT_LOG_I("netease: real position available (pid=%lu)", (unsigned long)mem.pid);
    } else {
        WT_LOG_W("netease: could not find schedule pointer (no real position)");
    }
    DWORD mem_pid = mem.pid;

    std::vector<TrackInfo> tracks;
    QueueStamp queue_stamp, fm_stamp;
    const std::string fm_path = fm_play_path();
    TrackInfo fm_current;
    bool have_fm = false;

    WT_PlaybackState last;
    std::memset(&last, 0, sizeof(last));

    bool was_running = false;
    PlaybackMotion motion;
    std::string current_title;
    bool have_track = false;

    ULONGLONG next_scan = GetTickCount64() + 5000;
    while (g_running.load()) {
        DWORD live_pid = process_id(L"cloudmusic.exe");
        bool running = live_pid != 0;

        if (running && (!mem.hProcess || !process_alive(mem.hProcess)) && GetTickCount64() >= next_scan) {
            next_scan = GetTickCount64() + 5000;
            if (mem.hProcess) {
                WT_LOG_I("netease: process restarted, re-locating schedule pointer");
            }
            mem_find_schedule(mem);
            mem_pid = mem.pid;
            motion.reset();
        }

        WT_PlaybackState st;
        std::memset(&st, 0, sizeof(st));
        st.struct_version = WT_STRUCT_VERSION;

        bool track_changed = false;

        if (!running) {
            st.status = WT_STATUS_STOPPED;
            have_track = false;
            current_title.clear();
            motion.reset();
        } else {
            refresh_queue(path, queue_stamp, [&](const std::string &text) {
                bool valid;
                auto next = parse_track_list(text, &valid);
                if (valid) tracks.swap(next);
                return valid;
            });
            refresh_queue(fm_path, fm_stamp, [&](const std::string &text) {
                TrackInfo next;
                if (!parse_fm_current(text, next)) return false;
                fm_current = std::move(next);
                have_fm = true;
                return true;
            });

            /* Current song from UIA window title: "song - artist". */
            std::string title = uia_window_title(mem_pid && process_alive(mem.hProcess) ? mem_pid : live_pid);
            if (!title.empty()) {
                std::string t = title, artist;
                /* Split on the LAST " - " so titles containing " - " survive. */
                size_t sep = t.rfind(" - ");
                if (sep != std::string::npos) {
                    artist = t.substr(sep + 3);
                    t = t.substr(0, sep);
                }
                if (title != current_title) {
                    current_title = title;
                    track_changed = true;
                    motion.reset();
                }

                const TrackInfo *ti = nullptr;
                if (have_fm && title_matches(t, fm_current.title) && artist_matches(fm_current, artist)) {
                    ti = &fm_current;
                } else {
                    ti = find_track(tracks, t, artist);
                }

                set_track(st, ti, t, artist);
                have_track = !t.empty();
                if (track_changed) WT_LOG_I("netease: track -> %s - %s", st.title, st.artist);
            } else if (have_track) {
                st = last;
            } else {
                st.status = WT_STATUS_STOPPED;
            }
        }

        if (have_track) {
            double pos = mem_read_position(mem);
            /* Guard against NaN/inf/garbage reads and clamp to the duration. */
            if (pos >= 0 && pos < 86400.0) {
                int64_t pos_ms = (int64_t)(pos * 1000.0);
                if (track_changed) {
                    /* New track: the schedule pointer may still report the old
                       track's position, so force 0 for this poll. */
                    pos_ms = 0;
                }
                if (st.duration_ms > 0 && pos_ms > st.duration_ms) {
                    pos_ms = st.duration_ms;
                }
                st.position_ms = pos_ms;

                const auto monotonic_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                st.status = motion.update(pos_ms / 1000.0, monotonic_ms, track_changed)
                    ? WT_STATUS_PLAYING : WT_STATUS_PAUSED;
            } else if (!track_changed && strcmp(st.song_id, last.song_id) == 0) {
                st.position_ms = last.position_ms;
                const auto monotonic_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                st.status = motion.update(st.position_ms / 1000.0, monotonic_ms)
                    ? WT_STATUS_PLAYING : WT_STATUS_PAUSED;
            }
        }

        if (was_running && !running) {
            WT_LOG_I("netease: client closed");
        }
        was_running = running;

        st.updated_at = now_ms();

        bool changed = std::strcmp(st.title, last.title) != 0 ||
                       std::strcmp(st.artist, last.artist) != 0 ||
                       std::strcmp(st.album, last.album) != 0 ||
                       std::strcmp(st.song_id, last.song_id) != 0 ||
                       std::strcmp(st.cover_url, last.cover_url) != 0 ||
                       std::strcmp(st.source, last.source) != 0 ||
                       st.duration_ms != last.duration_ms || st.status != last.status;
        if (!changed && st.title[0] &&
            (st.position_ms - last.position_ms >= 250 || last.position_ms - st.position_ms >= 250)) {
            changed = true;
        }
        if (changed) {
            last = st;
            if (g_cb) {
                g_cb(&st, g_userdata);
            }
        }

        for (int i = 0; i < 5 && g_running.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }

    if (g_uia) {
        g_uia->Release();
        g_uia = nullptr;
    }
    mem_close(mem);
    if (SUCCEEDED(com)) CoUninitialize();
}

} // namespace

extern "C" {

WT_Result wt_netease_init(WT_NETEASE_Callback cb, void *userdata) {
    g_cb = cb;
    g_userdata = userdata;
    WT_LOG_I("netease bridge initialized");
    return WT_OK;
}

WT_Result wt_netease_start(void) {
    if (g_running.load()) {
        return WT_OK;
    }
    g_running = true;
    g_thread = std::thread(run);
    WT_LOG_I("netease bridge started");
    return WT_OK;
}

WT_Result wt_netease_stop(void) {
    if (!g_running.load()) {
        return WT_OK;
    }
    g_running = false;
    if (g_thread.joinable()) {
        g_thread.join();
    }
    WT_LOG_I("netease bridge stopped");
    return WT_OK;
}

} // extern "C"
