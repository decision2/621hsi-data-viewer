// Native sample editor; included by app.cpp after its file-dialog helpers.
#include "sample_info.h"
struct InfoRowControls {HWND id=0,range=0,brand=0,kind=0,target=0,copy=0;};
struct InfoDialog {
    HWND win=0,sourceText=0,confirm=0,remember=0,pageText=0;bool exporting=false,accepted=false,filtering=false,fromFile=false;
    size_t page=0;
    wstring source;std::vector<SampleInfo> rows;std::vector<InfoRowControls> edits;
    std::vector<wstring> brands,kinds;
};
static std::vector<SampleInfo> savedSampleRows;
static wstring savedSamplePath;
static const std::vector<wstring> flourBrands={
    L"金龙鱼",L"新良（纯享系列）",L"中粮福临门",L"舒可曼",L"金像牌",L"北大荒亲民（有机线）",
    L"金沙河",L"品品好",L"五得利",L"维良",L"中裕",L"陈克明",L"雪健",
    L"展艺",L"百钻",L"梨花",L"王后",L"山东发达",L"河套",L"白燕",L"白玉兰",L"想念",L"香满园"
};
static std::vector<wstring> brandOptions=flourBrands;
static std::vector<wstring> kindOptions={L"低筋",L"中筋",L"高筋"};
static bool rememberInfoOptions=true;
enum { INFO_MANUAL=2101,INFO_LOAD,INFO_SAVE,INFO_ADD,INFO_REMOVE,INFO_CONFIRM,INFO_REMEMBER,INFO_PREV,INFO_NEXT,INFO_ROW=2200 };
static const size_t infoPageSize=6;
static size_t infoPageCount(const InfoDialog& d){return std::max<size_t>(1,(d.rows.size()+infoPageSize-1)/infoPageSize);}
static HWND infoControl(InfoDialog& d,const wchar_t* cls,const wstring& title,int id,int x,int y,int w,int h,DWORD style=0,DWORD ex=0){
    HWND c=CreateWindowExW(ex,cls,title.c_str(),WS_CHILD|WS_VISIBLE|style,x,y,w,h,d.win,(HMENU)(INT_PTR)id,GetModuleHandleW(0),0);SendMessageW(c,WM_SETFONT,(WPARAM)a.font,TRUE);return c;
}
static wstring infoWindowText(HWND h){int n=GetWindowTextLengthW(h);std::vector<wchar_t> s(n+1);GetWindowTextW(h,s.data(),n+1);return trimInfo(s.data());}
static void addInfoOption(std::vector<wstring>& list,const wstring& value){if(value.empty())return;auto key=lower(value);if(std::none_of(list.begin(),list.end(),[&](const wstring& s){return lower(s)==key;}))list.push_back(value);}
static wstring infoOptionsPath(){const auto dir=settingsDirectory();return dir.empty()?wstring():dir+L"\\sample-options.csv";}
static bool legacyDemoBrand(const wstring& name){auto key=lower(name);return key==L"abb"||key==L"aaab"||key==L"aaaa"||key==L"bbb";}
static void loadInfoOptions(){try{auto path=infoOptionsPath();if(path.empty()||!exists(path))return;auto rows=parseInfoCSV(decodeInfoText(readText(path)));for(auto& row:rows)if(row.size()==2){if(row[0]==L"品牌"&&!legacyDemoBrand(row[1]))addInfoOption(brandOptions,row[1]);if(row[0]==L"种类")addInfoOption(kindOptions,row[1]);}}catch(...){} }
static void saveInfoOptions(){auto path=infoOptionsPath();if(path.empty())throw std::runtime_error(u8"无法保存品牌/种类清单。");wstring text;for(auto& s:brandOptions)text+=L"品牌,"+csvInfoQuote(s)+L"\r\n";for(auto& s:kindOptions)text+=L"种类,"+csvInfoQuote(s)+L"\r\n";writeText(path,"\xef\xbb\xbf"+utf8(text));}
static void collectInfo(InfoDialog& d){for(size_t i=0;i<d.edits.size();i++){auto& c=d.edits[i];auto& r=d.rows[d.page*infoPageSize+i];r.id=sampleId(infoWindowText(c.id));r.brand=infoWindowText(c.brand);r.kind=infoWindowText(c.kind);r.target=infoWindowText(c.target);}}
static void syncInfoExportButton(InfoDialog& d){EnableWindow(GetDlgItem(d.win,IDOK),!d.exporting||checked(d.confirm));}
static void invalidateInfoConfirmation(InfoDialog& d){if(d.confirm)SendMessageW(d.confirm,BM_SETCHECK,BST_UNCHECKED,0);syncInfoExportButton(d);}
static void validateInfoDialog(InfoDialog& d){collectInfo(d);validateSampleInfo(d.rows);if(d.exporting){orderedSampleInfo(a.series,d.rows);if(!checked(d.confirm))throw std::runtime_error(u8"请核对图像上的编号及对应内容，并勾选确认后导出。");}}
static void fillInfoCombo(HWND combo,const std::vector<wstring>& options,const wstring& value){SendMessageW(combo,CB_RESETCONTENT,0,0);for(auto& s:options)SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)s.c_str());SetWindowTextW(combo,value.c_str());}
static wstring infoRange(size_t i){if(i>=a.series.size())return L"选点后按编号核对";auto& s=a.series[i];if(s.circle.active())return L"圆心 ("+std::to_wstring(s.circle.x)+L", "+std::to_wstring(s.circle.y)+L")  半径 "+std::to_wstring(s.circle.radius);if(s.width*s.height==1)return L"("+std::to_wstring(s.x)+L", "+std::to_wstring(s.y)+L")";return L"("+std::to_wstring(s.x)+L","+std::to_wstring(s.y)+L")–("+std::to_wstring(s.x+s.width-1)+L","+std::to_wstring(s.y+s.height-1)+L")";}
static void buildInfoRows(InfoDialog& d){
    d.filtering=true;for(auto& c:d.edits)for(HWND h:{c.id,c.range,c.brand,c.kind,c.target,c.copy})if(h)DestroyWindow(h);d.edits.clear();
    d.page=std::min(d.page,infoPageCount(d)-1);
    const size_t first=d.page*infoPageSize;
    for(size_t i=first;i<std::min(d.rows.size(),first+infoPageSize);i++){
        auto& r=d.rows[i];InfoRowControls c;int y=208+int(i-first)*34,id=INFO_ROW+int(i)*10;
        c.id=infoControl(d,L"EDIT",r.id,id,16,y,75,27,ES_AUTOHSCROLL|WS_TABSTOP|(d.exporting?ES_READONLY:0),WS_EX_CLIENTEDGE);
        c.range=infoControl(d,L"STATIC",d.exporting?infoRange(i):L"待选点",0,100,y+3,190,26,SS_LEFT);
        c.brand=infoControl(d,WC_COMBOBOXW,L"",id+1,296,y,180,200,CBS_DROPDOWN|CBS_AUTOHSCROLL|WS_VSCROLL|WS_TABSTOP);
        c.kind=infoControl(d,WC_COMBOBOXW,L"",id+2,488,y,155,200,CBS_DROPDOWN|CBS_AUTOHSCROLL|WS_VSCROLL|WS_TABSTOP);
        c.target=infoControl(d,L"EDIT",r.target,id+3,655,y,120,27,ES_AUTOHSCROLL|WS_TABSTOP,WS_EX_CLIENTEDGE);
        c.copy=infoControl(d,L"BUTTON",L"复制上行",id+4,788,y,118,27,BS_PUSHBUTTON|WS_TABSTOP);EnableWindow(c.copy,i>0);
        for(HWND h:{c.id,c.target})SendMessageW(h,EM_LIMITTEXT,100,0);for(HWND h:{c.brand,c.kind})SendMessageW(h,CB_LIMITTEXT,100,0);
        fillInfoCombo(c.brand,d.brands,r.brand);fillInfoCombo(c.kind,d.kinds,r.kind);d.edits.push_back(c);
    }
    EnableWindow(GetDlgItem(d.win,INFO_ADD),!d.exporting&&d.rows.size()<MaxSelections);
    EnableWindow(GetDlgItem(d.win,INFO_REMOVE),!d.exporting&&d.rows.size()>1);
    EnableWindow(GetDlgItem(d.win,INFO_PREV),d.page>0);
    EnableWindow(GetDlgItem(d.win,INFO_NEXT),d.page+1<infoPageCount(d));
    SetWindowTextW(d.pageText,(std::to_wstring(d.page+1)+L" / "+std::to_wstring(infoPageCount(d))+
                   L" 页 · "+std::to_wstring(d.rows.size())+L" 个样本").c_str());
    d.filtering=false;syncInfoExportButton(d);InvalidateRect(d.win,0,TRUE);
}
static void filterInfoCombo(InfoDialog& d,HWND combo,bool brand){
    if(d.filtering)return;d.filtering=true;int n=GetWindowTextLengthW(combo);std::vector<wchar_t> buffer(n+1);GetWindowTextW(combo,buffer.data(),n+1);wstring value=buffer.data();
    DWORD sel=(DWORD)SendMessageW(combo,CB_GETEDITSEL,0,0);auto matches=filterInfoOptions(brand?d.brands:d.kinds,value);
    SendMessageW(combo,CB_RESETCONTENT,0,0);for(auto& s:matches)SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)s.c_str());
    SetWindowTextW(combo,value.c_str());if(IsWindowVisible(combo))SendMessageW(combo,CB_SHOWDROPDOWN,!matches.empty(),0);SetWindowTextW(combo,value.c_str());SendMessageW(combo,CB_SETEDITSEL,0,MAKELPARAM(LOWORD(sel),HIWORD(sel)));d.filtering=false;
}
static void loadRowsIntoInfo(InfoDialog& d,const std::vector<SampleInfo>& rows,const wstring& path){
    auto updated=d.rows;
    if(d.exporting){for(auto& current:updated){auto it=std::find_if(rows.begin(),rows.end(),[&](const SampleInfo& r){return r.id==current.id;});if(it==rows.end())throw std::runtime_error(u8"对应表缺少当前样本："+utf8(current.id));current=*it;}}
    else updated=rows;
    d.rows=updated;d.page=0;d.source=path;d.fromFile=true;for(auto& r:rows){addInfoOption(d.brands,r.brand);addInfoOption(d.kinds,r.kind);}SetWindowTextW(d.sourceText,(L"对应表："+path).c_str());
    SendMessageW(GetDlgItem(d.win,INFO_MANUAL),BM_SETCHECK,BST_UNCHECKED,0);SendMessageW(GetDlgItem(d.win,INFO_LOAD),BM_SETCHECK,BST_CHECKED,0);buildInfoRows(d);invalidateInfoConfirmation(d);
}
static void paintInfoPreview(HDC dc){
    RECT box={728,10,906,158};fill(dc,box,RGB(23,33,47));if(!a.loaded||a.rotated.pixels.empty()){text(dc,box,L"可先准备对应表",RGB(200,211,225),a.small,DT_CENTER|DT_VCENTER|DT_SINGLELINE);return;}
    const auto& img=a.rotated;
    double f=std::min(174./img.width,144./img.height);int w=std::max(1,int(img.width*f)),h=std::max(1,int(img.height*f)),x=728+(178-w)/2,y=10+(148-h)/2;
    BITMAPINFO bi={};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=img.width;bi.bmiHeader.biHeight=-img.height;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    StretchDIBits(dc,x,y,w,h,0,0,img.width,img.height,img.pixels.data(),&bi,DIB_RGB_COLORS,SRCCOPY);
    const int saved=SaveDC(dc);
    IntersectClipRect(dc,box.left,box.top,box.right,box.bottom);
    for(size_t i=0;i<a.series.size();i++)
        selectionMark(dc,{x,y,x+w,y+h},a.rotation,a.series[i],COLORS[i],sampleId(a.series[i].label),true);
    if(saved)RestoreDC(dc,saved);
}
static LRESULT CALLBACK infoProc(HWND win,UINT msg,WPARAM wp,LPARAM lp){
    auto d=(InfoDialog*)GetWindowLongPtrW(win,GWLP_USERDATA);if(msg==WM_NCCREATE){d=(InfoDialog*)((CREATESTRUCTW*)lp)->lpCreateParams;d->win=win;SetWindowLongPtrW(win,GWLP_USERDATA,(LONG_PTR)d);}if(!d)return DefWindowProcW(win,msg,wp,lp);
    switch(msg){
    case WM_CREATE:{
        infoControl(*d,L"STATIC",d->exporting?L"导出前填写或读取样本信息，并核对编号位置":L"提前准备样本对应表（最多 20 个点 / ROI）",0,16,14,700,26);
        // Make the export source file explicit (paired RAW / REFLECTANCE confusion guard).
        {wstring src=a.loaded?(L"导出数据源："+(scaled()?basename(a.refD.dataPath):basename(a.d.dataPath))+(scaled()?L"（反射率）":L"（RAW 原始值）")):wstring(L"尚未打开图像，可先填写并保存对应表。");
        if(a.loaded&&!a.refD.dataPath.empty()&&a.refD.dataPath!=a.d.dataPath)src+=L"　·　底图为："+basename(a.d.dataPath);
        infoControl(*d,L"STATIC",src,0,16,43,700,25,SS_PATHELLIPSIS);}
        infoControl(*d,L"BUTTON",L"手动填写",INFO_MANUAL,16,76,150,27,BS_AUTORADIOBUTTON|WS_TABSTOP|WS_GROUP);infoControl(*d,L"BUTTON",L"读取对应表…",INFO_LOAD,175,76,170,27,BS_AUTORADIOBUTTON|WS_TABSTOP);
        SendMessageW(GetDlgItem(win,d->fromFile?INFO_LOAD:INFO_MANUAL),BM_SETCHECK,BST_CHECKED,0);
        infoControl(*d,L"BUTTON",L"保存对应表…",INFO_SAVE,362,76,140,28,BS_PUSHBUTTON|WS_TABSTOP);
        infoControl(*d,L"BUTTON",L"添加一行",INFO_ADD,16,115,110,28,BS_PUSHBUTTON|WS_TABSTOP);infoControl(*d,L"BUTTON",L"删除末行",INFO_REMOVE,137,115,110,28,BS_PUSHBUTTON|WS_TABSTOP);
        infoControl(*d,L"BUTTON",L"上一页",INFO_PREV,266,115,78,28,BS_PUSHBUTTON|WS_TABSTOP);
        infoControl(*d,L"BUTTON",L"下一页",INFO_NEXT,353,115,78,28,BS_PUSHBUTTON|WS_TABSTOP);
        d->pageText=infoControl(*d,L"STATIC",L"",0,445,120,220,23);
        d->sourceText=infoControl(*d,L"STATIC",d->source.empty()?L"对应表：尚未读取（当前内容可保存复用）":L"对应表："+d->source,0,16,159,890,25,SS_PATHELLIPSIS);
        const wchar_t* heads[]={L"样本编号",L"原图坐标 / 范围",L"品牌（输入筛选）",L"种类（输入筛选）",L"目标值",L"快捷填写"};int xs[]={16,100,296,488,655,788};int ws[]={75,190,180,155,120,118};for(int i=0;i<6;i++)infoControl(*d,L"STATIC",heads[i],0,xs[i],187,ws[i],22);
        infoControl(*d,L"STATIC",L"品牌 / 种类按开头筛选，忽略字母大小写；也可输入新名称。目标值暂不设定单位。",0,16,421,890,24);
        d->remember=infoControl(*d,L"BUTTON",L"记住本次品牌和种类，供以后选择",INFO_REMEMBER,16,451,500,26,BS_AUTOCHECKBOX|WS_TABSTOP);SendMessageW(d->remember,BM_SETCHECK,rememberInfoOptions?BST_CHECKED:BST_UNCHECKED,0);
        d->confirm=infoControl(*d,L"BUTTON",L"已核对当前图像、样本编号及对应内容",INFO_CONFIRM,16,483,650,28,BS_AUTOCHECKBOX|WS_TABSTOP);ShowWindow(d->confirm,d->exporting?SW_SHOW:SW_HIDE);
        infoControl(*d,L"BUTTON",d->exporting?L"确认并导出…":L"应用到本次会话",IDOK,620,525,165,32,BS_DEFPUSHBUTTON|WS_TABSTOP);infoControl(*d,L"BUTTON",L"取消",IDCANCEL,798,525,108,32,BS_PUSHBUTTON|WS_TABSTOP);buildInfoRows(*d);return 0;}
    case WM_COMMAND:{int id=LOWORD(wp),code=HIWORD(wp);try{
        if(id==IDCANCEL){DestroyWindow(win);return 0;}
        if(id==INFO_CONFIRM&&code==BN_CLICKED){syncInfoExportButton(*d);return 0;}
        if(id==INFO_MANUAL){d->fromFile=false;invalidateInfoConfirmation(*d);return 0;}
        if(id==INFO_LOAD){wstring path;if(fileDialog(path,false,L"样本对应表 CSV\0*.csv\0",L"csv",L"",win))loadRowsIntoInfo(*d,loadSampleInfo(path),path);SendMessageW(GetDlgItem(win,INFO_LOAD),BM_SETCHECK,d->fromFile?BST_CHECKED:BST_UNCHECKED,0);SendMessageW(GetDlgItem(win,INFO_MANUAL),BM_SETCHECK,d->fromFile?BST_UNCHECKED:BST_CHECKED,0);SetActiveWindow(win);return 0;}
        if(id==INFO_SAVE){collectInfo(*d);validateSampleInfo(d->rows);wstring path;if(fileDialog(path,true,L"样本对应表 CSV\0*.csv\0",L"csv",L"样本对应表.csv",win)){saveSampleInfo(path,d->rows);SetWindowTextW(d->sourceText,(L"已保存对应表："+path).c_str());}SetActiveWindow(win);return 0;}
        if(id==INFO_PREV||id==INFO_NEXT){
            collectInfo(*d);
            if(id==INFO_PREV&&d->page>0)--d->page;
            if(id==INFO_NEXT&&d->page+1<infoPageCount(*d))++d->page;
            buildInfoRows(*d);
            return 0;
        }
        if(id==INFO_ADD||id==INFO_REMOVE){
            if(d->exporting)return 0;
            collectInfo(*d);
            if(id==INFO_ADD&&d->rows.size()<MaxSelections){
                int n=1;while(std::any_of(d->rows.begin(),d->rows.end(),[&](const SampleInfo& r){return r.id==L"P"+std::to_wstring(n);}))++n;
                d->rows.push_back({L"P"+std::to_wstring(n),L"",L"",L""});
                d->page=infoPageCount(*d)-1;
            }else if(id==INFO_REMOVE&&d->rows.size()>1)d->rows.pop_back();
            buildInfoRows(*d);
            return 0;
        }
        if(id==IDOK){validateInfoDialog(*d);
            savedSampleRows=d->rows;savedSamplePath=d->fromFile?d->source:L"";rememberInfoOptions=checked(d->remember);
            if(rememberInfoOptions){for(auto& r:d->rows){addInfoOption(brandOptions,r.brand);addInfoOption(kindOptions,r.kind);}try{saveInfoOptions();}catch(const std::exception& e){MessageBoxW(win,wide(e.what()).c_str(),L"内容已应用；清单未能保存",MB_OK|MB_ICONWARNING);}}
            d->accepted=true;DestroyWindow(win);return 0;}
        if(id>=INFO_ROW&&id<INFO_ROW+int(MaxSelections)*10){size_t i=(id-INFO_ROW)/10;int part=(id-INFO_ROW)%10;
            const size_t first=d->page*infoPageSize;
            if(d->filtering||i<first||i>=first+d->edits.size())return 0;
            if(part==4&&code==BN_CLICKED&&i>0){collectInfo(*d);d->rows[i].brand=d->rows[i-1].brand;d->rows[i].kind=d->rows[i-1].kind;d->rows[i].target=d->rows[i-1].target;buildInfoRows(*d);invalidateInfoConfirmation(*d);}
            if((part==1||part==2)&&code==CBN_EDITCHANGE){filterInfoCombo(*d,(HWND)lp,part==1);invalidateInfoConfirmation(*d);}
            if(!d->filtering&&(code==EN_CHANGE||code==CBN_SELCHANGE))invalidateInfoConfirmation(*d);
        }
    }catch(const std::exception& e){if(id==INFO_LOAD){SendMessageW(GetDlgItem(win,INFO_LOAD),BM_SETCHECK,d->fromFile?BST_CHECKED:BST_UNCHECKED,0);SendMessageW(GetDlgItem(win,INFO_MANUAL),BM_SETCHECK,d->fromFile?BST_UNCHECKED:BST_CHECKED,0);}MessageBoxW(win,wide(e.what()).c_str(),L"请检查样本信息",MB_OK|MB_ICONWARNING);}return 0;}
    case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(win,&ps);paintInfoPreview(dc);EndPaint(win,&ps);return 0;}
    case WM_CTLCOLORSTATIC:{SetTextColor((HDC)wp,INK);SetBkColor((HDC)wp,BG);return (LRESULT)a.bg;}
    case WM_CLOSE:DestroyWindow(win);return 0;
    }return DefWindowProcW(win,msg,wp,lp);
}
static HWND createInfoWindow(InfoDialog& d){
    WNDCLASSEXW c={};c.cbSize=sizeof c;c.hInstance=GetModuleHandleW(0);c.hCursor=LoadCursorW(0,IDC_ARROW);c.hbrBackground=a.bg;c.lpfnWndProc=infoProc;c.lpszClassName=L"HSILite.SampleInfo";RegisterClassExW(&c);
    RECT r={0,0,924,577};AdjustWindowRectEx(&r,WS_CAPTION|WS_SYSMENU|WS_POPUP,FALSE,WS_EX_DLGMODALFRAME);RECT owner;GetWindowRect(a.win,&owner);
    RECT work;SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);int w=r.right-r.left,h=r.bottom-r.top,x=std::max(work.left,std::min(work.right-w,owner.left+(owner.right-owner.left-w)/2)),y=std::max(work.top,std::min(work.bottom-h,owner.top+(owner.bottom-owner.top-h)/2));
    return CreateWindowExW(WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT,c.lpszClassName,d.exporting?L"V3.12.0 · 样本信息与导出确认":L"V3.12.0 · 样本对应表",WS_CAPTION|WS_SYSMENU|WS_POPUP,x,y,w,h,a.win,0,c.hInstance,&d);
}
static InfoDialog makeInfoDialog(bool exporting){
    InfoDialog d;d.exporting=exporting;d.source=savedSamplePath;d.fromFile=!d.source.empty();d.brands=brandOptions;d.kinds=kindOptions;
    if(exporting){for(auto& s:a.series){wstring id=sampleId(s.label);auto it=std::find_if(savedSampleRows.begin(),savedSampleRows.end(),[&](const SampleInfo& r){return r.id==id;});d.rows.push_back(it==savedSampleRows.end()?SampleInfo{id,L"",L"",L""}:*it);}}
    else {d.rows=savedSampleRows;if(d.rows.empty()){for(auto& s:a.series)d.rows.push_back({sampleId(s.label),L"",L"",L""});if(d.rows.empty())d.rows.push_back({L"P1",L"",L"",L""});}}
    for(auto& r:savedSampleRows){addInfoOption(d.brands,r.brand);addInfoOption(d.kinds,r.kind);}return d;
}
static bool editSampleInfo(bool exporting){
    InfoDialog d=makeInfoDialog(exporting);HWND win=createInfoWindow(d);if(!win){errorBox(L"无法创建样本信息窗口。");return false;}
    EnableWindow(a.win,FALSE);ShowWindow(win,SW_SHOW);SetForegroundWindow(win);if(!d.edits.empty())SetFocus(exporting?d.edits[0].brand:d.edits[0].id);
    MSG msg;while(IsWindow(win)&&GetMessageW(&msg,0,0,0)>0){
        if(msg.message==WM_KEYDOWN&&(msg.wParam==VK_RETURN||msg.wParam==VK_ESCAPE)){
            HWND focus=GetFocus(),combo=focus;wchar_t cls[40]={};GetClassNameW(combo,cls,40);if(wcscmp(cls,WC_COMBOBOXW)!=0)combo=GetParent(focus);
            GetClassNameW(combo,cls,40);if(wcscmp(cls,WC_COMBOBOXW)==0&&SendMessageW(combo,CB_GETDROPPEDSTATE,0,0)){
                if(msg.wParam==VK_RETURN){int index=(int)SendMessageW(combo,CB_GETCURSEL,0,0);if(index<0&&SendMessageW(combo,CB_GETCOUNT,0,0)>0)index=0;if(index>=0)SendMessageW(combo,CB_SETCURSEL,index,0);invalidateInfoConfirmation(d);}SendMessageW(combo,CB_SHOWDROPDOWN,FALSE,0);continue;
            }
        }
        if(!IsDialogMessageW(win,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}}
    EnableWindow(a.win,TRUE);SetActiveWindow(a.win);return d.accepted;
}
