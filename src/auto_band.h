#pragma once
// Included in platebatch. Compare real well rims, not the side calibration stripes.
static std::string cameraKey(const Header& h){
    std::ostringstream os;os.imbue(std::locale::classic());
    os<<h.samples<<' '<<h.lines<<' '<<h.bands<<' '<<h.type<<' '<<h.interleave<<' '
      <<std::setprecision(17)<<h.scale<<' '<<utf8(h.unit)<<'|';
    for(double v:h.wavelengths)os<<v<<',';
    return os.str();
}
static bool matchesLayout(const std::vector<PlateHole>& holes,const Item& it){
    if(holes.empty()||holes.size()!=it.rows.size())return false;
    for(auto& h:holes){
        auto id=L"ROI"+std::to_wstring(h.id);
        if(std::none_of(it.rows.begin(),it.rows.end(),[&](const SampleInfo& row){return row.id==id;}))return false;
    }
    return true;
}
static int bestBand(Run& r,const Item& it){
    Cube cube(resolve(it.path));const auto& h=cube.d.h;
    int step=(std::max(h.samples,h.lines)+2047)/2048;
    auto detect=[&](int band){
        int indices[]={band,0,0};
        return detectPlate(cube.render(indices,true,0,2048,&r.stop));
    };
    std::vector<PlateHole> holes;
    std::map<int,bool> tested;
    int seed=-1;
    for(int percent:{75,50,25,85,10,95,37,62}){
        int b=int((h.bands-1)*percent/100.);
        if(tested.count(b))continue;
        if(r.stopped())return 0;
        holes=detect(b);
        if((tested[b]=matchesLayout(holes,it))){seed=b;break;}
    }
    if(seed<0)return 0;
    // Only a few horizontal cuts through each well. Score a sharp transition
    // from a uniform interior to a darker exterior, rejecting isolated spikes.
    const int stride=std::max(1,(h.bands+4095)/4096);
    std::vector<std::pair<double,int>> ranking;
    for(int i=0;i<h.bands;i+=stride)ranking.emplace_back(0.,i);
    for(auto& hole:holes){
        int cx=hole.x*step,cy=hole.y*step;
        double radius=hole.radius*step;
        int extent=std::min({int(1.48*radius),cx,h.samples-1-cx});
        if(extent<6||extent<1.12*radius)continue;
        int width=2*extent+1,delta=std::max(1,int(radius*.07));
        if(r.stopped())return 0;
        bool grouped=stride==1&&uint64_t(h.bands)*width<=(4u<<20);
        std::vector<double> profiles;
        if(grouped)profiles=cube.bandProfiles(cy,cx-extent,width,0,h.bands);
        for(auto& candidate:ranking){
            if(!grouped)profiles=cube.bandProfiles(cy,cx-extent,width,candidate.second,1);
            auto p=profiles.data()+extent+(grouped?size_t(candidate.second)*width:0);
            for(int sign:{-1,1}){
                double inside=0,noise=0,edge=0,outer=0;
                int n=std::max(2,int(.53*radius)),tail=std::max(2,int(.14*radius));
                for(int x=1;x<=n;++x){
                    inside+=p[sign*x];noise+=std::abs(p[sign*x]-p[sign*(x-1)]);
                }
                for(int x=0;x<tail;++x)outer+=p[sign*(extent-x)];
                for(int x=int(.68*radius);x+delta<extent;++x)
                    edge=std::max(edge,p[sign*(x-delta)]-p[sign*(x+delta)]);
                double contrast=inside/n-outer/tail;
                if(contrast>0&&std::isfinite(contrast)&&std::isfinite(noise)&&std::isfinite(edge))
                    candidate.first+=std::min(edge,contrast)*contrast/(contrast+6*noise/n);
            }
        }
    }
    std::stable_sort(ranking.begin(),ranking.end(),[](const std::pair<double,int>& a,const std::pair<double,int>& b){return a.first>b.first;});
    int checks=0;
    for(auto& candidate:ranking){
        if(r.stopped())return 0;
        if(candidate.first<=0||checks>=6)break;
        int b=candidate.second;
        if(b==seed)return seed+1;
        if(tested.count(b))continue;
        ++checks;
        auto trial=detect(b);
        if(!matchesLayout(trial,it))continue;
        bool stable=true;
        for(size_t i=0;i<holes.size();++i){
            auto& v=trial[i];auto& ref=holes[i];
            if(std::hypot(double(v.x-ref.x),double(v.y-ref.y))>std::max(3.,.22*ref.radius)||
               int(v.radius*step)<=r.radius)stable=false;
        }
        if(stable)return b+1;
    }
    return seed+1;
}
static void chooseBand(Run& r){
    r.bandNote.clear();
    if(!r.eligible||r.mode==2||r.stopped())return;
    auto key=cameraKey(r.axis);
    if(!r.mode&&!r.bandFile.empty()){
        try{
            auto saved=readText(r.bandFile);
            auto line=saved.find('\n');
            if(line!=std::string::npos&&saved.substr(line+1)==key){
                int b=std::stoi(saved.substr(0,line));
                if(b>=1&&b<=r.axis.bands){
                    r.band=b;r.bandNote=L"沿用 B"+std::to_wstring(b);return;
                }
            }
        }catch(...){}
    }
    int tries=0;
    for(auto& it:r.items){
        if(!it.problem.empty())continue;
        if(r.stopped()||++tries>3)break;
        int b=0;
        try{b=bestBand(r,it);}catch(const std::exception&){continue;}
        if(r.stopped())break;
        if(!b)continue;
        r.band=b;r.bandNote=L"优选 B"+std::to_wstring(b)+L"（"+it.number+L"）";
        if(!r.bandFile.empty()){
            auto tmp=r.bandFile+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
            try{
                writeText(tmp,std::to_string(b)+"\n"+key);
                if(!MoveFileExW(tmp.c_str(),r.bandFile.c_str(),MOVEFILE_REPLACE_EXISTING))throw std::runtime_error("cache");
            }catch(...){DeleteFileW(tmp.c_str());r.bandNote+=L" 未记忆";}
        }
        return;
    }
    require(r.stopped(),L"未找到与板表匹配的清晰波段，请核对孔数或改用手动波段。");
}
