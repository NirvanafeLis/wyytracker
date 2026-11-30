#pragma once
// Native OBS window and an offline, loopback-only browser source.
static HWND g_overlay_hwnd = nullptr;
static ICoreWebView2Controller *g_overlay_controller = nullptr;
static ICoreWebView2 *g_overlay_view = nullptr;
static std::mutex g_obs_mutex;
static std::string g_obs_state = "{\"status\":\"stopped\",\"lyrics\":[]}";
static std::string g_obs_style = "{}";
static std::atomic<bool> g_obs_running{false};
static std::thread g_obs_thread;
static SOCKET g_obs_socket = INVALID_SOCKET;
static bool g_obs_available = false;
static void post_state_to_webview();
static void open_overlay();

static void post_json(ICoreWebView2 *view, const std::string &json) {
    if (view) view->PostWebMessageAsJson(to_wide(json).c_str());
}
static void post_both(const std::string &json) {
    post_json(g_webview, json);
    post_json(g_overlay_view, json);
}
#include "floating_lyrics.h"

static std::wstring style_path() {
    wchar_t base[MAX_PATH] = {};
    GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    std::wstring dir = std::wstring(base) + L"\\wyytracker";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\obs-style.json";
}
static void load_obs_style() {
    std::ifstream input(style_path(), std::ios::binary);
    if (!input) return;
    std::string raw((std::istreambuf_iterator<char>(input)), {});
    if (raw.size() > 2200000) return;
    WT_Json *parsed = wt_json_parse(raw.c_str());
    if (parsed && wt_json_type(parsed) == WT_JSON_OBJ) g_obs_style = raw;
    wt_json_free(parsed);
}
static bool save_obs_style(const std::string &raw) {
    if (raw.size() > 2200000) return false;
    WT_Json *parsed = wt_json_parse(raw.c_str());
    bool valid = parsed && wt_json_type(parsed) == WT_JSON_OBJ;
    wt_json_free(parsed);
    if (!valid) return false;
    auto target = style_path(), temp = target + L".tmp";
    { std::ofstream out(temp, std::ios::binary | std::ios::trunc);
      if (!out) return false;
      out.write(raw.data(), raw.size()); out.flush(); if (!out) return false; }
    if (!MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
    { std::lock_guard<std::mutex> guard(g_obs_mutex); g_obs_style = raw; }
    post_both("{\"type\":\"overlay_style\",\"style\":" + raw + "}");
    return true;
}
static std::vector<std::string> g_connection_history;
static void post_connection_history(ICoreWebView2 *view) {
    std::string json="{\"type\":\"connection_history\",\"entries\":[";
    for(size_t i=0;i<g_connection_history.size();++i){if(i)json+=',';json+=g_connection_history[i];}
    json+="]}";post_json(view,json);
}
static void record_connection_event(const WT_NetworkEvent &event) {
    static unsigned version=0;
    static WT_NetworkStatus previous=WT_NET_NOT_CONFIGURED;
    if(version!=event.config_version){version=event.config_version;previous=WT_NET_NOT_CONFIGURED;g_connection_history.clear();}
    const bool routine=!event.forced&&(event.phase==1?event.status==WT_NET_CONNECTED:event.status==WT_NET_CONNECTED&&previous==WT_NET_CONNECTED);
    if(event.phase!=1)previous=event.status;
    if(routine)return;
    SYSTEMTIME time;GetLocalTime(&time);char stamp[16];
    snprintf(stamp,sizeof(stamp),"%02u:%02u:%02u",time.wHour,time.wMinute,time.wSecond);
    std::string json="{\"time\":";json_escape_to(json,stamp);
    json+=",\"phase\":"+std::to_string(event.phase)+",\"forced\":"+(event.forced?"true":"false");
    json+=",\"http_status\":"+std::to_string(event.http_status)+",\"version\":"+std::to_string(event.config_version);
    json+=",\"status\":";json_escape_to(json,event.status==WT_NET_CONNECTED?"connected":event.status==WT_NET_DISCONNECTED?"disconnected":"not_configured");
    json+=",\"error\":";json_escape_to(json,event.error);json+="}";
    if(g_connection_history.size()>=100)g_connection_history.erase(g_connection_history.begin());
    g_connection_history.push_back(json);
    post_json(g_webview,"{\"type\":\"connection_event\",\"entry\":"+json+"}");
}
static void post_config(ICoreWebView2 *view) {
    std::string json = "{\"type\":\"config\",\"config\":{";
    const char *keys[] = {"worker_url","device_token","device_id","device_name","proxy"};
    const char *values[] = {g_cfg.worker_url,g_cfg.device_token,g_cfg.device_id,g_cfg.device_name,g_cfg.proxy};
    for (int i=0;i<5;++i) { if(i) json+=','; json_escape_to(json,keys[i]); json+=':'; json_escape_to(json,values[i]); }
    json += ",\"startup_mode\":\"";
    json += g_cfg.startup_mode == WT_STARTUP_FOREGROUND ? "foreground" : g_cfg.startup_mode == WT_STARTUP_BACKGROUND ? "background" : "off";
    json += "\"";
    json += "},\"local_url\":";
    json_escape_to(json,g_obs_available ? "http://127.0.0.1:18765/overlay.html" : "");
    { std::lock_guard<std::mutex> guard(g_obs_mutex); json += ",\"style\":" + g_obs_style + "}"; }
    post_json(view,json);
    post_connection_history(view);
    post_json(view,"{\"type\":\"floating_config\",\"floating\":"+floating_json(g_floating)+"}");
    { std::lock_guard<std::mutex> guard(g_obs_mutex); post_json(view,"{\"type\":\"overlay_style\",\"style\":"+g_obs_style+"}"); }
}
static bool local_page(const wchar_t *uri) {
    if (!uri) return false;
    const std::wstring prefix=L"https://app.wyytracker.local/";
    return std::wstring(uri).compare(0,prefix.size(),prefix)==0;
}
static void apply_window_theme(bool dark) {
    using SetAttribute = HRESULT (WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    static HMODULE module = LoadLibraryW(L"dwmapi.dll");
    static auto set_attribute = module ? reinterpret_cast<SetAttribute>(GetProcAddress(module,"DwmSetWindowAttribute")) : nullptr;
    if (!set_attribute) return;
    BOOL enabled = dark;
    if (FAILED(set_attribute(g_hwnd,20,&enabled,sizeof(enabled)))) set_attribute(g_hwnd,19,&enabled,sizeof(enabled));
}
static void configure_view(ICoreWebView2 *view) {
    ComPtr<ICoreWebView2_3> view3;
    if (SUCCEEDED(view->QueryInterface(IID_PPV_ARGS(&view3))))
        view3->SetVirtualHostNameToFolderMapping(L"app.wyytracker.local",web_dir().c_str(),COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
    ComPtr<ICoreWebView2Settings> settings;
    view->get_Settings(&settings);
    if(settings){settings->put_AreDefaultContextMenusEnabled(FALSE);settings->put_IsStatusBarEnabled(FALSE);}
    EventRegistrationToken nav{},msg{};
    view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
        [](ICoreWebView2 *,ICoreWebView2NavigationStartingEventArgs *args)->HRESULT {
            LPWSTR uri=nullptr;args->get_Uri(&uri);
            if(!local_page(uri)) args->put_Cancel(TRUE);
            CoTaskMemFree(uri); return S_OK;
        }).Get(),&nav);
    view->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
        [](ICoreWebView2 *sender,ICoreWebView2WebMessageReceivedEventArgs *args)->HRESULT {
            LPWSTR source=nullptr;args->get_Source(&source);bool trusted=local_page(source);CoTaskMemFree(source);if(!trusted)return S_OK;
            LPWSTR raw=nullptr;args->get_WebMessageAsJson(&raw);if(!raw)return S_OK;
            std::string utf8=to_utf8(raw);CoTaskMemFree(raw);
            WT_Json *root=wt_json_parse(utf8.c_str());if(!root)return S_OK;
            const char *type=wt_json_str(wt_json_get(root,"type"));
            if(type && strcmp(type,"ready")==0){
                post_config(sender);post_state_to_webview();
                if(sender==g_webview && g_close_requested)post_json(sender,"{\"type\":\"close_requested\"}");
            }
            else if(type && strcmp(type,"close_action")==0 && sender==g_webview && g_close_requested){
                const char *action=wt_json_str(wt_json_get(root,"action"));
                if(action && strcmp(action,"exit")==0){g_close_requested=false;PostMessageW(g_hwnd,WM_COMMAND,IDM_EXIT,0);}
                else if(action && strcmp(action,"tray")==0){g_close_requested=false;ShowWindow(g_hwnd,SW_HIDE);}
                else if(action && strcmp(action,"cancel")==0){g_close_requested=false;}
            }
            else if(type && strcmp(type,"open_overlay")==0){open_overlay();}
            else if(type && sender==g_webview && (strcmp(type,"floating_settings")==0 || strcmp(type,"toggle_floating")==0)){
                bool ok=change_floating(wt_json_get(root,"floating"),strcmp(type,"toggle_floating")==0);
                post_json(sender,ok?"{\"type\":\"floating_saved\",\"ok\":true}":"{\"type\":\"floating_saved\",\"ok\":false}");
            }
            else if(type && strcmp(type,"retry")==0){wt_network_retry();}
            else if(type && strcmp(type,"author_link")==0 && sender==g_webview){
                const char *link=wt_json_str(wt_json_get(root,"link"));
                if(link && strcmp(link,"github")==0)ShellExecuteW(nullptr,L"open",L"https://github.com/NirvanafeLis",nullptr,nullptr,SW_SHOWNORMAL);
                else if(link && strcmp(link,"homepage")==0)ShellExecuteW(nullptr,L"open",L"https://maonie.nekoweb.org/",nullptr,nullptr,SW_SHOWNORMAL);
            }
            else if(type && strcmp(type,"app_theme")==0 && sender==g_webview){
                const WT_Json *dark=wt_json_get(root,"dark");
                if(wt_json_type(dark)==WT_JSON_BOOL)apply_window_theme(wt_json_bool(dark));
            }
            else if(type && strcmp(type,"settings")==0 && sender==g_webview){apply_settings_json(utf8);}
            else if(type && strcmp(type,"overlay_style")==0 && sender==g_webview){
                const char *style=wt_json_str(wt_json_get(root,"json"));
                bool ok=style && save_obs_style(style);
                post_json(sender,ok?"{\"type\":\"style_saved\",\"ok\":true}":"{\"type\":\"style_saved\",\"ok\":false}");
            }
            wt_json_free(root);return S_OK;
        }).Get(),&msg);
}
static void minimum_client_size(HWND hwnd, MINMAXINFO *info, int width, int height) {
    const UINT dpi = GetDpiForWindow(hwnd);
    RECT rc = {0, 0, MulDiv(width, dpi, 96), MulDiv(height, dpi, 96)};
    AdjustWindowRectExForDpi(&rc, static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE)), FALSE,
                            static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE)), dpi);
    info->ptMinTrackSize = {rc.right - rc.left, rc.bottom - rc.top};
}
static void apply_dpi_bounds(HWND hwnd, LPARAM lp) {
    const RECT *rc = reinterpret_cast<const RECT *>(lp);
    SetWindowPos(hwnd, nullptr, rc->left, rc->top, rc->right - rc->left, rc->bottom - rc->top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}
static LRESULT CALLBACK OverlayProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_SIZE && wp!=SIZE_MINIMIZED && g_overlay_controller){RECT rc;GetClientRect(hwnd,&rc);g_overlay_controller->put_Bounds(rc);return 0;}
    if(msg==WM_GETMINMAXINFO){DefWindowProcW(hwnd,msg,wp,lp);minimum_client_size(hwnd,reinterpret_cast<MINMAXINFO*>(lp),320,180);return 0;}
    if(msg==WM_DPICHANGED){apply_dpi_bounds(hwnd,lp);return 0;}
    if(msg==WM_DESTROY){
        if(g_overlay_controller){g_overlay_controller->Close();g_overlay_controller->Release();g_overlay_controller=nullptr;}
        if(g_overlay_view){g_overlay_view->Release();g_overlay_view=nullptr;}
        g_overlay_hwnd=nullptr;return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
static void open_overlay() {
    if(g_overlay_hwnd){ShowWindow(g_overlay_hwnd,SW_RESTORE);SetForegroundWindow(g_overlay_hwnd);return;}
    if(!g_env)return;
    WNDCLASSEXW wc={};wc.cbSize=sizeof(wc);wc.lpfnWndProc=OverlayProc;wc.hInstance=g_inst;wc.lpszClassName=L"wyytrackerOBS";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hIcon=LoadIcon(g_inst,MAKEINTRESOURCE(IDI_APP));wc.hbrBackground=(HBRUSH)GetStockObject(BLACK_BRUSH);RegisterClassExW(&wc);
    g_overlay_hwnd=CreateWindowExW(0,wc.lpszClassName,L"wyytracker — OBS 抓取",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,960,400,nullptr,nullptr,g_inst,nullptr);
    if(!g_overlay_hwnd)return;
    const HWND target=g_overlay_hwnd;ShowWindow(target,SW_SHOW);
    g_env->CreateCoreWebView2Controller(target,Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
        [target](HRESULT hr,ICoreWebView2Controller *ctrl)->HRESULT{
            if(FAILED(hr)||!ctrl)return hr;
            if(g_overlay_hwnd!=target||!IsWindow(target)){ctrl->Close();return S_OK;}
            ctrl->AddRef();g_overlay_controller=ctrl;ctrl->get_CoreWebView2(&g_overlay_view);
            configure_view(g_overlay_view);
            ComPtr<ICoreWebView2Controller2> ctrl2;if(SUCCEEDED(ctrl->QueryInterface(IID_PPV_ARGS(&ctrl2)))){COREWEBVIEW2_COLOR transparent={0,0,0,0};ctrl2->put_DefaultBackgroundColor(transparent);}
            RECT rc;GetClientRect(target,&rc);ctrl->put_Bounds(rc);g_overlay_view->Navigate(page_url("overlay.html").c_str());return S_OK;
        }).Get());
}
static bool socket_send(SOCKET client,const std::string &bytes){
    size_t offset=0;while(offset<bytes.size()){int n=send(client,bytes.data()+offset,(int)std::min<size_t>(bytes.size()-offset,32768),0);if(n<=0)return false;offset+=n;}return true;
}
static void serve_obs_client(SOCKET client){
    DWORD timeout=1500;setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,(char*)&timeout,sizeof(timeout));setsockopt(client,SOL_SOCKET,SO_SNDTIMEO,(char*)&timeout,sizeof(timeout));
    std::string request;char buffer[2048];
    while(request.find("\r\n\r\n")==std::string::npos && request.size()<8192){int n=recv(client,buffer,sizeof(buffer),0);if(n<=0)return;request.append(buffer,n);}
    size_t end=request.find("\r\n");if(end==std::string::npos)return;
    std::string first=request.substr(0,end),lower=request;std::transform(lower.begin(),lower.end(),lower.begin(),[](unsigned char c){return (char)std::tolower(c);});
    bool host=lower.find("\r\nhost: 127.0.0.1:18765\r\n")!=std::string::npos || lower.find("\r\nhost: localhost:18765\r\n")!=std::string::npos;
    int status=200;std::string body,mime="application/json; charset=utf-8";
    if(!host || first.rfind("GET ",0)!=0){status=403;body="{\"error\":\"forbidden\"}";}
    else {
        size_t space=first.find(' ',4);std::string path=first.substr(4,space-4);path=path.substr(0,path.find('?'));
        if(path=="/state"){std::lock_guard<std::mutex> guard(g_obs_mutex);body=g_obs_state;}
        else if(path=="/overlay-style"){std::lock_guard<std::mutex> guard(g_obs_mutex);body=g_obs_style;}
        else {
            const char *allowed[]={"/overlay.html","/overlay.css","/overlay-style.js","/app.js"};bool found=false;for(auto name:allowed)if(path==name)found=true;
            if(!found){status=404;body="{\"error\":\"not_found\"}";}
            else {std::ifstream input(web_dir()+to_wide(path),std::ios::binary);if(!input){status=404;body="{}";}else{body.assign(std::istreambuf_iterator<char>(input),{});mime=path.find(".html")!=std::string::npos?"text/html; charset=utf-8":path.find(".css")!=std::string::npos?"text/css; charset=utf-8":"text/javascript; charset=utf-8";}}
        }
    }
    std::string headers="HTTP/1.1 "+std::to_string(status)+(status==200?" OK\r\n":" Error\r\n");
    headers+="Content-Type: "+mime+"\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\nContent-Length: "+std::to_string(body.size())+"\r\n\r\n";
    socket_send(client,headers+body);
}
static void start_obs_server(){
    WSADATA ws{};if(WSAStartup(MAKEWORD(2,2),&ws)!=0)return;
    SOCKET sock=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);if(sock==INVALID_SOCKET){WSACleanup();return;}
    BOOL exclusive=TRUE;setsockopt(sock,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,(char*)&exclusive,sizeof(exclusive));
    sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(18765);addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if(bind(sock,(sockaddr*)&addr,sizeof(addr))==SOCKET_ERROR||listen(sock,8)==SOCKET_ERROR){closesocket(sock);WSACleanup();return;}
    g_obs_socket=sock;g_obs_running=true;g_obs_available=true;
    g_obs_thread=std::thread([sock]{while(g_obs_running){fd_set reads;FD_ZERO(&reads);FD_SET(sock,&reads);timeval tv{0,250000};if(select(0,&reads,nullptr,nullptr,&tv)<=0)continue;SOCKET client=accept(sock,nullptr,nullptr);if(client!=INVALID_SOCKET){serve_obs_client(client);closesocket(client);}}});
}
static void stop_obs_server(){
    if(!g_obs_available)return;g_obs_running=false;if(g_obs_thread.joinable())g_obs_thread.join();closesocket(g_obs_socket);g_obs_socket=INVALID_SOCKET;g_obs_available=false;WSACleanup();
}
