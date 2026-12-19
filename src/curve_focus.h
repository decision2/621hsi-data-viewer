// Screen-only state. Never change series order or the contents of an export.
#include "sample_info.h"
static std::vector<SampleInfo> savedSampleRows;
static int activeCurve=-1;
static HWND curveSummary=nullptr;
static wstring fileDetails;
enum { FILE_DETAILS=3985 };
static HWND samplePanel,sampleHeading,fileHeading,fileButton;
static std::vector<std::vector<POINT>> curvePaths;
static void updateTable();
static size_t tableIndex(){
    return activeCurve>=0&&size_t(activeCurve)<a.series.size()?size_t(activeCurve):a.series.size()-1;
}
static void refreshCurveInfo(){
    if(!curveSummary)return;
    wstring line=a.series.empty()?L"":L"单击曲线或编号定位样本，点图内空白处取消";
    wstring heading=L"选中样本",details;
    if(activeCurve>=0&&size_t(activeCurve)<a.series.size()){
        const auto& s=a.series[activeCurve];
        const auto id=sampleId(s.label);
        auto it=std::find_if(savedSampleRows.begin(),savedSampleRows.end(),[&](const SampleInfo& row){return row.id==id;});
        line=id;
        heading+=L"    "+id;
        if(it!=savedSampleRows.end()){
            for(const auto& v:{it->tube,it->bag,it->brand,it->kind,it->content})if(!v.empty())line+=L"   ·   "+v;
            details+=L"管编号    "+it->tube+L"\r\n袋号        "+it->bag+L"\r\n品牌        "+it->brand+
                     L"\r\n槽位筋度    "+it->kind+L"\r\n内容        "+it->content+L"\r\n";
        }else{
            line+=L"   ·   未匹配样本信息";
            details+=L"未匹配到该编号，请核对样本对应表。\r\n";
        }
        if(s.circle.active())details+=L"圆心 ("+std::to_wstring(s.circle.x)+L", "+std::to_wstring(s.circle.y)+L")   r="+std::to_wstring(s.circle.radius);
        else details+=L"坐标 ("+std::to_wstring(s.x)+L", "+std::to_wstring(s.y)+L")   "+std::to_wstring(s.width)+L" × "+std::to_wstring(s.height);

    }
    SetWindowTextW(curveSummary,line.c_str());
    SetWindowTextW(sampleHeading,heading.c_str());
    SetWindowTextW(samplePanel,details.empty()?L"点击光谱曲线或图例编号\r\n查看对应样本。":details.c_str());
}
static void focusCurve(int index){
    if(index<0||size_t(index)>=a.series.size())index=-1;
    activeCurve=index;
    if(index>=0){
        const auto& s=a.series[index];
        POINT c=s.circle.active()?screenPoint(s.circle.x+.5,s.circle.y+.5):screenPoint(s.x+s.width*.5,s.y+s.height*.5);
        RECT view;GetClientRect(a.imageWin,&view);
        if(c.x<18||c.x>view.right-18||c.y<18||c.y>view.bottom-45){
            a.fit=false;a.panX+=view.right/2-c.x;a.panY+=view.bottom/2-c.y;
        }
    }
    updateTable();
    InvalidateRect(a.imageWin,nullptr,FALSE);
    InvalidateRect(a.plotWin,nullptr,FALSE);
}
static void highlightRegion(HDC dc,const RECT& view){
    if(activeCurve<0||size_t(activeCurve)>=a.series.size())return;
    const auto& s=a.series[activeCurve];
    double x=s.circle.active()?double(s.circle.x)-s.circle.radius:s.x;
    double y=s.circle.active()?double(s.circle.y)-s.circle.radius:s.y;
    double w=s.circle.active()?2.*s.circle.radius+1:s.width,h=s.circle.active()?w:s.height;
    POINT p=imageToView(x,y,view,a.rotation),q=imageToView(x+w,y+h,view,a.rotation);
    RECT box={std::min(p.x,q.x),std::min(p.y,q.y),std::max(p.x,q.x),std::max(p.y,q.y)};
    InflateRect(&box,std::max(4L,11-(box.right-box.left)/2),std::max(4L,11-(box.bottom-box.top)/2));
    auto brush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
    for(int width:{6,3}){
        HPEN pen=CreatePen(PS_SOLID,width,width==6?RGB(16,25,36):RGB(255,226,50));
        auto old=SelectObject(dc,pen);
        if(s.circle.active())Ellipse(dc,box.left,box.top,box.right,box.bottom);
        else Rectangle(dc,box.left,box.top,box.right,box.bottom);
        SelectObject(dc,old);DeleteObject(pen);
    }
    SelectObject(dc,brush);
}
static RECT legendBox(const RECT& rc,int k){
    const int cols=plotLegendColumns(rc),step=std::max(52L,(rc.right-24)/cols);
    const int x=14+(k%cols)*step,y=27+(k/cols)*16;
    return {x,y,x+step-2,y+16};
}
// Use exactly the polylines drawn on screen (including zoom, gaps, SD and SNV).
static int nearestCurve(POINT mouse){
    double best=64.01;
    int hit=-1;
    for(size_t i=0;i<curvePaths.size();++i){
        POINT prev={};bool connected=false;
        for(auto p:curvePaths[i]){
            if(p.x==LONG_MIN){connected=false;continue;}
            if(!connected)prev=p;
            const double dx=double(p.x)-prev.x,dy=double(p.y)-prev.y;
            const double x=double(mouse.x)-prev.x,y=double(mouse.y)-prev.y;
            const double len=dx*dx+dy*dy;
            double t=len?std::max(0.,std::min(1.,(x*dx+y*dy)/len)):0;
            double dist=(x-t*dx)*(x-t*dx)+(y-t*dy)*(y-t*dy);
            if(dist<best){best=dist;hit=int(i);}
            prev=p;connected=true;
        }
    }
    return hit;
}
