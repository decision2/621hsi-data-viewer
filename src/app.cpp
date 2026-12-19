#include "envi.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <gdiplus.h>
#include <algorithm>
#include <map>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <stdexcept>
#include <deque>
#include "folder_history.h"

using namespace hsi;
using std::wstring;
#include "plate_detection.h"
const COLORREF BG=RGB(243,246,250),INK=RGB(30,48,70),MUTED=RGB(100,115,132);
const COLORREF COLORS[]={
    RGB(17,151,180),RGB(237,139,50),RGB(138,92,205),RGB(56,164,108),RGB(218,78,114),
    RGB(83,123,227),RGB(161,113,27),RGB(216,49,48),RGB(81,104,47),RGB(21,118,137),
    RGB(114,41,104),RGB(138,73,35),RGB(41,63,149),RGB(200,84,24),RGB(25,127,64),
    RGB(169,67,151),RGB(209,161,29),RGB(74,143,228),RGB(125,45,63),RGB(113,120,137)
};
static_assert(sizeof(COLORS)/sizeof(COLORS[0])==MaxSelections,"one color per selection");
enum { OPEN=101,FOLDER,EXPORT_DATA,EXPORTPNG,HELP,FILES,FILTER,MODE,BANDR,BANDG,BANDB,STRETCH,APPLY,TOOL,FIT,ONE,ROTATE,CLEAR,SCALE,SHOWSD,CANCEL,BANDSLIDER,HSI_PREV,HSI_NEXT,SAMPLEINFO,UNDO_SELECTION,PLOT_SNV,PLOT_RESET,AUTO_PLATE,BATCH_EXPORT,SNV_RANGE };
enum { DONE=WM_APP+1, INITIAL=WM_APP+2, PROBE_DONE=WM_APP+3, ATLAS_DONE=WM_APP+4, ATLAS_BAND_READY=WM_APP+5, EXPORT_DONE=WM_APP+6 };
enum SelectionTool { PanTool, PointTool, RectangleTool, CircleTool };
struct PixelProbe { HWND win;Dataset data;int x=0,y=0,band=0;unsigned generation=0;double divisor=1,value=0;bool reflectance=false;wstring error; };
enum JobType { Load,Render,Sample,Scan,PlateSample };
struct PlateRequest {
    std::vector<RoiCircle> circles;
    std::vector<int> ids;
};
struct PlateBackup {
    std::vector<Spectrum> raw,ref;
    int points=0,regions=0;
    size_t previousPlate=0;
};
struct Job {
    JobType type;wstring path;Dataset d,refD;int bands[3]={0,0,0};bool gray=false;int stretch=0,maxSide=2048;int x=0,y=0,w=1,h=1;
    RoiCircle circle;
    PlateRequest plate;
};
struct Result {
    Dataset refD;Spectrum refS;
    std::vector<Spectrum> batch,batchRef;
    int lastHole=0;
    JobType type;wstring error;Dataset d;Image image;Spectrum s;std::vector<wstring> paths;int bands[3]={0,0,0};bool gray=false;int stretch=0,maxSide=2048;
};
static Dataset pairedReflectance(const Dataset& d) {
    if(d.h.scale>0)return d;
    auto p=dirname(d.dataPath)+L"\\REFLECTANCE_"+basename(stem(d.dataPath))+L".hdr";
    if(!exists(p))return Dataset();
    try{auto ref=resolve(p);if(ref.h.scale>0&&ref.h.samples==d.h.samples&&ref.h.lines==d.h.lines&&ref.h.bands==d.h.bands&&ref.h.wavelengths==d.h.wavelengths)return ref;}catch(...){}
    return Dataset();
}
struct CachedFrame { wstring key;std::shared_ptr<const Image> image; };
struct PlotAxis {
    double first=0,span=1;
    void moveTo(double start,double size) {
        span=size;
        first=std::max(0.,std::min(1.-span,start));
    }
    void zoom(double factor,double cursor){
        const double size=std::max(1./100,std::min(1.,span*factor));
        moveTo(first+cursor*(span-size),size);
    }
};
struct AtlasJob {
    HWND window = nullptr;
    HANDLE thread = nullptr;
    Dataset dataset;
    volatile LONG cancel = 0;
    std::atomic<int> priorityBand{-1};
    int firstBand = 0;
    bool complete = false;
    PreviewAtlas result;
};
struct App {
    HWND win=0,imageWin=0,plotWin=0,list=0,meta=0,table=0,status=0,progress=0,fileLabel=0;
    HWND filter=0,mode=0,band[3]={},stretch=0,tool=0,scale=0,sd=0,cancelBtn=0,slider=0,bandLabel=0;
    HFONT font=0,bold=0,title=0,small=0;HBRUSH bg=0,white=0;
    std::vector<HWND> controls;
    std::vector<wstring> paths,visible;
    FolderHistory openFolders, exportFolders;
    Dataset d,refD;std::shared_ptr<const Image> image;Image rotated;std::vector<Spectrum> series,refSeries;
    std::vector<wstring> wavelengthLabels;
    std::vector<double> lastComboWavelengths;
    int lastComboBands=0;
    bool rgbBandsReady=false;
    int loadBands[3]={};
    std::vector<double> tableSnv;
    PlotAxis plotX,plotY;
    SnvRange range;
    bool snvEnabled=false,plotDragging=false;
    POINT plotLast={};
    PreviewAtlas atlas;
    std::unique_ptr<AtlasJob> atlasJob;
    bool atlasRequested = false;
    bool loaded=false,busy=false,closing=false,fit=true,dragging=false,panning=false,selecting=false;
    bool frameCurrent=false,bandDragging=false,shownGray=true;int shownBands[3]={0,0,0},shownMaxSide=2048;
    JobType active=Load;std::unique_ptr<Job> pendingRender;
    std::deque<CachedFrame> cache;size_t cacheBytes=0;unsigned renderStarts=0,cacheHits=0;
    int rotation=0,serial=0,roiSerial=0;double zoom=1,panX=0,panY=0;POINT down={},last={},roiA={},roiB={};
    int dragTool=PanTool;
    int plateRadius=15;
    wstring plateRadiusPath;
    size_t plateCount=0;
    std::unique_ptr<PlateBackup> plateBackup;
    HANDLE worker=0,exportThread=0;volatile LONG cancel=0;wstring initial;
    HANDLE probeThread=0;bool hover=false,hoverDirty=false;int hoverX=0,hoverY=0;unsigned hoverGeneration=0;wstring pixelText=L"移入图像查看当前波段数值";double pixelValue=0;unsigned pixelGeneration=0;
} a;
static const Image& sourceImage(){
    static const Image empty;
    return a.image?*a.image:empty;
}
static const Image& viewImage(){return a.rotation?a.rotated:sourceImage();}
static void layout();
static void rotateImage();
static void highlightBand();
static void pumpRender();
static void syncBandBar();
static void hoverAt(int x,int y);

static wstring number(double d,int precision=6) {if(!std::isfinite(d))return L"—";std::wostringstream o;o.imbue(std::locale::classic());o<<std::setprecision(precision)<<d;return o.str();}
static void status(const wstring& s){SetWindowTextW(a.status,s.c_str());}
static void text(HDC dc,RECT r,const wstring& s,COLORREF c=INK,HFONT f=0,UINT flags=DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS) {
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);HGDIOBJ old=SelectObject(dc,f?f:a.font);DrawTextW(dc,s.c_str(),(int)s.size(),&r,flags);SelectObject(dc,old);
}
static void fill(HDC dc,const RECT& r,COLORREF c){HBRUSH b=CreateSolidBrush(c);FillRect(dc,&r,b);DeleteObject(b);}
static HWND control(const wchar_t* cls,const wstring& title,int id,DWORD style=0,DWORD ex=0) {
    HWND h=CreateWindowExW(ex,cls,title.c_str(),WS_CHILD|WS_VISIBLE|style,0,0,0,0,a.win,(HMENU)(INT_PTR)id,GetModuleHandleW(0),0);
    SendMessageW(h,WM_SETFONT,(WPARAM)a.font,TRUE);return h;
}
static HWND button(const wstring& s,int id){HWND h=control(L"BUTTON",s,id,BS_PUSHBUTTON|WS_TABSTOP);a.controls.push_back(h);return h;}
static HWND combo(int id,const std::vector<wstring>& options) {
    HWND h=control(WC_COMBOBOXW,L"",id,CBS_DROPDOWNLIST|WS_VSCROLL|WS_TABSTOP);
    for(auto& s:options)SendMessageW(h,CB_ADDSTRING,0,(LPARAM)s.c_str());SendMessageW(h,CB_SETCURSEL,0,0);a.controls.push_back(h);return h;
}
static void move(HWND h,int x,int y,int w,int ht){MoveWindow(h,x,y,std::max(0,w),std::max(0,ht),TRUE);}
static int selection(HWND h){return (int)SendMessageW(h,CB_GETCURSEL,0,0);}
static bool checked(HWND h){return SendMessageW(h,BM_GETCHECK,0,0)==BST_CHECKED;}
static bool scaled(){return a.loaded&&!a.refD.dataPath.empty()&&selection(a.scale)==0;}
static double divisor(){return scaled()?a.refD.h.scale:1;}
static const std::vector<Spectrum>& displayedSeries(){return scaled()?a.refSeries:a.series;}
static void errorBox(const wstring& s){MessageBoxW(a.win,s.c_str(),L"光谱轻览 · 无法完成操作",MB_OK|MB_ICONWARNING);}
static void invalidatePixelLabel(){
    RECT footer;
    GetClientRect(a.imageWin,&footer);
    footer.top=std::max(0L,footer.bottom-34);
    InvalidateRect(a.imageWin,&footer,FALSE);
}
static DWORD WINAPI probeWork(void* raw) {
    std::unique_ptr<PixelProbe> q((PixelProbe*)raw);
    try{Cube cube(q->data);q->value=cube.value(q->x,q->y,q->band)/q->divisor;}catch(const std::exception& e){q->error=wide(e.what());}
    if(PostMessageW(q->win,PROBE_DONE,0,(LPARAM)q.get()))q.release();return 0;
}
static void hoverAt(int x,int y) {
    if(!a.loaded||(a.busy&&a.active==Load))return;a.hover=true;a.hoverX=x;a.hoverY=y;a.hoverDirty=true;++a.hoverGeneration;
    a.pixelText=L"x="+std::to_wstring(x)+L"  y="+std::to_wstring(y)+L"  B"+std::to_wstring(a.shownBands[0]+1)+L"  "+(scaled()?L"反射率":L"原始值")+L"：读取中…";
    invalidatePixelLabel();
}
static void startProbe() {
    if(!a.loaded||!a.hover||!a.hoverDirty||a.probeThread||a.busy)return;
    PixelProbe* q=new PixelProbe;q->win=a.win;q->data=scaled()?a.refD:a.d;q->reflectance=scaled();q->divisor=divisor();q->x=a.hoverX;q->y=a.hoverY;q->band=a.shownBands[0];q->generation=a.hoverGeneration;
    a.hoverDirty=false;a.probeThread=CreateThread(0,0,probeWork,q,0,0);if(!a.probeThread){delete q;a.hoverDirty=true;}
}
static void finishProbe(PixelProbe* raw) {
    std::unique_ptr<PixelProbe> q(raw);WaitForSingleObject(a.probeThread,INFINITE);CloseHandle(a.probeThread);a.probeThread=0;
    if(!a.hover||q->generation!=a.hoverGeneration)return;
    a.pixelValue=q->value;a.pixelGeneration=q->generation;
    a.pixelText=L"x="+std::to_wstring(q->x)+L"  y="+std::to_wstring(q->y)+L"  "+(a.shownGray?L"B":L"R通道 B")+std::to_wstring(q->band+1)+L"  "+(q->reflectance?L"反射率":L"原始值")+L"："+(q->error.empty()?number(q->value,9):L"读取失败");
    invalidatePixelLabel();
}

static DWORD WINAPI work(void* raw) {
    std::unique_ptr<Job> j((Job*)raw);std::unique_ptr<Result> r(new Result);r->type=j->type;
    r->gray=j->gray;r->stretch=j->stretch;r->maxSide=j->maxSide;
    try {
        if(j->type==Scan)r->paths=scan(j->path);
        else {
            r->d=j->type==Load?resolve(j->path):std::move(j->d);Cube cube(r->d);
            if(j->type==Load)r->refD=pairedReflectance(r->d);
            if(j->type==PlateSample){
                const auto& ids=j->plate.ids;
                const auto& circles=j->plate.circles;
                if(ids.empty()||ids.size()!=circles.size()||ids.size()>12)
                    throw std::runtime_error(u8"圆孔选区为空或编号不一致。");
                r->batch=cube.circleSpectra(circles,&a.cancel);
                if(j->refD.dataPath.empty())r->batchRef.resize(ids.size());
                else if(j->refD.dataPath==r->d.dataPath)r->batchRef=r->batch;
                else {Cube paired(j->refD);r->batchRef=paired.circleSpectra(circles,&a.cancel);}
                if(r->batch.size()!=ids.size()||r->batchRef.size()!=ids.size())
                    throw std::runtime_error(u8"圆孔光谱未全部读取。");
                for(size_t i=0;i<ids.size();++i){
                    if(ids[i]<=r->lastHole||ids[i]>12)throw std::runtime_error(u8"圆孔编号无效。");
                    r->lastHole=ids[i];
                    r->batch[i].label=r->batchRef[i].label=L"ROI "+std::to_wstring(ids[i]);
                }
            }
            else if(j->type==Sample){
                r->s=cube.spectrum(j->x,j->y,j->w,j->h,&a.cancel,j->circle);
                const auto& ref=j->refD;
                if(!ref.dataPath.empty()){
                    if(ref.dataPath==r->d.dataPath)r->refS=r->s;
                    else{Cube rc(ref);r->refS=rc.spectrum(j->x,j->y,j->w,j->h,&a.cancel,j->circle);}
                }
            }
            else {
                for(int i=0;i<3;i++)r->bands[i]=j->bands[i];
                if(j->type==Load){
                    for(int i=0;i<3;i++)r->bands[i]=r->d.h.defaults.size()>=3?r->d.h.defaults[i]:std::min(r->d.h.bands-1,(r->d.h.bands-1)*(3-i)/4);
                    // Present the first useful frame before the full preview and atlas.
                    if(std::max(r->d.h.samples,r->d.h.lines)>(r->d.h.interleave=="bip"?1536:512))r->maxSide=512;
                }
                r->image=cube.render(r->bands,j->gray,j->stretch,r->maxSide,&a.cancel);
            }
        }
    }catch(const std::exception& e){r->error=wide(e.what());}catch(...){r->error=L"读取失败：内存不足或数据格式无效。";}
    if(InterlockedCompareExchange(&a.cancel,0,0))r->error=L"操作已取消。";
    PostMessageW(a.win,DONE,0,(LPARAM)r.release());return 0;
}
static bool exportReady(){
    return a.loaded&&a.frameCurrent&&!a.busy&&!a.bandDragging&&!a.exportThread;
}
static void updateExportButtons(){
    const bool ready=exportReady();
    for(int id:{EXPORT_DATA,AUTO_PLATE}){
        HWND button=GetDlgItem(a.win,id);
        const bool enabled=ready&&(id!=EXPORT_DATA||!a.series.empty());
        if(bool(IsWindowEnabled(button))!=enabled)EnableWindow(button,enabled);
    }
}
static void updateSelectionButtons() {
    const bool hasSelection = a.loaded && !a.busy && !a.series.empty();
    updateExportButtons();
    EnableWindow(GetDlgItem(a.win, UNDO_SELECTION), hasSelection);
    EnableWindow(GetDlgItem(a.win, SNV_RANGE),hasSelection);
    EnableWindow(GetDlgItem(a.win, PLOT_SNV), hasSelection);
    EnableWindow(GetDlgItem(a.win, PLOT_RESET), hasSelection);
}
static void setBusy(bool busy) {
    a.busy=busy;
    const bool live=!busy||a.active==Render,gray=selection(a.mode)==1;
    const bool hasSelection=!busy&&a.loaded&&!a.series.empty();
    for(HWND h:a.controls){
        bool enabled=!busy;
        switch(GetDlgCtrlID(h)){
        case MODE:case BANDR:case STRETCH:case APPLY:case SAMPLEINFO:enabled=live;break;
        case FIT:case ONE:case ROTATE:enabled=live&&a.loaded;break;
        case BANDG:case BANDB:enabled=live&&!gray;break;
        case BANDSLIDER:case HSI_PREV:case HSI_NEXT:enabled=live&&gray&&a.loaded;break;
        case EXPORT_DATA:enabled=hasSelection&&exportReady();break;
        case UNDO_SELECTION:case SNV_RANGE:case PLOT_SNV:case PLOT_RESET:enabled=hasSelection;break;
        case AUTO_PLATE:enabled=exportReady();break;
        case SCALE:enabled=!busy&&a.loaded;break;
        case SHOWSD:enabled=!busy&&!a.snvEnabled;break;
        }
        if(bool(IsWindowEnabled(h))!=enabled)EnableWindow(h,enabled);
    }
    if(bool(IsWindowEnabled(a.list))==busy)EnableWindow(a.list,!busy);
    if(bool(IsWindowEnabled(a.cancelBtn))!=busy){
        EnableWindow(a.cancelBtn,busy);ShowWindow(a.progress,busy?SW_SHOW:SW_HIDE);
        SendMessageW(a.progress,PBM_SETMARQUEE,busy,30);
    }
}
static void start(Job* j,const wstring& message) {
    if(a.busy){delete j;return;}
    if((j->type==Sample||j->type==PlateSample)&&j->d.dataPath==a.d.dataPath)j->refD=a.refD;
    a.active=j->type;if(j->type==Render)++a.renderStarts;InterlockedExchange(&a.cancel,0);status(message);setBusy(true);
    a.worker=CreateThread(0,0,work,j,0,0);if(!a.worker){delete j;setBusy(false);errorBox(L"无法启动读取线程。");}
}
static DWORD WINAPI buildAtlas(void* state) {
    auto& job = *static_cast<AtlasJob*>(state);
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
    try {
        Cube cube(job.dataset);
        cube.fillPreviewAtlas(job.result, &job.cancel, &job.priorityBand, job.firstBand, [&](int band) {
            PostMessageW(job.window, ATLAS_BAND_READY, band, 0);
        });
        job.complete = true;
    } catch (...) {
        // The regular per-band reader remains available if an optional preview fails.
    }
    PostMessageW(job.window, ATLAS_DONE, 0, 0);
    return 0;
}

