#pragma once
#include "envi.h"
#include <algorithm>
#include <cmath>
#include <vector>

// A location is always stored in the supplied image's coordinate system.
// Radius estimates the usable inscribed circle, independent of user ROI size.
struct PlateHole {int id=0,x=0,y=0;double radius=0;};

// Physical rows are zero-based from the top of the unrotated image.
// The middle column is traversed from bottom to top in both directions of the mapping.
inline int plateHoleId(int column,int row){
    return 4*column+1+(column==1?3-row:row);
}
inline int plateHoleRow(int id){
    int offset=(id-1)%4;
    return (id-1)/4==1?3-offset:offset;
}

namespace plate_detail {
struct Spot {double x,y,r;};
inline int intensity(uint32_t p){
    return int(((p&255)*29+((p>>8)&255)*150+((p>>16)&255)*77)>>8);
}
inline double median(std::vector<double>& v){
    if(v.empty())return 0.;
    std::sort(v.begin(),v.end());
    return (v[(v.size()-1)/2]+v[v.size()/2])*.5;
}
inline int quantile(const int* hist,int count){
    for(int i=0;i<256;++i)if((count-=hist[i])<=0)return i;
    return 255;
}
struct Small {
    int step,w,h,contrast=0,base=0;
    std::vector<unsigned char> light;
    explicit Small(const hsi::Image& src){
        step=std::max(1,(std::max(src.width,src.height)+319)/320);
        w=src.width/step;h=src.height/step;
        light.resize(size_t(w)*h);
        int hist[256]={},n=0;
        // Estimate contrast away from the bright calibration strips on either side.
        for(int y=0;y<h;++y){
            const auto* row=src.pixels.data()+size_t(y*step+(step-1)/2)*src.width+(step-1)/2;
            for(int x=0;x<w;++x){
                int v=intensity(row[x*step]);
                light[y*w+x]=static_cast<unsigned char>(v);
                if(x>=w/5&&x<w-w/5){++hist[v];++n;}
            }
        }
        base=quantile(hist,n/5);
        contrast=quantile(hist,n*98/100)-base;
    }
    std::vector<Spot> components(int depth,double fraction=.60) const {
        std::vector<Spot> spots;
        if(contrast<20||w<30||h<40)return spots;
        const int threshold=base+int(contrast*fraction);
        std::vector<unsigned char> mask(w*h,0);
        for(int y=1;y<h-1;++y)for(int i=y*w+1;i<(y+1)*w-1;++i){
            if(light[i]<threshold)continue;
            if(depth&&(light[i-w]<threshold||light[i+w]<threshold||
                         light[i-1]<threshold||light[i+1]<threshold))continue;
            mask[i]=1;
        }
        for(int layer=1;layer<depth;++layer){
            auto before=mask;
            for(int i=w+1;i<(h-1)*w-1;++i)if(before[i])
                mask[i]=before[i-w]&&before[i+w]&&before[i-1]&&before[i+1];
        }
        std::vector<int> stack;
        const int offset=(step-1)/2;
        const int neighbors[]={-w,-1,1,w};
        for(int p=w;p<w*(h-1);++p){
            if(!mask[p])continue;
            mask[p]=0;stack.push_back(p);
            int left=w,top=h,right=0,bottom=0,sx=0,sy=0,area=0;
            while(!stack.empty()){
                const int i=stack.back();stack.pop_back();
                const int y=i/w,x=i-y*w;
                sx+=x;sy+=y;++area;
                left=std::min(x,left);right=std::max(x,right);
                top=std::min(y,top);bottom=std::max(y,bottom);
                for(int d:neighbors)if(mask[i+d]){
                    mask[i+d]=0;stack.push_back(i+d);
                }
            }
            const int dx=right-left+1,dy=bottom-top+1;
            if(dx<5||dy<5||dx>w/3||dy>h/4||dx*10<dy*6||dy*10<dx*6)continue;
            if(area<dx*dy*.49||area>dx*dy*.94)continue;
            spots.push_back({double(sx)*step/area+offset,double(sy)*step/area+offset,
                             (std::sqrt(area/3.141592653589793)+depth*.95)*step});
            if(spots.size()>50)return {};
        }
        return spots;
    }
};

// Estimate each center from the strongest outward light-to-dark transitions
// on opposed chords. Median aggregation limits the effect of local glare.
inline double axis(const hsi::Image& im,Spot& s,bool vertical,int contrast){
    const int r=int(s.r+.5),a=std::max(1,int(s.r*.16+.5));
    const int w=vertical?im.height:im.width,h=vertical?im.width:im.height;
    const int dx=vertical?im.width:1,dy=vertical?1:im.width;
    const int cx=int((vertical?s.y:s.x)+.5),cy=int((vertical?s.x:s.y)+.5);
    const int lo=std::max(1,int(.53*r)),hi=int(1.4*r+.5);
    std::vector<double> mids,radii;
    mids.reserve(11);radii.reserve(11);
    for(int line=-5;line<=5;++line){
        const int off=int(std::round(r*line*.105));
        if(cy+off<0||cy+off>=h)continue;
        auto* row=im.pixels.data()+dy*(cy+off)+dx*cx;
        double edge[2]={};
        for(int dir:{-1,1}){
            const int last=std::min(hi,(dir>0?w-1-cx:cx)-a);
            int best=0,at=-1;
            const int inc=dir*dx;
            for(int i=lo;i<=last;++i){
                const int v=intensity(row[(i-a)*inc])-intensity(row[(i+a)*inc]);
                if(v>best){best=v;at=i;}
            }
            if(best<contrast*.18)break;
            double sum=0,weight=0;
            for(int i=std::max(lo,at-a);i<=std::min(last,at+a);++i){
                const int v=intensity(row[(i-a)*inc])-intensity(row[(i+a)*inc]);
                if(v>0){sum+=v*i;weight+=v;}
            }
            if(weight>0){
                // A specular rim makes the strongest gradient fall inside the
                // actual well. Also locate the low-contrast foot of that edge.
                const int end=std::min(last+a,at+3*a);
                int dark=255;
                for(int i=at;i<=end;++i)dark=std::min(dark,intensity(row[i*inc]));
                const int cut=dark+best/6;
                int foot=at;
                while(foot<end&&intensity(row[foot*inc])>cut)++foot;
                edge[dir>0]=.25*(sum/weight)+.75*foot;
            }
        }
        if(edge[0]==0||edge[1]==0)continue;
        const double half=(edge[0]+edge[1])*.5;
        mids.push_back(cx+(edge[1]-edge[0])*.5);
        radii.push_back(std::sqrt(half*half+off*off));
    }
    if(mids.size()<6)return 0.;
    (vertical?s.y:s.x)=median(mids);
    return median(radii);
}

// Two neighboring occupied columns leave two possible numberings. Look for
// the tray's crossbars and rim in the empty column before relying on centering.
inline double rimEvidence(const hsi::Image& im,double x,double y,double pitch,double rise,int contrast){
    double score=0;
    for(int j=0;j<5;++j){
        const double bar=y+(j-.5)*rise;
        double sum=0;
        for(int k=-4;k<=4;++k){
            const int ix=int(x+pitch*k*.08+.5);
            if(ix<0||ix>=im.width)continue;
            double peak=0,body=0;
            int count=0;
            for(int iy=int(bar-.51*rise);iy<=bar+.51*rise;++iy){
                if(iy<0||iy>=im.height)continue;
                double v=intensity(im.pixels[iy*im.width+ix]);
                if(std::abs(iy-bar)<rise*.13)peak=std::max(peak,v);
                else if(std::abs(iy-bar)>rise*.32){body+=v;++count;}
            }
            if(count)sum+=std::min(contrast*.30,std::max(0.,peak-body/count));
        }
        score+=sum;
    }
    return score/(45.*contrast);
}
inline std::vector<PlateHole> locate(const hsi::Image& im,const Small& sm,std::vector<Spot> spots,int method){
    if(spots.size()<6)return {};
    std::vector<double> radii;
    for(const auto& p:spots)radii.push_back(p.r);
    const double r=median(radii);
    spots.erase(std::remove_if(spots.begin(),spots.end(),[&](const Spot& p){
        return p.r<.70*r||p.r>1.32*r;
    }),spots.end());
    if(spots.size()<6||spots.size()>16)return {};
    std::vector<double> horizontal,vertical,skewX,skewY;
    for(const auto& a:spots)for(const auto& b:spots){
        const double dx=b.x-a.x,dy=b.y-a.y;
        if(dx>1.85*r&&dx<4.2*r&&std::abs(dy)<.77*r){horizontal.push_back(dx);skewY.push_back(dy);}
        if(dy>1.85*r&&dy<4.2*r&&std::abs(dx)<.77*r){vertical.push_back(dy);skewX.push_back(dx);}
    }
    if(vertical.size()<2)return {};
    const double py=median(vertical),sx=median(skewX);
    if(horizontal.size()<2){
        // The center column may be empty.
        for(const auto& a:spots)for(const auto& b:spots){
            const double dx=b.x-a.x,dy=b.y-a.y;
            if(dx>1.64*py&&dx<2.52*py&&std::abs(dy)<1.1*r){horizontal.push_back(.5*dx);skewY.push_back(.5*dy);}
        }
    }
    if(horizontal.size()<2)return {};
    const double px=median(horizontal),sy=median(skewY);
    if(px<py*.73||px>py*1.38)return {};
    const double det=px*py-sx*sy;
    // Index only observed components. Never interpolate an absent sample.
    struct Cell{int col,row;Spot p;};
    std::vector<Cell> cells;
    int left=0,top=0,right=0,bottom=0;
    for(const auto& origin:spots){
        std::vector<Cell> trial;
        int x1=0,y1=0,x2=0,y2=0;
        for(const auto& p:spots){
            const double dx=p.x-origin.x,dy=p.y-origin.y;
            const double u=(py*dx-sx*dy)/det,v=(px*dy-sy*dx)/det;
            const int i=int(std::round(u)),j=int(std::round(v));
            if(std::abs(u-i)>.17||std::abs(v-j)>.17)continue;
            x1=std::min(x1,i);x2=std::max(x2,i);y1=std::min(y1,j);y2=std::max(y2,j);
            trial.push_back({i,j,p});
        }
        if(trial.size()>cells.size()){cells=std::move(trial);left=x1;right=x2;top=y1;bottom=y2;}
    }
    if(cells.size()<6||right-left<1||right-left>2||bottom-top!=3)return {};
    std::vector<double> xs,ys;
    for(auto& c:cells){
        c.col-=left;c.row-=top;
        xs.push_back(c.p.x-px*c.col-sx*c.row);
        ys.push_back(c.p.y-py*c.row-sy*c.col);
    }
    const double x0=median(xs),y0=median(ys);
    int firstColumn=0;
    if(right-left==1){
        const double a=rimEvidence(im,x0-px+1.5*sx,y0-sy,px,py,sm.contrast);
        const double b=rimEvidence(im,x0+2*px+1.5*sx,y0+2*sy,px,py,sm.contrast);
        if(std::abs(a-b)>.018)firstColumn=a>b;
        else{
            const double offset=x0+.5*px+1.5*sx-(im.width-1)*.5;
            if(std::abs(offset)<.18*px)return {};
            firstColumn=offset>0;
        }
    }
    // Refit the two axes on the consensus set: adjacent-column medians
    // alone can tilt the grid when the same side of a row is in shadow.
    double ux=px,vx=sx,uy=sy,vy=py,ox=x0,oy=y0;
    if(method==0){
        double cu=0,cv=0,cx=0,cy=0,uu=0,vv=0,uv=0,xu=0,xv=0,yu=0,yv=0;
        for(const auto& c:cells){cu+=c.col;cv+=c.row;cx+=c.p.x;cy+=c.p.y;}
        const double n=cells.size();
        cu/=n;cv/=n;cx/=n;cy/=n;
        for(const auto& c:cells){
            const double u=c.col-cu,v=c.row-cv,x=c.p.x-cx,y=c.p.y-cy;
            uu+=u*u;vv+=v*v;uv+=u*v;xu+=x*u;xv+=x*v;yu+=y*u;yv+=y*v;
        }
        const double det2=uu*vv-uv*uv;
        if(det2<1e-8)return {};
        ux=(xu*vv-xv*uv)/det2;vx=(xv*uu-xu*uv)/det2;
        uy=(yu*vv-yv*uv)/det2;vy=(yv*uu-yu*uv)/det2;
        ox=cx-ux*cu-vx*cv;oy=cy-uy*cu-vy*cv;
    }
    std::vector<PlateHole> holes;
    bool used[12]={};
    for(auto c:cells){
        Spot s=c.p;
        if(method==0){
            const double rx=axis(im,s,false,sm.contrast),ry=axis(im,s,true,sm.contrast);
            if(rx<.65*r||ry<.65*r||rx>1.38*r||ry>1.38*r)continue;
            if(std::abs(s.x-c.p.x)>.25*r||std::abs(s.y-c.p.y)>.25*r)continue;
            // Local shadows and highlights can distort one edge by several pixels.
            // Use the fit across the tray to stabilize individual edge estimates.
            const double gx=ox+ux*c.col+vx*c.row,gy=oy+vy*c.row+uy*c.col;
            s.x=.45*gx+.10*c.p.x+.45*s.x;
            s.y=.45*gy+.10*c.p.y+.45*s.y;
            s.r=std::min(c.p.r,std::min(rx,ry));
        }
        const int slot=(firstColumn+c.col)*4+c.row;
        if(slot<0||slot>=12||used[slot])return {};
        used[slot]=true;
        PlateHole hole;
        hole.id=plateHoleId(firstColumn+c.col,c.row);hole.x=int(s.x+.5);hole.y=int(s.y+.5);hole.radius=s.r;
        holes.push_back(hole);
    }
    if(holes.size()<6)return {};
    std::sort(holes.begin(),holes.end(),[](const PlateHole& a,const PlateHole& b){return a.id<b.id;});
    return holes;
}
} // namespace plate_detail

// 1: thresholded components. 2: morphological separation before components.
// 0: separation plus full-resolution opposed-edge refinement.
static std::vector<PlateHole> detectPlate(const hsi::Image& input,int method=0){
    if(input.width<30||input.height<40||input.width>16384||input.height>16384||
       input.pixels.size()!=size_t(input.width)*input.height)return {};
    plate_detail::Small sm(input);
    auto best=plate_detail::locate(input,sm,sm.components(method==1?0:1),method);
    if(method==0 && best.size()<12){
        if(best.size()==8 && (best[3].id-1)/4==(best[0].id-1)/4 &&
           (best[7].id-1)/4==(best[4].id-1)/4)return best;
        // Split connected rims with a second erosion. Only retry a lower
        // threshold for a weak or incomplete fit, never guess missing IDs.
        for(double threshold:{.60,.50,.72}){
            auto trial=plate_detail::locate(input,sm,sm.components(2,threshold),method);
            if(trial.size()>best.size())best=std::move(trial);
            if(best.size()==12 || best.size()==8)break;
        }
    }
    return best;
}
