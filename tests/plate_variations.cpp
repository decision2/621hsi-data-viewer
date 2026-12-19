// Synthetic checks, independent of the camera scenes. Run after tuning.
// g++ -O2 -std=c++11 -static tests/plate_variations.cpp -o variants.exe
#include "../src/plate_detection.h"
#include <random>
#include <iostream>
#include <map>
int main(){
    std::mt19937 rng(316);
    const int w=640,h=460;
    for(int group=0;group<4;group++){
        int correct=0,expected=0,found=0,ok=0,wrong=0;
        double err=0,maxErr=0;
        for(int t=0;t<100;++t){
            hsi::Image img;img.width=w;img.height=h;img.pixels.resize(w*h);
            auto gray=[](int c){return unsigned(std::min(255,std::max(0,c)))*0x10101;};
            for(int y=0;y<h;y++)for(int x=0;x<w;x++)
                img.pixels[y*w+x]=gray((x<34||x>=w-34?208:14)+x/42+int(rng()%13)-6);
            const int cx=320+int(rng()%171)-85,cy=230+int(rng()%131)-65;
            const int r=16+rng()%12;
            const double angle=(int(rng()%17)-8)*3.14159265/180.0;
            const int missing=t%12+1;
            std::map<int,std::pair<int,int>> ref;
            for(int i=1;i<=12;i++){
                if(group==1&&i==missing)continue;
                if(group==2&&i>=5&&i<=8)continue;
                if(group==3&&i>5)continue;
                const double u=((i-1)/4-1)*2.56*r,v=((i-1)%4-1.5)*2.42*r;
                const int x=cx+int(std::lround(u*cos(angle)-v*sin(angle)));
                const int y=cy+int(std::lround(v*cos(angle)+u*sin(angle)));
                const int level=155+int(rng()%66);
                if(group!=3)ref[i>=5 && i<=8 ? 13-i : i]={x,y};
                for(int j=-r;j<=r;j++)for(int k=-r;k<=r;k++)if(k*k+j*j<=r*r)
                    img.pixels[(y+j)*w+x+k]=gray(level+18*j/r+int(rng()%23)-11);
            }
            auto holes=detectPlate(img);
            expected+=ref.size();found+=holes.size();
            bool exact=holes.size()==ref.size();
            for(const auto& p:holes){
                auto it=ref.find(p.id);
                if(it==ref.end()){++wrong;exact=false;continue;}
                const double d=std::hypot(it->second.first-p.x,it->second.second-p.y);
                if(d>5){++wrong;exact=false;continue;}
                ++correct;err+=d;maxErr=std::max(maxErr,d);
            }
            ok+=exact;
        }
        std::cout<<"group="<<group<<" frames="<<ok<<"/100 expected="<<expected<<" found="<<found
                 <<" correct="<<correct<<" wrong="<<wrong<<" mean="<<(correct?err/correct:0)
                 <<" max="<<maxErr<<"\n";
    }
}