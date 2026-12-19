// Native sample editor; included by app.cpp after its file-dialog helpers.
#include "sample_info.h"
#include "sample_contents.h"
struct InfoRowControls {HWND id=0,range=0,label=0,brand=0,kind=0,content=0,copy=0,tube=0;};
struct InfoDialog {
    HWND win=0,sourceText=0,confirm=0,remember=0,pageText=0;bool exporting=false,accepted=false,filtering=false,fromFile=false;
    size_t page=0;
    int rowStep=28;
    LabelFormat labelFormat=LabelFormat::Name;
    wstring source;std::vector<SampleInfo> rows,allRows;std::vector<InfoRowControls> edits,pool;
    std::vector<wstring> brands,kinds;
};

static wstring savedSamplePath;
static LabelFormat savedLabelFormat=LabelFormat::Name;
static const std::vector<wstring> flourBrands={
    L"金龙鱼",L"新良（纯享系列）",L"中粮福临门",L"舒可曼",L"金像牌",L"北大荒亲民（有机线）",
    L"金沙河",L"品品好",L"五得利",L"维良",L"中裕",L"陈克明",L"雪健",
    L"展艺",L"百钻",L"梨花",L"王后",L"山东发达",L"河套",L"白燕",L"白玉兰",L"想念",L"香满园"
};
static std::vector<wstring> brandOptions=flourBrands;
static std::vector<wstring> kindOptions={L"低筋",L"中筋",L"高筋"};
static bool rememberInfoOptions=true;
enum { INFO_MANUAL=2101,INFO_LOAD,INFO_SAVE,INFO_ADD,INFO_REMOVE,INFO_CONFIRM,INFO_REMEMBER,INFO_PREV,INFO_NEXT,INFO_LABEL_FORMAT,
       INFO_HEADING,INFO_DATASOURCE,INFO_PAGE_TEXT,INFO_MAP_SOURCE,INFO_ROW=2200 };
