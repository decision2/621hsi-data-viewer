#pragma once
#include "flour_labels.h"
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <set>
#include <sstream>
#include <stdexcept>

namespace hsi {
inline std::wstring trimInfo(const std::wstring& s) {
    size_t first=0,last=s.size();while(first<last&&iswspace(s[first]))++first;while(last>first&&iswspace(s[last-1]))--last;return s.substr(first,last-first);
}
inline std::wstring sampleId(std::wstring s) {
    s.erase(std::remove_if(s.begin(),s.end(),[](wchar_t c){return iswspace(c)!=0;}),s.end());
    for(auto& c:s)c=towupper(c);return s;
}
inline bool validSampleId(const std::wstring& s) {
    size_t p=s.compare(0,3,L"ROI")==0?3:(s.compare(0,1,L"P")==0?1:0);
    if(!p||p==s.size()||s[p]=='0')return false;
    return std::all_of(s.begin()+p,s.end(),[](wchar_t c){return c>='0'&&c<='9';});
}
inline std::wstring csvInfoQuote(const std::wstring& s) {std::wstring r=L"\"";for(wchar_t c:s){if(c=='"')r+='"';r+=c;}return r+L'"';}
inline void validateSampleInfo(const std::vector<SampleInfo>& rows) {
    if(rows.empty()||rows.size()>MaxSelections)throw std::runtime_error(u8"对应表需有 1–20 行。");
    std::set<std::wstring> seen;
    for(const auto& r:rows){
        if(!validSampleId(r.id))throw std::runtime_error(u8"样本编号请使用 P1、P2、ROI1 等格式。");
        if(!seen.insert(r.id).second)throw std::runtime_error(u8"样本编号重复："+utf8(r.id));
        for(const auto& s:{r.brand,r.kind,r.content})if(s.empty()||s.size()>100||s.find_first_of(L"\r\n\t")!=s.npos)throw std::runtime_error(u8"请填写每一行的品牌、槽位筋度和内容（单项不超过 100 字）。");
        if(!r.bag.empty()&&!matchesFlourLabel(r))throw std::runtime_error(u8"袋号与表内品牌或槽位筋度不一致："+utf8(r.id));
        if(r.tube.size()>100||r.tube.find_first_of(L"\r\n\t")!=r.tube.npos)
            throw std::runtime_error(u8"管编号须为单行，且不超过 100 字。");
    }
}
inline std::vector<SampleInfo> orderedSampleInfo(const std::vector<Spectrum>& spectra,const std::vector<SampleInfo>& rows){
    validateSampleInfo(rows);std::vector<SampleInfo> ordered;
    for(const auto& s:spectra){auto it=std::find_if(rows.begin(),rows.end(),[&](const SampleInfo& r){return r.id==sampleId(s.label);});if(it==rows.end())throw std::runtime_error(u8"对应表缺少当前样本："+utf8(sampleId(s.label)));ordered.push_back(*it);}
    return ordered;
}
inline std::wstring decodeInfoText(const std::string& bytes){
    if(bytes.size()>=2&&(unsigned char)bytes[0]==0xff&&(unsigned char)bytes[1]==0xfe){
        if(bytes.size()%2)throw std::runtime_error(u8"UTF-16 文件长度不完整。");std::wstring s;for(size_t i=2;i<bytes.size();i+=2)s+=(wchar_t)((unsigned char)bytes[i]|((unsigned char)bytes[i+1]<<8));return s;
    }
    UINT cp=CP_UTF8;int n=MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,bytes.data(),(int)bytes.size(),0,0);
    if(!n&&!bytes.empty()){cp=936;n=MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,bytes.data(),(int)bytes.size(),0,0);}
    if(!n&&!bytes.empty())throw std::runtime_error(u8"无法识别文件编码，请保存为 CSV UTF-8。");std::wstring s(n,0);if(n)MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,bytes.data(),(int)bytes.size(),&s[0],n);return s;
}
inline std::vector<std::vector<std::wstring>> parseInfoCSV(const std::wstring& text){
    std::vector<std::vector<std::wstring>> result;std::vector<std::wstring> row;std::wstring cell;bool quoted=false,closed=false;
    for(size_t i=0;i<text.size();i++){
        wchar_t c=text[i];if(c==0)throw std::runtime_error(u8"CSV 包含无效字符。");
        if(quoted){if(c=='"'){if(i+1<text.size()&&text[i+1]=='"'){cell+='"';++i;}else{quoted=false;closed=true;}}else cell+=c;continue;}
        if(c=='"'&&cell.empty()&&!closed){quoted=true;continue;}
        if(c==','||c=='\r'||c=='\n'){
            row.push_back(trimInfo(cell));cell.clear();closed=false;
            if(c!=','){if(c=='\r'&&i+1<text.size()&&text[i+1]=='\n')++i;bool blank=std::all_of(row.begin(),row.end(),[](const std::wstring& s){return s.empty();});if(!blank)result.push_back(row);row.clear();}
        }else{if(closed&&!iswspace(c))throw std::runtime_error(u8"CSV 引号后的分隔符无效。");if(!closed)cell+=c;}
    }
    if(quoted)throw std::runtime_error(u8"CSV 引号未闭合。");
    if(!row.empty()||!cell.empty()||closed){row.push_back(trimInfo(cell));result.push_back(row);}return result;
}
inline std::vector<SampleInfo> loadSampleInfo(const std::wstring& path){
    auto cells=parseInfoCSV(decodeInfoText(readText(path)));
    const std::vector<std::wstring> legacy={L"样本编号",L"品牌",L"种类",L"目标值"};
    const std::vector<std::wstring> current={L"样本编号",L"品牌",L"槽位筋度",L"内容"};
    if(cells.empty())throw std::runtime_error(u8"样本对应表为空。");
    auto header=cells[0];
    const bool hasTube=header.back()==L"管编号";
    if(hasTube)header.pop_back();
    const bool hasBag=header.size()==5&&header.back()==L"袋号";
    if(hasBag)header.pop_back();
    if(header!=current&&header!=legacy)
        throw std::runtime_error(u8"表头应为：样本编号,品牌,槽位筋度,内容（末尾可加袋号、管编号）。");
    std::vector<SampleInfo> rows;
    for(size_t i=1;i<cells.size();i++){
        const auto& row=cells[i];
        if(row.size()!=cells[0].size())throw std::runtime_error(u8"对应表列数应与表头一致。");
        rows.push_back({sampleId(row[0]),row[1],row[2],row[3],hasBag?sampleId(row[4]):std::wstring(),
                        hasTube?row.back():std::wstring()});
    }
    validateSampleInfo(rows);return rows;
}
inline void saveSampleInfo(const std::wstring& path,const std::vector<SampleInfo>& rows){
    validateSampleInfo(rows);const bool hasBag=hasFlourBags(rows),hasTube=hasTubeNumbers(rows);
    std::wstring s=L"样本编号,品牌,槽位筋度,内容";
    if(hasBag)s+=L",袋号";
    if(hasTube)s+=L",管编号";
    s+=L"\r\n";
    for(const auto& r:rows){
        s+=csvInfoQuote(r.id)+L","+csvInfoQuote(r.brand)+L","+csvInfoQuote(r.kind)+L","+csvInfoQuote(r.content);
        if(hasBag)s+=L","+csvInfoQuote(r.bag);
        if(hasTube)s+=L","+csvInfoQuote(r.tube);
        s+=L"\r\n";
    }
    writeText(path,"\xef\xbb\xbf"+utf8(s));
}
inline std::vector<std::wstring> filterInfoOptions(const std::vector<std::wstring>& values,const std::wstring& input){
    std::vector<std::wstring> result;auto prefix=lower(input);for(const auto& s:values)if(lower(s).compare(0,prefix.size(),prefix)==0)result.push_back(s);return result;
}
}
