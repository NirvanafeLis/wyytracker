#define NOMINMAX
#include <windows.h>
#include <algorithm>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#include <cassert>
#include <chrono>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "wt_types.h"
#include "wt_json.h"
#include "wt_network.h"
extern "C" WT_Result wt_http_get(const char *,const char *,WT_HttpResponse *response){
    std::ifstream in("floating-render.png",std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(in)),{});
    if(bytes.empty()||bytes.size()>=sizeof(response->body))return WT_ERR_IO;
    memcpy(response->body,bytes.data(),bytes.size());response->body_len=bytes.size();response->status_code=200;return WT_OK;
}

static HWND g_hwnd=nullptr;
static HINSTANCE g_inst=GetModuleHandleW(nullptr);
static std::string last_message;
static void navigate_settings(){}
static void post_both(const std::string &json){last_message=json;}
static std::wstring to_wide(const std::string &s){int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,nullptr,0);std::wstring out(n,L'\0');MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,out.data(),n);out.resize(n-1);return out;}
static void json_escape_to(std::string &out,const char *s){out+='"';while(*s){if(*s=='"'||*s=='\\')out+='\\';out+=*s++;}out+='"';}
static size_t transparent_pixels=0,ink_pixels=0;
static int renders=0;
static unsigned primary_alpha=0;
static bool saw_gradient=false;
static bool save_image=false;
static BOOL capture_layer(HWND window,HDC screen,POINT *destination,SIZE *size,HDC source,POINT *origin,COLORREF key,BLENDFUNCTION *blend,DWORD flags){
    DIBSECTION dib={};assert(GetObjectW(GetCurrentObject(source,OBJ_BITMAP),sizeof(dib),&dib));
    auto pixels=static_cast<unsigned char*>(dib.dsBm.bmBits);transparent_pixels=ink_pixels=0;primary_alpha=0;
    unsigned light=0,dark=255;
    for(int y=0;y<size->cy;++y)for(int x=0;x<size->cx;++x){auto p=pixels+y*dib.dsBm.bmWidthBytes+x*4;if(!p[3])++transparent_pixels;else ++ink_pixels;if(y>=46&&y<90){primary_alpha=(std::max)(primary_alpha,static_cast<unsigned>(p[3]));if(p[3]==255){light=(std::max)(light,static_cast<unsigned>(p[0]));dark=(std::min)(dark,static_cast<unsigned>(p[0]));}}assert(p[0]<=p[3]&&p[1]<=p[3]&&p[2]<=p[3]);}
    if(light>dark+10)saw_gradient=true;
    assert(transparent_pixels>0&&ink_pixels>0);assert(blend->AlphaFormat==AC_SRC_ALPHA&&blend->SourceConstantAlpha==255);++renders;
    if(save_image){Gdiplus::Bitmap image(size->cx,size->cy,dib.dsBm.bmWidthBytes,PixelFormat32bppPARGB,pixels);CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};assert(image.Save(L"floating-render.png",&png)==Gdiplus::Ok);}
    BOOL ok=UpdateLayeredWindow(window,screen,destination,size,source,origin,key,blend,flags);assert(ok);return ok;
}
#define UpdateLayeredWindow capture_layer
#include "../client/gui/floating_lyrics.h"
#undef UpdateLayeredWindow

