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
#include <unordered_set>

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
    std::vector<std::wstring> headers;
    std::unordered_set<std::wstring> unconventional;
    WIN32_FIND_DATAW f;
    HANDLE h=FindFirstFileW((folder+L"\\*").c_str(),&f);
    if(h==INVALID_HANDLE_VALUE)return;
    do{
        std::wstring n=f.cFileName;
        if(n==L"."||n==L".."||(f.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        auto path=folder+L"\\"+n;
        if(f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){scanInto(path,r,depth+1);continue;}
        auto p=n.find_last_of(L'.');
        const auto ext=p==n.npos?L"":lower(n.substr(p));
        if(ext==L".raw"||ext==L".dat"||ext==L".img"||ext==L".bil"||ext==L".bip"||ext==L".bsq")r.push_back(path);
        else if(ext==L".hdr")headers.push_back(path);
        else unconventional.insert(lower(n));
    }while(FindNextFileW(h,&f));
    FindClose(h);
    // Conventional data files are already listed. Parse only headers for unusual names.
    for(const auto& hdr:headers){
        const auto base=stem(hdr);
        if(!unconventional.count(lower(basename(base))))continue;
        try{if(resolve(hdr).dataPath==base)r.push_back(base);}catch(const std::exception&){}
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
template<class T> static T nativeSample(const unsigned char* source) {
    T value;
    memcpy(&value,source,sizeof(value));
    return value;
}
template<class T,bool HasIgnore> static void decodeNativeRow(const unsigned char* source,size_t stride,double* dest,int count,double ignore) {
    for(int i=0;i<count;++i){
        const double value=nativeSample<T>(source+size_t(i)*stride);
        dest[i]=(!std::isfinite(value)||(HasIgnore&&value==ignore))?NaN:value;
    }
}
void Cube::decodeBandRow(const unsigned char* source,size_t stride,double* dest,int count) const {
    const auto& h=d.h;
    if(h.byteOrder==0&&h.type==12){
        if(h.hasIgnore)decodeNativeRow<uint16_t,true>(source,stride,dest,count,h.ignore);
        else decodeNativeRow<uint16_t,false>(source,stride,dest,count,h.ignore);
    }else if(h.byteOrder==0&&h.type==4){
        if(h.hasIgnore)decodeNativeRow<float,true>(source,stride,dest,count,h.ignore);
        else decodeNativeRow<float,false>(source,stride,dest,count,h.ignore);
    }else{
        for(int i=0;i<count;++i)dest[i]=decode(source+size_t(i)*stride);
    }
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
// Read a short horizontal profile across bands. One contiguous read for BIL/BIP.
std::vector<double> Cube::bandProfiles(int y,int x,int width,int first,int count){
    const Header& h=d.h;
    if(y<0||y>=h.lines||x<0||width<1||width>h.samples-x||first<0||count<1||
       count>h.bands-first||uint64_t(width)*count>(16u<<20))throw std::runtime_error("Invalid profile");
    std::vector<double> out(size_t(width)*count);
    const auto start=index(x,y,first);
    uint64_t bytes=(index(x+width-1,y,first+count-1)-start+1)*h.bytes;
    bool split=h.interleave=="bsq"||bytes>(32u<<20);
    if(split)bytes=(index(x+width-1,y,first)-start+1)*h.bytes;
    if(bytes>(128u<<20))throw std::runtime_error("Profile too large");
    buffer.resize(size_t(bytes));
    if(!split)readAt(h.offset+start*h.bytes,buffer.data(),buffer.size());
    for(int i=0;i<count;++i){
        auto pos=index(x,y,first+i);
        if(split)readAt(h.offset+pos*h.bytes,buffer.data(),buffer.size());
        decodeBandRow(buffer.data()+(split?0:(pos-start)*h.bytes),
            size_t(h.bytes)*(h.interleave=="bip"?h.bands:1),out.data()+size_t(i)*width,width);
    }
    return out;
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
            decodeBandRow(source,xStride,dest,w);
        }
        y += contiguous ? rows : step;
    }
    return out;
}
struct IntegerBandMoments {
    uint64_t sum=0,squares=0,count=0;
};
template<class T,int Bias,bool HasIgnore>
static void addIntegerSpan(IntegerBandMoments& acc,const unsigned char* source,int count,size_t stride,double ignore) {
    uint64_t sum=0,squares=0,valid=0;
    for(int i=0;i<count;++i){
        const int raw=nativeSample<T>(source+size_t(i)*stride);
        if(HasIgnore&&raw==ignore)continue;
        const uint32_t value=raw+Bias;
        sum+=value;squares+=value*value;++valid;
    }
    acc.sum+=sum;acc.squares+=squares;acc.count+=valid;
}
// Manual and automatic ROIs share the same clipping, ignore rules, and statistics.
struct Cube::RoiAccumulator {
    const Cube& cube;
    Spectrum s;
    std::vector<IntegerBandMoments> moments;
    using AccumulateInteger=void (*)(IntegerBandMoments&,const unsigned char*,int,size_t,double);
    AccumulateInteger accumulate=nullptr;
    int bias=0;

    RoiAccumulator(const Cube& source,int x,int y,int width,int height,const RoiCircle& circle):cube(source) {
        const auto& h=cube.d.h;
        if(circle.active()){
            if(circle.x<0||circle.y<0||circle.x>=h.samples||circle.y>=h.lines)
                throw std::runtime_error("Invalid circle center");
            x=std::max<int64_t>(0,int64_t(circle.x)-circle.radius);
            y=std::max<int64_t>(0,int64_t(circle.y)-circle.radius);
            width=std::min<int64_t>(h.samples,int64_t(circle.x)+circle.radius+1)-x;
            height=std::min<int64_t>(h.lines,int64_t(circle.y)+circle.radius+1)-y;
        }
        if(x<0||y<0||width<1||height<1||x>h.samples-width||y>h.lines-height)
            throw std::runtime_error("Invalid pixel/ROI bounds");
        s.x=x;s.y=y;s.width=width;s.height=height;s.circle=circle;
        s.mean.resize(h.bands);s.sd.resize(h.bands);s.count.resize(h.bands);
        // The worst-case squared sum of uint16_t readings fits at this pixel count.
        if(h.byteOrder==0&&uint64_t(width)*height<=UINT32_MAX){
            if(h.type==12)accumulate=h.hasIgnore?addIntegerSpan<uint16_t,0,true>:addIntegerSpan<uint16_t,0,false>;
            if(h.type==2){
                bias=32768;
                accumulate=h.hasIgnore?addIntegerSpan<int16_t,32768,true>:addIntegerSpan<int16_t,32768,false>;
            }
            if(h.type==1)accumulate=h.hasIgnore?addIntegerSpan<uint8_t,0,true>:addIntegerSpan<uint8_t,0,false>;
        }
        if(accumulate)moments.resize(h.bands);
    }
    std::array<int,2> spanAt(int y)const {
        const auto& c=s.circle;
        if(!c.active())return {s.x,s.x+s.width};
        const int64_t dy=y-c.y;
        const int dx=int(std::sqrt(double(int64_t(c.radius)*c.radius-dy*dy)));
        return {int(std::max<int64_t>(s.x,int64_t(c.x)-dx)),
                int(std::min<int64_t>(s.x+s.width,int64_t(c.x)+dx+1))};
    }
    void consume(int b,const unsigned char* data,int pixels,size_t stride){
        if(accumulate){accumulate(moments[b],data,pixels,stride,cube.d.h.ignore);return;}
        uint64_t n=s.count[b];
        double mean=s.mean[b],m2=s.sd[b];
        for(int i=0;i<pixels;++i){
            const double value=cube.decode(data+size_t(i)*stride);
            if(!std::isfinite(value))continue;
            const double delta=value-mean;
            mean+=delta/++n;m2+=delta*(value-mean);
        }
        s.count[b]=n;s.mean[b]=mean;s.sd[b]=m2;
    }
    Spectrum finish(){
        for(int b=0;b<cube.d.h.bands;++b){
            if(accumulate){
                const auto& acc=moments[b];
                s.count[b]=acc.count;
                if(acc.count){
                    const uint64_t center=acc.sum/acc.count,remainder=acc.sum%acc.count;
                    // Center the sum of squares using integers before converting to double.
                    const uint64_t centered=acc.squares-center*acc.sum-center*remainder;
                    const double fraction=double(remainder)/acc.count;
                    s.mean[b]=double(center)-bias+fraction;
                    s.sd[b]=sqrt(std::max(0.0,double(centered)/acc.count-fraction*fraction));
                }
            }else if(s.count[b])s.sd[b]=sqrt(std::max(0.0,s.sd[b]/s.count[b]));
            if(!s.count[b])s.mean[b]=s.sd[b]=NaN;
        }
        return std::move(s);
    }
};

Spectrum Cube::spectrum(int x,int y,int width,int height,volatile LONG* cancel,const RoiCircle& circle) {
    const auto& h=d.h;
    RoiAccumulator roi(*this,x,y,width,height,circle);
    x=roi.s.x;y=roi.s.y;width=roi.s.width;height=roi.s.height;
    auto canceled=[&](){if(cancel&&InterlockedCompareExchange(cancel,0,0))throw std::runtime_error("Cancelled");};
    if(width==1&&height==1) {
        if(h.interleave=="bip"||h.interleave=="bil"){
            const size_t stride=size_t(h.bytes)*(h.interleave=="bil"?h.samples:1);
            const uint64_t bytes=(uint64_t(h.bands)-1)*stride+h.bytes;
            if(bytes<=128*1024*1024){
                buffer.resize(static_cast<size_t>(bytes));
                readAt(h.offset+index(x,y,0)*h.bytes,buffer.data(),buffer.size());
                for(int b=0;b<h.bands;++b)roi.consume(b,buffer.data()+b*stride,1,h.bytes);
            }else{
                unsigned char value[8];
                for(int b=0;b<h.bands;++b){
                    canceled();readAt(h.offset+index(x,y,b)*h.bytes,value,h.bytes);roi.consume(b,value,1,h.bytes);
                }
            }
        }else{
            unsigned char value[8];
            for(int b=0;b<h.bands;++b){
                canceled();readAt(h.offset+index(x,y,b)*h.bytes,value,h.bytes);roi.consume(b,value,1,h.bytes);
            }
        }
    } else if(h.interleave=="bil"||h.interleave=="bip") {
        const bool bip=h.interleave=="bip";
        const uint64_t readBytes=uint64_t(bip?width:h.samples)*h.bands*h.bytes;
        if(readBytes>128*1024*1024)throw std::runtime_error("Data row exceeds 128 MB buffer limit");
        buffer.resize(static_cast<size_t>(readBytes));
        for(int iy=y;iy<y+height;iy++) {
            canceled();readAt(h.offset+index(bip?x:0,iy,0)*h.bytes,buffer.data(),buffer.size());
            const auto span=roi.spanAt(iy);
            for(int b=0;b<h.bands;++b){
                const size_t pos=bip?size_t(span[0]-x)*h.bands+b:size_t(b)*h.samples+span[0];
                roi.consume(b,buffer.data()+pos*h.bytes,span[1]-span[0],size_t(h.bytes)*(bip?h.bands:1));
            }
        }
    } else {
        std::vector<std::array<int,2>> spans(height);
        for(int row=0;row<height;++row)spans[row]=roi.spanAt(y+row);
        const size_t rowBytes=size_t(width)*h.bytes,stride=size_t(h.samples)*h.bytes;
        if(rowBytes>128*1024*1024)throw std::runtime_error("Data row exceeds buffer limit");
        // Batch reads when the selection occupies enough of each scan line.
        const int batch=width>=std::max(1,h.samples/8)?int(std::max<size_t>(1,512*1024/stride)):1;
        buffer.resize(size_t(std::min(batch,height)-1)*stride+rowBytes);
        for(int b=0;b<h.bands;++b)for(int iy=y;iy<y+height;){
            canceled();
            const int rows=std::min(batch,y+height-iy);
            readAt(h.offset+index(x,iy,b)*h.bytes,buffer.data(),size_t(rows-1)*stride+rowBytes);
            for(int row=0;row<rows;++row){
                const auto& span=spans[iy-y+row];
                roi.consume(b,buffer.data()+size_t(row)*stride+size_t(span[0]-x)*h.bytes,span[1]-span[0],h.bytes);
            }
            iy+=rows;
        }
    }
    return roi.finish();
}

std::vector<Spectrum> Cube::circleSpectra(const std::vector<RoiCircle>& circles,volatile LONG* cancel) {
    std::vector<Spectrum> result;
    if(circles.empty())return result;
    const auto& h=d.h;
    const auto checkCancel=[&](){if(cancel&&InterlockedCompareExchange(cancel,0,0))throw std::runtime_error("Cancelled");};
    const uint64_t rowBytes=uint64_t(h.samples)*h.bands*h.bytes;
    for(const auto& c:circles)if(!c.active())throw std::runtime_error("Invalid circle radius");
    result.reserve(circles.size());
    if(h.interleave!="bil"||circles.size()==1||rowBytes>128*1024*1024){
        for(const auto& c:circles){
            checkCancel();
            result.push_back(spectrum(c.x,c.y,1,1,cancel,c));
        }
        return result;
    }

    // In BIL, one scan line contains every wavelength of all the wells on that row.
    // Skip gaps between wells and retain input order even when ROIs overlap.
    std::vector<RoiAccumulator> batch;
    batch.reserve(circles.size());
    int y=h.lines;
    for(const auto& c:circles){
        checkCancel();
        batch.emplace_back(*this,c.x,c.y,1,1,c);
        y=std::min(y,batch.back().s.y);
    }
    buffer.resize(size_t(rowBytes));
    while(y<h.lines){
        checkCancel();
        int next=h.lines;
        bool loaded=false;
        for(auto& roi:batch){
            const int start=roi.s.y,end=start+roi.s.height;
            if(y<start){next=std::min(next,start);continue;}
            if(y>=end)continue;
            if(y+1<end)next=y+1;
            if(!loaded){
                readAt(h.offset+index(0,y,0)*h.bytes,buffer.data(),buffer.size());
                loaded=true;
            }
            const auto span=roi.spanAt(y);
            for(int b=0;b<h.bands;++b){
                const size_t offset=(size_t(b)*h.samples+span[0])*h.bytes;
                roi.consume(b,buffer.data()+offset,span[1]-span[0],h.bytes);
            }
        }
        y=next;
    }
    checkCancel();
    for(auto& roi:batch)result.push_back(roi.finish());
    return result;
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
    // An interleaved RGB image needs one row read, regardless of channel count.
    const bool sharedBip=!gray&&h.interleave=="bip";
    if(sharedBip){
        const uint64_t row=uint64_t(h.samples)*h.bands*h.bytes;
        if(row>128*1024*1024)throw std::runtime_error("A data row exceeds the 128 MB buffer limit");
        for(int c=0;c<3;++c){
            if(bands[c]<0||bands[c]>=h.bands)throw std::runtime_error("Invalid RGB band");
            values[c].resize(size_t(im.width)*im.height);
        }
        buffer.resize(size_t(row));
        for(int iy=0;iy<im.height;++iy){
            if(cancel&&InterlockedCompareExchange(cancel,0,0))throw std::runtime_error("Cancelled");
            readAt(h.offset+index(0,iy*step,0)*h.bytes,buffer.data(),buffer.size());
            for(int c=0;c<3;++c){
                decodeBandRow(buffer.data()+size_t(bands[c])*h.bytes,size_t(step)*h.bands*h.bytes,
                              values[c].data()+size_t(iy)*im.width,im.width);
            }
        }
    }
    for(int c=0;c<channels;c++) {
        if(cancel&&InterlockedCompareExchange(cancel,0,0))throw std::runtime_error("Cancelled");
        if(!sharedBip)values[c]=band(bands[c],step,cancel);
        std::vector<double> sample;sample.reserve(65536);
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

    auto adjacent=[&](int index){
        int delta=index%2?-(index+1)/2:index/2;
        return (firstBand+h.bands+delta)%h.bands;
    };
    if (h.interleave == "bsq") {
        // A BSQ atlas only needs one sampled band in working memory.
        // Prioritize the selected band's two neighbours before filling the rest.
        int sequential = 0;
        while (sequential < h.bands) {
            const int requested = priorityBand ? priorityBand->exchange(-1, std::memory_order_relaxed) : -1;
            int b = requested;
            if (b < 0 || b >= h.bands || atlas.hasFrame(b)) b = adjacent(sequential++);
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
                decodeBandRow(source,size_t(step)*h.bytes,dest,atlas.width);
            }
        }
        int sequential=0;
        while(sequential<h.bands){
            int b=priorityBand?priorityBand->exchange(-1,std::memory_order_relaxed):-1;
            if(b<0||b>=h.bands||atlas.hasFrame(b))b=adjacent(sequential++);
            if(!atlas.hasFrame(b))storeBand(b,values.data()+size_t(b)*pixels);
        }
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

int SnvRange::validate(const Header& h) const {
    if(!active())return h.bands;
    if(!std::isfinite(lo)||!std::isfinite(hi)||lo<0||lo>=hi)
        throw std::runtime_error(u8"请填写递增的起止波长。");
    if(h.wavelengths.empty())throw std::runtime_error(u8"文件没有波长信息，请使用全波段 SNV。");
    int n=0;
    for(int b=0;b<h.bands;++b)if(contains(h,b))++n;
    if(n<2)throw std::runtime_error(u8"SNV 范围内不足两个波段，请检查波长范围和单位。");
    return n;
}
std::vector<double> snvSpectrum(const std::vector<double>& values,const Header& h,const SnvRange& range){
    if(!range.active())return standardNormalVariate(values);
    range.validate(h);
    if(values.size()!=size_t(h.bands))throw std::runtime_error("SNV axis mismatch");
    auto masked=values;
    for(int b=0;b<h.bands;++b)if(!range.contains(h,b))masked[b]=NaN;
    return standardNormalVariate(masked);
}

bool hasFlourBags(const std::vector<SampleInfo>& rows) {
    return std::any_of(rows.begin(),rows.end(),[](const SampleInfo& row){return !row.bag.empty();});
}
bool hasTubeNumbers(const std::vector<SampleInfo>& rows) {
    return std::any_of(rows.begin(),rows.end(),[](const SampleInfo& row){return !row.tube.empty();});
}

void exportSpectra(const std::wstring& path,const Dataset& d,const std::vector<Spectrum>& series,bool reflectance,
                   const std::vector<SampleInfo>& samples,bool snv,const SnvRange& range) {
    if(reflectance&&!(d.h.scale>0))throw std::runtime_error("Reflectance scale factor is unavailable");
    if(!samples.empty()&&samples.size()!=series.size())throw std::runtime_error("Sample metadata count does not match spectra");
    std::ostringstream out;out.imbue(std::locale::classic());out<<"\xef\xbb\xbf"<<quote(utf8(snv?L"SNV；行：样本（坐标/范围）；列：波长":L"行：样本（坐标/范围）；列：波长"))<<std::setprecision(15);
    for(int b=0;b<d.h.bands;b++){if(snv&&!range.contains(d.h,b))continue;out<<',';if(d.h.wavelengths.empty())out<<"Band_"<<b+1;else out<<d.h.wavelengths[b];}
    const bool hasBag=hasFlourBags(samples);
    const bool hasTube=hasTubeNumbers(samples);
    if(!samples.empty())out<<','<<quote(utf8(L"品牌"))<<','<<quote(utf8(L"槽位筋度"))<<','<<quote(utf8(L"内容"));
    if(hasBag)out<<','<<utf8(L"袋号");
    if(hasTube)out<<','<<utf8(L"管编号");
    out<<"\r\n";
    const double divisor=reflectance?d.h.scale:1.;
    for(size_t i=0;i<series.size();i++){const auto& s=series[i];
        std::string label=utf8(s.label);label.erase(std::remove(label.begin(),label.end(),' '),label.end());
        if(s.circle.active())label+=" (cx="+std::to_string(s.circle.x)+",cy="+std::to_string(s.circle.y)+",r="+std::to_string(s.circle.radius)+")";
        else if(s.width==1&&s.height==1)label+=" (x="+std::to_string(s.x)+",y="+std::to_string(s.y)+")";
        else label+=" (x1="+std::to_string(s.x)+",y1="+std::to_string(s.y)+",x2="+std::to_string(s.x+s.width-1)+",y2="+std::to_string(s.y+s.height-1)+")";
        out<<quote(label);
        const auto transformed=snv?snvSpectrum(s.mean,d.h,range):std::vector<double>();
        const auto& values=snv?transformed:s.mean;
        for(int b=0;b<d.h.bands;b++){if(snv&&!range.contains(d.h,b))continue;out<<',';if(std::isfinite(values[b]))out<<values[b]/(snv?1.:divisor);}
        if(!samples.empty()){const auto& info=samples[i];out<<','<<quote(utf8(info.brand))<<','<<quote(utf8(info.kind))<<','<<quote(utf8(info.content));if(hasBag)out<<','<<quote(utf8(info.bag));if(hasTube)out<<','<<quote(utf8(info.tube));}out<<"\r\n";
    }
    writeText(path,out.str());
}
void exportBandStatistics(const std::wstring& path,const Dataset& d,const std::vector<Spectrum>& series,
                          bool reflectance,const std::vector<SampleInfo>& samples) {
    const double divisor=reflectance?d.h.scale:1.;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    const bool hasBag=hasFlourBags(samples);
    const bool hasTube=hasTubeNumbers(samples);
    out<<"\xef\xbb\xbf"<<utf8(L"样本编号,品牌,槽位筋度,内容,形状,x,y,宽,高,圆心x,圆心y,半径,波段号,波长,波长单位,均值,总体标准差,有效像素数,数值类型,读数文件");
    if(hasBag)out<<','<<utf8(L"袋号");
    if(hasTube)out<<','<<utf8(L"管编号");
    out<<"\r\n";
    out<<std::setprecision(17);
    for(size_t i=0;i<series.size();++i){
        const auto& s=series[i];
        const auto& sample=samples.at(i);
        const auto& circle=s.circle;
        std::ostringstream row;
        row.imbue(std::locale::classic());
        row<<quote(utf8(sample.id))<<','<<quote(utf8(sample.brand))<<','<<quote(utf8(sample.kind))<<','<<quote(utf8(sample.content))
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
            out<<','<<s.count[b]<<','<<utf8(reflectance?L"反射率":L"原始存储值")<<','<<quote(utf8(basename(d.dataPath)));
            if(hasBag)out<<','<<quote(utf8(sample.bag));
            if(hasTube)out<<','<<quote(utf8(sample.tube));
            out<<"\r\n";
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
