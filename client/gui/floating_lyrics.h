#pragma once
#include <algorithm>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#include <vector>
#include <cmath>
#include <climits>
#include <future>
#include <memory>

struct FloatingSettings {
    bool enabled = false, topmost = true, locked = false, translation = true, showInfo = true;
    int fontSize = 40, fontWeight = 700, outline = 2, x = INT_MIN, y = INT_MIN;
    int translationSize = 24, lyricOpacity = 100, translationOpacity = 100;
    int width = 960, height = 0;
    std::string fontFamily = "Microsoft YaHei", color = "#ffffff", translationColor = "#c4b5fd", align = "center", mode = "lyrics";
};
struct FloatingLine { int64_t time; std::wstring text, translation; };
static FloatingSettings g_floating;
static HWND g_floating_hwnd = nullptr;
static ULONG_PTR g_gdiplus = 0;
static std::wstring g_floating_text = L"等待播放", g_floating_translation, g_floating_info;
static std::string g_floating_lyrics;
static std::vector<FloatingLine> g_floating_lines;
static bool g_floating_rendering = false;
static std::wstring g_floating_title, g_floating_artist;
static int64_t g_floating_position = 0, g_floating_duration = 0;
static std::future<std::vector<BYTE>> g_floating_cover_task;
static std::string g_floating_cover_url, g_floating_cover_request;
static std::unique_ptr<Gdiplus::Bitmap> g_floating_cover;
static IStream *g_floating_cover_stream = nullptr;
static bool g_floating_hovered = false, g_floating_sizing = false;
static int g_floating_hot = -1, g_floating_pressed = -1;
static void render_floating();
static bool apply_floating();
static bool change_floating(const WT_Json *root,bool toggle);
static void navigate_settings();
static Gdiplus::Color floating_color(const std::string &hex);

static float floating_control_left(int id,int width,float scale) {
    if(g_floating.locked)return width-8*scale-26*scale;
    if(id==0||id==2||id==3)return 8*scale+(id==0?0:id-1)*26*scale;
    return width-8*scale-78*scale+(id==1?0:id-3)*26*scale;
}
static int floating_button_at(POINT point,int width,float scale) {
    if(point.y<8*scale||point.y>=34*scale)return -1;
    for(int id=0;id<(g_floating.locked?1:6);++id){
        float left=floating_control_left(id,width,scale);
        if(point.x>=left&&point.x<left+26*scale)return id;
    }
    return -1;
}
static void draw_floating_controls(Gdiplus::Graphics &graphics,int width,int height,float scale) {
    using namespace Gdiplus;
    if(!g_floating_hovered)return;
    if(g_floating.locked){
        const float edge=8*scale,button=26*scale,left=floating_control_left(0,width,scale);
        SolidBrush background(Color(235,35,44,64)),ink(Color(255,255,255,255));
        Pen border(Color(240,110,165,235),scale);
        graphics.FillRectangle(&background,left,edge,button,button);
        graphics.DrawRectangle(&border,left,edge,button,button);
        Pen icon(Color(255,255,255,255),1.6f*scale);
        graphics.DrawArc(&icon,left+10*scale,edge+5*scale,9*scale,11*scale,180,210);
        graphics.DrawRectangle(&icon,left+8*scale,edge+13*scale,14*scale,11*scale);
        Font font(L"Microsoft YaHei UI",12*scale,FontStyleRegular,UnitPixel);
        graphics.DrawString(L"解锁",-1,&font,PointF(left+button+6*scale,edge+6*scale),&ink);
        return;
    }
    GraphicsPath frame;
    const float radius=10*scale,w=static_cast<float>(width-1),h=static_cast<float>(height-1);
    frame.AddArc(0.f,0.f,radius,radius,180,90);frame.AddArc(w-radius,0.f,radius,radius,270,90);
    frame.AddArc(w-radius,h-radius,radius,radius,0,90);frame.AddArc(0.f,h-radius,radius,radius,90,90);frame.CloseFigure();
    SolidBrush background(Color(185,24,26,34));Pen border(Color(115,160,165,185),scale);
    graphics.FillPath(&background,&frame);graphics.DrawPath(&border,&frame);
    const float edge=8*scale,button=26*scale,left=width-86*scale;
    for(int i=0;i<(g_floating.locked?1:6);++i){
        float x=floating_control_left(i,width,scale),cx=x+button/2,cy=edge+button/2;
        if(i==g_floating_hot){SolidBrush hot(Color(110,100,110,145));graphics.FillEllipse(&hot,x+2*scale,edge+2*scale,button-4*scale,button-4*scale);}
        Pen ink(i==0&&g_floating.topmost?floating_color(g_floating.translationColor):Color(240,240,241,248),1.6f*scale);
        ink.SetStartCap(LineCapRound);ink.SetEndCap(LineCapRound);
        if(i==0){
            graphics.DrawLine(&ink,cx-4*scale,cy-6*scale,cx+4*scale,cy-6*scale);
            graphics.DrawLine(&ink,cx-3*scale,cy-6*scale,cx-3*scale,cy);
            graphics.DrawLine(&ink,cx+3*scale,cy-6*scale,cx+3*scale,cy);
            graphics.DrawLine(&ink,cx-6*scale,cy+2*scale,cx+6*scale,cy+2*scale);
            graphics.DrawLine(&ink,cx,cy+2*scale,cx,cy+8*scale);
        }else if(i==1){
            graphics.DrawArc(&ink,cx-4*scale,cy-7*scale,8*scale,9*scale,180,180);
            graphics.DrawRectangle(&ink,cx-6*scale,cy-1*scale,12*scale,9*scale);
        }else if(i==2||i==3){
            graphics.DrawLine(&ink,cx-5*scale,cy,cx+5*scale,cy);
            if(i==3)graphics.DrawLine(&ink,cx,cy-5*scale,cx,cy+5*scale);
        }else if(i==4){
            graphics.DrawEllipse(&ink,cx-5*scale,cy-5*scale,10*scale,10*scale);
            graphics.DrawEllipse(&ink,cx-1.5f*scale,cy-1.5f*scale,3*scale,3*scale);
            for(int tooth=0;tooth<8;++tooth){float angle=tooth*3.14159265f/4;graphics.DrawLine(&ink,cx+5*scale*cosf(angle),cy+5*scale*sinf(angle),cx+8*scale*cosf(angle),cy+8*scale*sinf(angle));}
        }else{
            graphics.DrawLine(&ink,cx-5*scale,cy-5*scale,cx+5*scale,cy+5*scale);graphics.DrawLine(&ink,cx+5*scale,cy-5*scale,cx-5*scale,cy+5*scale);
        }
    }
    const wchar_t *labels[]={L"总是在最上方",L"锁定",L"字号大小",L"字号大小",L"设置与外观",L"关闭"};
    std::wstring label=g_floating_hot>=0?labels[g_floating_hot]:L"";
    if(g_floating_hot==2||g_floating_hot==3)label+=L"  "+std::to_wstring(g_floating.fontSize)+L" px";
    if(left>190*scale&&!label.empty()){
        Font font(L"Microsoft YaHei UI",11*scale,FontStyleRegular,UnitPixel);SolidBrush ink(Color(220,225,225,235));
        StringFormat labelFormat;labelFormat.SetTrimming(StringTrimmingEllipsisCharacter);labelFormat.SetFormatFlags(StringFormatFlagsNoWrap);
        graphics.DrawString(label.c_str(),-1,&font,RectF(100*scale,edge+4*scale,left-108*scale,22*scale),&labelFormat,&ink);
    }
    Pen grip(Color(150,215,217,230),scale);
    for(int i=0;i<3;++i){float inset=(5+i*4)*scale;graphics.DrawLine(&grip,width-inset,height-5*scale,width-5*scale,height-inset);}
}