static const size_t infoPageSize=10;
static const int infoRowsTop=208;
static const UINT_PTR infoWarmTimer=902;
static HWND cachedInfoWindow=nullptr;
static std::vector<InfoRowControls> cachedInfoRows;
static int cachedRowStep=28;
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
static void collectInfo(InfoDialog& d){
    for(size_t i=0;i<d.edits.size();i++){
        const auto& c=d.edits[i];auto& r=d.rows[d.page*infoPageSize+i];
        r.id=sampleId(infoWindowText(c.id));r.brand=infoWindowText(c.brand);
        r.kind=infoWindowText(c.kind);r.content=infoWindowText(c.content);r.tube=infoWindowText(c.tube);
        if(!r.bag.empty()&&!matchesFlourLabel(r))r.bag.clear();
    }
}
static void syncInfoExportButton(InfoDialog& d){EnableWindow(GetDlgItem(d.win,IDOK),!d.exporting||checked(d.confirm));}
static void invalidateInfoConfirmation(InfoDialog& d){if(d.confirm)SendMessageW(d.confirm,BM_SETCHECK,BST_UNCHECKED,0);syncInfoExportButton(d);}
static void validateInfoDialog(InfoDialog& d){collectInfo(d);validateSampleInfo(d.rows);if(d.exporting){orderedSampleInfo(a.series,d.rows);if(!checked(d.confirm))throw std::runtime_error(u8"请核对图像上的编号及对应内容，并勾选确认后导出。");}}
static void fillInfoCombo(HWND combo,const std::vector<wstring>& options,const wstring& value){SendMessageW(combo,CB_RESETCONTENT,0,0);for(auto& s:options)SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)s.c_str());SetWindowTextW(combo,value.c_str());}
static void fillFlourCombo(HWND combo,const wstring& query={},const wstring& selectedBag={}) {
    const auto prefix=lower(query);
    SendMessageW(combo,CB_RESETCONTENT,0,0);
    const auto& labels=flourLabels();
    for(size_t i=0;i<labels.size();++i){
        const auto& label=labels[i];
        if(lower(label.bag).find(prefix)!=0&&
           lower(flourLabelText(label,LabelFormat::Name)).find(prefix)!=0)continue;
        const auto item=SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)label.bag);
        if(item>=0)SendMessageW(combo,CB_SETITEMDATA,item,i);
        if(item>=0&&selectedBag==label.bag)SendMessageW(combo,CB_SETCURSEL,item,0);
    }
    if(selectedBag.empty())SetWindowTextW(combo,query.c_str());
}
static void selectFlourLabel(InfoDialog& d,size_t index) {
    auto& edit=d.edits[index];
    const int item=selection(edit.label);
    if(item<0)return;
    const auto pos=static_cast<size_t>(SendMessageW(edit.label,CB_GETITEMDATA,item,0));
    if(pos>=flourLabels().size())return;
    const auto& label=flourLabels()[pos];
    d.filtering=true;
    d.rows[d.page*infoPageSize+index].bag=label.bag;
    SetWindowTextW(edit.brand,label.brand);
    SetWindowTextW(edit.kind,label.kind);
    d.filtering=false;
    invalidateInfoConfirmation(d);
}
static wstring infoRange(size_t i){if(i>=a.series.size())return L"选点后按编号核对";auto& s=a.series[i];if(s.circle.active())return L"圆心 ("+std::to_wstring(s.circle.x)+L", "+std::to_wstring(s.circle.y)+L")  半径 "+std::to_wstring(s.circle.radius);if(s.width*s.height==1)return L"("+std::to_wstring(s.x)+L", "+std::to_wstring(s.y)+L")";return L"("+std::to_wstring(s.x)+L","+std::to_wstring(s.y)+L")–("+std::to_wstring(s.x+s.width-1)+L","+std::to_wstring(s.y+s.height-1)+L")";}
static void addInfoRowControls(InfoDialog& d) {
    const int y=infoRowsTop+int(d.pool.size())*d.rowStep,cellHeight=d.rowStep-2;
    const DWORD entry=ES_AUTOHSCROLL|WS_TABSTOP;
    const DWORD picker=CBS_DROPDOWN|CBS_AUTOHSCROLL|WS_VSCROLL|WS_TABSTOP;
    InfoRowControls c;
    c.id=infoControl(d,L"EDIT",L"",0,16,y,65,cellHeight,entry,WS_EX_CLIENTEDGE);
    c.range=infoControl(d,L"STATIC",L"",0,90,y+3,140,cellHeight-2,SS_LEFT|SS_ENDELLIPSIS);
    c.tube=infoControl(d,L"EDIT",L"",0,235,y,92,cellHeight,entry,WS_EX_CLIENTEDGE);
    c.label=infoControl(d,WC_COMBOBOXW,L"",0,336,y,72,200,picker);
    c.brand=infoControl(d,WC_COMBOBOXW,L"",0,417,y,143,200,picker);
    c.kind=infoControl(d,WC_COMBOBOXW,L"",0,569,y,87,200,picker);
    c.content=infoControl(d,WC_COMBOBOXW,L"",0,665,y,137,220,picker);
    c.copy=infoControl(d,L"BUTTON",L"复制上行",0,811,y,95,cellHeight,BS_PUSHBUTTON|WS_TABSTOP);
    for(HWND h:{c.id,c.tube})SendMessageW(h,EM_LIMITTEXT,100,0);
    for(HWND h:{c.label,c.brand,c.kind,c.content})SendMessageW(h,CB_LIMITTEXT,100,0);
    SendMessageW(c.brand,CB_SETDROPPEDWIDTH,270,0);
    SendMessageW(c.content,CB_SETDROPPEDWIDTH,193,0);
    d.pool.push_back(c);
}
static void buildInfoRows(InfoDialog& d){
    d.filtering=true;
    d.edits.clear();
    d.page=std::min(d.page,infoPageCount(d)-1);
    const size_t first=d.page*infoPageSize;
    const size_t count=std::min(d.rows.size()-first,infoPageSize);
    while(d.pool.size()<count)addInfoRowControls(d);
    for(size_t slot=0;slot<d.pool.size();++slot){
        const auto& c=d.pool[slot];
        const int visible=slot<count?SW_SHOWNA:SW_HIDE;
        for(HWND h:{c.id,c.range,c.tube,c.label,c.brand,c.kind,c.content,c.copy}){
            if(bool(GetWindowLongW(h,GWL_STYLE)&WS_VISIBLE)!=(slot<count))ShowWindow(h,visible);
        }
        if(slot>=count)continue;
        const size_t i=first+slot;
        const auto& r=d.rows[i];
        const int id=INFO_ROW+int(i)*10;
        const HWND numbered[]={c.id,c.brand,c.kind,c.content,c.copy,c.label,c.tube};
        for(int part=0;part<7;++part)SetWindowLongPtrW(numbered[part],GWLP_ID,id+part);
        SendMessageW(c.id,EM_SETREADONLY,d.exporting,0);
        EnableWindow(c.copy,i>0);
        for(HWND combo:{c.label,c.brand,c.kind,c.content}){
            if(SendMessageW(combo,CB_GETCOUNT,0,0)>0)SendMessageW(combo,CB_RESETCONTENT,0,0);
        }
        SetWindowTextW(c.id,r.id.c_str());SetWindowTextW(c.tube,r.tube.c_str());
        SetWindowTextW(c.range,d.exporting?infoRange(i).c_str():L"待选点");
        SetWindowTextW(c.label,r.bag.c_str());SetWindowTextW(c.content,r.content.c_str());
        SetWindowTextW(c.brand,r.brand.c_str());SetWindowTextW(c.kind,r.kind.c_str());
        d.edits.push_back(c);
    }
    EnableWindow(GetDlgItem(d.win,INFO_ADD),!d.exporting&&d.rows.size()<MaxSelections);
    EnableWindow(GetDlgItem(d.win,INFO_REMOVE),!d.exporting&&d.rows.size()>1);
    EnableWindow(GetDlgItem(d.win,INFO_PREV),d.page>0);
    EnableWindow(GetDlgItem(d.win,INFO_NEXT),d.page+1<infoPageCount(d));
    SetWindowTextW(d.pageText,(std::to_wstring(d.page+1)+L" / "+std::to_wstring(infoPageCount(d))+
                   L" 页 · "+std::to_wstring(d.rows.size())+L" 个样本").c_str());
    d.filtering=false;syncInfoExportButton(d);
}
static void filterInfoCombo(InfoDialog& d,HWND combo,const std::vector<wstring>& options){
    if(d.filtering)return;d.filtering=true;int n=GetWindowTextLengthW(combo);std::vector<wchar_t> buffer(n+1);GetWindowTextW(combo,buffer.data(),n+1);wstring value=buffer.data();
    DWORD sel=(DWORD)SendMessageW(combo,CB_GETEDITSEL,0,0);auto matches=filterInfoOptions(options,value);
    SendMessageW(combo,CB_RESETCONTENT,0,0);for(auto& s:matches)SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)s.c_str());
    SetWindowTextW(combo,value.c_str());if(IsWindowVisible(combo))SendMessageW(combo,CB_SHOWDROPDOWN,!matches.empty(),0);SetWindowTextW(combo,value.c_str());SendMessageW(combo,CB_SETEDITSEL,0,MAKELPARAM(LOWORD(sel),HIWORD(sel)));d.filtering=false;
}
// An export only edits the selected IDs. Preserve other plate rows for
// subsequent views with more occupied wells.
static std::vector<SampleInfo> sessionRows(const InfoDialog& d){
    if(!d.exporting)return d.rows;
    auto merged=d.allRows;
    for(const auto& row:d.rows){
        auto it=std::find_if(merged.begin(),merged.end(),[&](const SampleInfo& old){return old.id==row.id;});
        if(it!=merged.end())*it=row;
        else merged.push_back(row);
    }
    return merged.size()<=MaxSelections?merged:d.rows;
}
static void loadRowsIntoInfo(InfoDialog& d,const std::vector<SampleInfo>& rows,const wstring& path){
    auto updated=d.rows;
    if(d.exporting){for(auto& current:updated){auto it=std::find_if(rows.begin(),rows.end(),[&](const SampleInfo& r){return r.id==current.id;});if(it==rows.end())throw std::runtime_error(u8"对应表缺少当前样本："+utf8(current.id));current=*it;}}
    else updated=rows;
    d.allRows=rows;d.rows=updated;d.page=0;d.source=path;d.fromFile=true;for(auto& r:rows){addInfoOption(d.brands,r.brand);addInfoOption(d.kinds,r.kind);}SetWindowTextW(d.sourceText,(L"对应表："+path).c_str());
    SendMessageW(GetDlgItem(d.win,INFO_MANUAL),BM_SETCHECK,BST_UNCHECKED,0);SendMessageW(GetDlgItem(d.win,INFO_LOAD),BM_SETCHECK,BST_CHECKED,0);buildInfoRows(d);invalidateInfoConfirmation(d);
}
static void paintInfoPreview(HDC dc){
    const auto& img=viewImage();
    RECT box={728,10,906,158};fill(dc,box,RGB(23,33,47));if(!a.loaded||img.pixels.empty()){text(dc,box,L"可先准备对应表",RGB(200,211,225),a.small,DT_CENTER|DT_VCENTER|DT_SINGLELINE);return;}
    double f=std::min(174./img.width,144./img.height);int w=std::max(1,int(img.width*f)),h=std::max(1,int(img.height*f)),x=728+(178-w)/2,y=10+(148-h)/2;
    BITMAPINFO bi={};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=img.width;bi.bmiHeader.biHeight=-img.height;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    StretchDIBits(dc,x,y,w,h,0,0,img.width,img.height,img.pixels.data(),&bi,DIB_RGB_COLORS,SRCCOPY);
    const int saved=SaveDC(dc);
    IntersectClipRect(dc,box.left,box.top,box.right,box.bottom);
    for(size_t i=0;i<a.series.size();i++)
        selectionMark(dc,{x,y,x+w,y+h},a.rotation,a.series[i],COLORS[i],sampleId(a.series[i].label),true,i<a.plateCount);
    if(saved)RestoreDC(dc,saved);
}
static const wchar_t* infoTitle(bool exporting){
    return exporting?L"V4.1.0 · 样本信息与导出确认":L"V4.1.0 · 样本对应表";
}
static void bindInfoSession(InfoDialog& d){
    const HWND win=d.win;
    d.pageText=GetDlgItem(win,INFO_PAGE_TEXT);d.sourceText=GetDlgItem(win,INFO_MAP_SOURCE);
    d.remember=GetDlgItem(win,INFO_REMEMBER);d.confirm=GetDlgItem(win,INFO_CONFIRM);
    SetWindowTextW(win,infoTitle(d.exporting));
    SetDlgItemTextW(win,INFO_HEADING,d.exporting?L"导出前填写或读取样本信息，并核对编号位置":L"提前准备样本对应表（最多 20 个点 / ROI）");
    wstring source=L"尚未打开图像，可先填写并保存对应表。";
    if(a.loaded)source=L"导出数据源："+(scaled()?basename(a.refD.dataPath):basename(a.d.dataPath))+(scaled()?L"（反射率）":L"（RAW 原始值）");
    if(a.loaded&&!a.refD.dataPath.empty()&&a.refD.dataPath!=a.d.dataPath)source+=L"　·　底图为："+basename(a.d.dataPath);
    SetDlgItemTextW(win,INFO_DATASOURCE,source.c_str());
    SetWindowTextW(d.sourceText,d.source.empty()?L"对应表：尚未读取（当前内容可保存复用）":(L"对应表："+d.source).c_str());
    CheckRadioButton(win,INFO_MANUAL,INFO_LOAD,d.fromFile?INFO_LOAD:INFO_MANUAL);
    SendMessageW(GetDlgItem(win,INFO_LABEL_FORMAT),CB_SETCURSEL,int(d.labelFormat),0);
    SendMessageW(d.remember,BM_SETCHECK,rememberInfoOptions?BST_CHECKED:BST_UNCHECKED,0);
    SendMessageW(d.confirm,BM_SETCHECK,BST_UNCHECKED,0);
    ShowWindow(d.confirm,d.exporting?SW_SHOWNA:SW_HIDE);
    SetDlgItemTextW(win,IDOK,d.exporting?L"确认并导出…":L"应用到本次会话");
    buildInfoRows(d);
    InvalidateRect(win,nullptr,TRUE);
}
static void closeInfoSession(InfoDialog& d){
    const HWND win=d.win;
    if(!win)return;
    if(win==cachedInfoWindow){
        SetWindowLongPtrW(win,GWLP_USERDATA,0);
        ShowWindow(win,SW_HIDE);
        cachedInfoRows=std::move(d.pool);
    }else DestroyWindow(win);
    d.win=nullptr;
}
static LRESULT CALLBACK infoProc(HWND win,UINT msg,WPARAM wp,LPARAM lp){
    auto d=(InfoDialog*)GetWindowLongPtrW(win,GWLP_USERDATA);if(msg==WM_NCCREATE){d=(InfoDialog*)((CREATESTRUCTW*)lp)->lpCreateParams;d->win=win;SetWindowLongPtrW(win,GWLP_USERDATA,(LONG_PTR)d);}if(!d)return DefWindowProcW(win,msg,wp,lp);
    switch(msg){
    case WM_CREATE:{
        infoControl(*d,L"STATIC",L"",INFO_HEADING,16,14,700,26);
        infoControl(*d,L"STATIC",L"",INFO_DATASOURCE,16,43,700,25,SS_PATHELLIPSIS);
        infoControl(*d,L"BUTTON",L"手动填写",INFO_MANUAL,16,76,150,27,BS_AUTORADIOBUTTON|WS_TABSTOP|WS_GROUP);infoControl(*d,L"BUTTON",L"读取对应表…",INFO_LOAD,175,76,170,27,BS_AUTORADIOBUTTON|WS_TABSTOP);
        infoControl(*d,L"BUTTON",L"保存对应表…",INFO_SAVE,362,76,140,28,BS_PUSHBUTTON|WS_TABSTOP);
        infoControl(*d,L"BUTTON",L"添加一行",INFO_ADD,16,115,110,28,BS_PUSHBUTTON|WS_TABSTOP);infoControl(*d,L"BUTTON",L"删除末行",INFO_REMOVE,137,115,110,28,BS_PUSHBUTTON|WS_TABSTOP);
        infoControl(*d,L"BUTTON",L"上一页",INFO_PREV,266,115,78,28,BS_PUSHBUTTON|WS_TABSTOP);
        infoControl(*d,L"BUTTON",L"下一页",INFO_NEXT,353,115,78,28,BS_PUSHBUTTON|WS_TABSTOP);
        infoControl(*d,L"STATIC",L"",INFO_PAGE_TEXT,445,120,220,23);
        infoControl(*d,L"STATIC",L"",INFO_MAP_SOURCE,16,159,570,25,SS_PATHELLIPSIS);
        infoControl(*d,L"STATIC",L"图例格式",0,595,159,70,25);
        HWND format=infoControl(*d,WC_COMBOBOXW,L"",INFO_LABEL_FORMAT,665,154,241,120,CBS_DROPDOWNLIST|WS_TABSTOP);
        for(auto title:{L"品牌 + 筋度",L"袋号 + 品牌 + 筋度",L"仅袋号"})SendMessageW(format,CB_ADDSTRING,0,(LPARAM)title);
        const wchar_t* heads[]={L"样本编号",L"原图坐标 / 范围",L"管编号",L"袋号",L"品牌",L"槽位筋度",L"内容",L"快捷填写"};
        const int xs[]={16,90,235,336,417,569,665,811},ws[]={70,140,92,72,143,87,137,95};
        for(int i=0;i<8;i++)infoControl(*d,L"STATIC",heads[i],0,xs[i],187,ws[i],22);
        const int footer=infoRowsTop+int(infoPageSize)*d->rowStep+4;
        infoControl(*d,L"STATIC",L"选择袋号可带出品牌与槽位筋度。内容可下拉筛选，也可手填。",0,16,footer,890,22);
        infoControl(*d,L"BUTTON",L"记住本次品牌和槽位筋度，供以后选择",INFO_REMEMBER,16,footer+23,500,24,BS_AUTOCHECKBOX|WS_TABSTOP);
        infoControl(*d,L"BUTTON",L"已核对当前图像、样本编号及对应内容",INFO_CONFIRM,16,footer+48,590,30,BS_AUTOCHECKBOX|WS_TABSTOP);
        infoControl(*d,L"BUTTON",L"",IDOK,620,footer+47,165,32,BS_DEFPUSHBUTTON|WS_TABSTOP);
        infoControl(*d,L"BUTTON",L"取消",IDCANCEL,798,footer+47,108,32,BS_PUSHBUTTON|WS_TABSTOP);
        bindInfoSession(*d);return 0;}
    case WM_COMMAND:{int id=LOWORD(wp),code=HIWORD(wp);try{
        if(id==IDCANCEL){closeInfoSession(*d);return 0;}
        if(id==INFO_CONFIRM&&code==BN_CLICKED){syncInfoExportButton(*d);return 0;}
        if(id==INFO_MANUAL){d->fromFile=false;invalidateInfoConfirmation(*d);return 0;}
        if(id==INFO_LOAD){wstring path;if(fileDialog(path,false,L"样本对应表 CSV\0*.csv\0",L"csv",L"",win))loadRowsIntoInfo(*d,loadSampleInfo(path),path);SendMessageW(GetDlgItem(win,INFO_LOAD),BM_SETCHECK,d->fromFile?BST_CHECKED:BST_UNCHECKED,0);SendMessageW(GetDlgItem(win,INFO_MANUAL),BM_SETCHECK,d->fromFile?BST_UNCHECKED:BST_CHECKED,0);SetActiveWindow(win);return 0;}
        if(id==INFO_SAVE){collectInfo(*d);validateSampleInfo(d->rows);wstring path;if(fileDialog(path,true,L"样本对应表 CSV\0*.csv\0",L"csv",L"样本对应表.csv",win)){saveSampleInfo(path,d->rows);SetWindowTextW(d->sourceText,(L"已保存对应表："+path).c_str());}SetActiveWindow(win);return 0;}
        if(id==INFO_LABEL_FORMAT&&code==CBN_SELCHANGE){
            int mode=selection(GetDlgItem(win,INFO_LABEL_FORMAT));
            if(mode>=0&&mode<=int(LabelFormat::BagOnly)){
                d->labelFormat=static_cast<LabelFormat>(mode);
            }
            return 0;
        }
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
            savedSampleRows=sessionRows(*d);refreshCurveInfo();savedSamplePath=d->fromFile?d->source:L"";savedLabelFormat=d->labelFormat;rememberInfoOptions=checked(d->remember);
            if(rememberInfoOptions){
                const size_t optionCount=brandOptions.size()+kindOptions.size();
                for(auto& r:d->rows){addInfoOption(brandOptions,r.brand);addInfoOption(kindOptions,r.kind);}
                if(optionCount!=brandOptions.size()+kindOptions.size())try{saveInfoOptions();}catch(const std::exception& e){MessageBoxW(win,wide(e.what()).c_str(),L"内容已应用；清单未能保存",MB_OK|MB_ICONWARNING);}
            }
            d->accepted=true;closeInfoSession(*d);return 0;}
        if(id>=INFO_ROW&&id<INFO_ROW+int(MaxSelections)*10){size_t i=(id-INFO_ROW)/10;int part=(id-INFO_ROW)%10;
            const size_t first=d->page*infoPageSize;
            if(d->filtering||i<first||i>=first+d->edits.size())return 0;
            auto& edit=d->edits[i-first];
            if(part==4&&code==BN_CLICKED&&i>0){
                collectInfo(*d);
                const auto& prior=d->rows[i-1];
                auto& row=d->rows[i];
                row.bag=prior.bag;row.brand=prior.brand;row.kind=prior.kind;row.content=prior.content;
                d->filtering=true;
                SetWindowTextW(edit.label,row.bag.c_str());SetWindowTextW(edit.brand,row.brand.c_str());
                SetWindowTextW(edit.kind,row.kind.c_str());SetWindowTextW(edit.content,row.content.c_str());
                d->filtering=false;
                invalidateInfoConfirmation(*d);
            }
            if(part==5&&code==CBN_SELENDOK){selectFlourLabel(*d,i-first);return 0;}
            if(part==5&&code==CBN_DROPDOWN){
                d->filtering=true;
                fillFlourCombo(edit.label,L"",d->rows[i].bag);
                d->filtering=false;
                return 0;
            }
            if(part==5&&code==CBN_EDITCHANGE){
                d->filtering=true;
                const auto query=infoWindowText(edit.label);
                const DWORD caret=(DWORD)SendMessageW(edit.label,CB_GETEDITSEL,0,0);
                fillFlourCombo(edit.label,query);
                if(IsWindowVisible(edit.label))SendMessageW(edit.label,CB_SHOWDROPDOWN,SendMessageW(edit.label,CB_GETCOUNT,0,0)>0,0);
                SetWindowTextW(edit.label,query.c_str());
                SendMessageW(edit.label,CB_SETEDITSEL,0,caret);
                d->filtering=false;
                return 0;
            }
            if(part==5&&(code==CBN_KILLFOCUS||code==CBN_SELENDCANCEL)){
                d->filtering=true;
                SetWindowTextW(edit.label,d->rows[i].bag.c_str());
                d->filtering=false;
                return 0;
            }
            if((part==1||part==2||part==3)&&code==CBN_DROPDOWN){
                d->filtering=true;
                HWND combo=(HWND)lp;
                fillInfoCombo(combo,part==1?d->brands:part==2?d->kinds:sampleContents(),infoWindowText(combo));
                d->filtering=false;
                return 0;
            }
            if((part==1||part==2||part==3)&&code==CBN_EDITCHANGE){
                filterInfoCombo(*d,(HWND)lp,part==1?d->brands:part==2?d->kinds:sampleContents());
                invalidateInfoConfirmation(*d);
            }
            if(!d->filtering&&(code==EN_CHANGE||code==CBN_SELCHANGE||code==CBN_EDITCHANGE)){
                if((part==1||part==2)&&!d->rows[i].bag.empty()){
                    const auto* label=findFlourLabel(d->rows[i].bag);
                    if(!label||infoWindowText(edit.brand)!=label->brand||infoWindowText(edit.kind)!=label->kind){
                        d->rows[i].bag.clear();
                        d->filtering=true;
                        fillFlourCombo(edit.label);
                        d->filtering=false;
                    }
                }
                invalidateInfoConfirmation(*d);
            }
        }
    }catch(const std::exception& e){if(id==INFO_LOAD){SendMessageW(GetDlgItem(win,INFO_LOAD),BM_SETCHECK,d->fromFile?BST_CHECKED:BST_UNCHECKED,0);SendMessageW(GetDlgItem(win,INFO_MANUAL),BM_SETCHECK,d->fromFile?BST_UNCHECKED:BST_CHECKED,0);}MessageBoxW(win,wide(e.what()).c_str(),L"请检查样本信息",MB_OK|MB_ICONWARNING);}return 0;}
    case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(win,&ps);paintInfoPreview(dc);EndPaint(win,&ps);return 0;}
    case WM_CTLCOLORSTATIC:{SetTextColor((HDC)wp,INK);SetBkColor((HDC)wp,BG);return (LRESULT)a.bg;}
    case WM_CLOSE:closeInfoSession(*d);return 0;
    }return DefWindowProcW(win,msg,wp,lp);
}
static HWND createInfoWindow(InfoDialog& d){
    WNDCLASSEXW c={};c.cbSize=sizeof c;c.hInstance=GetModuleHandleW(0);c.hCursor=LoadCursorW(0,IDC_ARROW);c.hbrBackground=a.bg;c.lpfnWndProc=infoProc;c.lpszClassName=L"HSILite.SampleInfo";RegisterClassExW(&c);
    RECT work;SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    d.rowStep=work.bottom-work.top<630?24:28;
    RECT r={0,0,924,infoRowsTop+LONG(infoPageSize)*d.rowStep+93};AdjustWindowRectEx(&r,WS_CAPTION|WS_SYSMENU|WS_POPUP,FALSE,WS_EX_DLGMODALFRAME);RECT owner;GetWindowRect(a.win,&owner);
    int w=r.right-r.left,h=r.bottom-r.top,x=std::max(work.left,std::min(work.right-w,owner.left+(owner.right-owner.left-w)/2)),y=std::max(work.top,std::min(work.bottom-h,owner.top+(owner.bottom-owner.top-h)/2));
    return CreateWindowExW(WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT,c.lpszClassName,infoTitle(d.exporting),WS_CAPTION|WS_SYSMENU|WS_POPUP|WS_CLIPCHILDREN,x,y,w,h,a.win,0,c.hInstance,&d);
}
static HWND openInfoSession(InfoDialog& d){
    if(!cachedInfoWindow){
        cachedInfoWindow=createInfoWindow(d);
        cachedRowStep=d.rowStep;
    }else{
        d.win=cachedInfoWindow;d.rowStep=cachedRowStep;d.pool=std::move(cachedInfoRows);
        SetWindowLongPtrW(d.win,GWLP_USERDATA,(LONG_PTR)&d);
        bindInfoSession(d);
    }
    return d.win;
}
static void warmInfoWindow(){
    if(a.closing||a.busy||a.bandDragging||a.panning||a.dragging||a.selecting||a.plotDragging||!IsWindowEnabled(a.win))return;
    if(cachedInfoRows.size()>=infoPageSize){KillTimer(a.win,infoWarmTimer);return;}
    InfoDialog idle;
    if(!cachedInfoWindow){
        if(!openInfoSession(idle)){KillTimer(a.win,infoWarmTimer);return;}
    }else{
        idle.win=cachedInfoWindow;idle.rowStep=cachedRowStep;idle.pool=std::move(cachedInfoRows);
    }
    addInfoRowControls(idle);
    closeInfoSession(idle);
}
static InfoDialog makeInfoDialog(bool exporting){
    InfoDialog d;d.exporting=exporting;d.source=savedSamplePath;d.fromFile=!d.source.empty();d.brands=brandOptions;d.kinds=kindOptions;d.labelFormat=savedLabelFormat;
    if(exporting){d.allRows=savedSampleRows;for(auto& s:a.series){wstring id=sampleId(s.label);auto it=std::find_if(savedSampleRows.begin(),savedSampleRows.end(),[&](const SampleInfo& r){return r.id==id;});d.rows.push_back(it==savedSampleRows.end()?SampleInfo{id,L"",L"",L""}:*it);}}
    else {d.rows=savedSampleRows;if(d.rows.empty()){for(auto& s:a.series)d.rows.push_back({sampleId(s.label),L"",L"",L""});if(d.rows.empty())d.rows.push_back({L"P1",L"",L"",L""});}}
    for(auto& r:savedSampleRows){addInfoOption(d.brands,r.brand);addInfoOption(d.kinds,r.kind);}return d;
}
static void commitInfoCombo(HWND win,HWND combo) {
    const int control=GetDlgCtrlID(combo);
    const bool flourControl=control>=INFO_ROW&&(control-INFO_ROW)%10==5;
    const bool contentControl=control>=INFO_ROW&&(control-INFO_ROW)%10==3;
    int index=selection(combo);
    const auto count=SendMessageW(combo,CB_GETCOUNT,0,0);
    if(index<0&&((flourControl||contentControl)?count==1:count>0))index=0;
    if(index<0)return;
    SendMessageW(combo,CB_SETCURSEL,index,0);
    const int notify=flourControl?CBN_SELENDOK:CBN_SELCHANGE;
    SendMessageW(win,WM_COMMAND,MAKEWPARAM(control,notify),(LPARAM)combo);
}
static bool editSampleInfo(bool exporting){
    InfoDialog d=makeInfoDialog(exporting);HWND win=openInfoSession(d);if(!win){errorBox(L"无法创建样本信息窗口。");return false;}
    EnableWindow(a.win,FALSE);ShowWindow(win,SW_SHOW);SetForegroundWindow(win);if(!d.edits.empty())SetFocus(exporting?d.edits[0].label:d.edits[0].id);
    MSG msg;while(d.win&&IsWindow(win)&&GetMessageW(&msg,0,0,0)>0){
        if(msg.message==WM_KEYDOWN&&(msg.wParam==VK_RETURN||msg.wParam==VK_ESCAPE)){
            HWND focus=GetFocus(),combo=focus;wchar_t cls[40]={};GetClassNameW(combo,cls,40);if(wcscmp(cls,WC_COMBOBOXW)!=0)combo=GetParent(focus);
            GetClassNameW(combo,cls,40);if(wcscmp(cls,WC_COMBOBOXW)==0&&SendMessageW(combo,CB_GETDROPPEDSTATE,0,0)){
                if(msg.wParam==VK_RETURN)commitInfoCombo(win,combo);
                SendMessageW(combo,CB_SHOWDROPDOWN,FALSE,0);continue;
            }
        }
        if(!IsDialogMessageW(win,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}}
    EnableWindow(a.win,TRUE);SetActiveWindow(a.win);return d.accepted;
}
