#include <windows.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "wt_core.h"
#include "wt_config.h"
#include "wt_events.h"
#include "wt_json.h"
#include "wt_network.h"
#include "wt_logger.h"
#include "../client/gui/startup_mode.h"
#include "../client/gui/network_notice.h"
#include "../client/platforms/windows/netease_bridge.cpp"

static std::atomic<int> uploads{0};
static std::atomic<int> in_flight{0};
static std::atomic<int> event_count{0};
static WT_EventType last_event;
static void event_cb(WT_EventType event, const void *, void *) { ++event_count; last_event = event; }
extern "C" WT_Result wt_http_post(const char *, const char *, const char *, WT_HttpResponse *response) {
    ++uploads;
    in_flight = 1;
    Sleep(100);
    response->status_code = 200;
    response->body[0] = 0;
    in_flight = 0;
    return WT_OK;
}
extern "C" const char *wt_http_last_error() { return "error"; }

int main() {
    assert(startup_command(L"C:\\test app\\tracker.exe",WT_STARTUP_FOREGROUND)==L"\"C:\\test app\\tracker.exe\"");
    assert(startup_command(L"C:\\test app\\tracker.exe",WT_STARTUP_BACKGROUND)==L"\"C:\\test app\\tracker.exe\" --minimized");
    const wchar_t *registry_path=L"Software\\wyytracker\\StartupRegression";
    for(auto mode:{WT_STARTUP_FOREGROUND,WT_STARTUP_BACKGROUND,WT_STARTUP_OFF}) {
        assert(write_startup_mode(registry_path,L"test",L"C:\\test app\\tracker.exe",mode)==ERROR_SUCCESS);
        wchar_t command[256]={};DWORD bytes=sizeof(command);
        LSTATUS result=RegGetValueW(HKEY_CURRENT_USER,registry_path,L"test",RRF_RT_REG_SZ,nullptr,command,&bytes);
        if(mode==WT_STARTUP_OFF)assert(result==ERROR_FILE_NOT_FOUND);
        else {assert(result==ERROR_SUCCESS);assert(command==startup_command(L"C:\\test app\\tracker.exe",mode));}
    }
    RegDeleteKeyW(HKEY_CURRENT_USER,registry_path);
    NetworkNoticeGate gate;WT_NetworkEvent notification={WT_NET_DISCONNECTED,0,"failed"};
    assert(gate.accept(notification));assert(!gate.accept(notification));notification.forced=1;assert(gate.accept(notification));
    notification.status=WT_NET_CONNECTED;assert(!gate.accept(notification));notification.status=WT_NET_DISCONNECTED;notification.forced=0;assert(gate.accept(notification));
    const char *invalid[] = {"\"unterminated", "\"\\u", "\"\\u123", "\"\\uZZZZ\"", "\"\\q\"", "\"\\uD800\"", "\"\\uDC00\"", "\"\\u0000\"", "\"raw\ncontrol\"", "01", "1.", "1e+", "-", "1e9999", "[1,]", "{\"a\":1,}"};
    for (auto value : invalid) { auto parsed = wt_json_parse(value); assert(!parsed); }
    std::string nested(150, '['); nested += "0"; nested += std::string(150, ']'); assert(!wt_json_parse(nested.c_str()));
    auto parsed = wt_json_parse("{\"x\":\"\\uD83D\\uDE00\\n\\t\",\"n\":-1.25e2}");assert(parsed);assert(wt_json_num(wt_json_get(parsed,"n")) == -125);wt_json_free(parsed);
    for (int i=0;i<2000;++i) {
        std::string malformed="\"\\u"+std::string(i%5,'f');
        parsed=wt_json_parse(malformed.c_str());assert(!parsed);
    }
    TrackInfo a, b; a.title=b.title="same";a.artist="one";b.artist="two";std::vector<TrackInfo> tracks={a,b};assert(find_track(tracks,"same","two")->artist=="two");
    const auto queue=parse_track_list("{\"list\":[{\"track\":{\"id\":123,\"name\":\"test\"}}]}");assert(queue.size()==1&&queue[0].id=="123"&&queue[0].duration_ms==0);
    char cover[12]="http://test";httpsify(cover,sizeof(cover));assert(strcmp(cover,"http://test")==0);
    WT_Config config;wt_config_defaults(&config);assert(config.upload_interval_sec==5);
    const char *filename="config-regression-中文.ini";
    assert(wt_config_save(&config,filename)==WT_OK);
    assert(wt_config_load(&config,filename)==WT_OK);
    for(auto mode:{WT_STARTUP_FOREGROUND,WT_STARTUP_BACKGROUND,WT_STARTUP_OFF}) {
        config.startup_mode=mode;assert(wt_config_save(&config,filename)==WT_OK);
        WT_Config loaded;assert(wt_config_load(&loaded,filename)==WT_OK);assert(loaded.startup_mode==mode);
    }
    const auto file=CreateFileW(L"config-regression-中文.ini",GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);assert(file!=INVALID_HANDLE_VALUE);
    strcpy(config.device_name,"must-not-save");assert(wt_config_save(&config,filename)==WT_ERR_IO);CloseHandle(file);
    WT_Config reloaded;assert(wt_config_load(&reloaded,filename)==WT_OK);assert(strcmp(reloaded.device_name,"must-not-save")!=0);DeleteFileW(L"config-regression-中文.ini");
    assert(wt_core_init(&config)==WT_OK);wt_log_set_level(WT_LOG_ERROR);wt_event_subscribe(event_cb,nullptr);
    WT_PlaybackState state={};strcpy(state.title,"same");strcpy(state.artist,"one");strcpy(state.song_id,"A");state.status=WT_STATUS_PAUSED;
    wt_core_update_state(&state);assert(last_event==WT_EVENT_TRACK_CHANGED);
    strcpy(state.song_id,"B");wt_core_update_state(&state);assert(event_count==2&&last_event==WT_EVENT_TRACK_CHANGED);
    strcpy(state.artist,"two");wt_core_update_state(&state);assert(event_count==3&&last_event==WT_EVENT_TRACK_CHANGED);
    state.position_ms=5000;wt_core_update_state(&state);assert(last_event==WT_EVENT_POSITION_UPDATED);
    memset(state.title,1,sizeof(state.title)-1);state.title[sizeof(state.title)-1]=0;
    auto json=wt_upload_build_json(&state,"device\n\"\\");assert(json&&strlen(json)>1000);parsed=wt_json_parse(json);assert(parsed);assert(strcmp(wt_json_str(wt_json_get(parsed,"title")),state.title)==0);wt_json_free(parsed);free(json);
    wt_network_init("https://example.invalid","","regression");wt_network_set_interval(1);
    for(int cycle=0;cycle<3;++cycle) {
        int before=uploads;
        assert(wt_network_start()==WT_OK);wt_network_retry();
        for(int i=0;i<100&&!in_flight;++i)Sleep(5);assert(in_flight);
        wt_network_stop();assert(uploads==before+1);
        int stopped=uploads;wt_core_update_state(&state);Sleep(20);assert(uploads==stopped);
    }
    wt_core_shutdown();
    puts("PASS: strict JSON, Unicode config and failed-save preservation, same-title identity, queue numeric IDs, upload escaping, repeated network start/stop without final stale upload.");
}