static void clear_floating_cover() {
    g_floating_cover.reset();
    if(g_floating_cover_stream){g_floating_cover_stream->Release();g_floating_cover_stream=nullptr;}
}
static bool update_floating_cover(const std::string &url) {
    bool changed=url!=g_floating_cover_url;
    if(changed){g_floating_cover_url=url;clear_floating_cover();}
    if(g_floating_cover_task.valid()&&g_floating_cover_task.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        auto bytes=g_floating_cover_task.get();
        if(g_floating_cover_request==url&&!bytes.empty()){
            HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,bytes.size());
            if(memory){
                void *target=GlobalLock(memory);
                if(target){memcpy(target,bytes.data(),bytes.size());GlobalUnlock(memory);
                    if(SUCCEEDED(CreateStreamOnHGlobal(memory,TRUE,&g_floating_cover_stream))){
                        auto image=std::make_unique<Gdiplus::Bitmap>(g_floating_cover_stream);
                        if(image->GetLastStatus()==Gdiplus::Ok&&image->GetWidth()<=2048&&image->GetHeight()<=2048){g_floating_cover=std::move(image);changed=true;}
                        else{image.reset();clear_floating_cover();}
                    }else GlobalFree(memory);
                }else GlobalFree(memory);
            }
        }
    }
    if(!g_floating_cover_task.valid()&&url!=g_floating_cover_request){
        g_floating_cover_request=url;
        if(url.rfind("https://",0)==0||url.rfind("http://",0)==0){
            std::string request=url;
            if(request.rfind("http://",0)==0)request.replace(0,7,"https://");
            request+=(request.find('?')==std::string::npos?"?":"&");request+="param=200y200";
            g_floating_cover_task=std::async(std::launch::async,[request]{
                std::vector<BYTE> result;auto response=std::make_unique<WT_HttpResponse>();
                if(wt_http_get(request.c_str(),nullptr,response.get())==WT_OK&&response->status_code==200&&response->body_len>0&&response->body_len<sizeof(response->body))result.assign(response->body,response->body+response->body_len);
                return result;
            });
        }
    }
    return changed;
}

