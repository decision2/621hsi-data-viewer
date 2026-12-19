#pragma once
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include <map>
#include <cstdint>
#include <memory>
#include <array>
#include <atomic>
#include <functional>

namespace hsi {
std::string utf8(const std::wstring& s);
std::wstring wide(const std::string& s);
std::wstring basename(const std::wstring& s);
std::wstring dirname(const std::wstring& s);
std::wstring stem(const std::wstring& s);
std::wstring lower(std::wstring s);
bool exists(const std::wstring& path);
uint64_t fileSize(const std::wstring& path);
std::string readText(const std::wstring& path);
void writeText(const std::wstring& path, const std::string& text);
struct Header {
    int samples=0, lines=0, bands=0, type=0, bytes=0, byteOrder=0;
    uint64_t offset=0;
    std::string interleave;
    std::vector<double> wavelengths;
    std::vector<int> defaults;
    std::wstring unit, warning, source;
    bool inferred=false, hasIgnore=false;
    double ignore=0, scale=0;
};
struct Dataset {
    std::wstring dataPath, headerPath, label;
    Header h;
};
struct RoiCircle {
    int x=0, y=0, radius=-1;
    bool active() const { return radius >= 0; }
};
struct Spectrum {
    std::wstring label;
    int x=0, y=0, width=1, height=1;
    RoiCircle circle;
    std::vector<double> mean, sd;
    std::vector<uint64_t> count;
};
struct SampleInfo { std::wstring id,brand,kind,content,bag,tube; };
bool hasFlourBags(const std::vector<SampleInfo>& rows);
bool hasTubeNumbers(const std::vector<SampleInfo>& rows);
constexpr size_t MaxSelections=20;
struct Image {
    int width=0, height=0;
    std::vector<uint32_t> pixels;
    double low[3]={0,0,0}, high[3]={0,0,0};
};
struct PreviewAtlas {
    enum { MaxSide = 160 };
    int width = 0, height = 0, bands = 0, step = 1;
    // One tone per stretch mode. 256 marks an invalid pixel.
    std::vector<std::array<uint16_t, 2>> tones;
    std::unique_ptr<std::atomic<bool>[]> ready;
    PreviewAtlas() = default;
    explicit PreviewAtlas(const Header& header);
    bool empty() const { return tones.empty(); }
    bool hasFrame(int band) const;
    Image frame(int band, int stretch) const;
};
Header parseHeader(const std::wstring& path);
Dataset resolve(const std::wstring& path);
std::vector<std::wstring> scan(const std::wstring& folder);
std::wstring kind(const std::wstring& path);
class Cube {
    struct RoiAccumulator;
    HANDLE file=INVALID_HANDLE_VALUE;
    uint64_t length=0;
    std::vector<unsigned char> buffer;
    void readAt(uint64_t offset, void* dest, size_t bytes);
    double decode(const unsigned char* p) const;
    void decodeBandRow(const unsigned char* source, size_t stride, double* dest, int count) const;
    uint64_t index(int x,int y,int band) const;
public:
    Dataset d;
    explicit Cube(const Dataset& dataset);
    ~Cube();
    Cube(const Cube&)=delete;
    Cube& operator=(const Cube&)=delete;
    double value(int x,int y,int band);
    std::vector<double> bandProfiles(int y,int x,int width,int first,int count);
    std::vector<double> band(int band, int step=1, volatile LONG* cancel=nullptr);
    Spectrum spectrum(int x,int y,int width=1,int height=1, volatile LONG* cancel=nullptr,
                      const RoiCircle& circle=RoiCircle());
    std::vector<Spectrum> circleSpectra(const std::vector<RoiCircle>& circles, volatile LONG* cancel=nullptr);
    Image render(const int bands[3], bool gray, int stretch, int maxSide=2048, volatile LONG* cancel=nullptr);
    void fillPreviewAtlas(PreviewAtlas& atlas, volatile LONG* cancel, std::atomic<int>* priorityBand,
                          int firstBand, const std::function<void(int)>& onBandReady);
};
struct SnvRange {
    double lo=0,hi=0;
    bool active() const {return lo!=0||hi!=0;}
    bool contains(const Header& h,int b) const {
        return !active()||(!h.wavelengths.empty()&&h.wavelengths[b]>=lo&&h.wavelengths[b]<=hi);
    }
    int validate(const Header& h) const;
};
std::vector<double> snvSpectrum(const std::vector<double>& values,const Header& h,const SnvRange& range);
std::vector<double> standardNormalVariate(const std::vector<double>& spectrum);
void exportSpectra(const std::wstring& path, const Dataset& d, const std::vector<Spectrum>& series, bool reflectance,
                   const std::vector<SampleInfo>& samples={}, bool snv=false,const SnvRange& range=SnvRange());
void exportBandStatistics(const std::wstring& path, const Dataset& d, const std::vector<Spectrum>& series,
                          bool reflectance, const std::vector<SampleInfo>& samples);
void exportInspect(const std::wstring& folder, const Dataset& d, const Spectrum& p, const Spectrum& roi, const Image& image);
}
