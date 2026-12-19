// Work in unrotated image coordinates so the well IDs stay stable under view changes.
struct PlatePreview {
    HWND win=nullptr,edit=nullptr,slider=nullptr;
    int step=1,radius=15,limit=0;
    bool updating=false,confirmed=false,twoAdjacent=false;
    std::vector<PlateHole> holes;
    PlateRequest result;
    RECT preview={14,14,416,476};
    RECT view={};
};
enum { PL_RADIUS=3501,PL_SLIDE,PL_SUMMARY,PL_HINT,PL_COLUMNS,PL_CHECK=3550 };
static void loadPlateRadius(const wstring& folder){
    if(folder.empty())return;
    a.plateRadiusPath=folder+L"\\plate-radius.txt";
    try{
        if(exists(a.plateRadiusPath)){
            int value=std::stoi(readText(a.plateRadiusPath));
            if(value>0&&value<=10000000)a.plateRadius=value;
        }
    }catch(...){}
}
static void commitPlate(Result& r){
    std::unique_ptr<PlateBackup> prior(new PlateBackup);
    prior->raw=std::move(a.series);prior->ref=std::move(a.refSeries);
    prior->points=a.serial;prior->regions=a.roiSerial;prior->previousPlate=a.plateCount;
    a.plateBackup=std::move(prior);
    a.series=std::move(r.batch);a.refSeries=std::move(r.batchRef);
    activeCurve=-1;a.plateCount=a.series.size();a.serial=0;a.roiSerial=r.lastHole;
    a.plotX=PlotAxis{};a.plotY=PlotAxis{};
    const int radius=a.series.front().circle.radius;
    if(a.plateRadius!=radius){
        a.plateRadius=radius;
        if(!a.plateRadiusPath.empty())try{writeText(a.plateRadiusPath,std::to_string(radius));}catch(...){}
    }
    updateTable();
    status(L"已提取 "+std::to_wstring(a.plateCount)+L" 个圆孔的光谱  ·  半径 "+std::to_wstring(radius)+
           L" 像素  ·  左列向下、中列向上、右列向下  ·  Ctrl+Z 撤回本批");
}
static void startPlate(const PlateRequest& plate){
    if(!exportReady()||plate.ids.empty())return;
    std::unique_ptr<Job> j(new Job);
    j->type=PlateSample;j->d=a.d;j->plate=plate;
    start(j.release(),L"正在提取 "+std::to_wstring(plate.ids.size())+L" 个圆孔的完整光谱…");
}
static bool setupPlate(PlatePreview& d,std::vector<PlateHole> holes){
    if(holes.empty()||holes.size()>12)return false;
    const auto& img=sourceImage();
    if(img.pixels.empty()||!a.frameCurrent)return false;
    d.step=(std::max(a.d.h.samples,a.d.h.lines)+2047)/2048;
    std::sort(holes.begin(),holes.end(),[](const PlateHole& l,const PlateHole& r){return l.id<r.id;});
    int last=0;
    d.limit=std::min(a.d.h.samples,a.d.h.lines)/2;
    double x0=img.width,y0=img.height,x1=0,y1=0;
    for(const auto& h:holes){
        if(h.id<=last||h.id>12||h.x<0||h.y<0||h.x>=img.width||h.y>=img.height||
           !std::isfinite(h.radius)||h.radius<=1||h.radius>std::min(img.width,img.height)/2.)return false;
        last=h.id;
        const int x=h.x*d.step,y=h.y*d.step;
        const int edge=std::min(std::min(x,y),std::min(a.d.h.samples-1-x,a.d.h.lines-1-y));
        d.limit=std::min(d.limit,std::min(edge,int(std::floor(h.radius*d.step))-1));
        for(const auto& other:holes)if(other.id<h.id){
            const double dx=other.x-h.x,dy=other.y-h.y;
            d.limit=std::min(d.limit,int(std::floor((std::sqrt(dx*dx+dy*dy)*d.step-1)/2)));
        }
        const double padding=1.50*h.radius;
        x0=std::min(x0,h.x-padding);y0=std::min(y0,h.y-padding);
        x1=std::max(x1,h.x+padding);y1=std::max(y1,h.y+padding);
    }
    if(d.limit<1)return false;
    d.twoAdjacent=(holes.back().id-1)/4-(holes.front().id-1)/4==1;
    if(d.twoAdjacent){
        // Keep both possible empty columns in view when the tray is off-center.
        const double margin=(x1-x0)*.48;
        x0=std::max(0.,x0-margin);x1=std::min(double(img.width),x1+margin);
    }
    d.holes=std::move(holes);d.radius=std::min(d.limit,std::max(1,a.plateRadius));
    const double scale=std::min((d.preview.right-d.preview.left)/(x1-x0),(d.preview.bottom-d.preview.top)/(y1-y0));
    int left=std::lround((d.preview.right+d.preview.left-(x0+x1)*scale)*.5);
    int top=std::lround((d.preview.bottom+d.preview.top-(y0+y1)*scale)*.5);
    d.view={left,top,left+LONG(std::lround(scale*img.width)),top+LONG(std::lround(scale*img.height))};
    return true;
}
static bool plateSelected(const PlatePreview& d,int id){
    return checked(GetDlgItem(d.win,PL_CHECK+id));
}
static PlateRequest selectedCircles(const PlatePreview& d){
    PlateRequest r;
    if(d.radius<1||d.radius>d.limit)return r;
    for(const auto& h:d.holes)if(plateSelected(d,h.id)){
        RoiCircle c;c.x=h.x*d.step;c.y=h.y*d.step;c.radius=d.radius;
        r.ids.push_back(h.id);r.circles.push_back(c);
    }
    return r;
}
static void syncPlate(PlatePreview& d,bool fromEdit){
    if(d.updating)return;
    d.updating=true;
    if(fromEdit){
        BOOL valid=FALSE;
        const UINT radius=GetDlgItemInt(d.win,PL_RADIUS,&valid,FALSE);
        d.radius=(valid&&radius>=1&&radius<=UINT(d.limit))?int(radius):0;
    }else SetDlgItemInt(d.win,PL_RADIUS,d.radius,FALSE);
    if(d.radius)SendMessageW(d.slider,TBM_SETPOS,TRUE,d.radius);
    const auto selected=selectedCircles(d).ids.size();
    const wstring summary=L"检测到 "+std::to_wstring(d.holes.size())+L" / 12 孔     已选 "+std::to_wstring(selected)+L" 孔";
    SetDlgItemTextW(d.win,PL_SUMMARY,summary.c_str());
    wstring hint;
    if(!d.radius)hint=L"请输入 1 至 "+std::to_wstring(d.limit)+L" 的整数";
    else if(!selected)hint=L"请至少选择一个圆孔";
    else if(d.twoAdjacent)hint=L"请核对实际列位";
    else if(d.holes.size()<12)hint=L"灰色孔未检出，保留空号。请核对孔位。";
    else hint=L"可取消勾选个别孔，其他孔号不变。";
    SetDlgItemTextW(d.win,PL_HINT,hint.c_str());
    EnableWindow(GetDlgItem(d.win,IDOK),selected!=0);
    InvalidateRect(d.win,&d.preview,FALSE);
    d.updating=false;
}
static void paintPlate(PlatePreview& d,HDC dc){
    const auto& img=sourceImage();
    fill(dc,d.preview,RGB(18,29,42));
    int state=SaveDC(dc);
    IntersectClipRect(dc,d.preview.left,d.preview.top,d.preview.right,d.preview.bottom);
    const auto& v=d.view;
    const int w=v.right-v.left,h=v.bottom-v.top;
    BITMAPINFO bi={};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=img.width;
    bi.bmiHeader.biHeight=-img.height;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    SetStretchBltMode(dc,COLORONCOLOR);
    StretchDIBits(dc,v.left,v.top,w,h,0,0,img.width,img.height,img.pixels.data(),&bi,DIB_RGB_COLORS,SRCCOPY);
    SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
    for(const auto& hole:d.holes){
        int x=v.left+int(std::lround((hole.x+.5)*w/img.width));
        int y=v.top+int(std::lround((hole.y+.5)*h/img.height));
        int r=std::max(1,int(std::lround((d.radius+.5)*w/(d.step*double(img.width)))));
        bool on=plateSelected(d,hole.id)&&d.radius>0;
        COLORREF color=on?RGB(52,238,213):RGB(171,183,196);
        if(on){
            for(int stroke:{4,2}){
                HPEN p=CreatePen(PS_SOLID,stroke,stroke==4?RGB(7,39,50):color);
                auto old=SelectObject(dc,p);Ellipse(dc,x-r,y-r,x+r+1,y+r+1);SelectObject(dc,old);DeleteObject(p);
            }
        }
        const int labelY=on&&r<18?y-30:y;
        RECT tag={x-12,labelY-10,x+12,labelY+10};
        fill(dc,tag,on?RGB(8,54,70):RGB(47,57,68));
        text(dc,tag,std::to_wstring(hole.id),color,a.bold,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
    }
    if(state)RestoreDC(dc,state);
}
static LRESULT CALLBACK plateProc(HWND win,UINT msg,WPARAM wp,LPARAM lp){
    auto* d=reinterpret_cast<PlatePreview*>(GetWindowLongPtrW(win,GWLP_USERDATA));
    if(msg==WM_NCCREATE){
        d=static_cast<PlatePreview*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        d->win=win;SetWindowLongPtrW(win,GWLP_USERDATA,LONG_PTR(d));
    }
    if(!d)return DefWindowProcW(win,msg,wp,lp);
    switch(msg){
    case WM_CREATE:{
        d->updating=true;
        auto make=[&](const wchar_t* cls,int id,const wstring& title,int x,int y,int w,int h,DWORD style){
            HWND child=CreateWindowExW(id==PL_RADIUS?WS_EX_CLIENTEDGE:0,cls,title.c_str(),
                WS_CHILD|WS_VISIBLE|style,x,y,w,h,win,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
            SendMessageW(child,WM_SETFONT,(WPARAM)(id==PL_SUMMARY?a.bold:a.font),FALSE);
            return child;
        };
        make(L"STATIC",PL_SUMMARY,L"",438,16,318,25,SS_LEFT);
        make(L"STATIC",0,L"按原图，左列向下，中列向上，右列向下。",438,47,310,23,SS_LEFT);
        for(int i=1;i<=12;++i){
            const int x=439+99*((i-1)/4),y=79+30*plateHoleRow(i);
            HWND chk=make(L"BUTTON",PL_CHECK+i,L"ROI"+std::to_wstring(i),x,y,90,26,BS_AUTOCHECKBOX|WS_TABSTOP);
            bool found=std::any_of(d->holes.begin(),d->holes.end(),[&](const PlateHole& p){return p.id==i;});
            SendMessageW(chk,BM_SETCHECK,found?BST_CHECKED:BST_UNCHECKED,0);
            EnableWindow(chk,found);
        }
        make(L"STATIC",PL_HINT,L"",438,209,d->twoAdjacent?136:311,38,SS_LEFT);
        if(d->twoAdjacent){
            HWND cols=make(L"COMBOBOX",PL_COLUMNS,L"",576,203,152,100,CBS_DROPDOWNLIST|WS_TABSTOP);
            SendMessageW(cols,CB_ADDSTRING,0,LPARAM(L"左列 ＋ 中列"));
            SendMessageW(cols,CB_ADDSTRING,0,LPARAM(L"中列 ＋ 右列"));
            SendMessageW(cols,CB_SETCURSEL,(d->holes.front().id-1)/4,0);
        }
        make(L"STATIC",0,L"圆形 ROI 半径",438,254,118,25,SS_LEFT);
        d->edit=make(L"EDIT",PL_RADIUS,L"",566,249,68,29,ES_NUMBER|ES_CENTER|WS_TABSTOP|ES_AUTOHSCROLL);
        SendMessageW(d->edit,EM_LIMITTEXT,7,0);
        make(L"STATIC",0,L"像素",644,254,70,24,SS_LEFT);
        d->slider=make(TRACKBAR_CLASSW,PL_SLIDE,L"",432,284,304,33,TBS_NOTICKS|TBS_HORZ|WS_TABSTOP);
        SendMessageW(d->slider,TBM_SETRANGEMIN,FALSE,1);SendMessageW(d->slider,TBM_SETRANGEMAX,TRUE,d->limit);
        make(L"STATIC",0,L"可选 1 至 "+std::to_wstring(d->limit)+L" 像素，按原图尺寸计算。",438,322,316,24,SS_LEFT);
        make(L"STATIC",0,L"取谱前核对圆框，避开孔壁与阴影。",438,355,316,23,SS_LEFT);
        make(L"STATIC",0,a.series.empty()?L"应用后按 Ctrl+Z 可整批撤回。":L"将替换现有 "+std::to_wstring(a.series.size())+L" 个选区，可按 Ctrl+Z 撤回。",438,385,317,43,SS_LEFT);
        make(L"BUTTON",IDOK,a.series.empty()?L"应用并取谱":L"替换并取谱",438,438,171,36,BS_DEFPUSHBUTTON|WS_TABSTOP);
        make(L"BUTTON",IDCANCEL,L"取消",620,438,111,36,BS_PUSHBUTTON|WS_TABSTOP);
        d->updating=false;syncPlate(*d,false);return 0;
    }
    case WM_COMMAND:{
        int id=LOWORD(wp);
        if(id==PL_COLUMNS&&HIWORD(wp)==CBN_SELCHANGE&&d->twoAdjacent){
            const int index=selection(GetDlgItem(win,PL_COLUMNS));
            if(index<0||index>1)return 0;
            const int columnShift=index-(d->holes.front().id-1)/4;
            bool selected[13]={},available[13]={};
            for(auto& h:d->holes){
                const bool on=plateSelected(*d,h.id);
                int column=(h.id-1)/4+columnShift;
                h.id=plateHoleId(column,plateHoleRow(h.id));
                selected[h.id]=on;
                available[h.id]=true;
            }
            std::sort(d->holes.begin(),d->holes.end(),[](const PlateHole& left,const PlateHole& right){
                return left.id<right.id;
            });
            for(int k=1;k<=12;++k){
                SendDlgItemMessageW(win,PL_CHECK+k,BM_SETCHECK,selected[k]?BST_CHECKED:BST_UNCHECKED,0);
                EnableWindow(GetDlgItem(win,PL_CHECK+k),available[k]);
            }
            syncPlate(*d,true);return 0;
        }
        if(id==PL_RADIUS&&HIWORD(wp)==EN_CHANGE)syncPlate(*d,true);
        if(id>PL_CHECK&&id<=PL_CHECK+12&&HIWORD(wp)==BN_CLICKED)syncPlate(*d,true);
        if(id==IDOK){
            d->result=selectedCircles(*d);
            if(!d->result.ids.empty()){d->confirmed=true;DestroyWindow(win);}
        }else if(id==IDCANCEL)DestroyWindow(win);
        return 0;
    }
    case WM_HSCROLL:
        if(HWND(lp)==d->slider){
            d->radius=int(SendMessageW(d->slider,TBM_GETPOS,0,0));syncPlate(*d,false);
        }
        return 0;
    case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:{
        HDC dc=HDC(wp);SetBkColor(dc,BG);
        SetTextColor(dc,GetDlgCtrlID(HWND(lp))==PL_SUMMARY?RGB(0,103,110):INK);
        return LRESULT(a.bg);
    }
    case WM_PAINT:{
        static PaintBuffer buffer;
        paintBuffered(win,buffer,[&](HDC dc,const RECT& c){fill(dc,c,BG);paintPlate(*d,dc);});
        return 0;
    }
    case WM_CLOSE:DestroyWindow(win);return 0;
    }
    return DefWindowProcW(win,msg,wp,lp);
}
static HWND createPlateWindow(PlatePreview& d){
    WNDCLASSEXW cls={};cls.cbSize=sizeof cls;cls.lpfnWndProc=plateProc;
    cls.hInstance=GetModuleHandleW(nullptr);cls.hbrBackground=a.bg;cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.lpszClassName=L"HSILite.PlateROI";RegisterClassExW(&cls);
    const DWORD style=WS_CAPTION|WS_POPUP|WS_SYSMENU|WS_CLIPCHILDREN;
    const DWORD ex=WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT;
    RECT bounds={0,0,752,490},owner={},area={};
    AdjustWindowRectEx(&bounds,style,FALSE,ex);GetWindowRect(a.win,&owner);
    SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    int w=bounds.right-bounds.left,h=bounds.bottom-bounds.top;
    int x=std::max(area.left,std::min(area.right-w,(owner.left+owner.right-w)/2));
    int y=std::max(area.top,std::min(area.bottom-h,(owner.top+owner.bottom-h)/2));
    return CreateWindowExW(ex,cls.lpszClassName,L"自动圆孔 ROI  ·  3 列 × 4 行",style,x,y,w,h,a.win,nullptr,cls.hInstance,&d);
}
static void openPlateDialog(){
    if(!exportReady())return;
    try{
        PlatePreview d;
        if(!setupPlate(d,detectPlate(sourceImage()))){
            MessageBoxW(a.win,L"当前画面未找到可靠的 3 列 × 4 行样品板。\r\n请切换到孔壁清晰的波段后重试，或使用「圆形 ROI」手动选取。\r\n原选区已保留。",L"自动圆孔 ROI",MB_OK|MB_ICONINFORMATION);
            return;
        }
        HWND win=createPlateWindow(d);
        if(!win){errorBox(L"无法打开圆孔预览。");return;}
        EnableWindow(a.win,FALSE);ShowWindow(win,SW_SHOW);SetActiveWindow(win);
        SetFocus(d.edit);SendMessageW(d.edit,EM_SETSEL,0,-1);
        MSG msg;
        while(IsWindow(win)&&GetMessageW(&msg,nullptr,0,0)>0){
            if(!IsDialogMessageW(win,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
        }
        EnableWindow(a.win,TRUE);SetActiveWindow(a.win);
        if(d.confirmed)startPlate(d.result);
    }catch(const std::exception& e){errorBox(wide(e.what()));}
}