static std::wstring floating_path() {
    wchar_t base[32768] = {};
    GetEnvironmentVariableW(L"LOCALAPPDATA", base, 32768);
    std::wstring dir = std::wstring(base) + L"\\wyytracker";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\floating-lyrics.json";
}
static std::string floating_json(const FloatingSettings &s) {
    std::string out = "{";
    const char *keys[] = {"enabled","topmost","locked","translation","showInfo"};
    bool values[] = {s.enabled,s.topmost,s.locked,s.translation,s.showInfo};
    for (int i=0;i<4;++i) { if(i)out+=','; json_escape_to(out,keys[i]); out+=values[i]?":true":":false"; }
    out += ",\"fontSize\":"+std::to_string(s.fontSize)+",\"fontWeight\":"+std::to_string(s.fontWeight)+",\"outline\":"+std::to_string(s.outline);
    out += ",\"translationSize\":"+std::to_string(s.translationSize)+",\"lyricOpacity\":"+std::to_string(s.lyricOpacity)+",\"translationOpacity\":"+std::to_string(s.translationOpacity);
    out += ",\"width\":"+std::to_string(s.width)+",\"height\":"+std::to_string(s.height);
    const char *names[] = {"fontFamily","color","translationColor","align","mode"};
    const std::string *strings[] = {&s.fontFamily,&s.color,&s.translationColor,&s.align,&s.mode};
    for(int i=0;i<5;++i){out+=',';json_escape_to(out,names[i]);out+=':';json_escape_to(out,strings[i]->c_str());}
    return out+",\"x\":"+std::to_string(s.x)+",\"y\":"+std::to_string(s.y)+"}";
}
static bool floating_color_valid(const char *value) {
    if(!value || strlen(value)!=7 || value[0]!='#')return false;
    for(int i=1;i<7;++i)if(!std::isxdigit(static_cast<unsigned char>(value[i])))return false;
    return true;
}
static bool floating_parse(const WT_Json *root, FloatingSettings &s, bool position = false) {
    if(wt_json_type(root)!=WT_JSON_OBJ)return false;
    const char *keys[]={"enabled","topmost","locked","translation","showInfo"};
    bool *values[]={&s.enabled,&s.topmost,&s.locked,&s.translation,&s.showInfo};
    for(int i=0;i<5;++i)if(auto field=wt_json_get(root,keys[i])){if(wt_json_type(field)!=WT_JSON_BOOL)return false;*values[i]=wt_json_bool(field);}
    const char *numbers[]={"fontSize","fontWeight","outline","x","y"};
    int *dest[]={&s.fontSize,&s.fontWeight,&s.outline,&s.x,&s.y};
    const int mins[]={14,400,0,INT_MIN,INT_MIN},maxs[]={100,700,4,INT_MAX,INT_MAX};
    for(int i=0;i<(position?5:3);++i)if(auto field=wt_json_get(root,numbers[i])){
        double v=wt_json_num(field);
        if(wt_json_type(field)!=WT_JSON_NUM||!std::isfinite(v)||v<mins[i]||v>maxs[i]||floor(v)!=v)return false;
        *dest[i]=static_cast<int>(v);
    }
    if(s.fontWeight!=400&&s.fontWeight!=700)return false;
    const char *textKeys[]={"translationSize","lyricOpacity","translationOpacity"};
    int *textValues[]={&s.translationSize,&s.lyricOpacity,&s.translationOpacity};
    for(int i=0;i<3;++i)if(auto field=wt_json_get(root,textKeys[i])){
        double v=wt_json_num(field);
        if(wt_json_type(field)!=WT_JSON_NUM||!std::isfinite(v)||floor(v)!=v||v<(i==0?10:0)||v>100)return false;
        *textValues[i]=static_cast<int>(v);
    }
    if(position){
        for(const char *key:{"width","height"})if(auto field=wt_json_get(root,key)){
            double value=wt_json_num(field);bool width=strcmp(key,"width")==0;
            if(wt_json_type(field)!=WT_JSON_NUM||!std::isfinite(value)||floor(value)!=value||value<(width?280:0)||value>7680)return false;
            if(width)s.width=static_cast<int>(value);else s.height=static_cast<int>(value);
        }
    }
    if(auto field=wt_json_get(root,"fontFamily")){
        const char *v=wt_json_str(field);if(!v||!*v||strlen(v)>128||strpbrk(v,"\r\n"))return false;s.fontFamily=v;
    }
    const char *colors[]={"color","translationColor"};std::string *colorDest[]={&s.color,&s.translationColor};
    for(int i=0;i<2;++i)if(auto field=wt_json_get(root,colors[i])){const char *v=wt_json_str(field);if(!floating_color_valid(v))return false;*colorDest[i]=v;}
    if(auto field=wt_json_get(root,"align")){const char *v=wt_json_str(field);if(!v||(strcmp(v,"left")&&strcmp(v,"center")&&strcmp(v,"right")))return false;s.align=v;}
    if(auto field=wt_json_get(root,"mode")){const char *v=wt_json_str(field);if(!v||(strcmp(v,"lyrics")&&strcmp(v,"song")&&strcmp(v,"album")))return false;s.mode=v;}
    return true;
}
static bool save_floating(const FloatingSettings &s) {
    auto path=floating_path(),temp=path+L".tmp";
    {std::ofstream out(temp,std::ios::binary|std::ios::trunc);std::string raw=floating_json(s);if(!out)return false;out.write(raw.data(),raw.size());out.flush();if(!out)return false;}
    return MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
}
static void load_floating() {
    Gdiplus::GdiplusStartupInput startup;
    if(Gdiplus::GdiplusStartup(&g_gdiplus,&startup,nullptr)!=Gdiplus::Ok)g_gdiplus=0;
    std::ifstream input(floating_path(),std::ios::binary);
    if(!input)return;
    std::string raw((std::istreambuf_iterator<char>(input)),{});
    if(raw.size()>8192)return;
    WT_Json *root=wt_json_parse(raw.c_str());FloatingSettings candidate;
    if(floating_parse(root,candidate,true))g_floating=candidate;
    wt_json_free(root);
}
static void post_floating() { post_both("{\"type\":\"floating_config\",\"floating\":"+floating_json(g_floating)+"}"); }
static RECT floating_work_area() {
    RECT anchor={g_floating.x,g_floating.y,g_floating.x==INT_MAX?INT_MAX:g_floating.x+1,g_floating.y==INT_MAX?INT_MAX:g_floating.y+1};
    MONITORINFO monitor={sizeof(monitor)};
    HMONITOR target=g_floating_hwnd?MonitorFromWindow(g_floating_hwnd,MONITOR_DEFAULTTONEAREST):g_floating.x==INT_MIN?MonitorFromWindow(g_hwnd,MONITOR_DEFAULTTONEAREST):MonitorFromRect(&anchor,MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(target,&monitor);return monitor.rcWork;
}
static Gdiplus::Color floating_color(const std::string &hex) {
    unsigned long rgb=strtoul(hex.c_str()+1,nullptr,16);
    return Gdiplus::Color(255,(rgb>>16)&255,(rgb>>8)&255,rgb&255);
}
static void render_floating() {
    if(!g_floating_hwnd||!g_gdiplus||g_floating_rendering)return;
    g_floating_rendering=true;
    using namespace Gdiplus;
    const float scale=GetDpiForWindow(g_floating_hwnd)/96.f;
    RECT area=floating_work_area();
    const int width=(std::min)(static_cast<int>(g_floating.width*scale),static_cast<int>(area.right-area.left));
    const bool album=g_floating.mode=="album",song=g_floating.mode=="song";
    const float coverSize=album?static_cast<float>((std::max)(72,g_floating.fontSize*2))*scale:0;
    const float pad=12*scale, textLeft=pad+(album?coverSize+18*scale:0),inner=(std::max)(1.f,width-pad-textLeft);
    Bitmap measuring(1,1,PixelFormat32bppPARGB);Graphics measure(&measuring);
    FontFamily requested(to_wide(g_floating.fontFamily).c_str());
    const FontFamily *family=requested.GetLastStatus()==Ok?&requested:FontFamily::GenericSansSerif();
    const int weight=g_floating.fontWeight==700?FontStyleBold:FontStyleRegular;
    StringFormat format;format.SetAlignment(g_floating.align=="left"?StringAlignmentNear:g_floating.align=="right"?StringAlignmentFar:StringAlignmentCenter);
    format.SetTrimming(StringTrimmingEllipsisCharacter);
    std::wstring songText=g_floating_title;
    if(song&&!g_floating_artist.empty())songText+=L" - "+g_floating_artist;
    if((album||song)&&songText.empty())songText=L"等待播放";
    const std::wstring empty;
    const std::wstring *texts[]={album||song?&songText:&g_floating_text,album||song?&empty:&g_floating_translation,g_floating.showInfo?&g_floating_info:&empty};
    const float sizes[]={g_floating.fontSize*scale,g_floating.translationSize*scale,(std::max)(12.f,g_floating.fontSize*.4f)*scale};
    const float top=pad+34*scale;
    float heights[3]={},y=top;
    for(int i=0;i<3;++i){
        if(texts[i]->empty()||(i==1&&!g_floating.translation))continue;
        Font font(family,sizes[i],i==2?FontStyleRegular:weight,UnitPixel);RectF bounds;
        measure.MeasureString(texts[i]->c_str(),-1,&font,RectF(0,0,inner,10000),&format,&bounds);
        heights[i]=ceilf(bounds.Height+6*scale);y+=heights[i];
    }
    if(album)y=(std::max)(y+30*scale,top+coverSize);
    const int naturalHeight=static_cast<int>(ceilf(y+pad));
    const int height=(std::min)((std::max)(static_cast<int>(80*scale),g_floating.height?static_cast<int>(g_floating.height*scale):naturalHeight),static_cast<int>(area.bottom-area.top));
    BITMAPINFO bmi={};bmi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bmi.bmiHeader.biWidth=width;bmi.bmiHeader.biHeight=-height;bmi.bmiHeader.biPlanes=1;bmi.bmiHeader.biBitCount=32;bmi.bmiHeader.biCompression=BI_RGB;
    HDC screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);void *pixels=nullptr;
    HBITMAP dib=CreateDIBSection(screen,&bmi,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(dib&&dc){
        HGDIOBJ old=SelectObject(dc,dib);
        ZeroMemory(pixels,static_cast<size_t>(width)*height*4);
        {
            Bitmap image(width,height,width*4,PixelFormat32bppPARGB,static_cast<BYTE*>(pixels));Graphics graphics(&image);
            graphics.SetSmoothingMode(SmoothingModeAntiAlias);graphics.SetCompositingMode(CompositingModeSourceOver);
            draw_floating_controls(graphics,width,height,scale);
            if(album){
                if(g_floating_cover){graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);graphics.DrawImage(g_floating_cover.get(),RectF(pad,top,coverSize,coverSize));}
                else{SolidBrush disc(Color(180,55,55,65)),center(Color(210,160,155,180));graphics.FillEllipse(&disc,pad,top,coverSize,coverSize);graphics.FillEllipse(&center,pad+coverSize*.4f,top+coverSize*.4f,coverSize*.2f,coverSize*.2f);}
            }
            y=top;
            const auto contentState=graphics.Save();
            graphics.SetClip(RectF(pad,top,width-pad*2,(std::max)(0.f,height-top-pad)));
            for(int i=0;i<3;++i){
                if(!heights[i])continue;
                GraphicsPath path;path.AddString(texts[i]->c_str(),-1,family,i==2?FontStyleRegular:weight,sizes[i],RectF(textLeft,y,inner,heights[i]),&format);
                const int opacity=i==1?g_floating.translationOpacity:i==0?g_floating.lyricOpacity:100;
                if(g_floating.outline){Pen pen(Color(static_cast<BYTE>(220*opacity/100),0,0,0),g_floating.outline*2*scale);pen.SetLineJoin(LineJoinRound);graphics.DrawPath(&pen,&path);}
                Color color=floating_color(i==1?g_floating.translationColor:g_floating.color);color.SetValue((color.GetValue()&0xffffff)|(static_cast<ARGB>(255*opacity/100)<<24));
                if(i<2){
                    RectF bounds;path.GetBounds(&bounds);
                    auto channel=[](BYTE v,float factor,int addition){return static_cast<BYTE>((std::min)(255,(std::max)(0,static_cast<int>(v*factor)+addition)));};
                    Color light(color.GetA(),channel(color.GetR(),.85f,38),channel(color.GetG(),.85f,38),channel(color.GetB(),.85f,38));
                    Color dark(color.GetA(),channel(color.GetR(),.83f,0),channel(color.GetG(),.83f,0),channel(color.GetB(),.83f,0));
                    LinearGradientBrush brush(PointF(0,bounds.Y),PointF(0,bounds.Y+(std::max)(1.f,bounds.Height)),light,dark);
                    graphics.FillPath(&brush,&path);
                }else{SolidBrush brush(color);graphics.FillPath(&brush,&path);}
                y+=heights[i];
            }
            if(album){
                const float barY=height-pad-18*scale;Pen track(Color(100,150,150,150),4*scale),progress(floating_color(g_floating.color),4*scale);
                graphics.DrawLine(&track,textLeft,barY,width-pad,barY);
                float ratio=g_floating_duration>0?(std::min)(1.f,static_cast<float>(g_floating_position)/g_floating_duration):0;
                if(ratio>0)graphics.DrawLine(&progress,textLeft,barY,textLeft+inner*ratio,barY);
                auto time=[](int64_t ms){int seconds=static_cast<int>(ms/1000);return std::to_wstring(seconds/60)+L":"+(seconds%60<10?L"0":L"")+std::to_wstring(seconds%60);};
                std::wstring timing=time(g_floating_position)+L" / "+time(g_floating_duration);Font font(family,12*scale,FontStyleRegular,UnitPixel);SolidBrush brush(floating_color(g_floating.color));
                graphics.DrawString(timing.c_str(),-1,&font,RectF(textLeft,barY+4*scale,inner,18*scale),&format,&brush);
            }
            graphics.Restore(contentState);
            graphics.Flush(FlushIntentionSync);
        }
        RECT current;GetWindowRect(g_floating_hwnd,&current);
        int x=g_floating.x==INT_MIN?area.left+(area.right-area.left-width)/2:current.left;
        int windowTop=g_floating.y==INT_MIN?area.bottom-height-static_cast<int>(70*scale):current.top;
        x=(std::max)(static_cast<int>(area.left),(std::min)(x,static_cast<int>(area.right-width)));windowTop=(std::max)(static_cast<int>(area.top),(std::min)(windowTop,static_cast<int>(area.bottom-height)));
        POINT dst={x,windowTop},origin={};SIZE size={width,height};BLENDFUNCTION blend={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        UpdateLayeredWindow(g_floating_hwnd,screen,&dst,&size,dc,&origin,0,&blend,ULW_ALPHA);
        SelectObject(dc,old);
    }
    if(dib)DeleteObject(dib);if(dc)DeleteDC(dc);if(screen)ReleaseDC(nullptr,screen);
    g_floating_rendering=false;
}
static void remember_floating_position() {
    RECT rect;if(!g_floating_hwnd||!GetWindowRect(g_floating_hwnd,&rect))return;
    g_floating.x=rect.left;g_floating.y=rect.top;save_floating(g_floating);
}
static int floating_resize_edge(POINT point,RECT client,float scale) {
    int margin=static_cast<int>(7*scale),edge=0;
    if(point.x<margin)edge|=1;else if(point.x>=client.right-margin)edge|=2;
    if(point.y<margin)edge|=4;else if(point.y>=client.bottom-margin)edge|=8;
    return edge;
}
static int g_floating_resize_edge=0;
static float g_floating_resize_ratio=1.f;
static RECT g_floating_drag_rect={};
static POINT g_floating_drag_mouse={};
static void update_floating_hover() {
    if(!g_floating_hwnd||g_floating_sizing)return;
    POINT cursor;GetCursorPos(&cursor);RECT rect;GetWindowRect(g_floating_hwnd,&rect);
    POINT client={cursor.x-rect.left,cursor.y-rect.top};
    int hotCandidate=floating_button_at(client,rect.right-rect.left,GetDpiForWindow(g_floating_hwnd)/96.f);
    bool hovered=IsWindowVisible(g_floating_hwnd)&&PtInRect(&rect,cursor);
    if(hovered&&!g_floating.locked&&!g_floating.topmost&&GetAncestor(WindowFromPoint(cursor),GA_ROOT)!=g_floating_hwnd)hovered=false;
    int hot=hovered&&(!g_floating.locked||hotCandidate==0)?hotCandidate:-1;
    if(hovered!=g_floating_hovered||hot!=g_floating_hot){g_floating_hovered=hovered;g_floating_hot=hot;render_floating();}
}
static void floating_control_action(int button) {
    FloatingSettings previous=g_floating;
    if(button==0){if(g_floating.locked)g_floating.locked=false;else g_floating.topmost=!g_floating.topmost;}
    else if(button==1)g_floating.locked=true;
    else if(button==2)g_floating.fontSize=(std::max)(14,g_floating.fontSize-2);
    else if(button==3)g_floating.fontSize=(std::min)(100,g_floating.fontSize+2);
    else if(button==4){
        ShowWindow(g_hwnd,IsIconic(g_hwnd)?SW_RESTORE:SW_SHOW);SetForegroundWindow(g_hwnd);navigate_settings();return;
    }else if(button==5)g_floating.enabled=false;
    else return;
    if(!save_floating(g_floating)){g_floating=previous;MessageBeep(MB_ICONWARNING);return;}
    if(!g_floating.enabled){g_floating_hovered=false;g_floating_hot=-1;}
    apply_floating();post_floating();
}
static LRESULT CALLBACK FloatingProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg){
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_NCHITTEST:{
        POINT p={static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp))};ScreenToClient(hwnd,&p);
        RECT client;GetClientRect(hwnd,&client);float scale=GetDpiForWindow(hwnd)/96.f;
        int button=floating_button_at(p,client.right,scale);
        if(g_floating.locked)return button==0?HTCLIENT:HTTRANSPARENT;
        return floating_resize_edge(p,client,scale)||button>=0?HTCLIENT:HTCAPTION;
    }
    case WM_SETCURSOR:{
        POINT p;GetCursorPos(&p);ScreenToClient(hwnd,&p);RECT client;GetClientRect(hwnd,&client);
        float scale=GetDpiForWindow(hwnd)/96.f;int button=floating_button_at(p,client.right,scale);if(g_floating.locked){if(button==0){SetCursor(LoadCursor(nullptr,IDC_HAND));return TRUE;}break;}int edge=floating_resize_edge(p,client,scale);
        LPCWSTR cursor=edge==5||edge==10?IDC_SIZENWSE:edge==6||edge==9?IDC_SIZENESW:edge&3?IDC_SIZEWE:edge&12?IDC_SIZENS:floating_button_at(p,client.right,scale)>=0?IDC_HAND:IDC_SIZEALL;
        SetCursor(LoadCursor(nullptr,cursor));return TRUE;
    }
    case WM_LBUTTONDOWN:{
        POINT p={static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp))};RECT client;GetClientRect(hwnd,&client);float scale=GetDpiForWindow(hwnd)/96.f;if(g_floating.locked){if(floating_button_at(p,client.right,scale)!=0)return 0;g_floating_pressed=0;SetCapture(hwnd);return 0;}
        g_floating_resize_edge=floating_resize_edge(p,client,scale);
        if(g_floating_resize_edge){
            GetWindowRect(hwnd,&g_floating_drag_rect);GetCursorPos(&g_floating_drag_mouse);
            g_floating_resize_ratio=static_cast<float>(g_floating_drag_rect.right-g_floating_drag_rect.left)/(std::max)(1L,g_floating_drag_rect.bottom-g_floating_drag_rect.top);
            g_floating_sizing=true;
            g_floating.x=g_floating_drag_rect.left;g_floating.y=g_floating_drag_rect.top;
            SetCapture(hwnd);
        }else{g_floating_pressed=floating_button_at(p,client.right,scale);if(g_floating_pressed>=0)SetCapture(hwnd);}
        return 0;
    }
    case WM_MOUSEMOVE:{
        if(!g_floating_sizing||GetCapture()!=hwnd){update_floating_hover();break;}
        POINT mouse;GetCursorPos(&mouse);int dx=mouse.x-g_floating_drag_mouse.x,dy=mouse.y-g_floating_drag_mouse.y;
        RECT rc=g_floating_drag_rect,area=floating_work_area();const float scale=GetDpiForWindow(hwnd)/96.f;
        int minWidth=static_cast<int>(280*scale),minHeight=static_cast<int>(80*scale);
        if(g_floating_resize_edge&1)rc.left=(std::max)(area.left,(std::min)(rc.right-minWidth,rc.left+dx));
        if(g_floating_resize_edge&2)rc.right=(std::min)(area.right,(std::max)(rc.left+minWidth,rc.right+dx));
        if(g_floating_resize_edge&4)rc.top=(std::max)(area.top,(std::min)(rc.bottom-minHeight,rc.top+dy));
        if(g_floating_resize_edge&8)rc.bottom=(std::min)(area.bottom,(std::max)(rc.top+minHeight,rc.bottom+dy));
        const int oldWidth=g_floating_drag_rect.right-g_floating_drag_rect.left,oldHeight=g_floating_drag_rect.bottom-g_floating_drag_rect.top;
        int width=rc.right-rc.left,height=rc.bottom-rc.top;
        bool horizontal=(g_floating_resize_edge&3)!=0,vertical=(g_floating_resize_edge&12)!=0;
        bool useWidth=horizontal&&!vertical||horizontal&&vertical&&std::abs(width-oldWidth)>=std::abs(height-oldHeight)*g_floating_resize_ratio;
        if(useWidth){height=(std::max)(minHeight,static_cast<int>(std::round(width/g_floating_resize_ratio)));if(g_floating_resize_edge&4)rc.top=rc.bottom-height;else rc.bottom=rc.top+height;}
        else if(vertical){width=(std::max)(minWidth,static_cast<int>(std::round(height*g_floating_resize_ratio)));if(g_floating_resize_edge&1)rc.left=rc.right-width;else rc.right=rc.left+width;}
        if(rc.left<area.left){rc.left=area.left;if(useWidth)rc.right=rc.left+static_cast<int>(std::round((rc.bottom-rc.top)*g_floating_resize_ratio));}
        if(rc.right>area.right){rc.right=area.right;if(useWidth)rc.left=rc.right-static_cast<int>(std::round((rc.bottom-rc.top)*g_floating_resize_ratio));}
        if(rc.top<area.top){rc.top=area.top;if(!useWidth)rc.bottom=rc.top+static_cast<int>(std::round((rc.right-rc.left)/g_floating_resize_ratio));}
        if(rc.bottom>area.bottom){rc.bottom=area.bottom;if(!useWidth)rc.top=rc.bottom-static_cast<int>(std::round((rc.right-rc.left)/g_floating_resize_ratio));}
        g_floating.width=static_cast<int>(roundf((rc.right-rc.left)/scale));g_floating.height=static_cast<int>(roundf((rc.bottom-rc.top)/scale));
        SetWindowPos(hwnd,nullptr,rc.left,rc.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);render_floating();return 0;
    }
    case WM_LBUTTONUP:{
        bool resizing=g_floating_sizing;int pressed=g_floating_pressed;g_floating_sizing=false;g_floating_resize_edge=0;g_floating_pressed=-1;
        if(GetCapture()==hwnd)ReleaseCapture();
        if(resizing)remember_floating_position();
        else if(pressed>=0){POINT p={static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp))};RECT client;GetClientRect(hwnd,&client);if(floating_button_at(p,client.right,GetDpiForWindow(hwnd)/96.f)==pressed)floating_control_action(pressed);}
        update_floating_hover();return 0;
    }
    case WM_CAPTURECHANGED:if(g_floating_sizing){g_floating_sizing=false;g_floating_resize_edge=0;remember_floating_position();}g_floating_pressed=-1;return 0;
    case WM_ENTERSIZEMOVE:{RECT rc;GetWindowRect(hwnd,&rc);g_floating.x=rc.left;g_floating.y=rc.top;g_floating_sizing=true;return 0;}
    case WM_EXITSIZEMOVE:g_floating_sizing=false;remember_floating_position();return 0;
    case WM_TIMER:if(wp==1){
        update_floating_hover();
    }return 0;
    case WM_NCLBUTTONDBLCLK:return 0;
    case WM_DISPLAYCHANGE:render_floating();return 0;
    case WM_DPICHANGED:{auto rc=reinterpret_cast<RECT*>(lp);SetWindowPos(hwnd,nullptr,rc->left,rc->top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);render_floating();return 0;}
    case WM_CLOSE:return 0;
    case WM_DESTROY:KillTimer(hwnd,1);g_floating_hwnd=nullptr;g_floating_hovered=false;return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