static WT_Json *parse(const char *value){auto root=wt_json_parse(value);assert(root);return root;}
int main(){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t temp[MAX_PATH];GetTempPathW(MAX_PATH,temp);std::wstring profile=std::wstring(temp)+L"wyytracker-floating-test-"+std::to_wstring(GetCurrentProcessId());assert(CreateDirectoryW(profile.c_str(),nullptr));SetEnvironmentVariableW(L"LOCALAPPDATA",profile.c_str());
    g_hwnd=CreateWindowExW(0,L"STATIC",L"test",WS_POPUP,50,50,100,100,nullptr,nullptr,g_inst,nullptr);assert(g_hwnd);load_floating();assert(g_gdiplus);assert(!g_floating.enabled);
    for(const char *bad:{"{\"fontSize\":0}","{\"fontSize\":40.5}","{\"fontSize\":101}","{\"color\":\"#fff\"}","{\"enabled\":1}","{\"fontWeight\":500}","{\"align\":\"other\"}","{\"outline\":5}"}){auto root=parse(bad);assert(!change_floating(root));wt_json_free(root);}
    auto enable=parse("{\"enabled\":true}");assert(change_floating(enable));wt_json_free(enable);assert(g_floating_hwnd&&IsWindowVisible(g_floating_hwnd));assert((GetWindowLongPtrW(g_floating_hwnd,GWL_STYLE)&WS_CAPTION)==0);assert(GetWindowLongPtrW(g_floating_hwnd,GWL_EXSTYLE)&WS_EX_LAYERED);assert(GetWindowLongPtrW(g_floating_hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST);
    WT_PlaybackState state={};strcpy(state.title,"曲名在这里显示");strcpy(state.artist,"歌手在这里显示");state.status=WT_STATUS_PAUSED;state.position_ms=1500;state.duration_ms=300000;
    const std::string lyrics="[{\"time\":1000,\"t\":\"歌词在这里显示\",\"tr\":\"译文在这里显示\"},{\"time\":2000,\"t\":\"second\",\"tr\":\"translation\"}]";
    save_image=true;update_floating(state,lyrics);save_image=false;assert(g_floating_text==L"歌词在这里显示");assert(g_floating_translation==L"译文在这里显示");int previous=renders;update_floating(state,lyrics);assert(renders==previous);
    auto alpha=parse("{\"lyricOpacity\":25,\"translationOpacity\":50,\"translationSize\":30,\"outline\":0}");assert(change_floating(alpha));wt_json_free(alpha);assert(primary_alpha>0&&primary_alpha<=63);assert(g_floating.translationSize==30&&g_floating.translationOpacity==50);
    auto restoreAlpha=parse("{\"lyricOpacity\":100,\"translationOpacity\":100,\"outline\":2}");assert(change_floating(restoreAlpha));wt_json_free(restoreAlpha);
    state.position_ms=2500;update_floating(state,lyrics);assert(g_floating_text==L"second");state.position_ms=1500;update_floating(state,lyrics);assert(g_floating_text==L"歌词在这里显示");
    state.status=WT_STATUS_PLAYING;state.position_ms=1500;state.updated_at=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()-700;update_floating(state,lyrics);assert(g_floating_text==L"second");
    auto lock=parse("{\"locked\":true,\"topmost\":false,\"translation\":false,\"fontSize\":50,\"fontFamily\":\"missing-font-for-fallback\",\"color\":\"#ff0000\",\"align\":\"left\"}");assert(change_floating(lock));wt_json_free(lock);assert(!(GetWindowLongPtrW(g_floating_hwnd,GWL_EXSTYLE)&WS_EX_TRANSPARENT));assert(!(GetWindowLongPtrW(g_floating_hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST));assert(SendMessageW(g_floating_hwnd,WM_NCHITTEST,0,0)==HTTRANSPARENT);
    auto unlock=parse("{\"locked\":false,\"fontFamily\":\"Microsoft YaHei\"}");assert(change_floating(unlock));wt_json_free(unlock);assert(!(GetWindowLongPtrW(g_floating_hwnd,GWL_EXSTYLE)&WS_EX_TRANSPARENT));assert(saw_gradient);
    assert(floating_resize_edge({0,0},{0,0,960,180},1)==5);assert(floating_resize_edge({959,179},{0,0,960,180},1)==10);assert(floating_resize_edge({500,80},{0,0,960,180},1)==0);
    assert(floating_button_at({10,20},960,1)==0);assert(floating_button_at({500,100},960,1)==-1);
    for(int width:{280,400,960}){for(int id=0;id<6;++id){int center=static_cast<int>(floating_control_left(id,width,1)+13);assert(floating_button_at({center,20},width,1)==id);}assert(floating_button_at({width/2,20},width,1)==-1);}
    int oldSize=g_floating.fontSize;floating_control_action(3);assert(g_floating.fontSize==oldSize+2);floating_control_action(2);assert(g_floating.fontSize==oldSize);
    floating_control_action(0);assert(g_floating.topmost);floating_control_action(0);assert(!g_floating.topmost);
    RECT original;GetWindowRect(g_floating_hwnd,&original);float dpi=GetDpiForWindow(g_floating_hwnd)/96.f;
    g_floating_hovered=true;g_floating_hot=4;save_image=true;render_floating();save_image=false;g_floating_hovered=false;g_floating_hot=-1;render_floating();
    SendMessageW(g_floating_hwnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(original.right-original.left-1,original.bottom-original.top-1));assert(g_floating_sizing);assert(GetCapture()==g_floating_hwnd);
    g_floating_drag_mouse.x-=100;g_floating_drag_mouse.y-=60;SendMessageW(g_floating_hwnd,WM_MOUSEMOVE,MK_LBUTTON,0);
    assert(g_floating.width>=280&&g_floating.height>=80);SendMessageW(g_floating_hwnd,WM_LBUTTONUP,0,0);assert(!g_floating_sizing);assert(GetCapture()!=g_floating_hwnd);
    auto song=parse("{\"mode\":\"song\"}");assert(change_floating(song));wt_json_free(song);assert(g_floating.mode=="song");
    auto album=parse("{\"mode\":\"album\"}");assert(change_floating(album));wt_json_free(album);strcpy(state.cover_url,"https://example.test/cover.png");update_floating(state,lyrics);assert(g_floating_cover_task.valid());g_floating_cover_task.wait();update_floating(state,lyrics);assert(g_floating_cover&&g_floating_cover_stream);
    auto lyricsMode=parse("{\"mode\":\"lyrics\"}");assert(change_floating(lyricsMode));wt_json_free(lyricsMode);update_floating(state,lyrics);assert(!g_floating_cover&&!g_floating_cover_stream);
    SetWindowPos(g_floating_hwnd,nullptr,120,130,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);SendMessageW(g_floating_hwnd,WM_EXITSIZEMOVE,0,0);assert(g_floating.x==120&&g_floating.y==130);
    auto filename=floating_path();SetFileAttributesW(filename.c_str(),FILE_ATTRIBUTE_READONLY);auto failed=parse("{\"fontSize\":70}");assert(!change_floating(failed));assert(g_floating.fontSize==50);wt_json_free(failed);SetFileAttributesW(filename.c_str(),FILE_ATTRIBUTE_NORMAL);
    assert(change_floating(nullptr,true));assert(!IsWindowVisible(g_floating_hwnd));assert(change_floating(nullptr,true));assert(IsWindowVisible(g_floating_hwnd));
    state.status=WT_STATUS_STOPPED;update_floating(state,lyrics);assert(g_floating_text==L"等待播放"&&g_floating_translation.empty()&&g_floating_info.empty());
    int savedWidth=g_floating.width,savedHeight=g_floating.height;
    stop_floating();assert(!g_floating_hwnd);g_floating={};load_floating();assert(g_floating.enabled&&g_floating.fontSize==50&&g_floating.x==120&&g_floating.y==130&&!g_floating.translation);assert(g_floating.width==savedWidth&&g_floating.height==savedHeight);stop_floating();
    DestroyWindow(g_hwnd);DeleteFileW(filename.c_str());DeleteFileW((filename+L".tmp").c_str());RemoveDirectoryW((profile+L"\\wyytracker").c_str());RemoveDirectoryW(profile.c_str());
    puts("PASS: per-pixel transparency, premultiplied alpha, current lyric/translation, seek and playback timing, redraw stability, font fallback, topmost, click-through lock, hide/show, settings isolation and persistence, failed-save preservation.");
}