static void startRequestedAtlas() {
    if (!a.atlasRequested || a.atlasJob || a.busy || a.closing) return;
    a.atlasRequested = false;
    if (!a.atlas.empty() || (a.d.h.interleave != "bsq" && a.d.h.interleave != "bil") || a.d.h.bands > 512) return;
    std::unique_ptr<AtlasJob> job(new AtlasJob);
    job->window = a.win;
    job->dataset = a.d;
    job->firstBand = std::max(0, selection(a.band[0])-8);
    try {
        job->result = PreviewAtlas(a.d.h);
    } catch (const std::bad_alloc&) {
        return;
    }
    if (job->result.empty()) return;
    job->thread = CreateThread(nullptr, 0, buildAtlas, job.get(), 0, nullptr);
    if (!job->thread) return;
    a.atlasJob = std::move(job);
    status(L"图像已打开，正在后台准备快速波段预览…");
}

static void cancelAtlasBuild() {
    a.atlasRequested = false;
    if (a.atlasJob) InterlockedExchange(&a.atlasJob->cancel, 1);
}

static std::unique_ptr<AtlasJob> takeCompletedAtlas() {
    if (a.atlasJob) {
        WaitForSingleObject(a.atlasJob->thread, INFINITE);
        CloseHandle(a.atlasJob->thread);
    }
    return std::move(a.atlasJob);
}

static void openPath(const wstring& s){if(a.busy)return;cancelAtlasBuild();a.pendingRender.reset();a.bandDragging=false;a.hover=false;a.hoverDirty=false;++a.hoverGeneration;a.pixelText=L"移入图像查看当前波段数值";Job* j=new Job;j->type=Load;j->path=s;j->gray=selection(a.mode)==1;j->stretch=selection(a.stretch);start(j,L"正在读取并生成预览…");}
static void scanPath(const wstring& s){Job* j=new Job;j->type=Scan;j->path=s;start(j,L"正在扫描 ENVI 数据…");}
static wstring frameKey(const int bands[3],bool gray,int stretch,int maxSide) {
    int step=std::max(1,(std::max(a.d.h.samples,a.d.h.lines)+maxSide-1)/maxSide);
    wstring k=std::to_wstring(gray)+L":"+std::to_wstring(bands[0]);
    if(!gray)k+=L":"+std::to_wstring(bands[1])+L":"+std::to_wstring(bands[2]);
    return k+L":"+std::to_wstring(stretch)+L":"+std::to_wstring(step);
}
static void rememberFrame(const int bands[3],bool gray,int stretch,int maxSide) {
    MEMORYSTATUSEX m={};m.dwLength=sizeof(m);
    const size_t limit=GlobalMemoryStatusEx(&m)?std::max<size_t>(24<<20,std::min<size_t>(160<<20,m.ullAvailPhys/64)):24<<20;
    size_t bytes=sourceImage().pixels.size()*sizeof(uint32_t);if(bytes>limit)return;
    wstring key=frameKey(bands,gray,stretch,maxSide);
    for(auto i=a.cache.begin();i!=a.cache.end();++i)if(i->key==key){a.cacheBytes-=i->image->pixels.size()*4;a.cache.erase(i);break;}
    while(!a.cache.empty()&&(a.cache.size()>=32||a.cacheBytes+bytes>limit)){a.cacheBytes-=a.cache.back().image->pixels.size()*4;a.cache.pop_back();}
    CachedFrame item;item.key=key;item.image=a.image;a.cache.push_front(std::move(item));a.cacheBytes+=bytes;
}
static void showFrame(std::shared_ptr<const Image> image,const int bands[3],bool gray,int maxSide) {
    a.frameCurrent=maxSide==2048;
    if(!a.busy)updateExportButtons();
    a.image=std::move(image);a.shownGray=gray;a.shownMaxSide=maxSide;for(int i=0;i<3;i++)a.shownBands[i]=bands[i];
    rotateImage();highlightBand();InvalidateRect(a.imageWin,0,FALSE);InvalidateRect(a.plotWin,0,FALSE);
    if(a.hover)hoverAt(a.hoverX,a.hoverY);
    wstring s=gray?L"当前显示 B"+std::to_wstring(bands[0]+1):L"当前显示 RGB 伪彩色";
    if(gray&&!a.d.h.wavelengths.empty())s+=L" · 波长 "+number(a.d.h.wavelengths[bands[0]],7)+(a.d.h.unit.empty()?L"（单位未声明）":L" "+a.d.h.unit);
    status(s+(a.d.h.inferred?L"  [HDR 参数由参考文件推断]":L"")+L" · 左键拖动平移；移入图像查值；固定选点请切换工具。");
}
static void showFrame(Image&& image,const int bands[3],bool gray,int maxSide){
    showFrame(std::make_shared<const Image>(std::move(image)),bands,gray,maxSide);
}
static const PreviewAtlas* cachedAtlasForBand(int band);
static void pumpRender() {
    if(a.busy||!a.pendingRender||a.closing)return;
    std::unique_ptr<Job> j=std::move(a.pendingRender);wstring key=frameKey(j->bands,j->gray,j->stretch,j->maxSide);
    for(auto it=a.cache.begin();it!=a.cache.end();++it)if(it->key==key){
        CachedFrame hit=std::move(*it);a.cache.erase(it);a.cache.push_front(std::move(hit));
        ++a.cacheHits;showFrame(a.cache.front().image,j->bands,j->gray,j->maxSide);return;
    }
    if(j->gray&&j->maxSide==2048){
        const auto* atlas=cachedAtlasForBand(j->bands[0]);
        if(atlas&&(a.shownBands[0]!=j->bands[0]||!a.shownGray||a.shownMaxSide==2048))
            showFrame(atlas->frame(j->bands[0],j->stretch),j->bands,true,PreviewAtlas::MaxSide);
    }
    start(j.release(),L"正在切换波段…（可继续拖动滑条）");
}
static void refreshImage() {
    if(!a.loaded||(a.busy&&a.active!=Render))return;
    a.frameCurrent=false;
    Job* j=new Job;j->type=Render;j->d=a.d;j->gray=selection(a.mode)==1;j->stretch=selection(a.stretch);j->maxSide=a.bandDragging?768:2048;
    if (a.bandDragging) j->maxSide = PreviewAtlas::MaxSide;
    for(int i=0;i<3;i++)j->bands[i]=std::max(0,selection(a.band[i]));
    // One in-flight request and one replaceable latest request; never a drag backlog.
    a.pendingRender.reset(j);pumpRender();
}
static void setBandLabel(int band) {
    wstring label = L"波段 " + std::to_wstring(band+1) + L" / " + std::to_wstring(a.loaded ? a.d.h.bands : 0);
    SetWindowTextW(a.bandLabel, label.c_str());
}

static void syncBandBar() {
    const int band = std::max(0, selection(a.band[0]));
    SendMessageW(a.slider, TBM_SETPOS, TRUE, band+1);
    setBandLabel(band);
}

static AtlasJob* currentAtlasJob() {
    auto* job = a.atlasJob.get();
    if (!job || InterlockedCompareExchange(&job->cancel, 0, 0) || job->dataset.dataPath != a.d.dataPath)
        return nullptr;
    return job;
}

static const PreviewAtlas* cachedAtlasForBand(int band) {
    if (a.atlas.hasFrame(band)) return &a.atlas;
    const auto* job = currentAtlasJob();
    return job && job->result.hasFrame(band) ? &job->result : nullptr;
}

static bool showDragPreview(int band) {
    if (!a.bandDragging) return false;
    const auto* cache = cachedAtlasForBand(band);
    if (!cache) return false;
    const int bands[] = {band, 0, 0};
    a.pendingRender.reset();
    showFrame(cache->frame(band, selection(a.stretch)), bands, true, PreviewAtlas::MaxSide);
    return true;
}

static void finishAtlasBuild() {
    auto job = takeCompletedAtlas();
    if (job && !a.closing && !InterlockedCompareExchange(&job->cancel, 0, 0) &&
        job->dataset.dataPath == a.d.dataPath) {
        if (job->complete) {
            a.atlas = std::move(job->result);
            if (!showDragPreview(selection(a.band[0])) && !a.busy) status(L"快速波段预览已就绪，可拖动滑条查看。");
        } else if (a.bandDragging) {
            refreshImage();
        }
    }
    startRequestedAtlas();
}