static bool apply_floating() {
    if(!g_floating.enabled){if(g_floating_hwnd){KillTimer(g_floating_hwnd,1);ShowWindow(g_floating_hwnd,SW_HIDE);}g_floating_hovered=false;g_floating_hot=-1;return true;}
    if(!g_gdiplus)return false;
    if(!g_floating_hwnd){
        WNDCLASSEXW wc={};wc.cbSize=sizeof(wc);wc.lpfnWndProc=FloatingProc;wc.hInstance=g_inst;wc.lpszClassName=L"wyytrackerFloatingLyrics";wc.hCursor=LoadCursor(nullptr,IDC_SIZEALL);RegisterClassExW(&wc);
        RECT area=floating_work_area();
        int x=g_floating.x==INT_MIN?area.left:g_floating.x,y=g_floating.y==INT_MIN?area.top:g_floating.y;
        g_floating_hwnd=CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,wc.lpszClassName,L"wyytracker — 悬浮歌词",WS_POPUP,x,y,1,1,nullptr,nullptr,g_inst,nullptr);
        if(!g_floating_hwnd)return false;
    }
    LONG_PTR style=GetWindowLongPtrW(g_floating_hwnd,GWL_EXSTYLE);
    SetWindowLongPtrW(g_floating_hwnd,GWL_EXSTYLE,style&~WS_EX_TRANSPARENT);
    SetTimer(g_floating_hwnd,1,50,nullptr);
    SetWindowPos(g_floating_hwnd,g_floating.topmost?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    render_floating();ShowWindow(g_floating_hwnd,SW_SHOWNOACTIVATE);return true;
}
static bool change_floating(const WT_Json *root,bool toggle = false) {
    FloatingSettings old=g_floating,candidate=old;
    if(toggle)candidate.enabled=!candidate.enabled;
    else if(!floating_parse(root,candidate))return false;
    if(!save_floating(candidate))return false;
    g_floating=candidate;
    if(g_floating.showInfo!=old.showInfo)g_floating.height=0;
    if(!apply_floating()){g_floating=old;save_floating(old);apply_floating();return false;}
    post_floating();return true;
}
static void update_floating(const WT_PlaybackState &state,const std::string &lyrics) {
    if(!g_floating.enabled)return;
    if(lyrics!=g_floating_lyrics){
        g_floating_lyrics=lyrics;g_floating_lines.clear();WT_Json *root=wt_json_parse(lyrics.c_str());
        for(size_t i=0;i<wt_json_len(root);++i){
            const WT_Json *line=wt_json_at(root,i);const char *t=wt_json_str(wt_json_get(line,"t")),*tr=wt_json_str(wt_json_get(line,"tr"));
            if(t)g_floating_lines.push_back({static_cast<int64_t>(wt_json_num(wt_json_get(line,"time"))),to_wide(t),to_wide(tr?tr:"")});
        }
        wt_json_free(root);
        std::stable_sort(g_floating_lines.begin(),g_floating_lines.end(),[](const FloatingLine &a,const FloatingLine &b){return a.time<b.time;});
    }
    bool hasSong=state.title[0]&&state.status!=WT_STATUS_STOPPED;
    int64_t pos=(std::max)(int64_t(0),state.position_ms);
    if(state.status==WT_STATUS_PLAYING){
        auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        pos+=(std::min)(int64_t(30000),(std::max)(int64_t(0),static_cast<int64_t>(now)-state.updated_at));
    }
    if(state.duration_ms>0)pos=(std::min)(pos,state.duration_ms);
    bool imageChanged=update_floating_cover(hasSong&&g_floating.mode=="album"?state.cover_url:"");
    bool progressChanged=g_floating.mode=="album"&&(pos/1000!=g_floating_position/1000||state.duration_ms!=g_floating_duration);
    g_floating_position=hasSong?pos:0;g_floating_duration=hasSong?(std::max)(int64_t(0),state.duration_ms):0;
    g_floating_title=hasSong?to_wide(state.title):L"";g_floating_artist=hasSong?to_wide(state.artist):L"";
    const FloatingLine *line=nullptr;
    if(hasSong)for(const auto &item:g_floating_lines){if(item.time>pos)break;line=&item;}
    std::wstring text=!hasSong?L"等待播放":line?line->text:g_floating_lines.empty()?L"纯音乐或暂无歌词":L"前奏";
    std::wstring translation=line?line->translation:L"",info=g_floating.showInfo&&hasSong?to_wide(state.title):L"";
    if(hasSong&&state.artist[0])info+=L" · "+to_wide(state.artist);
    if(hasSong&&state.status==WT_STATUS_PAUSED)info+=L" · 已暂停";
    if(text==g_floating_text&&translation==g_floating_translation&&info==g_floating_info&&!imageChanged&&!progressChanged)return;
    g_floating_text=text;g_floating_translation=translation;g_floating_info=info;render_floating();
}
static void stop_floating() {
    if(g_floating_hwnd){remember_floating_position();DestroyWindow(g_floating_hwnd);}
    if(g_floating_cover_task.valid())g_floating_cover_task.get();
    clear_floating_cover();
    if(g_gdiplus){Gdiplus::GdiplusShutdown(g_gdiplus);g_gdiplus=0;}
}

