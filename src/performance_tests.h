// Local end-to-end timings. Use identical input, build flags and test steps when comparing releases.
static void waitForOperation(const std::function<bool()>& pending) {
    const double deadline=sliderTestMillis()+60000;
    while(pending()){
        MSG message;
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if(!pending())return;
        }
        if(!pending())break;
        if(sliderTestMillis()>deadline)throw std::runtime_error("Performance test operation timed out");
        MsgWaitForMultipleObjects(0,nullptr,FALSE,100,QS_ALLINPUT);
    }
}

static int profilePerformance(const wstring& input,const wstring& output,const wstring& sampleMap) {
    CreateDirectoryW(output.c_str(),nullptr);
    try {
        const auto workPending=[](){return a.busy||a.pendingRender;};
        const double started=sliderTestMillis();
        openPath(input);
        waitForOperation([](){return !a.loaded&&a.busy;});
        const double openMs=sliderTestMillis()-started;
        if(!a.loaded||a.d.h.bands<3)throw std::runtime_error("Performance dataset did not open");
        waitForOperation(workPending);
        const double fullOpenMs=sliderTestMillis()-started;
        waitForOperation([](){return a.atlasJob||a.atlasRequested;});
        const double atlasMs=sliderTestMillis()-started;
        const int target=(a.shownBands[0]+a.d.h.bands/3)%a.d.h.bands;
        SendMessageW(a.slider,TBM_SETPOS,TRUE,target+1);
        const double bandStart=sliderTestMillis();
        sliderChanged(TB_ENDTRACK);
        const bool bandImmediate=a.shownBands[0]==target;
        waitForOperation(workPending);
        const double bandMs=sliderTestMillis()-bandStart;
        if(a.shownBands[0]!=target||a.shownMaxSide!=2048)throw std::runtime_error("Full preview was not committed");

        const int width=std::min(256,a.d.h.samples),height=std::min(256,a.d.h.lines);
        const auto extract=[&](int w,int h){
            auto* job=new Job;
            job->type=Sample;job->d=a.d;job->x=(a.d.h.samples-w)/2;job->y=(a.d.h.lines-h)/2;job->w=w;job->h=h;
            const double t=sliderTestMillis();
            start(job,L"Performance test");
            waitForOperation(workPending);
            return sliderTestMillis()-t;
        };
        const double pointMs=extract(1,1);
        const double roiMs=extract(width,height);
        if(a.series.size()!=2)throw std::runtime_error("Spectra were not extracted");
        const auto file=scaled()?a.refD:a.d;
        exportSpectra(output+L"\\spectra.csv",file,displayedSeries(),scaled());
        std::vector<SampleInfo> samples={{L"P1",L"金龙鱼",L"高筋",L"测试加标 5%"},
                                          {L"ROI1",L"金龙鱼",L"高筋",L"真品空白"}};
        exportBandStatistics(output+L"\\statistics.csv",file,displayedSeries(),scaled(),samples);
        if(!savePNG(output+L"\\frame.png"))throw std::runtime_error("Full preview could not be saved");

        while(a.series.size()<MaxSelections){
            a.series.push_back(a.series[1]);
            if(a.refSeries.size()>1)a.refSeries.push_back(a.refSeries[1]);
        }
        const auto screen=GetDC(a.win);
        const auto canvas=CreateCompatibleDC(screen);
        const auto bitmap=CreateCompatibleBitmap(screen,960,265);
        const auto previous=SelectObject(canvas,bitmap);
        const double plotStart=sliderTestMillis();
        for(int i=0;i<6;++i){
            a.shownBands[0]=i;
            paintPlot(canvas,{0,0,960,265});
            GdiFlush();
        }
        const double plotMs=(sliderTestMillis()-plotStart)/6;
        SelectObject(canvas,previous);DeleteObject(bitmap);DeleteDC(canvas);ReleaseDC(a.win,screen);

        const auto rows=loadSampleInfo(sampleMap);
        if(rows.size()!=12)throw std::runtime_error("Expected the 12-row PL01 mapping");
        double dialogMs[2]={},pageMs[2]={};
        for(int i=0;i<2;++i){
            InfoDialog info;
            info.rows=rows;info.brands=brandOptions;info.kinds=kindOptions;
            const double t=sliderTestMillis();
            HWND win=openInfoSession(info);
            dialogMs[i]=sliderTestMillis()-t;
            if(!win||info.edits.size()!=10)throw std::runtime_error("Sample window did not show ten rows");
            const double p=sliderTestMillis();
            SendMessageW(win,WM_COMMAND,MAKEWPARAM(INFO_NEXT,BN_CLICKED),0);
            SendMessageW(win,WM_COMMAND,MAKEWPARAM(INFO_PREV,BN_CLICKED),0);
            pageMs[i]=(sliderTestMillis()-p)/2;
            if(info.page!=0||infoWindowText(info.edits.front().tube)!=L"K-0013")
                throw std::runtime_error("Sample page lost its data");
            closeInfoSession(info);
        }
        DestroyWindow(cachedInfoWindow);
        cachedInfoWindow=nullptr;cachedInfoRows.clear();
        for(size_t i=0;i<=infoPageSize;++i)warmInfoWindow();
        InfoDialog warmed;warmed.rows=rows;warmed.brands=brandOptions;warmed.kinds=kindOptions;
        const double warmStart=sliderTestMillis();
        if(!openInfoSession(warmed)||warmed.edits.size()!=10)throw std::runtime_error("Prepared sample window failed");
        const double warmedMs=sliderTestMillis()-warmStart;
        closeInfoSession(warmed);
        std::ostringstream report;
        report.imbue(std::locale::classic());
        report<<std::fixed<<std::setprecision(2)
              <<"{\"open_ms\":"<<openMs<<",\"full_open_ms\":"<<fullOpenMs<<",\"atlas_ms\":"<<atlasMs
              <<",\"band_ms\":"<<bandMs<<",\"band_immediate\":"<<(bandImmediate?"true":"false")
              <<",\"point_ms\":"<<pointMs<<",\"roi_ms\":"<<roiMs<<",\"plot_ms\":"<<plotMs
              <<",\"dialog_first_ms\":"<<dialogMs[0]<<",\"dialog_repeat_ms\":"<<dialogMs[1]
              <<",\"dialog_warm_first_ms\":"<<warmedMs<<",\"dialog_page_ms\":"<<(pageMs[0]+pageMs[1])/2<<"}";
        writeText(output+L"\\performance.json",report.str());
        return 0;
    }catch(const std::exception& err){
        writeText(output+L"\\performance-error.txt",err.what());
        return 1;
    }
}
