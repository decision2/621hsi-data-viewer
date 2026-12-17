#include "envi.h"
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <cstring>
#include <cstdlib>

namespace hsi {
static const double NaN=std::numeric_limits<double>::quiet_NaN();
std::string utf8(const std::wstring& s) {
    int n=WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),0,0,0,0);
    std::string r(n,0); if(n) WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),&r[0],n,0,0); return r;
}
std::wstring wide(const std::string& s) {
    int n=MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),0,0);
    std::wstring r(n,0); if(n) MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),&r[0],n); return r;
}
std::wstring lower(std::wstring s) { for(auto& c:s)c=towlower(c);return s; }
std::wstring basename(const std::wstring& s) { size_t p=s.find_last_of(L"/\\"); return p==s.npos?s:s.substr(p+1); }
std::wstring dirname(const std::wstring& s) { size_t p=s.find_last_of(L"/\\"); return p==s.npos?L".":s.substr(0,p); }
std::wstring stem(const std::wstring& s) { size_t p=s.find_last_of(L'.');return p==s.npos?s:s.substr(0,p); }
bool exists(const std::wstring& s) { DWORD a=GetFileAttributesW(s.c_str());return a!=INVALID_FILE_ATTRIBUTES && !(a&FILE_ATTRIBUTE_DIRECTORY); }
uint64_t fileSize(const std::wstring& s) {
    WIN32_FILE_ATTRIBUTE_DATA a; if(!GetFileAttributesExW(s.c_str(),GetFileExInfoStandard,&a)) throw std::runtime_error("Cannot read file: "+utf8(s));
    return ((uint64_t)a.nFileSizeHigh<<32)|a.nFileSizeLow;
}
std::string readText(const std::wstring& path) {
    if(fileSize(path)>16*1024*1024)throw std::runtime_error("Header/text file exceeds 16 MB limit");
    FILE* f=_wfopen(path.c_str(),L"rb");if(!f)throw std::runtime_error("Cannot open: "+utf8(path));
    std::string r; char b[8192];size_t n;while((n=fread(b,1,sizeof b,f)))r.append(b,n);fclose(f);
    if(r.compare(0,3,"\xef\xbb\xbf")==0)r.erase(0,3); return r;
}
void writeText(const std::wstring& path,const std::string& t) {
    FILE* f=_wfopen(path.c_str(),L"wb");if(!f)throw std::runtime_error("Cannot write: "+utf8(path));
    bool ok=fwrite(t.data(),1,t.size(),f)==t.size();if(fclose(f))ok=false;
    if(!ok)throw std::runtime_error("Write failed (disk full?): "+utf8(path));
}
static std::string trim(const std::string& s) { size_t a=s.find_first_not_of(" \t\r\n{}"); if(a==s.npos)return "";return s.substr(a,s.find_last_not_of(" \t\r\n{}")-a+1); }
static std::string lowercase(std::string s) { for(auto& c:s)c=(char)tolower((unsigned char)c);return s; }
static std::vector<double> numbers(const std::string& text) {
    std::string s=text;for(auto& c:s)if(c==','||c=='{'||c=='}')c=' ';
    std::istringstream in(s);in.imbue(std::locale::classic());std::vector<double> r;double v;while(in>>v)r.push_back(v);return r;
}
static uint64_t uintField(const std::map<std::string,std::string>& m,const char* key,bool required=true) {
    auto it=m.find(key);if(it==m.end()){if(required)throw std::runtime_error(std::string("Missing header field: ")+key);return 0;}
    std::string s=trim(it->second); if(s.empty()||s[0]=='-')throw std::runtime_error(std::string("Invalid header field: ")+key);
    char* end=nullptr;errno=0;unsigned long long v=strtoull(s.c_str(),&end,10);
    if(errno||!end||*end)throw std::runtime_error(std::string("Invalid header field: ")+key);return v;
}
Header parseHeader(const std::wstring& path) {
    std::string text=readText(path);std::istringstream in(text);std::string line;
    if(!std::getline(in,line)||lowercase(trim(line))!="envi")throw std::runtime_error("Not an ENVI header");
    std::map<std::string,std::string> fields;
    while(std::getline(in,line)) {
        if(trim(line).empty()||trim(line)[0]==';')continue;
        auto eq=line.find('=');if(eq==line.npos)continue;
        std::string key=lowercase(trim(line.substr(0,eq))), value=line.substr(eq+1);
        int braces=0;for(char c:value){if(c=='{')++braces;if(c=='}')--braces;}
        while(braces>0&&std::getline(in,line)){value+='\n';value+=line;for(char c:line){if(c=='{')++braces;if(c=='}')--braces;}}
        if(braces!=0)throw std::runtime_error("Unclosed header list: "+key);
        fields[key]=trim(value);
    }
    Header h;h.source=path;
    auto sizeField=[&](const char* k){uint64_t v=uintField(fields,k);if(v<1||v>10000000)throw std::runtime_error(std::string("Invalid dimension: ")+k);return (int)v;};
    h.samples=sizeField("samples");h.lines=sizeField("lines");h.bands=sizeField("bands");
    uint64_t type=uintField(fields,"data type");if(type>15)throw std::runtime_error("Unsupported ENVI data type");h.type=(int)type;
    switch(h.type){case 1:h.bytes=1;break;case 2:case 12:h.bytes=2;break;case 3:case 4:case 13:h.bytes=4;break;case 5:case 14:case 15:h.bytes=8;break;default:throw std::runtime_error("Unsupported ENVI data type (complex numbers are not supported)");}
    h.offset=uintField(fields,"header offset",false);
    auto order=uintField(fields,"byte order",false);if(order>1)throw std::runtime_error("Invalid byte order");h.byteOrder=(int)order;
    h.interleave=lowercase(fields["interleave"]);
    if(h.interleave!="bil"&&h.interleave!="bip"&&h.interleave!="bsq")throw std::runtime_error("Unsupported/missing interleave");
    h.wavelengths=numbers(fields["wavelength"]);
    if(!h.wavelengths.empty()&&(int)h.wavelengths.size()!=h.bands)throw std::runtime_error("Wavelength count does not match band count");
    for(double w:h.wavelengths)if(!std::isfinite(w))throw std::runtime_error("Invalid wavelength");
    h.unit=wide(fields["wavelength units"]);
    if(!h.wavelengths.empty()&&h.unit.empty())h.warning=L"头文件未声明波长单位；按原始数值显示。";
    for(double v:numbers(fields["default bands"])) if(v>=1&&v<=h.bands)h.defaults.push_back((int)v-1);
    if(fields.count("data ignore value")){auto v=numbers(fields["data ignore value"]);if(!v.empty()){h.hasIgnore=true;h.ignore=v[0];}}
    std::string scaleKey=fields.count("reflectance scale factor")?"reflectance scale factor":"scale factor";
    if(fields.count(scaleKey)){auto v=numbers(fields[scaleKey]);if(!v.empty()&&v[0]>0)h.scale=v[0];}
    uint64_t n=(uint64_t)h.samples*h.lines;
    if(h.offset>INT64_MAX||n>UINT64_MAX/(uint64_t)h.bands/h.bytes||n*h.bands*h.bytes>(uint64_t)INT64_MAX-h.offset)throw std::runtime_error("Data dimensions overflow");
    return h;
}
static std::vector<std::wstring> files(const std::wstring& folder) {
    std::vector<std::wstring> r;WIN32_FIND_DATAW f;HANDLE h=FindFirstFileW((folder+L"\\*").c_str(),&f);
    if(h==INVALID_HANDLE_VALUE)return r;
    do{if(!(f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))r.push_back(folder+L"\\"+f.cFileName);}while(FindNextFileW(h,&f));FindClose(h);std::sort(r.begin(),r.end());return r;
}
std::wstring kind(const std::wstring& path) {
    auto n=lower(basename(path));if(n.find(L"darkref_")==0)return L"暗场";if(n.find(L"whiteref_")==0)return L"白板";if(n.find(L"reflectance_")==0)return L"反射率文件";return L"原始数据";
}
Dataset resolve(const std::wstring& input) {
    Dataset d;auto ext=lower(input.substr(input.find_last_of(L'.')==input.npos?input.size():input.find_last_of(L'.')));
    if(ext==L".hdr"){
        d.headerPath=input;
        auto s=stem(input);std::vector<std::wstring> candidates={s,s+L".raw",s+L".dat",s+L".img",s+L".bil",s+L".bip",s+L".bsq"};
        for(const auto& p:candidates)if(exists(p)){d.dataPath=p;break;}
        if(d.dataPath.empty())throw std::runtime_error("No matching raw/dat/img data file for header");
    } else {
        d.dataPath=input;
        if(exists(input+L".hdr"))d.headerPath=input+L".hdr";
        else if(exists(stem(input)+L".hdr"))d.headerPath=stem(input)+L".hdr";
    }
    if(!d.headerPath.empty())d.h=parseHeader(d.headerPath);
    else {
        // Lumo captures in the supplied samples sometimes omit the main HDR.
        // Infer only from matching, mutually consistent white/dark references.
        std::wstring base=basename(stem(input)),dir=dirname(input);
        std::vector<std::wstring> refs={dir+L"\\WHITEREF_"+base+L".hdr",dir+L"\\DARKREF_"+base+L".hdr"};
        bool found=false;
        for(const auto& ref:refs)if(exists(ref)) {
            Header h=parseHeader(ref);
            if(found&&(h.samples!=d.h.samples||h.bands!=d.h.bands||h.type!=d.h.type||h.interleave!=d.h.interleave||h.byteOrder!=d.h.byteOrder||h.offset!=d.h.offset||h.wavelengths!=d.h.wavelengths))throw std::runtime_error("Reference headers disagree; cannot infer missing header safely");
            if(!found){d.h=h;d.headerPath=ref;found=true;}
        }
        if(!found||d.h.interleave!="bil")throw std::runtime_error("Missing matching .hdr; no consistent Lumo BIL reference header available");
        uint64_t len=fileSize(input),row=(uint64_t)d.h.samples*d.h.bands*d.h.bytes;
        if(len<=d.h.offset||(len-d.h.offset)%row)throw std::runtime_error("Data size does not match reference dimensions");
        uint64_t lines=(len-d.h.offset)/row;
        if(lines<1||lines>10000000)throw std::runtime_error("Invalid inferred line count");
        d.h.lines=(int)lines;d.h.inferred=true;
        auto log=stem(input)+L".log";
        if(exists(log)) {
            std::istringstream in(readText(log));std::string line;
            while(std::getline(in,line))if(line.find("frames recorded")!=line.npos){auto v=numbers(line.substr(0,line.find("frames recorded")));if(!v.empty()&&v[0]!=d.h.lines)throw std::runtime_error("Recorded frame count disagrees with inferred lines");}
        }
        d.h.warning=L"主 HDR 缺失：采样参数/波长来自同组参考 HDR，行数由文件大小推断；已核对可用采集日志。";
    }
    uint64_t expected=d.h.offset+(uint64_t)d.h.samples*d.h.lines*d.h.bands*d.h.bytes;
    auto size=fileSize(d.dataPath);
    if(size<expected)throw std::runtime_error("Truncated data: expected "+std::to_string(expected)+" bytes, got "+std::to_string(size));
    if(size>expected)d.h.warning+=L" 数据末尾有额外字节，按 HDR 尺寸读取。";
    d.label=basename(d.dataPath);return d;
}
static void scanInto(const std::wstring& folder,std::vector<std::wstring>& r,int depth) {
    if(depth>24||r.size()>10000)return;
    WIN32_FIND_DATAW f;HANDLE h=FindFirstFileW((folder+L"\\*").c_str(),&f);if(h==INVALID_HANDLE_VALUE)return;
    do{std::wstring n=f.cFileName;if(n==L"."||n==L"..")continue;auto path=folder+L"\\"+n;
        if(f.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)continue;
        if(f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)scanInto(path,r,depth+1);
        else {auto p=n.find_last_of(L'.');auto ext=p==n.npos?L"":lower(n.substr(p));if(ext==L".raw"||ext==L".dat"||ext==L".img"||ext==L".bil"||ext==L".bip"||ext==L".bsq")r.push_back(path);}
    }while(FindNextFileW(h,&f));FindClose(h);
    // Include ENVI binary files without a conventional extension, once only.
    for(const auto& p:files(folder))if(lower(p.substr(p.find_last_of(L'.')==p.npos?p.size():p.find_last_of(L'.')))==L".hdr"){
        try{auto d=resolve(p);if(std::find(r.begin(),r.end(),d.dataPath)==r.end())r.push_back(d.dataPath);}catch(...){}
    }
}
std::vector<std::wstring> scan(const std::wstring& folder) {
    std::vector<std::wstring> r;scanInto(folder,r,0);
    std::sort(r.begin(),r.end(),[](const std::wstring& a,const std::wstring& b){bool ar=kind(a)==L"反射率文件",br=kind(b)==L"反射率文件";if(ar!=br)return ar;return a<b;});return r;
}
Cube::Cube(const Dataset& dataset):d(dataset) {
    file=CreateFileW(d.dataPath.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot open data file (permission or sharing): "+utf8(d.dataPath));
    LARGE_INTEGER sz;if(!GetFileSizeEx(file,&sz)){CloseHandle(file);file=INVALID_HANDLE_VALUE;throw std::runtime_error("Cannot read file length");}length=(uint64_t)sz.QuadPart;
}
Cube::~Cube(){if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
void Cube::readAt(uint64_t at,void* dest,size_t bytes) {
    if(at>length||bytes>length-at)throw std::runtime_error("Read outside data file");
    LARGE_INTEGER p;p.QuadPart=at;if(!SetFilePointerEx(file,p,nullptr,FILE_BEGIN))throw std::runtime_error("Data seek failed");
    unsigned char* out=(unsigned char*)dest;
    while(bytes){DWORD want=(DWORD)std::min<size_t>(bytes,16*1024*1024),got=0;if(!ReadFile(file,out,want,&got,nullptr)||got!=want)throw std::runtime_error("Data read failed");out+=got;bytes-=got;}
}
double Cube::decode(const unsigned char* p)const {
    unsigned char b[8];if(d.h.byteOrder){for(int i=0;i<d.h.bytes;i++)b[i]=p[d.h.bytes-1-i];p=b;}
    double v=0;
    #define READ(T) {T n;memcpy(&n,p,sizeof n);v=(double)n;break;}
    switch(d.h.type){case 1:READ(uint8_t)case 2:READ(int16_t)case 3:READ(int32_t)case 4:READ(float)case 5:READ(double)case 12:READ(uint16_t)case 13:READ(uint32_t)case 14:READ(int64_t)case 15:READ(uint64_t)}
    #undef READ
    if(!std::isfinite(v)||(d.h.hasIgnore&&v==d.h.ignore))return NaN;return v;
}
uint64_t Cube::index(int x,int y,int b)const {
    const Header& h=d.h;
    if(h.interleave=="bil")return ((uint64_t)y*h.bands+b)*h.samples+x;
    if(h.interleave=="bip")return ((uint64_t)y*h.samples+x)*h.bands+b;
    return ((uint64_t)b*h.lines+y)*h.samples+x;
}
double Cube::value(int x,int y,int b) {
    if(x<0||y<0||b<0||x>=d.h.samples||y>=d.h.lines||b>=d.h.bands)throw std::runtime_error("Invalid pixel/band");
    unsigned char bytes[8];readAt(d.h.offset+index(x,y,b)*d.h.bytes,bytes,d.h.bytes);return decode(bytes);
}
std::vector<double> Cube::band(int b,int step,volatile LONG* cancel) {
    auto& h=d.h;if(b<0||b>=h.bands||step<1)throw std::runtime_error("Invalid band/step");
    int w=(h.samples+step-1)/step,ht=(h.lines+step-1)/step;
    if((uint64_t)w*ht>50000000)throw std::runtime_error("Band is too large; use a reduced preview");
    std::vector<double> out((size_t)w*ht);uint64_t row64=(uint64_t)h.samples*h.bytes;
    if(h.interleave=="bip")row64*=h.bands;
    if(row64>128*1024*1024)throw std::runtime_error("A data row exceeds the 128 MB buffer limit");
    const size_t row = (size_t)row64;
    const bool contiguous = h.interleave == "bsq" && step == 1;
    const int maxRows = contiguous ? std::min(h.lines, int(std::max<size_t>(1, 1024*1024 / row))) : 1;
    const bool pixelInterleaved = h.interleave == "bip";
    const size_t xStride = size_t(step) * h.bytes * (pixelInterleaved ? h.bands : 1);
    const size_t channelOffset = pixelInterleaved ? b*h.bytes : 0;
    buffer.resize(size_t(maxRows) * row);

    for (int y = 0, dy = 0; y < h.lines; ) {
        if (cancel && InterlockedCompareExchange(cancel, 0, 0)) throw std::runtime_error("Cancelled");
        const int rows = std::min(maxRows, h.lines-y);
        readAt(h.offset + index(0, y, pixelInterleaved ? 0 : b)*h.bytes, buffer.data(), size_t(rows)*row);
        for (int i = 0; i < rows; ++i, ++dy) {
            const auto* source = buffer.data() + size_t(i)*row + channelOffset;
            auto* dest = out.data() + size_t(dy)*w;
            for (int x = 0; x < w; ++x) dest[x] = decode(source + size_t(x)*xStride);
        }
        y += contiguous ? rows : step;
    }
    return out;
}
Spectrum Cube::spectrum(int x,int y,int width,int height,volatile LONG* cancel,const RoiCircle& circle) {
    const auto& h=d.h;
    if (circle.active()) {
        if (circle.x<0 || circle.y<0 || circle.x>=h.samples || circle.y>=h.lines)
            throw std::runtime_error("Invalid circle center");
        x=std::max<int64_t>(0, int64_t(circle.x)-circle.radius);
        y=std::max<int64_t>(0, int64_t(circle.y)-circle.radius);
        width=std::min<int64_t>(h.samples, int64_t(circle.x)+circle.radius+1)-x;
        height=std::min<int64_t>(h.lines, int64_t(circle.y)+circle.radius+1)-y;
    }
    if(x<0||y<0||width<1||height<1||x>h.samples-width||y>h.lines-height)throw std::runtime_error("Invalid pixel/ROI bounds");
    Spectrum s;s.x=x;s.y=y;s.width=width;s.height=height;s.circle=circle;s.mean.assign(h.bands,0);s.sd.assign(h.bands,0);s.count.assign(h.bands,0);
    std::vector<std::array<int,2>> spans(height, {x, x+width});
    if (circle.active()) {
        const int64_t radius2=int64_t(circle.radius)*circle.radius;
        for (int row=0;row<height;++row) {
            const int64_t dy=y+row-circle.y;
            const int dx=static_cast<int>(std::sqrt(static_cast<double>(radius2-dy*dy)));
            spans[row]={int(std::max<int64_t>(x,int64_t(circle.x)-dx)),
                        int(std::min<int64_t>(x+width,int64_t(circle.x)+dx+1))};
        }
    }
    auto add=[&](int b,double v){if(!std::isfinite(v))return;uint64_t n=++s.count[b];double delta=v-s.mean[b];s.mean[b]+=delta/n;s.sd[b]+=delta*(v-s.mean[b]);};
    auto canceled=[&](){if(cancel&&InterlockedCompareExchange(cancel,0,0))throw std::runtime_error("Cancelled");};
    if(width==1&&height==1) {
        if(h.interleave=="bip") {buffer.resize((size_t)h.bands*h.bytes);readAt(h.offset+index(x,y,0)*h.bytes,buffer.data(),buffer.size());for(int b=0;b<h.bands;b++)add(b,decode(buffer.data()+b*h.bytes));}
        else {unsigned char p[8];for(int b=0;b<h.bands;b++){readAt(h.offset+index(x,y,b)*h.bytes,p,h.bytes);add(b,decode(p));}}
    } else if(h.interleave=="bil"||h.interleave=="bip") {
        uint64_t row64=(uint64_t)h.samples*h.bands*h.bytes;if(row64>128*1024*1024)throw std::runtime_error("Data row exceeds 128 MB buffer limit");size_t row=(size_t)row64;buffer.resize(row);
        for(int iy=y;iy<y+height;iy++) {canceled();readAt(h.offset+index(0,iy,0)*h.bytes,buffer.data(),row);
            const auto& span=spans[iy-y];
            for(int b=0;b<h.bands;b++)for(int ix=span[0];ix<span[1];ix++){size_t pos=h.interleave=="bil"?((size_t)b*h.samples+ix):((size_t)ix*h.bands+b);add(b,decode(buffer.data()+pos*h.bytes));}
        }
    } else {
        size_t row=(size_t)width*h.bytes;if(row>128*1024*1024)throw std::runtime_error("Data row exceeds buffer limit");buffer.resize(row);
        for(int b=0;b<h.bands;b++)for(int iy=y;iy<y+height;iy++){
            canceled();
            const auto& span=spans[iy-y];
            const int pixels=span[1]-span[0];
            readAt(h.offset+index(span[0],iy,b)*h.bytes,buffer.data(),size_t(pixels)*h.bytes);
            for(int ix=0;ix<pixels;ix++)add(b,decode(buffer.data()+ix*h.bytes));
        }
    }
    for(int b=0;b<h.bands;b++){if(!s.count[b])s.mean[b]=s.sd[b]=NaN;else s.sd[b]=sqrt(std::max(0.0,s.sd[b]/s.count[b]));}return s;
}
static std::array<double, 2> displayLimits(std::vector<double>& finiteValues, int stretch) {
    if (finiteValues.empty()) return {0., 1.};
    double low, high;
    if (stretch) {
        const auto ends = std::minmax_element(finiteValues.begin(), finiteValues.end());
        low = *ends.first;
        high = *ends.second;
    } else {
        const size_t last = finiteValues.size()-1;
        auto lower = finiteValues.begin() + size_t(0.02*last);
        auto upper = finiteValues.begin() + size_t(0.98*last);
        std::nth_element(finiteValues.begin(), lower, finiteValues.end());
        low = *lower;
        std::nth_element(lower, upper, finiteValues.end());
        high = *upper;
    }
    return {low, high > low ? high : low + 1.};
}

static uint32_t displayTone(double value, double low, double high) {
    return (uint32_t)std::max(0.0, std::min(255.0, (value-low)*255.0/(high-low)));
}

static constexpr uint32_t InvalidPreviewPixel = 0x39485a;
static constexpr uint16_t InvalidPreviewTone = 256;

Image Cube::render(const int bands[3],bool gray,int stretch,int maxSide,volatile LONG* cancel) {
    auto& h=d.h;int step=std::max(1,(std::max(h.samples,h.lines)+maxSide-1)/maxSide);
    Image im;im.width=(h.samples+step-1)/step;im.height=(h.lines+step-1)/step;
    std::vector<double> values[3];int channels=gray?1:3;
    for(int c=0;c<channels;c++) {
        if(cancel&&InterlockedCompareExchange(cancel,0,0))throw std::runtime_error("Cancelled");
        values[c]=band(bands[c],step,cancel);std::vector<double> sample;sample.reserve(65536);
        size_t jump=std::max<size_t>(1,values[c].size()/65536);
        for(size_t j=0;j<values[c].size();j+=jump)if(std::isfinite(values[c][j]))sample.push_back(values[c][j]);
        const auto limits = displayLimits(sample, stretch);
        im.low[c] = limits[0];
        im.high[c] = limits[1];
    }
    im.pixels.resize((size_t)im.width*im.height);
    if (gray) {
        for (size_t i = 0; i < im.pixels.size(); ++i) {
            const double value = values[0][i];
            im.pixels[i] = std::isfinite(value)
                ? displayTone(value, im.low[0], im.high[0])*0x010101
                : InvalidPreviewPixel;
        }
    } else {
        for (size_t i = 0; i < im.pixels.size(); ++i) {
            uint32_t rgb = 0;
            for (int c = 0; c < 3; ++c) {
                const double value = values[c][i];
                if (!std::isfinite(value)) {
                    rgb = InvalidPreviewPixel;
                    break;
                }
                rgb |= displayTone(value, im.low[c], im.high[c]) << (16-8*c);
            }
            im.pixels[i] = rgb;
        }
    }
    return im;
}
static std::string quote(const std::string& s) {std::string r="\"";for(char c:s){if(c=='"')r+='"';r+=c;}return r+'"';}
PreviewAtlas::PreviewAtlas(const Header& h) {
    if ((h.interleave != "bil" && h.interleave != "bsq") || h.bands > 512) return;
    const uint64_t row = uint64_t(h.samples)*h.bands*h.bytes;
    if (h.interleave == "bil" && row > 128*1024*1024) return;
    bands = h.bands;
    step = (std::max(h.samples, h.lines) + MaxSide-1) / MaxSide;
    size_t count;
    do {
        width = (h.samples + step-1) / step;
        height = (h.lines + step-1) / step;
        count = size_t(width)*height;
        if (count*bands*sizeof(double) <= 32*1024*1024) break;
        ++step;
    } while (true);
    tones.resize(count*bands);
    ready.reset(new std::atomic<bool>[bands]);
    for (int b = 0; b < bands; ++b) ready[b].store(false, std::memory_order_relaxed);
}

bool PreviewAtlas::hasFrame(int band) const {
    return band >= 0 && band < bands && ready[band].load(std::memory_order_acquire);
}

Image PreviewAtlas::frame(int band, int stretch) const {
    if (!hasFrame(band)) return {};
    const size_t count = size_t(width)*height;
    const auto* source = tones.data() + size_t(band)*count;
    Image result;
    result.width = width;
    result.height = height;
    result.pixels.resize(count);
    for (size_t i = 0; i < count; ++i) {
        const uint16_t tone = source[i][stretch ? 1 : 0];
        result.pixels[i] = tone == InvalidPreviewTone ? InvalidPreviewPixel : uint32_t(tone)*0x010101;
    }
    return result;
}

PreviewAtlas Cube::previewAtlas(volatile LONG* cancel) {
    PreviewAtlas atlas(d.h);
    fillPreviewAtlas(atlas, cancel, nullptr, 0, {});
    return atlas;
}

void Cube::fillPreviewAtlas(PreviewAtlas& atlas, volatile LONG* cancel, std::atomic<int>* priorityBand,
                            int firstBand, const std::function<void(int)>& onBandReady) {
    if (atlas.empty()) return;
    const auto& h = d.h;
    const int step = atlas.step;
    const size_t pixels = size_t(atlas.width)*atlas.height;
    std::vector<double> finiteValues;
    finiteValues.reserve(pixels);
    const auto storeBand = [&](int bandIndex, const double* values) {
        if (cancel && InterlockedCompareExchange(cancel, 0, 0)) throw std::runtime_error("Cancelled");
        finiteValues.clear();
        for (size_t i = 0; i < pixels; ++i) {
            if (std::isfinite(values[i])) finiteValues.push_back(values[i]);
        }
        const auto clipped = displayLimits(finiteValues, 0);
        const auto range = displayLimits(finiteValues, 1);
        auto* dest = atlas.tones.data() + size_t(bandIndex)*pixels;
        for (size_t i = 0; i < pixels; ++i) {
            const double v = values[i];
            if (!std::isfinite(v)) dest[i] = {InvalidPreviewTone, InvalidPreviewTone};
            else dest[i] = {
                uint16_t(displayTone(v, clipped[0], clipped[1])),
                uint16_t(displayTone(v, range[0], range[1]))
            };
        }
        // Publish an entire band before the UI can read its pixels.
        atlas.ready[bandIndex].store(true, std::memory_order_release);
        if (onBandReady) onBandReady(bandIndex);
    };

    if (h.interleave == "bsq") {
        // A BSQ atlas only needs one sampled band in working memory.
        int sequential = 0;
        while (sequential < h.bands) {
            const int requested = priorityBand ? priorityBand->exchange(-1, std::memory_order_relaxed) : -1;
            int b = requested;
            if (b < 0 || b >= h.bands || atlas.hasFrame(b)) b = (firstBand + sequential++) % h.bands;
            if (atlas.hasFrame(b)) continue;
            auto values = band(b, step, cancel);
            storeBand(b, values.data());
        }
    } else {
        // One BIL row contains all bands.
        const size_t row = size_t(h.samples)*h.bands*h.bytes;
        std::vector<double> values(pixels*h.bands);
        buffer.resize(row);
        for (int y = 0, dy = 0; y < h.lines; y += step, ++dy) {
            if (cancel && InterlockedCompareExchange(cancel, 0, 0)) throw std::runtime_error("Cancelled");
            readAt(h.offset + index(0,y,0)*h.bytes, buffer.data(), row);
            for (int b = 0; b < h.bands; ++b) {
                auto* dest = values.data() + size_t(b)*pixels + size_t(dy)*atlas.width;
                const auto* source = buffer.data() + size_t(b)*h.samples*h.bytes;
                for (int x = 0; x < atlas.width; ++x) dest[x] = decode(source + size_t(x)*step*h.bytes);
            }
        }
        for (int b = 0; b < h.bands; ++b) storeBand(b, values.data() + size_t(b)*pixels);
    }
}
std::vector<double> standardNormalVariate(const std::vector<double>& spectrum) {
    double scale=0;
    for(double v:spectrum)if(std::isfinite(v))scale=std::max(scale,std::abs(v));
    std::vector<double> result(spectrum.size(),NaN);
    if(!scale)return result;
    size_t n=0;
    double mean=0,m2=0;
    for(double v:spectrum){
        if(!std::isfinite(v))continue;
        v/=scale;
        const double delta=v-mean;
        mean+=delta/++n;
        m2+=delta*(v-mean);
    }
    if(n<2||m2<=0)return result;
    const double sd=std::sqrt(m2/(n-1));
    if(!sd)return result;
    for(size_t i=0;i<spectrum.size();++i)
        if(std::isfinite(spectrum[i]))result[i]=(spectrum[i]/scale-mean)/sd;
    return result;
}

void exportSpectra(const std::wstring& path,const Dataset& d,const std::vector<Spectrum>& series,bool reflectance,
                   const std::vector<SampleInfo>& samples,bool snv) {
    if(reflectance&&!(d.h.scale>0))throw std::runtime_error("Reflectance scale factor is unavailable");
    if(!samples.empty()&&samples.size()!=series.size())throw std::runtime_error("Sample metadata count does not match spectra");
    std::ostringstream out;out.imbue(std::locale::classic());out<<"\xef\xbb\xbf"<<quote(utf8(snv?L"SNV；行：样本（坐标/范围）；列：波长":L"行：样本（坐标/范围）；列：波长"))<<std::setprecision(15);
    for(int b=0;b<d.h.bands;b++){out<<',';if(d.h.wavelengths.empty())out<<"Band_"<<b+1;else out<<d.h.wavelengths[b];}
    if(!samples.empty())out<<','<<quote(utf8(L"品牌"))<<','<<quote(utf8(L"种类"))<<','<<quote(utf8(L"目标值"));
    out<<"\r\n";
    const double divisor=reflectance?d.h.scale:1.;
    for(size_t i=0;i<series.size();i++){const auto& s=series[i];
        std::string label=utf8(s.label);label.erase(std::remove(label.begin(),label.end(),' '),label.end());
        if(s.circle.active())label+=" (cx="+std::to_string(s.circle.x)+",cy="+std::to_string(s.circle.y)+",r="+std::to_string(s.circle.radius)+")";
        else if(s.width==1&&s.height==1)label+=" (x="+std::to_string(s.x)+",y="+std::to_string(s.y)+")";
        else label+=" (x1="+std::to_string(s.x)+",y1="+std::to_string(s.y)+",x2="+std::to_string(s.x+s.width-1)+",y2="+std::to_string(s.y+s.height-1)+")";
        out<<quote(label);
        const auto transformed=snv?standardNormalVariate(s.mean):std::vector<double>();
        const auto& values=snv?transformed:s.mean;
        for(int b=0;b<d.h.bands;b++){out<<',';if(std::isfinite(values[b]))out<<values[b]/(snv?1.:divisor);}
        if(!samples.empty()){const auto& info=samples[i];out<<','<<quote(utf8(info.brand))<<','<<quote(utf8(info.kind))<<','<<utf8(info.target);}out<<"\r\n";
    }
    writeText(path,out.str());
}
void exportBandStatistics(const std::wstring& path,const Dataset& d,const std::vector<Spectrum>& series,
                          bool reflectance,const std::vector<SampleInfo>& samples) {
    const double divisor=reflectance?d.h.scale:1.;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<"\xef\xbb\xbf"<<utf8(L"样本编号,品牌,种类,目标值,形状,x,y,宽,高,圆心x,圆心y,半径,波段号,波长,波长单位,均值,总体标准差,有效像素数,数值类型,读数文件")<<"\r\n";
    out<<std::setprecision(17);
    for(size_t i=0;i<series.size();++i){
        const auto& s=series[i];
        const auto& sample=samples.at(i);
        const auto& circle=s.circle;
        std::ostringstream row;
        row.imbue(std::locale::classic());
        row<<quote(utf8(sample.id))<<','<<quote(utf8(sample.brand))<<','<<quote(utf8(sample.kind))<<','<<quote(utf8(sample.target))
           <<','<<utf8(circle.active()?L"圆形":s.width>1||s.height>1?L"矩形":L"点")
           <<','<<s.x<<','<<s.y<<','<<s.width<<','<<s.height<<',';
        if(circle.active())row<<circle.x<<','<<circle.y<<','<<circle.radius;
        else row<<",,";
        const std::string prefix=row.str();
        for(int b=0;b<d.h.bands;++b){
            out<<prefix<<','<<b+1<<',';
            if(!d.h.wavelengths.empty())out<<d.h.wavelengths[b];
            out<<','<<quote(utf8(d.h.unit))<<',';
            if(std::isfinite(s.mean[b]))out<<s.mean[b]/divisor;
            out<<',';
            if(std::isfinite(s.sd[b]))out<<s.sd[b]/divisor;
            out<<','<<s.count[b]<<','<<utf8(reflectance?L"反射率":L"原始存储值")<<','<<quote(utf8(basename(d.dataPath)))<<"\r\n";
        }
    }
    writeText(path,out.str());
}
// Development diagnostics in the original inspection format.
static void exportDiagnosticSpectra(const std::wstring& path,const Dataset& d,const std::vector<Spectrum>& series) {
    std::ostringstream out;out.imbue(std::locale::classic());out<<"\xef\xbb\xbf";
    out<<"Source,"<<quote(utf8(d.dataPath))<<"\r\nHeader,"<<quote(utf8(d.headerPath))<<"\r\nHeader_inferred,"<<(d.h.inferred?"true":"false")<<"\r\n";
    out<<"Coordinates,zero-based; x=column; y=row; ROI bounds inclusive\r\nValues,stored values; no implicit reflectance calibration; SD=population standard deviation\r\n";
    out<<"Wavelength_unit,"<<quote(utf8(d.h.unit.empty()?L"unspecified":d.h.unit))<<"\r\nReflectance_scale_factor,"<<d.h.scale<<"\r\nBand,Wavelength";
    for(const auto& s:series){std::string p=utf8(s.label)+" [x="+std::to_string(s.x)+" y="+std::to_string(s.y)+" w="+std::to_string(s.width)+" h="+std::to_string(s.height)+"]";out<<','<<quote(p+" Mean")<<','<<quote(p+" SD")<<','<<quote(p+" N");if(d.h.scale>0)out<<','<<quote(p+" Scaled_mean")<<','<<quote(p+" Scaled_SD");}
    out<<"\r\n"<<std::setprecision(17);
    for(int b=0;b<d.h.bands;b++){out<<b+1<<',';if(!d.h.wavelengths.empty())out<<d.h.wavelengths[b];for(const auto& s:series){out<<',';if(std::isfinite(s.mean[b]))out<<s.mean[b];out<<',';if(std::isfinite(s.sd[b]))out<<s.sd[b];out<<','<<s.count[b];if(d.h.scale>0){out<<',';if(std::isfinite(s.mean[b]))out<<s.mean[b]/d.h.scale;out<<',';if(std::isfinite(s.sd[b]))out<<s.sd[b]/d.h.scale;}}out<<"\r\n";}
    writeText(path,out.str());
}
static std::string json(const std::wstring& s){std::string r="\"";for(unsigned char c:utf8(s)){if(c=='"'||c=='\\'){r+='\\';r+=c;}else if(c<32){char b[8];sprintf(b,"\\u%04x",c);r+=b;}else r+=c;}return r+'"';}
void exportInspect(const std::wstring& folder,const Dataset& d,const Spectrum& p,const Spectrum& roi,const Image& im) {
    CreateDirectoryW(folder.c_str(),nullptr);std::ostringstream o;o.imbue(std::locale::classic());o<<std::setprecision(17);
    o<<"{\"source\":"<<json(d.dataPath)<<",\"header\":"<<json(d.headerPath)<<",\"samples\":"<<d.h.samples<<",\"lines\":"<<d.h.lines<<",\"bands\":"<<d.h.bands<<",\"type\":"<<d.h.type<<",\"interleave\":\""<<d.h.interleave<<"\",\"inferred\":"<<(d.h.inferred?"true":"false")<<",\"preview_width\":"<<im.width<<",\"preview_height\":"<<im.height<<"}";
    writeText(folder+L"\\metadata.json",o.str());
    exportSpectra(folder+L"\\spectra.csv",d,{p,roi},d.h.scale>0);
    exportSpectra(folder+L"\\spectra_raw.csv",d,{p,roi},false);
    exportDiagnosticSpectra(folder+L"\\statistics.csv",d,{p,roi});
    BITMAPFILEHEADER bh={};BITMAPINFOHEADER bi={};bh.bfType=0x4d42;bh.bfOffBits=sizeof bh+sizeof bi;bh.bfSize=bh.bfOffBits+(DWORD)(im.pixels.size()*4);bi.biSize=sizeof bi;bi.biWidth=im.width;bi.biHeight=-im.height;bi.biPlanes=1;bi.biBitCount=32;bi.biCompression=BI_RGB;
    FILE* f=_wfopen((folder+L"\\preview.bmp").c_str(),L"wb");if(!f)throw std::runtime_error("Cannot write preview");bool ok=fwrite(&bh,1,sizeof bh,f)==sizeof bh&&fwrite(&bi,1,sizeof bi,f)==sizeof bi&&fwrite(im.pixels.data(),4,im.pixels.size(),f)==im.pixels.size();if(fclose(f))ok=false;if(!ok)throw std::runtime_error("Preview write failed");
}
}