static void sliderChanged(int code) {
    if(!a.loaded||selection(a.mode)!=1||(a.busy&&a.active!=Render))return;
    if(code==TB_THUMBTRACK&&!a.bandDragging){a.bandDragging=true;updateExportButtons();}
    a.bandDragging=code==TB_THUMBTRACK;
    const int band = std::max(1, std::min(a.d.h.bands, int(SendMessageW(a.slider, TBM_GETPOS, 0, 0)))) - 1;
    if (selection(a.band[0]) != band) {
        SendMessageW(a.band[0], CB_SETCURSEL, band, 0);
        setBandLabel(band);
    }
    if (showDragPreview(band)) return;
    if (a.bandDragging) {
        if (auto* job = currentAtlasJob()) {
            job->priorityBand.store(band, std::memory_order_relaxed);
            if(a.d.h.interleave=="bsq"){a.pendingRender.reset();return;}
        }
    }
    refreshImage();
}
static void rotateImage() {
    if (a.rotation == 0) {
        if(!a.rotated.pixels.empty())a.rotated=Image{};
        return;
    }
    const auto& im=sourceImage();a.rotated.width=(a.rotation%2)?im.height:im.width;a.rotated.height=(a.rotation%2)?im.width:im.height;
    a.rotated.pixels.resize(im.pixels.size());
    for(int y=0;y<im.height;y++)for(int x=0;x<im.width;x++){
        int rx=x,ry=y;
        if(a.rotation==1){rx=im.height-1-y;ry=x;}if(a.rotation==2){rx=im.width-1-x;ry=im.height-1-y;}if(a.rotation==3){rx=y;ry=im.width-1-x;}
        a.rotated.pixels[(size_t)ry*a.rotated.width+rx]=im.pixels[(size_t)y*im.width+x];
    }
}
static RECT imageRect() {
    RECT rc;GetClientRect(a.imageWin,&rc);if(!a.loaded)return rc;
    int w=a.rotation%2?a.d.h.lines:a.d.h.samples,h=a.rotation%2?a.d.h.samples:a.d.h.lines;
    double z=a.fit?std::min((rc.right-32.0)/w,(rc.bottom-32.0)/h):a.zoom;
    z=std::max(0.001,z);a.zoom=z;
    int iw=std::max(1,(int)std::round(w*z)),ih=std::max(1,(int)std::round(h*z));
    int x=(rc.right-iw)/2+(int)a.panX,y=(rc.bottom-ih)/2+(int)a.panY;return RECT{x,y,x+iw,y+ih};
}
static bool imagePoint(int px,int py,POINT& p,bool clamp=false) {
    if(!a.loaded)return false;RECT r=imageRect();if(!clamp&&(px<r.left||py<r.top||px>=r.right||py>=r.bottom))return false;
    px=std::max<int>(r.left,std::min<int>(r.right-1,px));
    py=std::max<int>(r.top,std::min<int>(r.bottom-1,py));
    const int w=a.d.h.samples,h=a.d.h.lines;
    const int rx=int((px-r.left+.5)*(a.rotation%2?h:w)/(r.right-r.left));
    const int ry=int((py-r.top+.5)*(a.rotation%2?w:h)/(r.bottom-r.top));
    switch(a.rotation){
        case 1:p={ry,h-1-rx};break;
        case 2:p={w-1-rx,h-1-ry};break;
        case 3:p={w-1-ry,rx};break;
        default:p={rx,ry};
    }
    return true;
}
static POINT imageToView(double x,double y,const RECT& r,int rotation,const Header& header=a.d.h) {
    double u=x/header.samples,v=y/header.lines,sx=u,sy=v;
    if(rotation==1){sx=1-v;sy=u;}if(rotation==2){sx=1-u;sy=1-v;}if(rotation==3){sx=v;sy=1-u;}
    return POINT{r.left+(LONG)std::round(sx*(r.right-r.left)),r.top+(LONG)std::round(sy*(r.bottom-r.top))};
}
static POINT screenPoint(double x,double y) {return imageToView(x,y,imageRect(),a.rotation);}
// Verify the pixel-center round trip for all four rotations and border pixels.
// A failure here means imagePoint/screenPoint disagree about pixel geometry.
static bool verifyRotationMapping() {
    const int W=a.d.h.samples,H=a.d.h.lines;
    int xs[]={0,W/2,W-1},ys[]={0,H/2,H-1};
    for(int rotation=0;rotation<4;rotation++){
        a.rotation=rotation;
        for(int xi=0;xi<3;xi++)for(int yi=0;yi<3;yi++){
            POINT back;POINT sp=screenPoint(xs[xi]+0.5,ys[yi]+0.5);
            if(!imagePoint(sp.x,sp.y,back,true)||back.x!=xs[xi]||back.y!=ys[yi])return false;
        }
    }
    a.rotation=0;return true;
}
static RoiCircle draggedCircle() {
    const LONG dx=a.roiB.x-a.roiA.x,dy=a.roiB.y-a.roiA.y;
    RoiCircle circle;
    circle.radius=std::min(std::abs(dx),std::abs(dy))/2;
    circle.x=a.roiA.x+(dx<0?-circle.radius:circle.radius);
    circle.y=a.roiA.y+(dy<0?-circle.radius:circle.radius);
    return circle;
}
struct PaintBuffer {
    HDC dc=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ initial=nullptr;
    LONG width=0,height=0;
    void clear(){
        if(dc){SelectObject(dc,initial);DeleteDC(dc);}
        if(bitmap)DeleteObject(bitmap);
        dc=nullptr;bitmap=nullptr;width=height=0;
    }
    bool ensure(HDC screen,const RECT& client){
        if(dc&&width==client.right&&height==client.bottom)return true;
        clear();
        if(client.right<=0||client.bottom<=0)return false;
        dc=CreateCompatibleDC(screen);
        bitmap=CreateCompatibleBitmap(screen,client.right,client.bottom);
        if(!dc||!bitmap){clear();return false;}
        initial=SelectObject(dc,bitmap);
        width=client.right;height=client.bottom;
        return true;
    }
};
template<class Draw> static void paintBuffered(HWND win,PaintBuffer& buffer,const Draw& draw){
    PAINTSTRUCT ps;
    HDC dc=BeginPaint(win,&ps);
    RECT client;GetClientRect(win,&client);
    if(buffer.ensure(dc,client)){
        const RECT& r=ps.rcPaint;
        const int state=SaveDC(buffer.dc);
        if(state)IntersectClipRect(buffer.dc,r.left,r.top,r.right,r.bottom);
        draw(buffer.dc,client);
        if(state)RestoreDC(buffer.dc,state);
        BitBlt(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,buffer.dc,r.left,r.top,SRCCOPY);
    }else draw(dc,client);
    EndPaint(win,&ps);
}
static void selectionMark(HDC dc,const RECT& view,int rotation,const Spectrum& s,COLORREF color,
                          const wstring& label,bool labelInside=false,bool autoHole=false,const Header& header=a.d.h) {
    const auto& circle=s.circle;
    POINT p=circle.active()?imageToView(circle.x-double(circle.radius),circle.y-double(circle.radius),view,rotation,header)
                            :imageToView(s.x,s.y,view,rotation,header);
    POINT q=circle.active()?imageToView(circle.x+double(circle.radius)+1,circle.y+double(circle.radius)+1,view,rotation,header)
                            :imageToView(s.x+s.width,s.y+s.height,view,rotation,header);
    RECT r={std::min(p.x,q.x),std::min(p.y,q.y),std::max(p.x,q.x),std::max(p.y,q.y)};
    HPEN pen=CreatePen(PS_SOLID,2,color);HGDIOBJ old=SelectObject(dc,pen),brush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
    if(circle.active())Ellipse(dc,r.left,r.top,std::max(r.left+1,r.right),std::max(r.top+1,r.bottom));
    else if(s.width==1&&s.height==1){POINT c=imageToView(s.x+.5,s.y+.5,view,rotation,header);MoveToEx(dc,c.x-7,c.y,0);LineTo(dc,c.x+8,c.y);MoveToEx(dc,c.x,c.y-7,0);LineTo(dc,c.x,c.y+8);}
    else Rectangle(dc,r.left,r.top,r.right,r.bottom);
    SelectObject(dc,brush);SelectObject(dc,old);DeleteObject(pen);
    if(autoHole&&circle.active()){
        const size_t first=label.find_first_of(L"0123456789");
        if(first==wstring::npos)return;
        const bool mini=view.right-view.left<250;
        const int cx=(r.left+r.right)/2,cy=(r.top+r.bottom)/2;
        const int halfWidth=mini?7:11,halfHeight=mini?6:9;
        const int ty=!mini&&r.right-r.left<26&&cy>view.top+27?cy-18:cy;
        RECT tag={cx-halfWidth,ty-halfHeight,cx+halfWidth,ty+halfHeight};
        fill(dc,tag,RGB(12,35,53));
        text(dc,tag,label.substr(first),RGB(250,252,255),mini?a.small:a.bold,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        return;
    }
    LONG x=r.left+6,y=r.top-20;
    if(labelInside){
        x=std::max(view.left,std::min(x,view.right-64));
        y=y<view.top?std::min(r.bottom,view.bottom-20):y;
        y=std::max(view.top,std::min(y,view.bottom-20));
    }
    RECT t={x,y,x+144,y+20};text(dc,t,label,color,a.bold);
}
static int plotLegendColumns(const RECT& rc);
#include "curve_focus.h"
static void paintImage(HWND win,HDC dc) {
    RECT rc;GetClientRect(win,&rc);fill(dc,rc,RGB(21,30,43));
    if(!a.loaded){RECT title={20,rc.bottom/2-40,rc.right-20,rc.bottom/2};text(dc,title,L"打开一个高光谱数据文件",RGB(224,233,241),a.title,DT_CENTER|DT_VCENTER|DT_SINGLELINE);title.top+=50;title.bottom+=50;text(dc,title,L"支持 HDR + RAW / DAT · 可直接拖入文件或文件夹",RGB(147,164,182),a.font,DT_CENTER|DT_SINGLELINE);return;}
    const auto& img=viewImage();
    RECT r=imageRect();BITMAPINFO bi={};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=img.width;bi.bmiHeader.biHeight=-img.height;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
    SetStretchBltMode(dc,COLORONCOLOR);StretchDIBits(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,0,0,img.width,img.height,img.pixels.data(),&bi,DIB_RGB_COLORS,SRCCOPY);
    for(size_t i=0;i<a.series.size();i++)selectionMark(dc,r,a.rotation,a.series[i],COLORS[i],a.series[i].label,false,i<a.plateCount);
    highlightRegion(dc,r);
    if(a.selecting){
        Spectrum area;
        if(a.dragTool==CircleTool)area.circle=draggedCircle();
        else{
            area.x=std::min(a.roiA.x,a.roiB.x);area.y=std::min(a.roiA.y,a.roiB.y);
            area.width=abs(a.roiA.x-a.roiB.x)+1;area.height=abs(a.roiA.y-a.roiB.y)+1;
        }
        selectionMark(dc,r,a.rotation,area,RGB(255,255,255),L"ROI");
    }
    RECT badge={10,8,rc.right-10,34};wstring msg=number(a.zoom*100,4)+L"%   "+(a.shownGray?L"单波段 B"+std::to_wstring(a.shownBands[0]+1):L"RGB 伪彩色");
    if(a.shownGray&&!a.d.h.wavelengths.empty())msg+=L" · "+number(a.d.h.wavelengths[a.shownBands[0]],7);
    if(sourceImage().width<a.d.h.samples||sourceImage().height<a.d.h.lines)msg+=L"   降采样预览";
    text(dc,badge,msg,RGB(209,222,234),a.small);
    // Issue: with a paired REFLECTANCE dataset the base image stays rendered from
    // RAW while probe values and curves may come from the reflectance file. Make
    // both sources explicit so exported numbers are never mistaken for image pixels.
    if(a.loaded&&!a.refD.dataPath.empty()&&a.refD.dataPath!=a.d.dataPath){
        bool refl=scaled();
        RECT src={10,38,rc.right-10,64};
        wstring line=refl?L"底图：RAW 原始文件    读数/曲线：反射率文件"
                         :L"底图：RAW 原始文件    读数/曲线：RAW 原始文件";
        text(dc,src,line,refl?RGB(255,196,110):RGB(147,164,182),a.small);
    }
    RECT valueBox={8,rc.bottom-30,rc.right-8,rc.bottom-5};fill(dc,valueBox,RGB(21,30,43));text(dc,valueBox,a.pixelText,RGB(242,248,255),a.font);
}
static void zoomImage(POINT mouse, short delta) {
    if (!a.loaded || (a.busy && a.active != Render) || !delta) return;
    ScreenToClient(a.imageWin, &mouse);
    RECT client;
    GetClientRect(a.imageWin, &client);
    if (!PtInRect(&client, mouse)) return;
    imageRect();
    const double zoom = std::max(0.001, std::min(24.0, a.zoom * std::pow(1.2, double(delta) / WHEEL_DELTA)));
    const double factor = zoom / a.zoom;
    if (factor == 1.0) return;
    a.panX = (mouse.x - client.right / 2.0) * (1 - factor) + a.panX * factor;
    a.panY = (mouse.y - client.bottom / 2.0) * (1 - factor) + a.panY * factor;
    a.zoom = zoom;
    a.fit = false;
    InvalidateRect(a.imageWin, nullptr, FALSE);
}
static bool routeImageWheel(const MSG& msg, HWND hovered) {
    // Windows can deliver a wheel message to the focused control.
    if (msg.message != WM_MOUSEWHEEL || hovered != a.imageWin ||
        (msg.hwnd != a.win && !IsChild(a.win, msg.hwnd))) return false;
    zoomImage(POINT{GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam)}, GET_WHEEL_DELTA_WPARAM(msg.wParam));
    return true;
}
static LRESULT CALLBACK imageProc(HWND win,UINT msg,WPARAM wp,LPARAM lp) {
    static PaintBuffer buffer;
    switch(msg) {
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:paintBuffered(win,buffer,[&](HDC dc,const RECT&){paintImage(win,dc);});return 0;
    case WM_NCDESTROY:buffer.clear();break;
    case WM_SIZE:InvalidateRect(win,0,FALSE);return 0;
    case WM_MOUSEWHEEL:zoomImage(POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, GET_WHEEL_DELTA_WPARAM(wp));return 0;
    case WM_RBUTTONDOWN:case WM_MBUTTONDOWN:if(a.loaded&&!a.busy){a.panning=true;a.down=a.last=POINT{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};imageRect();a.fit=false;SetCapture(win);}return 0;
    case WM_LBUTTONDOWN:
        if(a.loaded&&(!a.busy||a.active==Render)){
            a.dragTool=selection(a.tool);
            if(a.dragTool==PanTool){a.panning=true;a.down=a.last=POINT{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};imageRect();a.fit=false;SetCapture(win);return 0;}
            if(a.busy)return 0;
            if(a.series.size()>=MaxSelections){status(L"已选满 20 个点或 ROI，请先导出或撤销选点。");return 0;}
            POINT p;if(imagePoint(GET_X_LPARAM(lp),GET_Y_LPARAM(lp),p)){a.down={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};a.roiA=a.roiB=p;a.dragging=true;a.selecting=a.dragTool==RectangleTool||a.dragTool==CircleTool;SetCapture(win);}
        }
        return 0;
    case WM_MOUSEMOVE:{POINT pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(a.panning){a.panX+=pt.x-a.last.x;a.panY+=pt.y-a.last.y;a.last=pt;InvalidateRect(win,0,FALSE);}
        else if(a.selecting){imagePoint(pt.x,pt.y,a.roiB,true);InvalidateRect(win,0,FALSE);}
        if(a.loaded){TRACKMOUSEEVENT tracking={sizeof tracking,TME_LEAVE,win,0};TrackMouseEvent(&tracking);POINT p;
            if(imagePoint(pt.x,pt.y,p)){if(!a.hover||p.x!=a.hoverX||p.y!=a.hoverY)hoverAt(p.x,p.y);}
            else if(a.hover){a.hover=false;a.hoverDirty=false;++a.hoverGeneration;a.pixelText=L"移入图像查看当前波段数值";invalidatePixelLabel();}}
        return 0;}
    case WM_LBUTTONUP:if(a.panning){a.panning=false;ReleaseCapture();POINT p;if(imagePoint(GET_X_LPARAM(lp),GET_Y_LPARAM(lp),p)){hoverAt(p.x,p.y);startProbe();}return 0;}if(a.dragging){bool wasSelecting=a.selecting;a.dragging=false;ReleaseCapture();if(!a.busy){Job* j=new Job;j->type=Sample;j->d=a.d;
        if(wasSelecting){
            imagePoint(GET_X_LPARAM(lp),GET_Y_LPARAM(lp),a.roiB,true);
            if(a.dragTool==CircleTool)j->circle=draggedCircle();
            else {j->x=std::min(a.roiA.x,a.roiB.x);j->y=std::min(a.roiA.y,a.roiB.y);j->w=abs(a.roiA.x-a.roiB.x)+1;j->h=abs(a.roiA.y-a.roiB.y)+1;}
        }
        else {j->x=a.roiA.x;j->y=a.roiA.y;}
        a.selecting=false;InvalidateRect(win,0,FALSE);start(j,wasSelecting?L"正在计算区域所有有效像素的均值和标准差…":L"正在读取该像素的完整光谱…");}}return 0;
    case WM_RBUTTONUP:case WM_MBUTTONUP:a.panning=false;ReleaseCapture();return 0;
    case WM_MOUSELEAVE:if(a.hover){a.hover=false;a.hoverDirty=false;++a.hoverGeneration;a.pixelText=L"移入图像查看当前波段数值";invalidatePixelLabel();}return 0;
    case WM_SETCURSOR:if(LOWORD(lp)==HTCLIENT){SetCursor(LoadCursor(0,selection(a.tool)==0?IDC_HAND:IDC_CROSS));return TRUE;}break;
    case WM_CAPTURECHANGED:a.dragging=a.panning=a.selecting=false;InvalidateRect(win,0,FALSE);return 0;
    case WM_LBUTTONDBLCLK:a.fit=true;a.panX=a.panY=0;InvalidateRect(win,0,FALSE);return 0;
    }
    return DefWindowProcW(win,msg,wp,lp);
}
static double plottedValue(const Spectrum& spectrum,int band){return (selection(a.sd)==2?spectrum.sd[band]:spectrum.mean[band])/divisor();}
static int plotLegendColumns(const RECT& rc){return std::max(1L,(rc.right-24)/52);}
static RECT plotArea(const RECT& rc,bool exportMean=false) {
    const int columns=plotLegendColumns(rc);
    const int rows=exportMean?0:(int(displayedSeries().size())+columns-1)/columns;
    const LONG top=40+rows*16;
    return {74,top,std::max(75L,rc.right-24),std::max(top+1,rc.bottom-42)};
}
#include "snv_dialog.h"
static void paintPlot(HDC dc,const RECT& rc,bool exportMean=false,bool exportSnv=false,const Dataset* batch=nullptr,const std::vector<Spectrum>* batchSeries=nullptr,const SnvRange* exportRange=nullptr) {
    const auto& h=batch?batch->h:a.d.h;
    fill(dc,rc,RGB(255,255,255));
    const bool useSnv=exportMean?exportSnv:a.snvEnabled;
    const SnvRange& range=exportRange?*exportRange:a.range;
    const bool onlySD=!exportMean&&!useSnv&&selection(a.sd)==2;
    const bool cursorVisible=!exportMean&&a.shownGray;
    const auto& series=batch?*batchSeries:displayedSeries();
    if(!exportMean){curvePaths.clear();curvePaths.resize(series.size());}
    const int focus=exportMean||activeCurve>=int(series.size())?-1:activeCurve;
    RECT title={14,6,rc.right-14,31};text(dc,title,useSnv?snvCaption(range):onlySD?L"区域标准差光谱":L"完整光谱",INK,a.bold);
    if(series.empty()){RECT hint={10,60,rc.right-10,rc.bottom-18};text(dc,hint,L"选一个点或 ROI，即可查看完整光谱。",MUTED,a.font,DT_CENTER|DT_WORDBREAK);return;}
    double xmin=1,xmax=h.bands;
    if(!h.wavelengths.empty()){auto mm=std::minmax_element(h.wavelengths.begin(),h.wavelengths.end());xmin=*mm.first;xmax=*mm.second;}
    if(useSnv&&range.active()){
        xmin=std::max(xmin,range.lo);xmax=std::min(xmax,range.hi);
    }
    if(xmax<=xmin)xmax=xmin+1;
    double ymin=1e300,ymax=-1e300,div=batch?h.scale:divisor();
    const bool sd=!exportMean&&!useSnv&&selection(a.sd)==1;
    std::vector<std::vector<double>> snvValues;
    if(useSnv)for(const auto& s:series)snvValues.push_back(snvSpectrum(s.mean,h,range));
    auto plotValue=[&](size_t k,int b){return useSnv?snvValues[k][b]:(onlySD?series[k].sd[b]:series[k].mean[b])/div;};
    for(size_t k=0;k<series.size();++k)for(size_t b=0;b<series[k].mean.size();++b){
        const double v=plotValue(k,int(b));
        if(!std::isfinite(v))continue;
        const double span=sd?series[k].sd[b]/div:0;
        ymin=std::min(ymin,v-span);ymax=std::max(ymax,v+span);
    }
    if(ymax<ymin){RECT hint={20,65,rc.right-20,rc.bottom-20};text(dc,hint,useSnv?L"SNV 需要至少两个有效波段，且光谱值不能全相同。":L"该区域没有有效数值。",MUTED);return;}
    double pad=std::max(1e-6,(ymax-ymin)*0.1);if(ymax==ymin)pad=std::max(1.0,std::abs(ymax)*0.1);ymin-=pad;ymax+=pad;if(onlySD)ymin=std::max(0.0,ymin);
    if(!exportMean){
        const double dx=xmax-xmin,dy=ymax-ymin;
        xmin+=dx*a.plotX.first;xmax=xmin+dx*a.plotX.span;
        ymin+=dy*a.plotY.first;ymax=ymin+dy*a.plotY.span;
    }
    const RECT gr=plotArea(rc,exportMean);
    auto X=[&](double v){return (int)(gr.left+(v-xmin)/(xmax-xmin)*(gr.right-gr.left));};
    auto Y=[&](double v){return (int)(gr.bottom-(v-ymin)/(ymax-ymin)*(gr.bottom-gr.top));};
    for(int i=0;i<=4;i++){
        int y=gr.top+(gr.bottom-gr.top)*i/4;HPEN p=CreatePen(PS_SOLID,1,RGB(229,235,242));auto old=SelectObject(dc,p);MoveToEx(dc,gr.left,y,0);LineTo(dc,gr.right,y);SelectObject(dc,old);DeleteObject(p);
        RECT label={0,y-9,gr.left-8,y+10};text(dc,label,number(ymax-(ymax-ymin)*i/4,5),MUTED,a.small,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
        int x=gr.left+(gr.right-gr.left)*i/4;RECT lab={x-38,gr.bottom+6,x+38,gr.bottom+25};text(dc,lab,number(xmin+(xmax-xmin)*i/4,6),MUTED,a.small,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    }
    Gdiplus::Graphics g(dc);g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetClip(Gdiplus::Rect(gr.left,gr.top,gr.right-gr.left+1,gr.bottom-gr.top+1));
    int selected=std::max(0,std::min(h.bands-1,batch?0:a.shownBands[0]));
    double selectedX=h.wavelengths.empty()?selected+1:h.wavelengths[selected];
    const bool showCursor=cursorVisible&&selectedX>=xmin&&selectedX<=xmax;
    if(showCursor){Gdiplus::Pen cursor(Gdiplus::Color(170,105,123,144),1.0f);cursor.SetDashStyle(Gdiplus::DashStyleDash);g.DrawLine(&cursor,(float)X(selectedX),(float)gr.top,(float)X(selectedX),(float)gr.bottom);}
    std::vector<Gdiplus::PointF> points;
    points.reserve(h.bands);
    std::vector<float> screenX(h.bands);
    for(int b=0;b<h.bands;b++)screenX[b]=float(X(h.wavelengths.empty()?b+1:h.wavelengths[b]));
    for(size_t order=0;order<series.size();++order){
        const size_t k=focus<0||order<size_t(focus)?order:order+1==series.size()?size_t(focus):order+1;
        const bool chosen=int(k)==focus,dim=focus>=0&&!chosen;
        const Spectrum& s=series[k];COLORREF col=COLORS[k];
        Gdiplus::Pen pen(Gdiplus::Color(dim?70:255,GetRValue(col),GetGValue(col),GetBValue(col)),chosen?3.4f:1.8f);
        if(sd&&s.width*s.height>1){
            // A translucent envelope expresses within-ROI variation without a fence of bars.
            std::vector<Gdiplus::PointF> segment;
            for(int begin=0;begin<h.bands;){
                while(begin<h.bands&&!std::isfinite(s.mean[begin]))++begin;int end=begin;
                while(end<h.bands&&std::isfinite(s.mean[end]))++end;segment.clear();
                for(int b=begin;b<end;b++){double x=h.wavelengths.empty()?b+1:h.wavelengths[b];segment.push_back(Gdiplus::PointF((float)X(x),(float)Y((s.mean[b]+s.sd[b])/div)));}
                for(int b=end-1;b>=begin;b--){double x=h.wavelengths.empty()?b+1:h.wavelengths[b];segment.push_back(Gdiplus::PointF((float)X(x),(float)Y((s.mean[b]-s.sd[b])/div)));}
                if(segment.size()>=4){Gdiplus::SolidBrush shade(Gdiplus::Color(dim?8:32,GetRValue(col),GetGValue(col),GetBValue(col)));g.FillPolygon(&shade,segment.data(),(int)segment.size());}begin=end;
            }
        }
        const auto drawSegment=[&](){
            if(points.empty())return;
            if(!exportMean){
                auto& path=curvePaths[k];path.reserve(h.bands);
                if(!path.empty())path.push_back({LONG_MIN,0});
                for(auto pt:points)path.push_back({LONG(pt.X),LONG(pt.Y)});
            }
            if(points.size()>1)g.DrawLines(&pen,points.data(),int(points.size()));
            else g.DrawEllipse(&pen,points.front().X-1,points.front().Y-1,2.0f,2.0f);
            points.clear();
        };
        for(int b=0;b<h.bands;b++){
            double v=plotValue(k,b);if(!std::isfinite(v)){drawSegment();continue;}
            points.emplace_back(screenX[b],(float)Y(v));
        }
        drawSegment();
        if(showCursor&&std::isfinite(plotValue(k,selected))){Gdiplus::SolidBrush dot(Gdiplus::Color(dim?70:255,GetRValue(col),GetGValue(col),GetBValue(col)));g.FillEllipse(&dot,(float)X(selectedX)-3,(float)Y(plotValue(k,selected))-3,6.0f,6.0f);}
        if(!exportMean){
            RECT tag=legendBox(rc,int(k));
            if(chosen)fill(dc,tag,RGB(255,227,70));
            text(dc,tag,s.label,chosen?INK:col,a.small);
        }
    }
    RECT ylabel={120,6,rc.right-12,30};wstring unit=useSnv?L"SNV（无量纲）":(batch||scaled())?L"反射率":L"原始存储值";if(onlySD)unit+=L" SD";text(dc,ylabel,unit,MUTED,a.small,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
    RECT xlabel={gr.left,rc.bottom-24,gr.right,rc.bottom-4};wstring xunit=h.wavelengths.empty()?L"波段序号（1 起）":L"波长"+(h.unit.empty()?L"（原始数值，单位未声明）":L" / "+h.unit);text(dc,xlabel,xunit,MUTED,a.small,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    if(showCursor){int lx=std::min<int>(gr.right-105,std::max<int>(gr.left,X(selectedX)+5));RECT label={lx,gr.top+3,lx+105,gr.top+22};fill(dc,label,RGB(250,252,255));text(dc,label,L"B"+std::to_wstring(selected+1)+L" · "+number(selectedX,7),MUTED,a.small);}
}
static void resetPlotView(){
    a.plotX=PlotAxis{};
    a.plotY=PlotAxis{};
    InvalidateRect(a.plotWin,nullptr,FALSE);
}
static LRESULT CALLBACK plotProc(HWND win,UINT msg,WPARAM wp,LPARAM lp){
    static PaintBuffer buffer;
    static bool moved=false;
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:paintBuffered(win,buffer,[](HDC dc,const RECT& rc){paintPlot(dc,rc);});return 0;
    case WM_NCDESTROY:buffer.clear();break;
    case WM_SIZE:InvalidateRect(win,nullptr,FALSE);return 0;
    case WM_LBUTTONDBLCLK:resetPlotView();return 0;
    case WM_MOUSEWHEEL:
    case WM_LBUTTONDOWN:
    case WM_MOUSEMOVE:{
        if(displayedSeries().empty())return 0;
        RECT rc;GetClientRect(win,&rc);
        const RECT graph=plotArea(rc);
        POINT mouse={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        const double w=graph.right-graph.left,h=graph.bottom-graph.top;
        if(msg==WM_MOUSEWHEEL){
            ScreenToClient(win,&mouse);
            if(!PtInRect(&graph,mouse))return 0;
            const double factor=std::pow(1.2,-double(GET_WHEEL_DELTA_WPARAM(wp))/WHEEL_DELTA);
            a.plotX.zoom(factor,(mouse.x-graph.left)/w);
            a.plotY.zoom(factor,(graph.bottom-mouse.y)/h);
        }else if(msg==WM_LBUTTONDOWN){
            for(int k=0;k<int(a.series.size());++k){
                RECT tag=legendBox(rc,k);
                if(PtInRect(&tag,mouse)){focusCurve(k);return 0;}
            }
            if(!PtInRect(&graph,mouse)){if(activeCurve>=0)focusCurve(-1);return 0;}
            moved=false;a.plotLast=mouse;a.plotDragging=true;SetCapture(win);
        }else{
            if(!a.plotDragging)return 0;
            if(!moved&&abs(mouse.x-a.plotLast.x)<4&&abs(mouse.y-a.plotLast.y)<4)return 0;
            moved=true;
            a.plotX.moveTo(a.plotX.first-(mouse.x-a.plotLast.x)*a.plotX.span/w,a.plotX.span);
            a.plotY.moveTo(a.plotY.first+(mouse.y-a.plotLast.y)*a.plotY.span/h,a.plotY.span);
            a.plotLast=mouse;
        }
        InvalidateRect(win,nullptr,FALSE);return 0;}
    case WM_LBUTTONUP:
        if(a.plotDragging){
            a.plotDragging=false;ReleaseCapture();
            POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            if(!moved&&abs(p.x-a.plotLast.x)<4&&abs(p.y-a.plotLast.y)<4){
                UpdateWindow(win);focusCurve(nearestCurve(p));
            }
        }
        return 0;
    case WM_CAPTURECHANGED:a.plotDragging=false;return 0;
    }
    return DefWindowProcW(win,msg,wp,lp);
}

static void updateTable() {
    refreshCurveInfo();
    LVCOLUMNW heading={};heading.mask=LVCF_TEXT;heading.pszText=(LPWSTR)(a.snvEnabled?L"SNV":L"均值");ListView_SetColumn(a.table,2,&heading);
    const auto& series=displayedSeries();
    const int rows=series.empty()?0:a.d.h.bands;
    a.tableSnv=a.snvEnabled&&rows?snvSpectrum(series[tableIndex()].mean,a.d.h,a.range):std::vector<double>();
    ListView_SetItemCountEx(a.table,rows,LVSICF_NOSCROLL);
    InvalidateRect(a.table,nullptr,FALSE);
    highlightBand();
}
static void populateBandCell(LVITEMW& item){
    const auto& series=displayedSeries();
    const int b=item.iItem;
    if(!(item.mask&LVIF_TEXT)||!item.pszText||item.cchTextMax<=0||b<0||b>=a.d.h.bands||series.empty())return;
    wstring value;
    switch(item.iSubItem){
    case 0:value=std::to_wstring(b+1);break;
    case 1:value=a.wavelengthLabels[b];break;
    case 2:value=number(a.snvEnabled&&!a.tableSnv.empty()?a.tableSnv[b]:series[tableIndex()].mean[b]/divisor(),8);break;
    case 3:value=a.snvEnabled?L"—":number(series[tableIndex()].sd[b]/divisor(),7);break;
    }
    lstrcpynW(item.pszText,value.c_str(),item.cchTextMax);
}
static void resetSelections() {
    activeCurve=-1;a.plateCount=0;a.plateBackup.reset();
    a.series.clear();
    a.refSeries.clear();
    a.serial = a.roiSerial = 0;
    a.plotX=PlotAxis{};
    a.plotY=PlotAxis{};
}
static bool isRegion(const Spectrum& spectrum) {
    return spectrum.circle.active() || spectrum.width > 1 || spectrum.height > 1;
}
static void addSelection(Spectrum raw, Spectrum reflectance) {
    if(a.series.size()>=MaxSelections)return;
    activeCurve=-1;
    raw.label = isRegion(raw) ? L"ROI " + std::to_wstring(++a.roiSerial)
                              : L"P " + std::to_wstring(++a.serial);
    reflectance.label = raw.label;
    a.series.push_back(std::move(raw));
    a.refSeries.push_back(std::move(reflectance));
    updateTable();
}
static void undoSelection() {
    if (a.series.empty()) return;
    activeCurve=-1;
    if(a.plateBackup&&a.series.size()==a.plateCount){
        auto undo=std::move(a.plateBackup);
        a.series=std::move(undo->raw);a.refSeries=std::move(undo->ref);
        a.serial=undo->points;a.roiSerial=undo->regions;
        a.plateCount=undo->previousPlate;
        a.plotX=PlotAxis{};a.plotY=PlotAxis{};
        updateTable();updateSelectionButtons();
        InvalidateRect(a.imageWin,nullptr,FALSE);InvalidateRect(a.plotWin,nullptr,FALSE);
        status(L"已撤销本次自动圆孔 ROI，恢复此前选区。");
        return;
    }
    const wstring removedLabel = a.series.back().label;
    if (isRegion(a.series.back())) {
        a.roiSerial=0;
        for(size_t i=a.series.size()-1;i>0;--i)if(isRegion(a.series[i-1])){
            a.roiSerial=_wtoi(a.series[i-1].label.c_str()+3);break;
        }
    }else --a.serial;
    if(a.series.size()<=a.plateCount&&a.plateCount)--a.plateCount;
    a.series.pop_back();
    a.refSeries.pop_back();
    if(a.series.empty()){a.plotX=PlotAxis{};a.plotY=PlotAxis{};}
    updateTable();
    updateSelectionButtons();
    InvalidateRect(a.imageWin, nullptr, FALSE);
    InvalidateRect(a.plotWin, nullptr, FALSE);
    status(L"已撤销 " + removedLabel);
}
static void highlightBand() {
    if(!a.loaded||displayedSeries().empty()||!a.shownGray)return;
    int b=std::max(0,std::min(a.d.h.bands-1,a.shownBands[0]));
    const int previous=ListView_GetNextItem(a.table,-1,LVNI_SELECTED);
    if(previous==b)return;
    if(previous>=0)ListView_SetItemState(a.table,previous,0,LVIS_SELECTED|LVIS_FOCUSED);
    ListView_SetItemState(a.table,b,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);ListView_EnsureVisible(a.table,b,FALSE);
}
static void metaInfo() {
    auto& d=a.d;auto& h=d.h;std::wostringstream o;o.imbue(std::locale::classic());
    o<<L"文件信息\r\n\r\n"<<basename(d.dataPath)<<L"\r\n\r\n"<<h.samples<<L" 列 × "<<h.lines<<L" 行\r\n"<<h.bands<<L" 个波段 · "<<wide(h.interleave)<<L"\r\nENVI 类型 "<<h.type<<L" · "<<(h.bytes*8)<<L" bit\r\n"<<(h.byteOrder?L"大端序":L"小端序")<<L" · "<<number(fileSize(d.dataPath)/1048576.0,5)<<L" MB\r\n";
    if(!h.wavelengths.empty())o<<number(h.wavelengths.front(),7)<<L" – "<<number(h.wavelengths.back(),7)<<(h.unit.empty()?L"（单位未声明）":L" "+h.unit)<<L"\r\n";
    if(h.scale>0)o<<L"缩放因子："<<number(h.scale)<<L"\r\n反射率 = 存储值 / 因子\r\n";
    o<<L"\r\n"<<(h.inferred?L"[推断参数] ":L"")<<h.warning<<L"\r\n\r\n数据路径\r\n"<<d.dataPath<<L"\r\n\r\n头文件来源\r\n"<<d.headerPath;
    fileDetails=o.str();
    std::wostringstream brief;
    brief<<h.samples<<L" × "<<h.lines<<L"   ·   "<<h.bands<<L" 波段\r\n";
    if(!h.wavelengths.empty())brief<<number(h.wavelengths.front(),6)<<L"–"<<number(h.wavelengths.back(),6)
        <<(h.unit.empty()?L"（单位未标）":L" "+h.unit);
    else brief<<L"波长未提供";
    brief<<L"\r\n"<<wide(h.interleave)<<L"   ·   "<<h.bytes*8<<L" bit   ·   "<<number(fileSize(d.dataPath)/1048576.,4)<<L" MB";
    SetWindowTextW(a.meta,brief.str().c_str());
    SetWindowTextW(fileHeading,h.inferred?L"文件信息 · 推断":L"文件信息");
    SetWindowTextW(fileButton,h.inferred?L"详情 !":L"详情…");EnableWindow(fileButton,TRUE);
}
static wstring shortLabel(const wstring& path) {
    auto n=basename(stem(path));size_t p=n.find_last_of(L'_');wstring id=p==n.npos?n:n.substr(p+1);return id+L"   "+kind(path);
}
// Issue: sample_0001_hsi ... sample_0015_hsi all collapsed to the label "hsi".
// Escalate only when the short label collides: full file name, then parent folder.
static void filterList() {
    SendMessageW(a.list,WM_SETREDRAW,FALSE,0);
    a.visible.clear();SendMessageW(a.list,LB_RESETCONTENT,0,0);int f=selection(a.filter);
    std::vector<const wstring*> visible;
    std::map<std::wstring,int> shortCount,fullCount,dirCount;
    for(const auto& p:a.paths){bool ref=kind(p)==L"白板"||kind(p)==L"暗场";if((f==0&&ref)||(f==2&&!ref))continue;visible.push_back(&p);}
    for(const wstring* p:visible){
        auto stemName=basename(stem(*p));auto kindName=kind(*p);
        size_t sp=stemName.find_last_of(L'_');
        shortCount[(sp==stemName.npos?stemName:stemName.substr(sp+1))+L"   "+kindName]++;
        fullCount[stemName+L"   "+kindName]++;
        auto dir=basename(dirname(*p));
        dirCount[(dir.empty()?stemName:dir+L"\\"+stemName)+L"   "+kindName]++;
    }
    for(const wstring* p:visible){
        auto stemName=basename(stem(*p));auto kindName=kind(*p);
        size_t sp=stemName.find_last_of(L'_');
        wstring s=(sp==stemName.npos?stemName:stemName.substr(sp+1))+L"   "+kindName;
        if(shortCount[s]>1){
            wstring full=stemName+L"   "+kindName;s=full;
            if(fullCount[full]>1){
                auto dir=basename(dirname(*p));
                wstring dl=(dir.empty()?stemName:dir+L"\\"+stemName)+L"   "+kindName;s=dl;
                if(dirCount[dl]>1)s=dirname(*p)+L"\\"+stemName+L"   "+kindName;
            }
        }
        a.visible.push_back(*p);SendMessageW(a.list,LB_ADDSTRING,0,(LPARAM)s.c_str());
    }
    SendMessageW(a.list,WM_SETREDRAW,TRUE,0);
    InvalidateRect(a.list,nullptr,TRUE);
    wstring s=L"数据列表  "+std::to_wstring(a.visible.size())+L" / "+std::to_wstring(a.paths.size());SetWindowTextW(a.fileLabel,s.c_str());
}
static void fillBandPicker(HWND box){
    const bool visible=(GetWindowLongW(box,GWL_STYLE)&WS_VISIBLE)!=0;
    if(visible)SendMessageW(box,WM_SETREDRAW,FALSE,0);
    SendMessageW(box,CB_RESETCONTENT,0,0);
    SendMessageW(box,CB_INITSTORAGE,a.d.h.bands,a.d.h.bands*48);
    for(int b=0;b<a.d.h.bands;++b){
        wstring s=std::to_wstring(b+1);
        if(!a.d.h.wavelengths.empty())s+=L" · "+a.wavelengthLabels[b];
        SendMessageW(box,CB_ADDSTRING,0,(LPARAM)s.c_str());
    }
    if(visible){
        SendMessageW(box,WM_SETREDRAW,TRUE,0);
        InvalidateRect(box,nullptr,TRUE);
    }
}
static void prepareRgbPickers(){
    if(a.rgbBandsReady||!a.loaded)return;
    for(int i=1;i<3;++i){
        fillBandPicker(a.band[i]);
        SendMessageW(a.band[i],CB_SETCURSEL,a.loadBands[i],0);
    }
    a.rgbBandsReady=true;
}
static void bandsInfo(const int band[3]) {
    if(a.lastComboBands!=a.d.h.bands||a.lastComboWavelengths!=a.d.h.wavelengths){
        a.lastComboBands=a.d.h.bands;
        a.lastComboWavelengths=a.d.h.wavelengths;
        a.wavelengthLabels.resize(a.d.h.bands);
        for(int b=0;b<a.d.h.bands;++b)
            a.wavelengthLabels[b]=a.d.h.wavelengths.empty()?L"—":number(a.d.h.wavelengths[b],7);
        a.rgbBandsReady=false;
        fillBandPicker(a.band[0]);
    }
    std::copy(band,band+3,a.loadBands);
    if(selection(a.mode)==0)prepareRgbPickers();
    for(int i=0;i<(a.rgbBandsReady?3:1);++i)SendMessageW(a.band[i],CB_SETCURSEL,band[i],0);
    SendMessageW(a.slider,TBM_SETRANGEMIN,FALSE,1);SendMessageW(a.slider,TBM_SETRANGEMAX,TRUE,a.d.h.bands);SendMessageW(a.slider,TBM_SETPAGESIZE,0,10);syncBandBar();
    EnableWindow(a.scale,TRUE);SendMessageW(a.scale,CB_SETCURSEL,a.refD.dataPath.empty()?1:0,0);
}
#include "plate_dialog.h"
static void finished(Result* raw) {
    std::unique_ptr<Result> r(raw);if(a.worker){WaitForSingleObject(a.worker,INFINITE);CloseHandle(a.worker);a.worker=0;}a.busy=false;
    if(a.closing){if(!a.exportThread)DestroyWindow(a.win);return;}
    if(r->type==PlateSample&&a.cancel&&r->error.empty())r->error=L"操作已取消。";
    if(!r->error.empty()){setBusy(false);status(r->type==Render&&!a.frameCurrent?r->error+L" 请点击「刷新图像」加载完整预览后再导出。":r->error);if(r->type==PlateSample&&r->error!=L"操作已取消。")errorBox(L"圆孔光谱提取失败，原选区已保留。\r\n"+r->error);else if(r->error!=L"操作已取消。")errorBox(L"文件未能读取。\r\n\r\n"+r->error+L"\r\n\r\n请确认 HDR 与数据文件配套、文件没有截断。原始数据未被修改。");pumpRender();startRequestedAtlas();return;}
    if(r->type==Scan){a.paths=std::move(r->paths);filterList();if(a.visible.empty()){setBusy(false);status(L"没有找到 RAW / DAT / IMG / BIL / BIP / BSQ 数据。可直接打开 HDR 文件。");return;}SendMessageW(a.list,LB_SETCURSEL,0,0);openPath(a.visible[0]);return;}
    if(r->type==Load&&a.range.active()&&(r->d.h.wavelengths!=a.d.h.wavelengths||r->d.h.unit!=a.d.h.unit)){
        a.range=SnvRange{};a.snvEnabled=false;
        SetWindowTextW(GetDlgItem(a.win,SNV_RANGE),L"SNV 全波段");
        SetWindowTextW(GetDlgItem(a.win,PLOT_SNV),L"预处理 · SNV");
    }
    if(r->type==Load){a.cache.clear();a.cacheBytes=0;a.pendingRender.reset();a.d=std::move(r->d);a.refD=std::move(r->refD);a.atlas=PreviewAtlas{};resetSelections();a.loaded=true;a.rotation=0;a.fit=true;a.panX=a.panY=0;bandsInfo(r->bands);metaInfo();updateTable();SetWindowTextW(a.win,(L"光谱轻览 HSI Lite 4.1.1  —  "+a.d.label).c_str());}
    const int selectedBand = selection(a.band[0]);
    const bool superseded = a.pendingRender ||
        (a.bandDragging && (r->bands[0] != selectedBand || cachedAtlasForBand(selectedBand)));
    if (r->type == Load || (r->type == Render && !superseded)) {
        showFrame(std::move(r->image), r->bands, r->gray, r->maxSide);
        if(r->type!=Load||r->maxSide==2048)rememberFrame(r->bands, r->gray, r->stretch, r->maxSide);
    }
    if(r->type==PlateSample)commitPlate(*r);
    if(r->type==Sample){addSelection(std::move(r->s),std::move(r->refS));const auto& q=a.series.back();status(q.label+L"  x="+std::to_wstring(q.x)+L" y="+std::to_wstring(q.y)+L"  "+std::to_wstring(q.width)+L" × "+std::to_wstring(q.height)+L" 像素  · 已计算全部波段；右侧表格显示最新曲线。");}
    setBusy(false);InvalidateRect(a.imageWin,0,FALSE);InvalidateRect(a.plotWin,0,FALSE);pumpRender();
    if (r->type == Load && (a.d.h.interleave == "bsq" || a.d.h.interleave == "bil")) a.atlasRequested = true;
    if(r->type==Load&&r->maxSide!=2048){
        if(IsWindowVisible(a.imageWin))UpdateWindow(a.imageWin);
        refreshImage();
    }
    startRequestedAtlas();
}

static bool fileDialog(wstring& path,bool save,const wchar_t* filter,const wchar_t* extension,const wstring& name=L"",HWND owner=0) {
    wchar_t buf[32768]={};if(!name.empty())wcsncpy(buf,name.c_str(),32767);OPENFILENAMEW o={};o.lStructSize=sizeof o;o.hwndOwner=owner?owner:a.win;o.lpstrFile=buf;o.nMaxFile=32768;o.lpstrFilter=filter;o.lpstrDefExt=extension;o.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if(save?GetSaveFileNameW(&o):GetOpenFileNameW(&o)){path=buf;return true;}return false;
}
static void openDialog() {wstring p;if(fileDialog(p,false,L"高光谱 ENVI 数据\0*.hdr;*.raw;*.dat;*.img;*.bil;*.bip;*.bsq\0所有文件\0*.*\0",L"hdr")){auto it=std::find(a.paths.begin(),a.paths.end(),p);if(it==a.paths.end()){a.paths.push_back(p);filterList();}openPath(p);}}
static int CALLBACK selectInitialFolder(HWND win, UINT msg, LPARAM, LPARAM path) {
    if (msg==BFFM_INITIALIZED && path && *reinterpret_cast<const wchar_t*>(path))
        SendMessageW(win,BFFM_SETSELECTIONW,TRUE,path);
    return 0;
}
static wstring chooseFolder(const wchar_t* title,const FolderHistory& history,HWND owner=nullptr) {
    BROWSEINFOW b={};
    b.hwndOwner=owner?owner:a.win;b.lpszTitle=title;b.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;
    const wstring initial=history.initialDirectory();
    b.lpfn=selectInitialFolder;
    b.lParam=reinterpret_cast<LPARAM>(initial.c_str());
    LPITEMIDLIST item=SHBrowseForFolderW(&b);
    if(!item)return {};
    wchar_t path[MAX_PATH]={};
    const bool ok=SHGetPathFromIDListW(item,path)!=FALSE;
    CoTaskMemFree(item);
    return ok?wstring(path):wstring();
}
static void folderDialog() {
    const auto path=chooseFolder(L"选择数据所在文件夹（会扫描子文件夹）",a.openFolders);
    if(path.empty())return;
    a.openFolders.remember(path);
    scanPath(path);
}
#include "sample_dialog.h"
#include "sample_tests.h"
#include "fast_png.h"
static bool savePNG(const wstring& p) {
    const auto& img=viewImage();
    return savePixelPNG(p,img.width,img.height,reinterpret_cast<const BYTE*>(img.pixels.data()));
}
#include "export_bundle.h"
#include "flour_label_tests.h"
#include "batch.h"
static void exportPNG() {
    if(!exportReady())return;
    wstring p;if(!fileDialog(p,true,L"PNG 图像\0*.png\0",L"png",basename(stem(a.d.dataPath))+L"_preview.png"))return;
    try{
        std::unique_ptr<ExportJob> job(new ExportJob);
        job->previewPath=p;job->original=exportImage();
        startExport(std::move(job));
    }catch(const std::exception& error){errorBox(wide(error.what()));}
}
static void help() {MessageBoxW(a.win,
    L"光谱轻览 HSI Lite  4.1.1\r\n\r\n"
    L"1. 打开 HDR、RAW、DAT，或打开整个数据文件夹。也可直接拖入。\r\n"
    L"2. 默认单波段：拖动波段滑条即可实时更新；左右按钮或方向键逐波段切换。\r\n"
    L"   波段下拉框、RGB 波段及拉伸方式也会自动更新，不必再点击刷新。\r\n"
    L"3. 默认左键拖动平移，鼠标下方显示当前波段的原始值或反射率。\r\n"
    L"   「固定选点」点击取值。矩形和圆形 ROI 都从外接框一角拖到对角。\r\n"
    L"   ROI 的每个波段使用区域内有效像素的算术平均值。\r\n"
    L"   3 列 4 行样品板点「自动圆孔 ROI」，调半径后取谱。按原图，左列向下、中列向上、右列向下。\r\n"
    L"4. 点击「撤销选点」或按 Ctrl+Z 撤销最近的点、ROI 或整批自动选区。\r\n"
    L"   点和 ROI 合计最多 20 个；右侧表格显示最新一条。±SD 为区域总体标准差。\r\n"
    L"5. 滚轮缩放，右键/中键拖动，双击恢复适应窗口；旋转只影响显示。\r\n"
    L"6. 在「样本信息」选袋号，自动填写品牌和槽位筋度，再填内容和管编号。每页最多 10 行。\r\n"
    L"   可从「板孔信息导入」按板号读取对应表，按孔位顺序画 ROI。\r\n"
    L"   点击「导出数据」并勾选核对后，后台保存光谱 CSV、逐波段统计、曲线图、标注图和原图。\r\n"
    L"   批量导出：FF1 → PL01–14 → FF2 → PL15–29 → FF3。无平场板勾选「仅 PL」。\r\n"
    L"   只保存当前无标注图像可按 Ctrl+Shift+S，无需选点或填写样本。\r\n"
    L"   曲线图与 CSV 导出均值，图例按颜色标注所选标签与内容。\r\n\r\n"
    L"下方是所选点/区域的完整光谱，切换显示波段不会改变它。\r\n"
    L"竖虚线和曲线圆点指示当前图像的波段，右侧表格同步定位。\r\n"
    L"单击曲线或编号可高亮选区，左下显示样本信息，右表同步切换。点图内空白取消。\r\n"
    L"在曲线内滚轮缩放，左键拖动平移；双击或点「恢复全图」复位。\r\n"
    L"点「SNV 全波段」设起止波长。仅 SNV 裁剪，原光谱保留全部波段。\r\n"
    L"统计选项：均值、均值±SD、仅SD；单像素的区域 SD 为 0。\r\n"
    L"快速拖动时可能先显示较小预览，松开后恢复正常分辨率。\r\n\r\n"
    L"波段从 1 开始，图像 x（列）/y（行）从 0 开始，ROI 包含两端像素。\r\n"
    L"数值类型选择 RAW/原始值或反射率；SD 会随类型同步换算。\r\n"
    L"配套反射率数据：底图始终来自 RAW 文件；左上角标注读数来源。\r\n"
    L"列表中同名数据自动补全文件名或文件夹，确保可区分。\r\n"
    L"NaN、Inf、头文件声明的无效值不计入均值；预览无效值显示蓝灰色。\r\n"
    L"图像最长边超过 2048 时使用降采样预览；点选/ROI 读取原始分辨率。\r\n"
    L"缺少主 HDR 时，仅对有匹配参考头文件的 Lumo BIL 数据推断参数并标注。\r\n"
    L"软件不执行白板/暗场校正。百分位拉伸仅影响图像显示，不改变数据。\r\n\r\n"
    L"原生 Windows 离线程序，无需 Python、.NET 或额外 DLL。\r\n"
    L"适用于 Windows 10 / 11 x64。批量扫描后可选前缀，按末尾数字匹配，断号不顺延。",
    L"使用说明",MB_OK|MB_ICONINFORMATION);}

static const struct ToolbarItem { int id,width; const wchar_t* title; } toolbar[]={
    {OPEN,94,L"打开文件…"},{FOLDER,108,L"打开文件夹…"},{AUTO_PLATE,122,L"自动圆孔 ROI"},
    {UNDO_SELECTION,96,L"撤销选点"},{CLEAR,88,L"清空曲线"},{SAMPLEINFO,92,L"样本信息"},
    {EXPORT_DATA,96,L"导出数据"},{BATCH_EXPORT,96,L"批量导出"},{HELP,80,L"使用说明"}
};
static void layout() {
    RECT rc;GetClientRect(a.win,&rc);int w=rc.right,h=rc.bottom;
    int x=14;
    for(const auto& item:toolbar){
        const int width=w<1080?std::min(item.width,item.id==AUTO_PLATE?110:item.id==FOLDER?100:85):item.width;
        move(GetDlgItem(a.win,item.id),x,56,width,30);
        x+=width+(w<1080?5:8);
    }
    move(a.cancelBtn,w-105,56,90,30);
    int left=238,main=left+20,mw=w-main-14,bottom=std::min(290,std::max(230,h/3)),plotY=h-bottom-32;
    move(a.fileLabel,14,101,left-14,24);move(a.filter,14,130,left-14,180);
    const int fileTop=h-32-92,sampleTop=fileTop-186;
    move(a.list,14,163,left-14,std::max(80,sampleTop-170));
    move(sampleHeading,14,sampleTop,left-14,24);
    move(samplePanel,14,sampleTop+25,left-14,151);
    move(fileHeading,14,fileTop,left-82,24);
    move(fileButton,left-65,fileTop,65,24);
    move(a.meta,14,fileTop+28,left-14,64);
    move(a.mode,main+38,101,112,180);
    int bw=std::max(74,std::min(140,(mw-365)/3));
    move(a.band[0],main+180,101,bw,340);move(a.band[1],main+212+bw,101,bw,340);move(a.band[2],main+244+bw*2,101,bw,340);
    move(GetDlgItem(a.win,APPLY),main+mw-102,101,102,28);
    move(a.stretch,main,137,134,140);move(a.tool,main+143,137,130,140);move(GetDlgItem(a.win,FIT),main+282,137,70,28);move(GetDlgItem(a.win,ONE),main+360,137,56,28);move(GetDlgItem(a.win,ROTATE),main+424,137,64,28);
    move(a.scale,main+491,137,134,180);move(a.sd,main+628,137,84,180);
    bool gray=selection(a.mode)==1;
    ShowWindow(a.band[1],gray?SW_HIDE:SW_SHOW);ShowWindow(a.band[2],gray?SW_HIDE:SW_SHOW);
    for(HWND item:{a.slider,a.bandLabel,GetDlgItem(a.win,HSI_PREV),GetDlgItem(a.win,HSI_NEXT)})ShowWindow(item,gray?SW_SHOW:SW_HIDE);
    move(a.bandLabel,main,178,140,25);move(GetDlgItem(a.win,HSI_PREV),main+142,175,34,29);move(a.slider,main+180,174,mw-222,32);move(GetDlgItem(a.win,HSI_NEXT),main+mw-36,175,36,29);
    int imageY=gray?216:177;move(a.imageWin,main,imageY,mw,std::max(90,plotY-imageY-10));
    int tw=std::min(330,std::max(262,mw/3));
    move(GetDlgItem(a.win,PLOT_SNV),main,plotY,124,26);
    move(GetDlgItem(a.win,SNV_RANGE),main+130,plotY,155,26);
    move(GetDlgItem(a.win,PLOT_RESET),main+291,plotY,86,26);
    move(curveSummary,main+386,plotY,std::max(0,mw-386),26);
    move(a.plotWin,main,plotY+30,mw-tw-10,bottom-30);
    move(a.table,main+mw-tw,plotY+30,tw,bottom-30);
    move(a.status,14,h-28,w-222,24);move(a.progress,w-200,h-24,184,16);
    ListView_SetColumnWidth(a.table,0,44);ListView_SetColumnWidth(a.table,1,78);ListView_SetColumnWidth(a.table,2,(tw-144)/2);ListView_SetColumnWidth(a.table,3,(tw-144)/2);
    InvalidateRect(a.win,0,TRUE);
}
static void createControls() {
    a.bg=CreateSolidBrush(BG);a.white=CreateSolidBrush(RGB(255,255,255));
    a.font=CreateFontW(-15,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    a.bold=CreateFontW(-15,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    a.title=CreateFontW(-24,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    a.small=CreateFontW(-12,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    for(const auto& item:toolbar)button(item.title,item.id);
    loadInfoOptions();
    a.cancelBtn=control(L"BUTTON",L"取消读取",CANCEL,BS_PUSHBUTTON|WS_TABSTOP);EnableWindow(a.cancelBtn,FALSE);
    a.fileLabel=control(L"STATIC",L"数据列表",0,SS_LEFT);
    a.filter=combo(FILTER,{L"样本数据",L"全部数据",L"白板 / 暗场"});
    a.list=control(L"LISTBOX",L"",FILES,LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_VSCROLL|WS_TABSTOP,WS_EX_CLIENTEDGE);
    sampleHeading=control(L"STATIC",L"选中样本",0,SS_CENTERIMAGE);
    fileHeading=control(L"STATIC",L"文件信息",0,SS_CENTERIMAGE);
    for(HWND title:{sampleHeading,fileHeading})SendMessageW(title,WM_SETFONT,WPARAM(a.bold),FALSE);
    samplePanel=control(L"EDIT",L"点击光谱曲线或图例编号\r\n查看对应样本。",0,ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL,WS_EX_CLIENTEDGE);
    fileButton=control(L"BUTTON",L"详情…",FILE_DETAILS,BS_PUSHBUTTON|WS_TABSTOP);
    EnableWindow(fileButton,FALSE);
    a.meta=control(L"EDIT",L"打开文件后显示图像参数。",0,ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,WS_EX_CLIENTEDGE);
    SendMessageW(a.meta,WM_SETFONT,WPARAM(a.small),FALSE);
    for(HWND panel:{samplePanel,a.meta})SendMessageW(panel,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(6,4));
    a.mode=combo(MODE,{L"RGB 伪彩色",L"单波段灰度"});SendMessageW(a.mode,CB_SETCURSEL,1,0);for(int i=0;i<3;i++)a.band[i]=combo(BANDR+i,{});
    button(L"刷新图像",APPLY);a.stretch=combo(STRETCH,{L"2–98% 拉伸",L"采样范围拉伸"});a.tool=combo(TOOL,{L"平移 / 查值",L"固定选点",L"矩形 ROI",L"圆形 ROI"});button(L"适应",FIT);button(L"1:1",ONE);button(L"旋转",ROTATE);
    a.bandLabel=control(L"STATIC",L"波段 — / —",0,SS_LEFT);
    a.slider=control(TRACKBAR_CLASSW,L"波段滑条",BANDSLIDER,TBS_HORZ|TBS_NOTICKS|TBS_TOOLTIPS|WS_TABSTOP);a.controls.push_back(a.slider);
    SendMessageW(a.slider,TBM_SETRANGE,TRUE,MAKELPARAM(1,224));SendMessageW(a.slider,TBM_SETLINESIZE,0,1);
    button(L"〈",HSI_PREV);button(L"〉",HSI_NEXT);
    a.scale=combo(SCALE,{L"值：反射率",L"值：RAW/原始值"});
    a.sd=combo(SHOWSD,{L"均值",L"均值±SD",L"仅 SD"});
    button(L"预处理 · SNV",PLOT_SNV);button(L"SNV 全波段",SNV_RANGE);button(L"恢复全图",PLOT_RESET);
    a.imageWin=CreateWindowExW(0,L"HSILite.Image",L"图像预览",WS_CHILD|WS_VISIBLE,0,0,0,0,a.win,0,GetModuleHandleW(0),0);
    curveSummary=control(L"STATIC",L"",0,SS_CENTERIMAGE|SS_ENDELLIPSIS|SS_NOPREFIX);
    a.plotWin=CreateWindowExW(WS_EX_STATICEDGE,L"HSILite.Plot",L"光谱曲线",WS_CHILD|WS_VISIBLE,0,0,0,0,a.win,0,GetModuleHandleW(0),0);
    a.table=control(WC_LISTVIEWW,L"最新曲线的波段值",0,LVS_REPORT|LVS_OWNERDATA|LVS_SINGLESEL|LVS_SHOWSELALWAYS|WS_TABSTOP,WS_EX_CLIENTEDGE);ListView_SetExtendedListViewStyle(a.table,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_GRIDLINES);
    const wchar_t* cols[]={L"波段",L"波长",L"均值",L"SD"};for(int i=0;i<4;i++){LVCOLUMNW c={};c.mask=LVCF_TEXT|LVCF_WIDTH;c.pszText=(LPWSTR)cols[i];c.cx=70;ListView_InsertColumn(a.table,i,&c);}
    a.status=control(L"STATIC",L"就绪 · 打开文件或文件夹开始查看",0,SS_LEFT|SS_ENDELLIPSIS);
    a.progress=control(PROGRESS_CLASSW,L"",0,PBS_MARQUEE);ShowWindow(a.progress,SW_HIDE);
    setBusy(false);DragAcceptFiles(a.win,TRUE);SetTimer(a.win,901,50,0);layout();
}
static void command(int id,int code) {
    if(a.closing)return;
    if(id==CANCEL){a.pendingRender.reset();a.bandDragging=false;InterlockedExchange(&a.cancel,1);status(L"正在取消，请稍候…");return;}
    bool liveControl=id==MODE||id==BANDR||id==BANDG||id==BANDB||id==STRETCH||id==APPLY||id==HSI_PREV||id==HSI_NEXT||id==SAMPLEINFO||id==FIT||id==ONE||id==ROTATE;
    if(a.busy&&!(a.active==Render&&liveControl))return;
    switch(id){
    case OPEN:openDialog();break;case FOLDER:folderDialog();break;case HELP:help();break;case SAMPLEINFO:editSampleInfo(false);break;case EXPORT_DATA:exportData();break;case EXPORTPNG:exportPNG();break;
    case BATCH_EXPORT:openBatch();break;
    case FILE_DETAILS:if(a.loaded)MessageBoxW(a.win,fileDetails.c_str(),L"文件详情",MB_OK|MB_ICONINFORMATION);break;
    case AUTO_PLATE:openPlateDialog();break;
    case UNDO_SELECTION:undoSelection();break;
    case SNV_RANGE:
        if(!displayedSeries().empty()&&editSnv(a.win,a.range,&a.d.h)){
            SetWindowTextW(GetDlgItem(a.win,SNV_RANGE),snvCaption(a.range).c_str());
            if(!a.snvEnabled)command(PLOT_SNV,BN_CLICKED);
            resetPlotView();updateTable();status(snvCaption(a.range)+L" · 原始光谱仍保留全部波段");
        }
        break;
    case PLOT_SNV:
        if(!displayedSeries().empty()){
            a.snvEnabled=!a.snvEnabled;a.plotX=PlotAxis{};
            a.plotY=PlotAxis{};
            SetWindowTextW(GetDlgItem(a.win,PLOT_SNV),a.snvEnabled?L"SNV 已开启":L"预处理 · SNV");
            EnableWindow(a.sd,!a.snvEnabled);
            updateTable();
            InvalidateRect(a.plotWin,0,FALSE);
            status(a.snvEnabled?L"已启用 SNV · 导出时附加 SNV 曲线图和数据表":L"已恢复未预处理的光谱");
        }
        break;
    case PLOT_RESET:resetPlotView();break;
    case CLEAR:resetSelections();updateTable();updateSelectionButtons();InvalidateRect(a.plotWin,0,FALSE);InvalidateRect(a.imageWin,0,FALSE);break;
    case FILES:if(code==LBN_SELCHANGE){int i=(int)SendMessageW(a.list,LB_GETCURSEL,0,0);if(i>=0&&i<(int)a.visible.size())openPath(a.visible[i]);}break;
    case FILTER:if(code==CBN_SELCHANGE)filterList();break;
    case MODE:if(code==CBN_SELCHANGE){a.bandDragging=false;if(selection(a.mode)==0)prepareRgbPickers();layout();setBusy(a.busy);refreshImage();}break;
    case BANDR:case BANDG:case BANDB:if(code==CBN_SELCHANGE){a.bandDragging=false;syncBandBar();refreshImage();}break;
    case HSI_PREV:case HSI_NEXT:if(a.loaded){int b=std::max(0,std::min(a.d.h.bands-1,selection(a.band[0])+(id==HSI_PREV?-1:1)));SendMessageW(a.band[0],CB_SETCURSEL,b,0);a.bandDragging=false;syncBandBar();refreshImage();}break;
    case STRETCH:if(code==CBN_SELCHANGE)refreshImage();break;
    case APPLY:a.cache.clear();a.cacheBytes=0;refreshImage();break;
    case FIT:a.fit=true;a.panX=a.panY=0;InvalidateRect(a.imageWin,0,FALSE);break;
    case ONE:a.fit=false;a.zoom=1;a.panX=a.panY=0;InvalidateRect(a.imageWin,0,FALSE);break;
    case ROTATE:if(a.loaded){a.rotation=(a.rotation+1)%4;a.fit=true;a.panX=a.panY=0;rotateImage();InvalidateRect(a.imageWin,0,FALSE);}break;
    case SCALE:if(selection(a.scale)==0&&a.refD.dataPath.empty()){SendMessageW(a.scale,CB_SETCURSEL,1,0);status(L"没有可用反射率：请打开配套 REFLECTANCE 文件。原始值不会被当作反射率。");}if(a.hover){hoverAt(a.hoverX,a.hoverY);startProbe();}updateTable();InvalidateRect(a.plotWin,0,FALSE);InvalidateRect(a.imageWin,0,FALSE);break;case SHOWSD:if(selection(a.sd)>0&&!displayedSeries().empty()&&displayedSeries()[tableIndex()].width*displayedSeries()[tableIndex()].height==1)status(L"单像素的区域 SD 为 0；框选 ROI 才能查看像素之间的差异。");InvalidateRect(a.plotWin,0,FALSE);break;
    }
}
static LRESULT CALLBACK mainProc(HWND win,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg){
    case WM_CREATE:a.win=win;createControls();return 0;
    case WM_SIZE:if(a.list)layout();return 0;
    case WM_GETMINMAXINFO:((MINMAXINFO*)lp)->ptMinTrackSize={1000,680};return 0;
    case WM_COMMAND:command(LOWORD(wp),HIWORD(wp));return 0;
    case WM_NOTIFY:{
        auto* message=reinterpret_cast<NMHDR*>(lp);
        if(message->hwndFrom==a.table&&message->code==LVN_GETDISPINFOW){
            populateBandCell(reinterpret_cast<NMLVDISPINFOW*>(lp)->item);
            return 0;
        }
        break;
    }
    case WM_HSCROLL:if((HWND)lp==a.slider){sliderChanged(LOWORD(wp));return 0;}break;
    case DONE:finished((Result*)lp);return 0;
    case ATLAS_DONE:finishAtlasBuild();return 0;
    case ATLAS_BAND_READY:if(int(wp)==selection(a.band[0]))showDragPreview(int(wp));return 0;
    case PROBE_DONE:finishProbe((PixelProbe*)lp);return 0;
    case EXPORT_DONE:finishExport(reinterpret_cast<ExportJob*>(lp));return 0;
    case WM_TIMER:
        if(wp==901){startProbe();return 0;}
        if(wp==infoWarmTimer){warmInfoWindow();return 0;}
        break;
    case INITIAL:if(!a.initial.empty()){DWORD attr=GetFileAttributesW(a.initial.c_str());if(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY))scanPath(a.initial);else openPath(a.initial);}return 0;
    case WM_DROPFILES:if(!a.busy){wchar_t p[32768];if(DragQueryFileW((HDROP)wp,0,p,32768)){DWORD attr=GetFileAttributesW(p);if(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY))scanPath(p);else openPath(p);}}DragFinish((HDROP)wp);return 0;
    case WM_CTLCOLORSTATIC:{HDC dc=(HDC)wp;SetTextColor(dc,INK);SetBkColor(dc,BG);return (LRESULT)a.bg;}
    case WM_CTLCOLOREDIT:{HDC dc=(HDC)wp;SetTextColor(dc,INK);SetBkColor(dc,RGB(255,255,255));return (LRESULT)a.white;}
    case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(win,&ps);RECT rc;GetClientRect(win,&rc);RECT t={14,8,248,44};text(dc,t,L"光谱轻览",INK,a.title);t={151,14,650,44};text(dc,t,L"HSI LITE  /  高光谱图像与数据",MUTED,a.small);t={rc.right-280,12,rc.right-16,42};text(dc,t,L"离线 · 只读 · Windows 便携版",MUTED,a.small,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
        int main=258,mw=rc.right-main-14,bw=std::max(74,std::min(140,(mw-365)/3));t={main,102,main+36,128};text(dc,t,L"显示",MUTED,a.small);t={main+157,102,main+179,128};text(dc,t,selection(a.mode)==1?L"B":L"R",MUTED,a.small);
        if(selection(a.mode)==0){t={main+190+bw,102,main+212+bw,128};text(dc,t,L"G",MUTED,a.small);t={main+222+bw*2,102,main+244+bw*2,128};text(dc,t,L"B",MUTED,a.small);}
        else {t={main+195+bw,102,main+mw-112,128};text(dc,t,L"拖动滑条实时预览 · ← / → 精调",MUTED,a.small);}
        EndPaint(win,&ps);return 0;}
    case WM_CLOSE:
        a.pendingRender.reset();cancelAtlasBuild();
        if(a.busy||a.exportThread){
            a.closing=true;
            InterlockedExchange(&a.cancel,1);
            status(a.exportThread?L"正在写完导出文件，完成后关闭…":L"正在停止读取并关闭…");
        }else DestroyWindow(win);
        return 0;
    case WM_DESTROY:{
        cancelAtlasBuild();takeCompletedAtlas();KillTimer(win,901);KillTimer(win,infoWarmTimer);
        if(a.probeThread){WaitForSingleObject(a.probeThread,INFINITE);CloseHandle(a.probeThread);a.probeThread=0;}
        if(a.exportThread){WaitForSingleObject(a.exportThread,INFINITE);CloseHandle(a.exportThread);a.exportThread=nullptr;}
        MSG queued;
        while(PeekMessageW(&queued,win,PROBE_DONE,PROBE_DONE,PM_REMOVE))delete (PixelProbe*)queued.lParam;
        while(PeekMessageW(&queued,win,EXPORT_DONE,EXPORT_DONE,PM_REMOVE))delete reinterpret_cast<ExportJob*>(queued.lParam);
        DeleteObject(a.font);DeleteObject(a.bold);DeleteObject(a.title);DeleteObject(a.small);DeleteObject(a.bg);DeleteObject(a.white);
        PostQuitMessage(0);return 0;}
    }
    return DefWindowProcW(win,msg,wp,lp);
}

static int inspect(int argc,wchar_t** argv) {
    if(argc<4)return 2;
    try {
        Dataset d=resolve(argv[2]);Cube cube(d);int x=d.h.samples/2,y=d.h.lines/2;
        auto p=cube.spectrum(x,y);p.label=L"center";
        int w=std::min(7,d.h.samples),h=std::min(5,d.h.lines);auto roi=cube.spectrum(std::max(0,std::min(x-3,d.h.samples-w)),std::max(0,std::min(y-2,d.h.lines-h)),w,h);roi.label=L"roi";
        int b[3]={std::min(d.h.bands-1,189),std::min(d.h.bands-1,155),std::min(d.h.bands-1,206)};
        Image im=cube.render(b,false,0,512);exportInspect(argv[3],d,p,roi,im);return 0;
    }catch(const std::exception& e){try{CreateDirectoryW(argv[3],0);writeText(wstring(argv[3])+L"\\error.txt",e.what());}catch(...){}return 1;}
}
// Internal regression checks exercise our handlers without injecting OS input.
// This is a development entry point; it does not operate another application.
static void waitForJob() {
    DWORD start=GetTickCount();MSG msg;
    while(a.busy||a.pendingRender||a.probeThread){pumpRender();while(PeekMessageW(&msg,0,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}if(GetTickCount()-start>60000)throw std::runtime_error("UI job timed out");Sleep(1);}
}
static int interactionRegression(const wstring& source, const wstring& out) {
    CreateDirectoryW(out.c_str(), nullptr);
    try {
        auto require = [](bool condition, const char* message) {
            if (!condition) throw std::runtime_error(message);
        };
        const auto testOpen=out+L"\\测试打开",testExport=out+L"\\测试导出";
        CreateDirectoryW(testOpen.c_str(),nullptr);
        CreateDirectoryW(testExport.c_str(),nullptr);
        FolderHistory inputHistory,outputHistory;
        inputHistory.load(out,L"test-open.txt");
        outputHistory.load(out,L"test-export.txt");
        inputHistory.remember(testOpen);
        outputHistory.remember(testExport);
        inputHistory.load(out,L"test-open.txt");
        outputHistory.load(out,L"test-export.txt");
        require(inputHistory.initialDirectory()==testOpen && outputHistory.initialDirectory()==testExport,
                "separate Chinese folder paths persist across reload");
        outputHistory.remember(testOpen);
        outputHistory.load(out,L"test-export.txt");
        require(outputHistory.initialDirectory()==testOpen,"replace previous export folder");
        require(RemoveDirectoryW(testExport.c_str())!=FALSE,"remove test folder");
        inputHistory.remember(testExport);
        require(inputHistory.initialDirectory()==testOpen,"unavailable folder cannot replace history");
        require(RemoveDirectoryW(testOpen.c_str())!=FALSE,"remove remembered test folder");
        require(inputHistory.initialDirectory().empty(),"fallback when saved folder no longer exists");
        openPath(source);
        waitForJob();
        require(a.loaded && scaled() && a.d.dataPath != a.refD.dataPath, "paired fixture");
        require(selection(a.tool) == 0, "default pan mode");
        const HWND undo = GetDlgItem(a.win, UNDO_SELECTION);
        const HWND exportButton = GetDlgItem(a.win, EXPORT_DATA);
        require(!IsWindowEnabled(undo), "initial undo state");
        RECT rect;
        GetClientRect(a.imageWin, &rect);
        POINT cursor = {rect.right / 2, rect.bottom / 2};
        ClientToScreen(a.imageWin, &cursor);
        command(ONE, BN_CLICKED);
        MSG wheel = {};
        wheel.hwnd = a.tool;
        wheel.message = WM_MOUSEWHEEL;
        wheel.wParam = MAKEWPARAM(0, 2 * WHEEL_DELTA);
        wheel.lParam = MAKELPARAM(cursor.x, cursor.y);
        require(!routeImageWheel(wheel, a.tool) && a.zoom == 1.0, "wheel outside image");
        require(routeImageWheel(wheel, a.imageWin) && std::abs(a.zoom - 1.44) < 1e-10, "wheel from focused combo");
        wheel.wParam = MAKEWPARAM(0, static_cast<WORD>(-2 * WHEEL_DELTA));
        require(routeImageWheel(wheel, a.imageWin) && std::abs(a.zoom - 1.0) < 1e-10, "wheel zoom out");
        require(selection(a.tool) == 0 && a.series.empty(), "zoom preserves pan mode");

        a.fit = false;
        a.zoom = 4;
        a.panX = a.panY = 0;
        auto selectPixels = [&](int tool, int left, int top, int right, int bottom) {
            SendMessageW(a.tool, CB_SETCURSEL, tool, 0);
            POINT start = screenPoint(left, top);
            POINT end = screenPoint(right, bottom);
            SendMessageW(a.imageWin, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(start.x, start.y));
            SendMessageW(a.imageWin, WM_LBUTTONUP, 0, MAKELPARAM(end.x, end.y));
            waitForJob();
        };
        selectPixels(1, 2, 2, 2, 2);
        selectPixels(1, 4, 4, 4, 4);
        require(a.series.size() == 2 && a.series.back().label == L"P 2" && IsWindowEnabled(undo), "two points");
        SendMessageW(undo, BM_CLICK, 0, 0);
        require(a.series.size() == 1 && displayedSeries().size() == 1 && displayedSeries().back().x == 2 &&
                ListView_GetItemCount(a.table) == a.d.h.bands, "undo updates reflectance and table");
        selectPixels(1, 4, 4, 4, 4);
        require(a.series.back().label == L"P 2", "reuse point number");
        selectPixels(2, 3, 3, 4, 4);
        require(a.series.back().label == L"ROI 1", "create ROI");
        command(UNDO_SELECTION, BN_CLICKED);
        require(a.series.size() == 2 && a.roiSerial == 0 && a.refSeries.back().label == L"P 2", "undo ROI");
        for (int i=2;i<int(MaxSelections);++i) selectPixels(PointTool,i+2,2,i+2,2);
        selectPixels(RectangleTool,23,2,25,4);
        require(a.series.size()==MaxSelections && a.refSeries.size()==MaxSelections &&
                a.series.front().label==L"P 1" && a.series.back().label==L"P 20","selection capacity retains all existing points");
        require(std::set<COLORREF>(COLORS,COLORS+MaxSelections).size()==MaxSelections,"distinct selection colors");

        InfoDialog info=makeInfoDialog(true);
        for(auto& row:info.rows){row.brand=L"金龙鱼";row.kind=L"低筋";row.content=L"0.5";}
        HWND infoWindow=createInfoWindow(info);
        require(infoWindow && infoPageCount(info)==2 && info.edits.size()==10,"20-sample editor");
        SetWindowTextW(info.edits.front().content,L"12");
        for(size_t i=1;i<infoPageCount(info);++i) SendMessageW(infoWindow,WM_COMMAND,INFO_NEXT,0);
        require(info.edits.size()==10 && info.rows[0].content==L"12" && info.rows.back().id==L"P20","edits survive page navigation");
        SetWindowTextW(info.edits.back().content,L"20");
        collectInfo(info);
        DestroyWindow(infoWindow);
        const auto capacity=out+L"\\容量测试";
        CreateDirectoryW(capacity.c_str(),nullptr);
        const auto sampleTable=capacity+L"\\样本对应表.csv";
        saveSampleInfo(sampleTable,info.rows);
        auto restored=loadSampleInfo(sampleTable);
        require(restored.size()==MaxSelections && restored.back().content==L"20","20-sample table round trip");
        saveDataFolder(capacity,restored);
        while (!a.series.empty()) command(UNDO_SELECTION, BN_CLICKED);
        require(a.refSeries.empty() && a.serial == 0 && !IsWindowEnabled(undo) &&
                !IsWindowEnabled(exportButton) && ListView_GetItemCount(a.table) == 0, "empty selection state");
        selectPixels(1, 2, 2, 2, 2);
        openPath(source);
        waitForJob();
        require(a.series.empty() && !IsWindowEnabled(undo), "new image resets undo");

        command(ONE, BN_CLICKED);
        const int width=a.d.h.samples,height=a.d.h.lines;
        const int x=width/2,y=height/2;
        const POINT rotatedPixels[]={{x,y},{height-1-y,x},{width-1-x,height-1-y},{y,width-1-x}};
        for(int rotation=0;rotation<4;++rotation){
            a.rotation=rotation;
            const RECT r=imageRect();
            POINT selected={};
            require(imagePoint(r.left+rotatedPixels[rotation].x,r.top+rotatedPixels[rotation].y,selected) &&
                    selected.x==x && selected.y==y,"1:1 rotated pixel mapping");
        }
        a.rotation=0;
        selectPixels(PointTool,15,20,15,20);
        selectPixels(RectangleTool,38,53,46,61);
        selectPixels(CircleTool,88,43,112,71);
        require(a.series.size()==3 && a.series.back().circle.active() &&
                a.series.back().circle.x==100&&a.series.back().circle.y==55&&
                a.series.back().circle.radius==12 && a.series.back().label==L"ROI 2","draw circle from bounding box corner");
        selectPixels(CircleTool,6,6,0,0);
        require(a.series.back().circle.x==3&&a.series.back().circle.y==3&&
                a.series.back().circle.radius==3 && a.series.back().count.front()==29,"reverse drag circle at image edge");
        command(UNDO_SELECTION, BN_CLICKED);
        require(a.series.size()==3 && a.refSeries.back().circle.radius==12,"undo circle");
        const std::vector<SampleInfo> samples={{L"P1",L"金龙鱼",L"低筋",L"10"},
                                               {L"ROI1",L"海禾",L"中筋",L"1"},
                                               {L"ROI2",L"山谷",L"高筋",L"2.5"}};
        require(curveLegendLine(samples[0])==L"金龙鱼 低筋 10","compact curve legend");
        const auto folder=saveDataFolder(out,samples);
        require(saveDataFolder(out,samples)!=folder,"preserve earlier export on retry");
        RECT plotClient={};
        GetClientRect(a.plotWin,&plotClient);
        const auto graph=plotArea(plotClient);
        const POINT plotCenter={(graph.left+graph.right)/2,(graph.top+graph.bottom)/2};
        POINT plotScreen=plotCenter;
        ClientToScreen(a.plotWin,&plotScreen);
        SendMessageW(a.plotWin,WM_MOUSEWHEEL,MAKEWPARAM(0,2*WHEEL_DELTA),MAKELPARAM(plotScreen.x,plotScreen.y));
        require(a.plotX.span<1 && a.plotY.span<1,"zoom both plot axes");
        const double priorX=a.plotX.first;
        SendMessageW(a.plotWin,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(plotCenter.x,plotCenter.y));
        SendMessageW(a.plotWin,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(plotCenter.x+8,plotCenter.y));
        SendMessageW(a.plotWin,WM_LBUTTONUP,0,MAKELPARAM(plotCenter.x+8,plotCenter.y));
        require(a.plotX.first<priorX,"pan zoomed spectrum");
        command(PLOT_RESET,BN_CLICKED);
        require(a.plotX.span==1 && a.plotY.span==1,"restore plot axes");
        const double missing=std::numeric_limits<double>::quiet_NaN();
        const auto normalized=standardNormalVariate({2.,4.,6.,missing});
        require(std::abs(normalized[0]+1)<1e-12 && std::abs(normalized[1])<1e-12 &&
                std::abs(normalized[2]-1)<1e-12 && std::isnan(normalized[3]),"SNV sample standard deviation and gaps");
        const auto constant=standardNormalVariate({2.,2.,missing});
        const auto single=standardNormalVariate({2.,missing});
        require(std::isnan(constant[0]) && std::isnan(single[0]),"SNV undefined for constant and single-band spectra");
        command(PLOT_SNV,BN_CLICKED);
        require(a.snvEnabled && !IsWindowEnabled(a.sd) && ListView_GetItemCount(a.table)==a.d.h.bands,"SNV display and table");
        const auto preprocessed=out+L"\\预处理";
        CreateDirectoryW(preprocessed.c_str(),nullptr);
        saveDataFolder(preprocessed,samples);
        command(PLOT_SNV,BN_CLICKED);
        require(!a.snvEnabled && IsWindowEnabled(a.sd) && a.series.size()==3,"restore original view");
        const auto background=out+L"\\后台";
        CreateDirectoryW(background.c_str(),nullptr);
        startExport(prepareDataExport(background,samples));
        require(!a.busy&&!IsWindowEnabled(exportButton)&&IsWindowEnabled(a.mode),"background export keeps viewer available");
        command(CLEAR,BN_CLICKED);
        const DWORD exportStarted=GetTickCount();
        while(a.exportThread){
            MsgWaitForMultipleObjects(0,nullptr,FALSE,50,QS_ALLINPUT);
            MSG msg;
            while(PeekMessageW(&msg,0,0,0,PM_REMOVE))DispatchMessageW(&msg);
            if(GetTickCount()-exportStarted>60000)throw std::runtime_error("Background export timed out");
        }
        require(a.series.empty(),"clearing current curves during export is independent of saved data");
        writeText(out + L"\\interaction-report.txt", "PASS: points and circular ROI, undo, 20 colors, sample pagination, plot zoom/pan, SNV and background export.\n");
        return 0;
    } catch (const std::exception& e) {
        writeText(out + L"\\interaction-report.txt", e.what());
        return 1;
    }
}
static int uiRegression(const wstring& root,const wstring& out) {
    CreateDirectoryW(out.c_str(),0);std::vector<std::string> checks;
    auto check=[&](bool ok,const char* name){if(!ok)throw std::runtime_error(name);checks.push_back(name);};
    try {
        scanPath(root);waitForJob();
        check(a.paths.size()==32&&a.visible.size()==14,"scan_32_filter_14");
        // Issue fix check: 15 same-stem datasets (sample_XXXX_hsi) must stay distinguishable.
        {
            std::vector<wstring> stems;
            for(int i=0;i<(int)a.visible.size();i++){
                int len=(int)SendMessageW(a.list,LB_GETTEXTLEN,i,0);
                std::vector<wchar_t> buf(len+1);
                SendMessageW(a.list,LB_GETTEXT,i,(LPARAM)buf.data());
                stems.push_back(buf.data());
            }
            std::sort(stems.begin(),stems.end());
            check(std::adjacent_find(stems.begin(),stems.end())==stems.end(),"list_labels_all_distinct");
        }
        check(a.loaded&&a.d.h.scale==10000&&scaled(),"load_reflectance_and_scale");
        check(selection(a.mode)==1&&a.shownGray,"single_band_default");
        check(selection(a.sd)==0,"standard_deviation_opt_in");
        check(SendMessageW(a.slider,TBM_GETRANGEMIN,0,0)==1&&SendMessageW(a.slider,TBM_GETRANGEMAX,0,0)==224,"slider_bounds_1_to_224");
        a.fit=false;a.zoom=4;a.panX=a.panY=0;
        int x=a.d.h.samples/2,y=a.d.h.lines/2;POINT p=screenPoint(x+0.5,y+0.5);
        check(selection(a.tool)==0,"default_mouse_tool_is_pan");
        imageProc(a.imageWin,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));imageProc(a.imageWin,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x+18,p.y+12));imageProc(a.imageWin,WM_LBUTTONUP,0,MAKELPARAM(p.x+18,p.y+12));waitForJob();
        check(a.panX==18&&a.panY==12&&a.series.empty(),"left_drag_pans_without_adding_spectrum");
        a.panX=a.panY=0;SendMessageW(a.tool,CB_SETCURSEL,1,0);

        imageProc(a.imageWin,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));imageProc(a.imageWin,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));waitForJob();
        check(a.series.size()==1&&a.series[0].x==x&&a.series[0].y==y&&a.series[0].width==1,("pixel_handler_coordinates; expected="+std::to_string(x)+","+std::to_string(y)+" actual="+(a.series.empty()?std::string("no series"):std::to_string(a.series[0].x)+","+std::to_string(a.series[0].y))).c_str());
        check(ListView_GetItemCount(a.table)==224,"spectrum_table_224_rows");
        wchar_t cell[64]={};
        NMLVDISPINFOW request={};request.hdr.hwndFrom=a.table;request.hdr.code=LVN_GETDISPINFOW;
        request.item.mask=LVIF_TEXT;request.item.pszText=cell;request.item.cchTextMax=64;
        request.item.iItem=189;request.item.iSubItem=2;
        SendMessageW(a.win,WM_NOTIFY,0,LPARAM(&request));
        check((GetWindowLongW(a.table,GWL_STYLE)&LVS_OWNERDATA)&&
              number(displayedSeries().back().mean[189]/divisor(),8)==cell,"virtual_table_matches_pixel");
        SendMessageW(a.tool,CB_SETCURSEL,2,0);
        POINT p1=screenPoint(x-20+0.5,y-15+0.5),p2=screenPoint(x+20+0.5,y+15+0.5);
        imageProc(a.imageWin,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p1.x,p1.y));imageProc(a.imageWin,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p2.x,p2.y));imageProc(a.imageWin,WM_LBUTTONUP,0,MAKELPARAM(p2.x,p2.y));waitForJob();
        check(a.series.size()==2&&a.series.back().width==41&&a.series.back().height==31,"roi_handler_41_by_31");
        check(a.series.back().count[0]==1271,"roi_full_resolution_count");
        const DWORD atlasStarted=GetTickCount();
        while(a.atlasJob||a.atlasRequested){
            MSG msg;
            while(PeekMessageW(&msg,0,0,0,PM_REMOVE))DispatchMessageW(&msg);
            if(GetTickCount()-atlasStarted>60000)throw std::runtime_error("BIL background atlas test timed out");
            Sleep(1);
        }
        check(a.atlas.hasFrame(189),"bil_background_atlas_available");
        exportInspect(out+L"\\atlas",a.d,a.series[0],a.series[1],a.atlas.frame(189,0));
        for(int r=0;r<4;r++){a.rotation=r;rotateImage();POINT sp=screenPoint(x+0.5,y+0.5),back;check(imagePoint(sp.x,sp.y,back,true)&&back.x==x&&back.y==y,("rotation_coordinates_"+std::to_string(r)).c_str());}
        check(verifyRotationMapping(),"rotation_mapping_borders_and_centers");
        check(savePNG(out+L"\\rotated_preview.png"),"png_export");
        exportSpectra(out+L"\\ui_spectra.csv",a.d,a.series,scaled());check(exists(out+L"\\ui_spectra.csv"),"csv_export");
        sampleRegression(out,check);
        {
            InfoDialog draft=makeInfoDialog(false);
            const HWND first=openInfoSession(draft);
            SetWindowTextW(draft.edits.front().tube,L"cancelled-entry");
            SendMessageW(first,WM_COMMAND,IDCANCEL,0);
            InfoDialog next=makeInfoDialog(true);
            check(openInfoSession(next)==first&&first&&!next.edits.empty()&&!checked(next.confirm)&&
                  !IsWindowEnabled(GetDlgItem(first,IDOK))&&infoWindowText(next.edits[0].tube)==next.rows[0].tube&&
                  (GetWindowLongW(next.edits[0].id,GWL_STYLE)&ES_READONLY),"editor_cancel_reuse_and_confirmation_reset");
            closeInfoSession(next);
        }
        SendMessageW(a.mode,CB_SETCURSEL,1,0);command(MODE,CBN_SELCHANGE);waitForJob();
        bool gray=true;for(auto px:sourceImage().pixels)if(px!=0x39485a&&((px&255)!=((px>>8)&255)||(px&255)!=((px>>16)&255))){gray=false;break;}
        check(gray,"grayscale_mode");
        SendMessageW(a.band[0],CB_SETCURSEL,60,0);command(BANDR,CBN_SELCHANGE);waitForJob();check(sourceImage().width==640&&sourceImage().height==774&&a.shownBands[0]==60,"automatic_combo_render");
        check(SendMessageW(a.slider,TBM_GETPOS,0,0)==61,"combo_slider_synchronized");
        if(GetDlgItem(a.win,EXPORTPNG))throw std::runtime_error("Obsolete export button");
        RECT prior={};
        for(int id:{OPEN,FOLDER,AUTO_PLATE,UNDO_SELECTION,CLEAR,SAMPLEINFO,EXPORT_DATA,BATCH_EXPORT,HELP,CANCEL}){
            RECT current={};
            if(!GetWindowRect(GetDlgItem(a.win,id),&current)||(prior.right&&current.left<=prior.right))
                throw std::runtime_error("Toolbar overlap or order");
            prior=current;
        }
        std::vector<double> spectrumBefore=a.series.back().mean;
        unsigned started=a.renderStarts;
        SendMessageW(a.slider,TBM_SETPOS,TRUE,1);sliderChanged(TB_THUMBTRACK);
        check(!a.atlas.empty()&&!a.busy,"atlas_drag_avoids_disk_reads");
        check(!exportReady()&&!IsWindowEnabled(GetDlgItem(a.win,EXPORT_DATA)),
              "block_temporary_preview_export");
        check(IsWindowEnabled(a.slider)&&IsWindowEnabled(a.band[0]),"slider_remains_enabled_during_read");
        for(int band=2;band<=224;band++){SendMessageW(a.slider,TBM_SETPOS,TRUE,band);sliderChanged(TB_THUMBTRACK);}
        sliderChanged(TB_ENDTRACK);waitForJob();
        check(a.renderStarts-started<=2,"drag_coalesces_224_requests_to_latest");
        check(a.shownBands[0]==223&&selection(a.band[0])==223,"rapid_drag_commits_latest_band");
        check(sourceImage().width==640&&sourceImage().height==774&&a.shownMaxSide==2048,"release_restores_full_preview");
        check(a.series.back().mean==spectrumBefore,"band_changes_preserve_full_spectrum");
        check(exportReady()&&IsWindowEnabled(GetDlgItem(a.win,EXPORT_DATA)),
              "full_preview_restores_export");
        check(ListView_GetNextItem(a.table,-1,LVNI_SELECTED)==223,"current_band_table_highlight");
        unsigned hits=a.cacheHits;command(HSI_PREV,BN_CLICKED);waitForJob();command(HSI_NEXT,BN_CLICKED);waitForJob();
        check(a.shownBands[0]==223&&a.cacheHits>hits,"step_buttons_and_cached_return");
        command(HSI_NEXT,BN_CLICKED);waitForJob();check(a.shownBands[0]==223,"step_clamps_at_last_band");
        check(SendMessageW(a.scale,CB_GETCOUNT,0,0)==2,"only_raw_and_reflectance_value_options");
        SendMessageW(a.sd,CB_SETCURSEL,2,0);command(SHOWSD,CBN_SELCHANGE);check(std::abs(plottedValue(displayedSeries().back(),30)-displayedSeries().back().sd[30]/10000)<1e-12,"reflectance_sd_uses_reflectance_units");
        SendMessageW(a.scale,CB_SETCURSEL,1,0);command(SCALE,CBN_SELCHANGE);check(!scaled()&&plottedValue(displayedSeries().back(),30)==displayedSeries().back().sd[30],"raw_sd_uses_raw_units");
        SendMessageW(a.scale,CB_SETCURSEL,0,0);command(SCALE,CBN_SELCHANGE);SendMessageW(a.sd,CB_SETCURSEL,1,0);check(std::abs(plottedValue(displayedSeries().back(),30)-displayedSeries().back().mean[30]/10000)<1e-12,"mean_with_sd_keeps_mean_curve");SendMessageW(a.sd,CB_SETCURSEL,0,0);
        check(a.cacheBytes<=160*1024*1024&&a.cache.size()<=32,"preview_cache_memory_limit");
        SendMessageW(a.mode,CB_SETCURSEL,0,0);command(MODE,CBN_SELCHANGE);waitForJob();
        check(IsWindowEnabled(a.band[1])&&IsWindowEnabled(a.band[2]),"rgb_controls_restored");
        while(a.series.size()<MaxSelections){Job* j=new Job;j->type=Sample;j->d=a.d;j->x=x+int(a.series.size());j->y=y;start(j,L"test");waitForJob();}
        check(a.series.size()==MaxSelections,"twenty_curve_limit");
        command(CLEAR,BN_CLICKED);check(a.series.empty()&&ListView_GetItemCount(a.table)==0,"clear_curves");
        auto missing=std::find_if(a.paths.begin(),a.paths.end(),[](const wstring& p){return basename(p)==L"test_plastic_emptyname_0043.raw";});check(missing!=a.paths.end(),"missing_hdr_sample_found");
        openPath(*missing);waitForJob();check(a.d.h.inferred&&a.d.h.lines==1801&&!scaled(),"inferred_header_1801_lines");
        SendMessageW(a.scale,CB_SETCURSEL,0,0);command(SCALE,CBN_SELCHANGE);check(!scaled()&&selection(a.scale)==1,"missing_reflectance_keeps_dn_label");
        check(a.cache.size()==1,"dataset_change_invalidates_cache");
        Job* j=new Job;j->type=Sample;j->d=a.d;j->w=a.d.h.samples;j->h=a.d.h.lines;start(j,L"test cancel");InterlockedExchange(&a.cancel,1);waitForJob();check(a.series.empty(),"cancel_roi_without_adding_series");
        auto rawSample=std::find_if(a.paths.begin(),a.paths.end(),[](const wstring& p){return basename(p)==L"test_plastic_emptyname_0047.raw";});
        openPath(*rawSample);waitForJob();
        if(!detectPlate(sourceImage()).empty())throw std::runtime_error("Non-plate false positive");
        check(scaled()&&basename(a.refD.dataPath)==L"REFLECTANCE_test_plastic_emptyname_0047.dat","raw_pair_default_reflectance");
        Job* point=new Job;point->type=Sample;point->d=a.d;point->x=180;point->y=150;start(point,L"test pair");waitForJob();
        Cube refCheck(a.refD);auto expected=refCheck.spectrum(180,150);check(displayedSeries().back().mean==expected.mean,"paired_reflectance_matches_source");
        exportSpectra(out+L"\\paired_reflectance.csv",a.refD,displayedSeries(),scaled());
        SendMessageW(a.scale,CB_SETCURSEL,1,0);command(SCALE,CBN_SELCHANGE);check(!scaled()&&displayedSeries().back().mean==a.series.back().mean,"raw_reflectance_switch_keeps_points");
        exportSpectra(out+L"\\paired_raw.csv",a.d,displayedSeries(),scaled());
        hoverAt(180,150);startProbe();waitForJob();Cube rawValue(a.d);
        check(std::abs(a.pixelValue-rawValue.value(180,150,a.shownBands[0]))<1e-9,"hover_raw_value_matches_original_pixel");
        SendMessageW(a.scale,CB_SETCURSEL,0,0);command(SCALE,CBN_SELCHANGE);waitForJob();
        check(std::abs(a.pixelValue-refCheck.value(180,150,a.shownBands[0])/a.refD.h.scale)<1e-12,"hover_reflectance_tracks_value_selector");
        check(a.pixelGeneration==a.hoverGeneration&&a.series.size()==1,"hover_does_not_add_fixed_points");
        hoverAt(180,150);startProbe();hoverAt(181,151);waitForJob();startProbe();waitForJob();
        check(a.pixelGeneration==a.hoverGeneration&&std::abs(a.pixelValue-refCheck.value(181,151,a.shownBands[0])/a.refD.h.scale)<1e-12,"hover_discards_stale_probe_results");

        std::ostringstream report;report<<"{\"result\":\"PASS\",\"count\":"<<checks.size()<<",\"checks\":[";for(size_t i=0;i<checks.size();i++){if(i)report<<',';report<<'"'<<checks[i]<<'"';}report<<"]}";writeText(out+L"\\ui-report.json",report.str());return 0;
    }catch(const std::exception& e){writeText(out+L"\\ui-error.txt",e.what());return 1;}
}
#include "slider_tests.h"
#include "performance_tests.h"
#include "plate_tests.h"

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show) {
    int argc=0;wchar_t** argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(argc>1&&wstring(argv[1])==L"--inspect"){int code=inspect(argc,argv);LocalFree(argv);return code;}
    if(argc==4&&wstring(argv[1])==L"--check-board-maps"){int code=checkBoardMaps(argv[2],argv[3]);LocalFree(argv);return code;}
    platebatch::Dialog batchTest;
    if(argc>=10&&(argc<=12||argc==14)&&wstring(argv[1])==L"--test-batch"){
        batchTest.onlyPL=(_wtoi(argv[9])&4)==0;
        if(argc==14){batchTest.range.lo=_wtof(argv[12]);batchTest.range.hi=_wtof(argv[13]);}
        if(argc>=12)batchTest.filter=lower(argv[11]);
        if(argc>=11)batchTest.last=_wtoi(argv[10]);
        batchTest.test=true;batchTest.root=argv[2];batchTest.maps=argv[3];batchTest.parent=argv[4];
        batchTest.first=_wtoi(argv[5]);batchTest.base=_wtoi(argv[6]);batchTest.radius=_wtoi(argv[7]);batchTest.band=_wtoi(argv[8]);
        batchTest.mode=batchTest.band>0?2:(batchTest.band==0?0:1);
        if(batchTest.mode!=2)batchTest.bandFile=batchTest.parent+L"\\plate-band.txt";
        batchTest.snv=(_wtoi(argv[9])&1)!=0;batchTest.stats=(_wtoi(argv[9])&2)!=0;
    }
    bool regression=argc>=4&&wstring(argv[1])==L"--self-test-ui";wstring testRoot,testOut;
    const bool interaction = argc >= 4 && wstring(argv[1]) == L"--self-test-interaction";
    const bool labelTest = argc >= 3 && wstring(argv[1]) == L"--self-test-labels";
    const bool sliderProfile = argc >= 4 && wstring(argv[1]) == L"--profile-slider";
    const bool perf=argc>=5&&wstring(argv[1])==L"--profile-performance";
    const bool plateTest=argc>=5&&wstring(argv[1])==L"--self-test-plate";
    const wstring perfMap=(perf||plateTest)?argv[4]:L"";
    const bool requirePreviews = sliderProfile && argc >= 5 && wstring(argv[4]) == L"--require-previews";
    if(regression||sliderProfile||interaction||perf||plateTest){testRoot=argv[2];testOut=argv[3];}
    else if(labelTest){testOut=argv[2];if(argc>=4)testRoot=argv[3];}
    else if(argc>1)a.initial=argv[1];
    LocalFree(argv);
    CoInitializeEx(0,COINIT_APARTMENTTHREADED);Gdiplus::GdiplusStartupInput input;ULONG_PTR token;Gdiplus::GdiplusStartup(&token,&input,0);
    INITCOMMONCONTROLSEX common={sizeof common,ICC_WIN95_CLASSES|ICC_PROGRESS_CLASS};InitCommonControlsEx(&common);
    WNDCLASSEXW c={};c.cbSize=sizeof c;c.hInstance=instance;c.hCursor=LoadCursor(0,IDC_ARROW);c.hIcon=LoadIcon(0,IDI_APPLICATION);c.hIconSm=c.hIcon;c.hbrBackground=CreateSolidBrush(BG);c.lpszClassName=L"HSILite.Main";c.lpfnWndProc=mainProc;RegisterClassExW(&c);
    c.lpszClassName=L"HSILite.Image";c.lpfnWndProc=imageProc;c.hbrBackground=0;c.style=CS_DBLCLKS;RegisterClassExW(&c);c.lpszClassName=L"HSILite.Plot";c.lpfnWndProc=plotProc;RegisterClassExW(&c);
    int w=std::min(1380,GetSystemMetrics(SM_CXSCREEN)-60),h=std::min(920,GetSystemMetrics(SM_CYSCREEN)-70);
    HWND win=CreateWindowExW(WS_EX_ACCEPTFILES,L"HSILite.Main",L"光谱轻览 HSI Lite 4.0  ·  x64",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,w,h,0,0,instance,0);
    if(batchTest.test){
        platebatch::display(batchTest);
        DestroyWindow(win);Gdiplus::GdiplusShutdown(token);CoUninitialize();return batchTest.result;
    }
    if(regression||sliderProfile||interaction||labelTest||perf||plateTest){
        const int result = plateTest ? plateRegression(testRoot,testOut,perfMap) : perf ? profilePerformance(testRoot,testOut,perfMap) : labelTest ? flourLabelRegression(testOut,testRoot) : sliderProfile ? profileSlider(testRoot, testOut, requirePreviews) :
                           interaction ? interactionRegression(testRoot, testOut) : uiRegression(testRoot, testOut);
        DestroyWindow(win);
        Gdiplus::GdiplusShutdown(token);
        CoUninitialize();
        return result;
    }
    const auto preferences=settingsDirectory();
    loadPlateRadius(preferences);
    a.openFolders.load(preferences,L"last-open-folder.txt");
    a.exportFolders.load(preferences,L"last-export-folder.txt");
    ShowWindow(win,show);UpdateWindow(win);PostMessageW(win,INITIAL,0,0);
    SetTimer(win,infoWarmTimer,120,nullptr);
    ACCEL keys[]={{FVIRTKEY | FCONTROL, 'Z', UNDO_SELECTION},
                  {FVIRTKEY | FCONTROL | FSHIFT, 'S', EXPORTPNG}};
    HACCEL shortcuts = CreateAcceleratorTableW(keys, 2);
    MSG msg;
    while(GetMessageW(&msg,0,0,0)>0){
        if (msg.message == WM_MOUSEWHEEL) {
            HWND hovered=WindowFromPoint(POINT{GET_X_LPARAM(msg.lParam),GET_Y_LPARAM(msg.lParam)});
            if(routeImageWheel(msg,hovered))continue;
            if(hovered==a.plotWin&&(msg.hwnd==win||IsChild(win,msg.hwnd))){
                SendMessageW(a.plotWin,msg.message,msg.wParam,msg.lParam);
                continue;
            }
        }
        if (shortcuts && TranslateAcceleratorW(win, shortcuts, &msg)) continue;
        if(!IsDialogMessageW(win,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
    }
    if (shortcuts) DestroyAcceleratorTable(shortcuts);
    Gdiplus::GdiplusShutdown(token);CoUninitialize();return (int)msg.wParam;
}
