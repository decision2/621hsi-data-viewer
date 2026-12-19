#pragma once
static wstring snvCaption(const SnvRange& r){
    return r.active()?L"SNV "+number(r.lo,10)+L"–"+number(r.hi,10):L"SNV 全波段";
}
struct RangeEditor {SnvRange range;const Header* axis;};
static INT_PTR CALLBACK rangeProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_INITDIALOG)SetWindowLongPtrW(w,DWLP_USER,lp);
    auto e=reinterpret_cast<RangeEditor*>(GetWindowLongPtrW(w,DWLP_USER));
    if(!e)return FALSE;
    auto set=[&](int id,const wstring& s){SetDlgItemTextW(w,id,s.c_str());};
    if(msg==WM_INITDIALOG){
        SetWindowTextW(w,L"SNV 波长范围");
        set(10,L"按文件波长数值填写，包含两端。仅影响 SNV。");
        set(11,L"起始");set(13,L"结束");set(16,L"恢复全波段");set(1,L"确定");set(2,L"取消");
        set(12,e->range.active()?number(e->range.lo,15):L"990");
        set(14,e->range.active()?number(e->range.hi,15):L"1700");
        set(15,L"原始光谱保留全部波段。批量扫描时核对范围，需至少两个波段。");
        if(e->axis){
            auto& h=*e->axis;
            if(h.wavelengths.empty())set(15,L"文件未提供波长，仅支持全波段。");
            else{
                auto mm=std::minmax_element(h.wavelengths.begin(),h.wavelengths.end());
                set(15,L"当前波长 "+number(*mm.first,9)+L"–"+number(*mm.second,9)+L" "+(h.unit.empty()?L"（单位未声明）":h.unit)+L"。原始光谱保留全部波段。");
            }
        }
        return TRUE;
    }
    if(msg==WM_COMMAND){
        int id=LOWORD(wp);
        if(id==IDCANCEL){EndDialog(w,IDCANCEL);return TRUE;}
        if(id==16){e->range=SnvRange{};EndDialog(w,IDOK);return TRUE;}
        if(id==IDOK){
            try{
                auto read=[&](int control){
                    wchar_t buf[64]={};GetDlgItemTextW(w,control,buf,64);
                    std::wistringstream in(buf);in.imbue(std::locale::classic());double v;wchar_t extra;
                    if(!(in>>v)||!std::isfinite(v)||v<0||(in>>extra))throw std::runtime_error(u8"请填写有效的波长数值。");
                    return v;
                };
                SnvRange r;r.lo=read(12);r.hi=read(14);
                if(r.lo>=r.hi)throw std::runtime_error(u8"结束波长须大于起始波长。");
                if(e->axis)r.validate(*e->axis);
                e->range=r;EndDialog(w,IDOK);
            }catch(const std::exception& ex){MessageBoxW(w,wide(ex.what()).c_str(),L"SNV",MB_ICONWARNING);}
            return TRUE;
        }
    }
    return FALSE;
}
static bool editSnv(HWND owner,SnvRange& r,const Header* h=nullptr){
    RangeEditor editor{r,h};
    if(DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(502),owner,rangeProc,LPARAM(&editor))!=IDOK)return false;
    r=editor.range;return true;
}
