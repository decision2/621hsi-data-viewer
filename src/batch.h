#pragma once
// Batch inputs are snapshots. No change to the open image, selections or sample editor.
namespace platebatch {
const UINT finished=WM_APP+80, progress=WM_APP+81;
inline wstring digits(int n,int width){
    wstring v=std::to_wstring(n);
    return wstring(std::max(0,width-int(v.size())),L'0')+v;
}
// Official scan positions from the 2026-12-18 board list, one-based.
static wstring boardName(int pos,bool onlyPL){
    if(pos<1||pos>(onlyPL?29:32))return L"";
    if(!onlyPL){
        if(pos==1)return L"FF1";
        if(pos==16)return L"FF2";
        if(pos==32)return L"FF3";
        pos-=pos<16?1:2;
    }
    return L"PL"+digits(pos,2);
}
static void boardList(HWND w,bool onlyPL,int index){
    SendDlgItemMessageW(w,15,CB_RESETCONTENT,0,0);
    for(int i=1;i<=(onlyPL?29:32);++i)
        SendDlgItemMessageW(w,15,CB_ADDSTRING,0,LPARAM(boardName(i,onlyPL).c_str()));
    SendDlgItemMessageW(w,15,CB_SETCURSEL,index-1,0);
}
struct Item {
    wstring number,board,path,problem;
    std::vector<SampleInfo> rows;
    std::string raw,snv;
    wstring issue,warning;
    bool done=false;
};
struct Run {
    wstring root,maps,parent,folder,error,preview;
    int first=355,base=1,band=190,radius=15,last=-1;
    SnvRange range;
    bool onlyPL=false;
    bool snv=false,stats=false,scanOnly=true;
    std::vector<Item> items;
    volatile LONG stop=0;
    HWND win=nullptr;
    HANDLE thread=nullptr;
    int success=0,eligible=0,workers=1,retryEnd=-1;
    volatile LONG paused=0,next=0,completed=0;
    ULONGLONG started=0;
    Header axis;
    wstring filter;
    std::vector<wstring> options;
    std::map<wstring,wstring> prefixes; // Fold only the lookup key, display the original spelling.
    std::map<wstring,wstring> unverified;
    std::map<wstring,bool> skip;
    bool retry=false;
    int mode=0; // auto / find again / manual
    wstring bandFile,bandNote;
    bool stopped(){return InterlockedCompareExchange(&stop,0,0)!=0;}
};
inline void require(bool ok,const wstring& msg){
    if(!ok)throw std::runtime_error(utf8(msg));
}
static wstring extended(wstring path);
static void collect(Run& r,const wstring& dir,std::vector<wstring>& files,int depth=0){
    require(depth<120&&dir.size()<32000,L"目录过深或路径过长："+dir);
    WIN32_FIND_DATAW f;
    HANDLE h=FindFirstFileW((dir+L"\\*").c_str(),&f);
    if(h==INVALID_HANDLE_VALUE){require(GetLastError()==ERROR_FILE_NOT_FOUND,L"无法扫描："+dir);return;}
    struct Guard{HANDLE h;~Guard(){FindClose(h);}} guard{h};
    std::vector<wstring> sub;
    do{
        if(r.stopped())return;
        wstring name=f.cFileName;
        if(name==L"."||name==L".."||(f.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        auto path=extended(dir+L"\\"+name);
        if(f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){sub.push_back(path);continue;}
        if(lower(name).find(L"reflectance_")!=0){
            // Bare camera names require explicit evidence in the HDR, not a
            // generic scale factor or the mere presence of four digits.
            if(kind(name)!=L"原始数据"||lower(name.substr(stem(name).size()))!=L".dat")continue;
            try{
                auto hdr=exists(path+L".hdr")?path+L".hdr":stem(path)+L".hdr";
                auto text=lower(wide(readText(hdr)));
                if(text.find(L"reflectance scale factor")==wstring::npos&&
                   text.find(L"reflectance *")==wstring::npos){
                    r.unverified[path]=L"缺少明确反射率标记";
                }
            }catch(...){r.unverified[path]=L"无法读取 HDR";}
        }
        const auto ext=lower(name.substr(stem(name).size()));
        if(ext==L".hdr"){
            auto base=stem(path);bool paired=false;
            for(auto suffix:{L"",L".dat",L".raw",L".img",L".bil",L".bip",L".bsq"})
                if(exists(base+suffix)){paired=true;break;}
            if(!paired)files.push_back(path);
        }else if(ext==L".dat"||ext==L".raw"||ext==L".img"||ext==L".bil"||ext==L".bip"||ext==L".bsq"||
                 (ext.empty()&&exists(path+L".hdr")))files.push_back(path);
    }while(FindNextFileW(h,&f));
    require(GetLastError()==ERROR_NO_MORE_FILES,L"目录读取中断："+dir);
    for(auto& path:sub){if(r.stopped())break;collect(r,extended(path),files,depth+1);}
}
static wstring extended(wstring path){
    if(path.size()<190||path.find(L"\\\\?\\")==0)return path;
    std::replace(path.begin(),path.end(),L'/',L'\\');
    if(path.find(L"\\\\")==0)return L"\\\\?\\UNC\\"+path.substr(2);
    return path.size()>2&&path[1]==L':'?L"\\\\?\\"+path:path;
}
static bool sameAxis(const Header& h,const Header& other){
    return h.bands==other.bands&&h.unit==other.unit&&h.wavelengths==other.wavelengths;
}
#include "auto_band.h"
static void plan(Run& r){
    r.prefixes.clear();r.unverified.clear();
    r.root=extended(r.root);r.maps=extended(r.maps);r.parent=extended(r.parent);
    r.items.clear();r.eligible=0;r.preview.clear();
    const int limit=r.onlyPL?29:32;
    require(r.first>=0&&r.first<=999999999&&r.base>=1&&r.base<=limit&&(r.mode!=2||r.band>=1)&&r.radius>=1&&
        r.radius<=1000000&&(r.last==-1||(r.last>=r.first&&r.last<=999999999)),L"请检查起止编号、板号、波段和半径。");
    require(availableDirectory(r.root)&&availableDirectory(r.maps)&&availableDirectory(r.parent),L"请选择有效的数据、对应表和保存目录。");
    std::vector<wstring> paths;collect(r,r.root,paths);
    if(r.stopped())return;
    std::map<int,std::vector<wstring>> numbered;
    int last=-1,excluded=0,width=4,expected=0,duplicates=0;
    std::map<wstring,wstring> ids;
    std::sort(paths.begin(),paths.end());
    for(auto& path:paths){
        wstring s=stem(basename(path));
        if(lower(path.substr(stem(path).size()))==L".hdr"&&lower(s.substr(stem(s).size()))==L".dat")s=stem(s);
        auto pos=s.find_last_not_of(L"0123456789")+1;
        auto displayPrefix=s.substr(0,pos);
        if(lower(displayPrefix).find(L"reflectance_")==0)displayPrefix.erase(0,12);
        if(displayPrefix.empty())displayPrefix=L"（纯编号）";
        const auto prefix=lower(displayPrefix);
        auto id=s.substr(pos);
        if(!id.empty()&&id.size()<=9)r.prefixes.emplace(prefix,displayPrefix);
        if(!r.filter.empty()&&prefix!=r.filter){++excluded;continue;}
        if(id.empty()||id.size()>9){
            Item bad;bad.path=path;bad.problem=L"末尾需 1–9 位数字";r.items.push_back(bad);continue;
        }
        int n=_wtoi(id.c_str());
        if(r.retry&&(n>r.retryEnd||r.skip.count(std::to_wstring(n))))continue;
        if(n<r.first||(r.last>=0&&n>r.last)){++excluded;continue;}
        if(last<0||n==r.first)width=int(id.size());
        ids[path]=id;
        numbered[n].push_back(path);last=std::max(last,n);
    }
    if(r.last>=0)last=r.last;
    if(r.retry)last=std::max(last,r.retryEnd);
    else r.retryEnd=last;
    require(last>=r.first||!numbered.empty()||!r.items.empty(),L"没有匹配的数据。请检查前缀、起止编号和反射率 HDR。");
    int gaps=0;
    // Never walk a potentially huge numeric gap beyond the available plates.
    for(int n=r.first;n<=std::min(last,r.first+limit-r.base);++n)
        if(!r.retry||!r.skip.count(std::to_wstring(n)))numbered[n];
    for(auto& entry:numbered){
        if(r.stopped())return;
        int n=entry.first,b=r.base+n-r.first;
        auto& group=numbered[n];
        if(group.empty()&&b>limit)continue;
        bool missing=group.empty();
        if(missing)group.push_back(L"");
        for(const auto& path:group){
            Item it;it.number=missing?digits(n,width):ids.at(path);it.path=path;it.board=boardName(b,r.onlyPL);
            if(missing){++gaps;it.problem=L"断号：缺少反射率文件";}
            else if(group.size()>1){if(path==group.front())++duplicates;it.problem=L"编号重复，请选前缀或分目录处理";}
            else if(r.unverified.count(path))it.problem=r.unverified.at(path);
            else if(b>limit)it.problem=r.onlyPL?L"超过 PL29，不接 YPL":L"超过 FF3，不接 YPL";
            else if(lower(path.substr(stem(path).size()))==L".hdr")it.problem=L"缺少配套数据文件";
            else try{
                auto table=r.maps+L"\\"+it.board+L".csv";
                require(exists(table),L"找不到 "+it.board+L".csv");
                it.rows=loadSampleInfo(table);
                require(!it.rows.empty()&&it.rows.size()<=12,L"对应表孔数不在 1–12 内");
                for(auto& row:it.rows){
                    bool valid=false;
                    for(int k=1;k<=12;++k)if(row.id==L"ROI"+std::to_wstring(k))valid=true;
                    require(valid,L"对应表含非板孔编号 "+row.id);
                }
                auto d=resolve(path);
                require(!d.h.inferred&&d.h.scale>0&&std::isfinite(d.h.scale),L"缺少可靠的反射率缩放因子");
                require(r.mode!=2||r.band<=d.h.bands,L"识别波段超出范围");
                if(r.eligible||(r.retry&&!r.skip.empty()))require(sameAxis(d.h,r.axis),L"波长、波段数或单位与首个有效文件不同");
                else r.axis=d.h;
                expected+=int(it.rows.size());++r.eligible;
            }catch(const std::exception& e){it.problem=wide(e.what());}
            r.items.push_back(std::move(it));
        }
    }
    int snvCount=r.snv&&r.eligible?r.range.validate(r.axis):0;
    chooseBand(r);
    if(r.stopped())return;
    SYSTEM_INFO cpu;GetSystemInfo(&cpu);MEMORYSTATUSEX mem={};mem.dwLength=sizeof(mem);
    int budget=GlobalMemoryStatusEx(&mem)?int(mem.ullAvailPhys/(512ULL<<20)):1;
    r.workers=std::max(1,std::min({4,int(cpu.dwNumberOfProcessors),budget,r.eligible}));
    r.preview=(r.bandNote.empty()?wstring():r.bandNote+L"   ")+L"可处理 "+std::to_wstring(r.eligible)+L"   断号 "+std::to_wstring(gaps)+L"   待核对 "+std::to_wstring(r.items.size()-r.eligible)+L"   重号 "+std::to_wstring(duplicates)+L"   预计 "+std::to_wstring(expected)+L" 孔   并行 "+std::to_wstring(r.workers)+L"   排除 "+std::to_wstring(excluded)+L"\r\n";
    if(snvCount)r.preview+=snvCaption(r.range)+L"   "+std::to_wstring(snvCount)+L" 个波段，按文件波长数值计算，原始反射率保留全谱。\r\n";
    for(auto& it:r.items)r.preview+=it.number+L"  "+it.board+L"  "+(it.problem.empty()?L"待识别":it.problem)+L"  "+it.path+L"\r\n";
}
static std::string field(const wstring& s){return utf8(csvInfoQuote(s));}
static std::string matrix(const Item& it,const ExportJob& job,bool snv,bool head){
    const auto& h=job.source.h;
    std::ostringstream os;os.imbue(std::locale::classic());os<<std::setprecision(15);
    if(head){
        os<<u8"文件编号,板号,样本编号,管编号,袋号,品牌,槽位筋度,内容,圆心x,圆心y,半径,反射率文件";
        for(int i=0;i<h.bands;++i){
            if(snv&&!job.range.contains(h,i))continue;
            os<<',';
            if(h.wavelengths.empty())os<<"Band_"<<i+1;else os<<h.wavelengths[i];
        }
        os<<"\r\n";
    }
    for(size_t i=0;i<job.spectra.size();++i){
        const auto& s=job.spectra[i];const auto& m=job.samples[i];
        os<<field(it.number)<<','<<field(it.board)<<','<<field(m.id)<<','<<field(m.tube)<<','<<field(m.bag)<<','
          <<field(m.brand)<<','<<field(m.kind)<<','<<field(m.content)<<','<<s.circle.x<<','<<s.circle.y<<','<<s.circle.radius<<','<<field(basename(it.path));
        auto values=snv?snvSpectrum(s.mean,h,job.range):s.mean;
        for(int b=0;b<h.bands;++b){
            if(snv&&!job.range.contains(h,b))continue;
            double x=values[b];
            double v=snv?x:x/h.scale;
            require(std::isfinite(v),L"含无效波段或无法计算 SNV："+m.id);
            os<<','<<v;
        }
        os<<"\r\n";
    }
    return os.str();
}
static void extract(Run& r,Item& it){
    ExportJob job;job.source=resolve(it.path);const auto& h=job.source.h;
    require(!h.inferred&&h.scale>0&&std::isfinite(h.scale)&&r.band<=h.bands,L"反射率参数无效");
    require(sameAxis(h,r.axis),L"波长或单位与扫描结果不同");
    Cube cube(job.source);int b[]={r.band-1,0,0};
    auto image=std::make_shared<Image>(cube.render(b,true,0,2048,&r.stop));
    auto holes=detectPlate(*image);
    require(holes.size()==it.rows.size(),L"孔数不符：检出 "+std::to_wstring(holes.size())+L"，表内 "+std::to_wstring(it.rows.size()));
    int step=(std::max(h.samples,h.lines)+2047)/2048;
    std::vector<RoiCircle> circles;
    for(auto& hole:holes){
        RoiCircle c;c.x=hole.x*step;c.y=hole.y*step;c.radius=r.radius;
        require(c.radius<=int(hole.radius*step)-1&&c.x>=c.radius&&c.y>=c.radius&&c.x+c.radius<h.samples&&c.y+c.radius<h.lines,L"半径过大或超出图像边界");
        for(auto& old:circles)require(std::hypot(double(old.x-c.x),double(old.y-c.y))>2.*c.radius,L"圆孔选区重叠");
        circles.push_back(c);
    }
    job.spectra=cube.circleSpectra(circles,&r.stop);
    for(size_t i=0;i<holes.size();++i)job.spectra.at(i).label=L"ROI "+std::to_wstring(holes[i].id);
    job.samples=orderedSampleInfo(job.spectra,it.rows);
    job.range=r.range;job.reflectance=true;job.original=image;job.stats=r.stats;
    job.prefix=it.board+L"_"+it.number;job.parent=r.folder;
    it.raw=matrix(it,job,false,true);
    if(r.snv)it.snv=matrix(it,job,true,true);
    int outside=0;
    for(auto& spectrum:job.spectra)for(double v:spectrum.mean)
        if(v<0||v>h.scale)++outside;
    if(outside)it.warning=std::to_wstring(outside)+L" 个 ROI 波段均值超出 [0,1]，保留原值";
    for(auto& hole:holes)if(r.radius>=.9*hole.radius*step){it.warning+=L" ROI 接近孔壁，请核对标注图";break;}
    if(h.wavelengths.empty())it.warning+=L" 仅有波段号，缺少波长";
    job.curve=drawExportCurve(job.samples,false,&job.source,&job.spectra);
    if(r.snv)job.snvCurve=drawExportCurve(job.samples,true,&job.source,&job.spectra,&job.range);
    job.annotated=drawAnnotatedImage(image.get(),&job.source,&job.spectra);
    if(r.stopped())throw std::runtime_error("Cancelled");
    writeDataFolder(job);
    it.done=true;
}
// Each worker owns one item at a time. Only the coordinator writes merged CSVs.
static DWORD WINAPI worker(void* arg){
    Run& r=*static_cast<Run*>(arg);
    auto co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    for(;;){
        while(!r.stopped()&&InterlockedCompareExchange(&r.paused,0,0))Sleep(40);
        if(r.stopped())break;
        size_t index=InterlockedIncrement(&r.next)-1;
        if(index>=r.items.size())break;
        auto& it=r.items[index];
        if(it.problem.empty()){
            try{extract(r,it);}
            catch(const std::exception& e){it.issue=r.stopped()?L"已取消，未处理":wide(e.what());}
            catch(...){it.issue=L"提取失败，请手动核对";}
            LONG count=InterlockedIncrement(&r.completed);
            if(r.win)PostMessageW(r.win,progress,count,0);
        }
    }
    if(SUCCEEDED(co))CoUninitialize();
    return 0;
}
static void mergeRows(std::string& dest,const std::string& block){
    if(block.empty())return;
    dest.append(block,dest.empty()?0:block.find('\n')+1,std::string::npos);
}
static void run(Run& r){
    SYSTEMTIME t;GetLocalTime(&t);r.success=0;
    auto name=extended(r.parent+L"\\批量导出_"+digits(t.wYear,4)+digits(t.wMonth,2)+digits(t.wDay,2)+L"_"+digits(t.wHour,2)+digits(t.wMinute,2)+digits(t.wSecond,2));
    for(int i=0;;++i){
        auto folder=name+(i?L"_"+std::to_wstring(i):L"");
        if(CreateDirectoryW(folder.c_str(),nullptr)){r.folder=folder;break;}
        require(GetLastError()==ERROR_ALREADY_EXISTS,L"无法创建导出目录");
    }
    r.next=r.completed=0;r.started=GetTickCount64();
    HANDLE pool[3];int count=0;
    for(int i=1;i<r.workers;i++){
        HANDLE t=CreateThread(nullptr,0,worker,&r,0,nullptr);
        if(t)pool[count++]=t;
    }
    worker(&r);
    for(int i=0;i<count;i++){WaitForSingleObject(pool[i],INFINITE);CloseHandle(pool[i]);}
    std::string raw,snv,log=u8"文件编号,板号,结果,原因,反射率路径,对应表,识别波段,半径,SNV\r\n",pending=log;
    r.preview.clear();
    for(auto& it:r.items){
        wstring why=it.problem.empty()?it.issue:it.problem;
        if(it.done){
            mergeRows(raw,it.raw);mergeRows(snv,it.snv);
            ++r.success;r.skip[std::to_wstring(_wtoi(it.number.c_str()))]=true;
        }else if(why.empty())why=L"已取消，未处理";
        r.preview+=it.number+L"  "+it.board+L"  "+(why.empty()?L"成功 "+it.warning:why)+L"  "+basename(it.path)+L"\r\n";
        auto record=field(it.number)+","+field(it.board)+","+field(why.empty()?L"成功":L"待处理")+","+field(it.done?it.warning:why)+","+field(it.path)+","+
            field(it.board.empty()?L"":r.maps+L"\\"+it.board+L".csv")+","+std::to_string(r.band)+","+std::to_string(r.radius)+","+(r.snv?"1":"0")+"\r\n";
        log+=record;if(!why.empty())pending+=record;
    }
    auto save=[&](const wchar_t* n,const std::string& s){writeText(r.folder+L"\\"+n,"\xef\xbb\xbf"+s);};
    save(L"批量处理记录.csv",log);save(L"待手动处理.csv",pending);
    if(r.success){save(L"全部样本反射率.csv",raw);if(r.snv)save(L"全部样本反射率_SNV.csv",snv);}
}


struct Dialog:Run {
    FolderHistory histories[3];
    bool test=false,initializing=true;
    wstring prefs;
    int result=1;
};
static DWORD WINAPI workBatch(void* state){
    auto& r=*static_cast<Dialog*>(state);
    auto co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    try{if(r.scanOnly)plan(r);else run(r);}
    catch(const std::exception& e){r.error=wide(e.what());}
    if(SUCCEEDED(co))CoUninitialize();
    PostMessageW(r.win,finished,0,0);return 0;
}
static void begin(Dialog& r,bool scan){
    r.scanOnly=scan;r.error.clear();r.folder.clear();
    InterlockedExchange(&r.stop,0);InterlockedExchange(&r.paused,0);
    ShowWindow(GetDlgItem(r.win,47),SW_HIDE);
    ShowWindow(GetDlgItem(r.win,46),scan?SW_HIDE:SW_SHOW);
    SetDlgItemTextW(r.win,46,L"暂停");
    r.thread=CreateThread(nullptr,0,workBatch,&r,0,nullptr);
    require(r.thread!=nullptr,L"无法启动批量任务");
    for(int i=11;i<=45;i++)if(i!=41&&i!=42)EnableWindow(GetDlgItem(r.win,i),FALSE);
    SetDlgItemTextW(r.win,42,scan?L"正在扫描并核对识别波段…":L"正在并行提取，完成后按板号汇总…");
    SetDlgItemTextW(r.win,IDCANCEL,L"停止");
}
static wstring value(HWND w,int id){
    wchar_t buf[32768]={};GetDlgItemTextW(w,id,buf,32768);return trimInfo(buf);
}
static int parse(HWND w,int id,int maxLen){
    auto s=value(w,id);
    require(!s.empty()&&int(s.size())<=maxLen&&s.find_first_not_of(L"0123456789")==wstring::npos,L"请填写有效的整数编号、波段和半径。");
    return _wtoi(s.c_str());
}
static void saveOptions(Dialog& d){
    if(d.test||d.prefs.empty())return;
    d.histories[0].remember(d.root);d.histories[1].remember(d.maps);d.histories[2].remember(d.parent);
    try{std::ostringstream s;s<<d.first<<" "<<d.base<<" "<<d.band<<" "<<d.radius<<" "<<d.snv<<" "<<d.stats<<" "<<d.onlyPL<<" "<<std::setprecision(17)<<d.range.lo<<" "<<d.range.hi;
        writeText(d.prefs+L"\\batch41.txt",s.str());}catch(...){}
}
static INT_PTR CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_INITDIALOG)SetWindowLongPtrW(w,DWLP_USER,lp);
    auto ptr=reinterpret_cast<Dialog*>(GetWindowLongPtrW(w,DWLP_USER));if(!ptr)return FALSE;
    Dialog& d=*ptr;
    auto set=[&](int id,const wstring& text){SetDlgItemTextW(w,id,text.c_str());};
    auto enable=[&](int id,bool on){EnableWindow(GetDlgItem(w,id),on);};
    try{
        if(msg==WM_INITDIALOG){
            d.win=w;
            if(d.test)SetWindowPos(w,nullptr,-29000,-29000,0,0,SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE);
            SetWindowTextW(w,L"批量导出反射率  ·  FF1 → PL01–14 → FF2 → PL15–29 → FF3");
            int n=101;
            for(auto name:{L"数据目录",L"板孔对应表",L"保存位置",L"起始编号",L"对应板号",L"结束编号（留空自动）",L"ROI 半径 / px",L"识别波段"})set(n++,name);
            set(110,L"文件前缀");
            set(33,snvCaption(d.range));set(34,L"仅 PL");
            CheckDlgButton(w,34,d.onlyPL?BST_CHECKED:BST_UNCHECKED);
            SendDlgItemMessageW(w,41,EM_SETLIMITTEXT,4000000,0);
            set(47,L"重试异常");
            ShowWindow(GetDlgItem(w,46),SW_HIDE);ShowWindow(GetDlgItem(w,47),SW_HIDE);
            SendDlgItemMessageW(w,19,CB_ADDSTRING,0,LPARAM(L"全部前缀（扫描后可选）"));
            SendDlgItemMessageW(w,19,CB_SETCURSEL,0,0);
            for(int k=21;k<=23;k++)set(k,L"浏览…");
            set(11,d.root);set(12,d.maps);set(13,d.parent);set(14,digits(d.first,4));
            boardList(w,d.onlyPL,d.base);
            if(d.last>=0)set(16,digits(d.last,4));
            set(17,std::to_wstring(d.radius));for(auto name:{L"自动",L"重新优选",L"手动"})SendDlgItemMessageW(w,20,CB_ADDSTRING,0,LPARAM(name));
            SendDlgItemMessageW(w,20,CB_SETCURSEL,d.mode,0);
            set(18,d.mode==2?std::to_wstring(d.band):L"");enable(18,d.mode==2);
            set(31,L"另存 SNV");set(32,L"逐波段统计");
            CheckDlgButton(w,31,d.snv?BST_CHECKED:BST_UNCHECKED);CheckDlgButton(w,32,d.stats?BST_CHECKED:BST_UNCHECKED);
            set(43,L"扫描并匹配");set(44,L"打开结果目录");set(45,L"开始批量导出");set(2,L"关闭");
            set(41,L"先扫描，再按需选择前缀并重新扫描。无 REFLECTANCE_ 的 DAT 需 HDR 明确标注反射率。\r\n示例：0854 → FF1，0855 → PL01。未扫描平场板时勾选「仅 PL」。断号留空，不接 YPL。");
            set(42,L"自动优选一次，同规格沿用。光照变化时选「重新优选」再扫描。");
            enable(44,false);enable(45,false);d.initializing=false;
            if(d.test)PostMessageW(w,WM_COMMAND,43,0);
            return TRUE;
        }
        if(msg==progress){
            if(!d.stopped()&&!InterlockedCompareExchange(&d.paused,0,0)){
                int n=InterlockedCompareExchange(&d.completed,0,0);
                auto seconds=(GetTickCount64()-d.started)*(d.eligible-n)/std::max(1,n)/1000;
                set(42,L"已处理  "+std::to_wstring(n)+L" / "+std::to_wstring(d.eligible)+L"    预计剩余约 "+std::to_wstring(seconds)+L" 秒");
            }
            return TRUE;
        }
        if(msg==finished&&d.thread){
            WaitForSingleObject(d.thread,INFINITE);CloseHandle(d.thread);d.thread=nullptr;
            for(int i=11;i<=43;i++)enable(i,true);
            ShowWindow(GetDlgItem(w,46),SW_HIDE);
            enable(18,d.mode==2);
            enable(44,!d.folder.empty());set(2,L"关闭");enable(2,true);
            if(!d.error.empty()){set(41,d.error);set(42,L"未完成，请检查目录和设置。");}
            else if(d.scanOnly){
                d.initializing=true;
                if(!d.stopped()&&d.eligible&&d.mode!=2){
                    set(18,std::to_wstring(d.band));d.mode=0;
                    SendDlgItemMessageW(w,20,CB_SETCURSEL,0,0);
                }
                SendDlgItemMessageW(w,19,CB_RESETCONTENT,0,0);
                SendDlgItemMessageW(w,19,CB_ADDSTRING,0,LPARAM(L"全部前缀"));
                d.options.clear();int selected=0;
                for(auto& kv:d.prefixes){
                    d.options.push_back(kv.first);
                    int idx=int(SendDlgItemMessageW(w,19,CB_ADDSTRING,0,LPARAM(kv.second.c_str())));
                    if(kv.first==d.filter)selected=idx;
                }
                SendDlgItemMessageW(w,19,CB_SETCURSEL,selected,0);
                d.initializing=false;
                set(41,(d.filter.empty()&&d.prefixes.size()>1?wstring(L"多个前缀，请核对是否属于同一批次。\r\n"):wstring())+d.preview);
                set(42,d.stopped()?L"已停止扫描":d.preview.substr(0,d.preview.find(L"\r\n"))+L"   请核对");
                set(45,d.eligible?L"开始批量导出":L"仅保存异常清单");enable(45,!d.items.empty()&&!d.stopped());
                if(!d.stopped()&&d.eligible)saveOptions(d);
            }else{
                set(41,(d.stopped()?L"已停止，已完成的结果保留。\r\n":L"")+d.folder+L"\r\n\r\n"+d.preview);
                set(42,L"成功 "+std::to_wstring(d.success)+L" 板    待处理 "+std::to_wstring(d.items.size()-d.success)+L" 项    详见「待手动处理.csv」");
                enable(45,false);
                if(d.success<int(d.items.size()))ShowWindow(GetDlgItem(w,47),SW_SHOW);
            }
            if(d.test){
                if(d.scanOnly&&d.error.empty()&&!d.items.empty())PostMessageW(w,WM_COMMAND,45,0);
                else{d.result=d.error.empty()?0:1;EndDialog(w,d.result);}
            }
            return TRUE;
        }
        if(msg!=WM_COMMAND&&msg!=WM_CLOSE)return FALSE;
        int id=msg==WM_CLOSE?IDCANCEL:LOWORD(wp);
        if(id==IDCANCEL){
            if(d.thread){InterlockedExchange(&d.stop,1);enable(2,false);set(42,L"正在停止，已完成的文件会保留…");}
            else EndDialog(w,0);
            return TRUE;
        }
        if(id==46&&d.thread&&!d.scanOnly&&!d.stopped()){
            LONG pause=!InterlockedCompareExchange(&d.paused,0,0);
            InterlockedExchange(&d.paused,pause);
            set(46,pause?L"继续":L"暂停");
            set(42,pause?L"已暂停分配，新板等待继续。正在处理的板会完成。":L"继续处理中…");
            return TRUE;
        }
        if(d.initializing||d.thread)return FALSE;
        if(id==47){
            d.retry=true;enable(45,false);set(41,L"重扫异常板，核对后导出至新目录。");
            begin(d,true);return TRUE;
        }
        if(id==33){
            if(!editSnv(w,d.range))return TRUE;
            set(33,snvCaption(d.range));CheckDlgButton(w,31,BST_CHECKED);
        }
        if(id==34)boardList(w,checked(GetDlgItem(w,34)),1);
        if((id>=11&&id<=20&&(HIWORD(wp)==EN_CHANGE||HIWORD(wp)==CBN_SELCHANGE))||id==31||id==32||id==33||id==34){
            if(id==20){
                d.mode=selection(GetDlgItem(w,20));enable(18,d.mode==2);
                if(d.mode==2&&value(w,18).empty())set(18,std::to_wstring(d.band));
            }
            if(id==11){
                SendDlgItemMessageW(w,19,CB_RESETCONTENT,0,0);
                SendDlgItemMessageW(w,19,CB_ADDSTRING,0,LPARAM(L"全部前缀（扫描后可选）"));
                SendDlgItemMessageW(w,19,CB_SETCURSEL,0,0);
            }
            ShowWindow(GetDlgItem(w,47),SW_HIDE);
            enable(45,false);set(42,L"请重新扫描并核对。");set(41,L"");return TRUE;
        }
        if(id>=21&&id<=23){
            auto s=chooseFolder(L"选择目录",d.histories[id-21],w);if(!s.empty())set(id-10,s);return TRUE;
        }
        if(id==43){
            enable(45,false);d.root=value(w,11);d.maps=value(w,12);d.parent=value(w,13);
            d.skip.clear();d.retry=false;
            if(!d.test){
                int idx=selection(GetDlgItem(w,19));
                d.filter=idx>0?d.options.at(idx-1):L"";
            }
            d.onlyPL=checked(GetDlgItem(w,34));d.first=parse(w,14,9);d.base=selection(GetDlgItem(w,15))+1;
            d.last=value(w,16).empty()?-1:parse(w,16,9);
            d.radius=parse(w,17,6);d.mode=selection(GetDlgItem(w,20));
            if(d.mode==2)d.band=parse(w,18,8);
            else{d.initializing=true;set(18,L"");d.initializing=false;}
            d.snv=checked(GetDlgItem(w,31));d.stats=checked(GetDlgItem(w,32));
            set(45,L"开始批量导出");set(41,L"");begin(d,true);return TRUE;
        }
        if(id==44&&availableDirectory(d.folder)){ShellExecuteW(w,L"open",d.folder.c_str(),nullptr,nullptr,SW_SHOWNORMAL);return TRUE;}
        if(id==45&&IsWindowEnabled(GetDlgItem(w,45))){
            if(!d.test&&d.filter.empty()&&d.prefixes.size()>1&&MessageBoxW(w,L"检测到多个前缀。确认它们属于同一采集序列并一起导出？",L"核对前缀",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return TRUE;
            if(!d.test&&d.eligible&&d.items.size()>size_t(d.eligible)&&MessageBoxW(w,L"存在断号或其他异常，已在列表标出。跳过异常项，仍按原编号匹配并导出吗？",L"核对匹配结果",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return TRUE;
            begin(d,false);return TRUE;
        }
    }catch(const std::exception& e){
        if(d.test){d.error=wide(e.what());EndDialog(w,1);}
        else MessageBoxW(w,wide(e.what()).c_str(),L"批量导出",MB_ICONWARNING);
        return TRUE;
    }
    return FALSE;
}
static void display(Dialog& d){
    if(DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(501),a.win,proc,LPARAM(&d))==-1)
        errorBox(L"无法打开批量导出窗口。");
}
} // namespace platebatch
static void openBatch(){
    platebatch::Dialog d;
    d.prefs=settingsDirectory();
    if(!d.prefs.empty())d.bandFile=d.prefs+L"\\plate-band.txt";
    for(int i=0;i<3;++i)d.histories[i].load(d.prefs,(L"batch-dir-"+std::to_wstring(i)+L".txt").c_str());
    d.root=d.histories[0].initialDirectory();if(d.root.empty())d.root=a.openFolders.initialDirectory();
    d.maps=d.histories[1].initialDirectory();
    wchar_t path[MAX_PATH]={};GetModuleFileNameW(nullptr,path,MAX_PATH);
    auto bundled=dirname(path)+L"\\板孔信息导入";
    if(d.maps.empty()||(!exists(d.maps+L"\\FF1.csv")&&exists(bundled+L"\\FF1.csv")&&
       basename(d.maps)==L"板孔信息导入"&&exists(dirname(d.maps)+L"\\HSIViewer-V4-x64.exe")))d.maps=bundled;
    d.parent=d.histories[2].initialDirectory();if(d.parent.empty())d.parent=a.exportFolders.initialDirectory();
    d.radius=a.plateRadius;
    try{
        bool current=exists(d.prefs+L"\\batch41.txt");
        if(!d.prefs.empty()&&(current||exists(d.prefs+L"\\batch.txt"))){
            std::istringstream s(readText(d.prefs+(current?L"\\batch41.txt":L"\\batch.txt")));
            int pos=1;s>>d.first>>pos>>d.band>>d.radius>>d.snv>>d.stats;
            if(current&&(s>>d.onlyPL>>d.range.lo>>d.range.hi)&&pos>=1&&pos<=(d.onlyPL?29:32))d.base=pos;
        }
    }catch(...){}
    platebatch::display(d);
}

