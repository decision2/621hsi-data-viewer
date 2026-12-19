// Compile with the app's MinGW-w64 compiler:
// g++ -O2 -std=c++11 -static -municode tests/benchmark_plate.cpp src/envi.cpp -o bench.exe
// bench.exe <zkday1_pre folder> <output folder>
#include "../src/plate_detection.h"
#include <sstream>
#include <iomanip>
#include <stdexcept>
#include <iostream>
using namespace hsi;
static double ms(){
    LARGE_INTEGER t,f;QueryPerformanceCounter(&t);QueryPerformanceFrequency(&f);
    return 1000.0*t.QuadPart/f.QuadPart;
}
static double median(std::vector<double> a){
    std::sort(a.begin(),a.end());return a[a.size()/2];
}
static void evaluate(const Image& im,const std::string& scene,int band,std::ostream& csv){
    for(int m=0;m<3;++m){
        const int method=(m+band)%3;
        std::vector<double> times;
        std::vector<PlateHole> holes;
        for(int k=0;k<5;++k){
            double t=ms();
            holes=detectPlate(im,method);
            times.push_back(ms()-t);
        }
        const double dt=median(times);
        if(holes.empty())holes.push_back(PlateHole{});
        for(auto& hole:holes)
            csv<<scene<<","<<band<<","<<method<<","<<std::fixed<<std::setprecision(6)<<dt<<","
               <<hole.id<<","<<hole.x<<","<<hole.y<<","<<hole.radius<<"\n";
    }
}
int wmain(int argc,wchar_t** argv){
    if(argc<3)return 2;
    const std::wstring root=argv[1],dest=argv[2];
    CreateDirectoryW(dest.c_str(),nullptr);
    try{
        const wchar_t* files[]={L"detections.csv",L"range.csv",L"raw.csv",L"raw-range.csv"};
        std::ostringstream csv[4],spec;
        for(auto& out:csv)out<<"scene,band,method,ms,id,x,y,radius\n";
        spec<<"scene,count,individual_ms,batch_ms\n";
        for(int n=352;n<=355;++n){
            const std::string scene="0"+std::to_string(n);
            const std::wstring sample=L"talc_PA66_"+wide(scene);
            for(int raw=0;raw<=1;++raw){
                Dataset d=resolve(root+L"\\"+sample+L"\\capture\\"+(raw?L"":L"REFLECTANCE_")+sample+L".hdr");
                Cube cube(d);
                for(int b=1;b<=d.h.bands;++b){
                    if(raw&&b!=1&&b!=60&&b!=90&&b!=120&&b!=150&&b!=190&&b!=220&&b!=224)continue;
                    int bands[]={b-1,0,0};
                    for(int stretch=0;stretch<2;++stretch){
                        if(stretch&&b!=1&&b!=60&&b!=90&&b!=120&&b!=150&&b!=190&&b!=220&&b!=224)continue;
                        Image img=cube.render(bands,true,stretch,2048);
                        evaluate(img,scene,b,csv[raw*2+stretch]);
                        if(!raw&&!stretch&&b==190){
                            auto detected=detectPlate(img);
                            std::vector<RoiCircle> circles;
                            for(auto& p:detected){RoiCircle c;c.x=p.x;c.y=p.y;c.radius=15;circles.push_back(c);}
                            std::vector<double> times[2];
                            for(int trial=0;trial<12;++trial){
                                std::vector<Spectrum> single,batch;
                                for(int j=0;j<2;++j){
                                    const int version=(trial+j)%2;
                                    const double started=ms();
                                    if(version)batch=cube.circleSpectra(circles,nullptr);
                                    else for(const auto& c:circles)single.push_back(cube.spectrum(c.x,c.y,1,1,nullptr,c));
                                    if(trial)times[version].push_back(ms()-started);
                                }
                                if(single.size()!=batch.size())throw std::runtime_error("Batch count mismatch");
                                for(size_t i=0;i<batch.size();++i)
                                    if(single[i].mean!=batch[i].mean||single[i].sd!=batch[i].sd||single[i].count!=batch[i].count)
                                        throw std::runtime_error("Batch values differ");
                            }
                            spec<<scene<<","<<circles.size()<<","<<median(times[0])<<","<<median(times[1])<<"\n";
                        }
                    }
                }
            }
            std::cout<<scene<<" OK"<<std::endl;
        }
        for(int i=0;i<4;++i)writeText(dest+L"\\"+files[i],csv[i].str());
        writeText(dest+L"\\batch.csv",spec.str());
    }catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
    return 0;
}