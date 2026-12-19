struct ExportDrawing {
    const int width,height;
    HBITMAP bitmap=nullptr;
    void* pixels=nullptr;
    ExportDrawing(int w,int h):width(w),height(h){}
    ~ExportDrawing(){if(bitmap)DeleteObject(bitmap);}
    bool save(const wstring& path) const {
        return savePixelPNG(path,width,height,static_cast<const BYTE*>(pixels));
    }
};
static std::unique_ptr<ExportDrawing> makeExportDrawing(int width,int height,const std::function<void(HDC)>& draw) {
    std::unique_ptr<ExportDrawing> image(new ExportDrawing(width,height));
    HDC canvas=CreateCompatibleDC(nullptr);
    if(!canvas)throw std::runtime_error(u8"无法创建导出画布。");
    BITMAPINFO info={};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width;
    info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    image->bitmap=CreateDIBSection(canvas,&info,DIB_RGB_COLORS,&image->pixels,nullptr,0);
    if(!image->bitmap){DeleteDC(canvas);throw std::runtime_error(u8"无法分配导出图像。");}
    const auto previous=SelectObject(canvas,image->bitmap);
    try {
        draw(canvas);
        GdiFlush();
    } catch (...) {
        SelectObject(canvas,previous);
        DeleteDC(canvas);
        throw;
    }
    SelectObject(canvas,previous);
    DeleteDC(canvas);
    return image;
}

static wstring curveLegendLine(const SampleInfo& sample,LabelFormat format=LabelFormat::Name) {
    if(format!=LabelFormat::Name){
        const auto* label=findFlourLabel(sample.bag);
        if(label)return flourLabelText(*label,format)+L" "+sample.content;
    }
    return sample.brand+L" "+sample.kind+L" "+sample.content;
}

static std::unique_ptr<ExportDrawing> drawExportCurve(const std::vector<SampleInfo>& samples,bool snv=false,const Dataset* batch=nullptr,const std::vector<Spectrum>* curves=nullptr,const SnvRange* range=nullptr) {
    std::vector<wstring> lines;
    int legendWidth=300;
    HDC measure=CreateCompatibleDC(nullptr);
    if(!measure)throw std::runtime_error(u8"无法测量曲线图例。");
    HGDIOBJ previous=SelectObject(measure,a.font);
    try {
        for(const auto& sample:samples){
            lines.push_back(curveLegendLine(sample,savedLabelFormat));
            SIZE size={};
            GetTextExtentPoint32W(measure,lines.back().c_str(),int(lines.back().size()),&size);
            legendWidth=std::max(legendWidth,int(size.cx)+106);
        }
    } catch (...) {
        SelectObject(measure,previous);DeleteDC(measure);throw;
    }
    SelectObject(measure,previous);
    DeleteDC(measure);
    const int width=std::max(1900,legendWidth+48),plotHeight=720,legendTop=plotHeight+8;
    const int height=legendTop+34+int(lines.size())*24;
    return makeExportDrawing(width,height,[&](HDC dc){
        fill(dc,{0,0,width,height},RGB(255,255,255));
        paintPlot(dc,{0,0,width,plotHeight},true,snv,batch,curves,range);
        const int left=width-24-legendWidth;
        fill(dc,{left,legendTop,width-24,height-14},RGB(246,249,253));
        for(size_t i=0;i<lines.size();++i){
            const int y=legendTop+10+int(i)*24;
            fill(dc,{left+24,y+9,left+70,y+13},COLORS[i]);
            text(dc,{left+82,y,width-24,y+22},lines[i],INK,a.font,
                 DT_LEFT|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        }
    });
}
static bool saveCurvePNG(const wstring& path,const std::vector<SampleInfo>& samples,bool snv=false) {
    return drawExportCurve(samples,snv)->save(path);
}

static std::unique_ptr<ExportDrawing> drawAnnotatedImage(const Image* preview=nullptr,const Dataset* batch=nullptr,const std::vector<Spectrum>* circles=nullptr) {
    const auto& img=preview?*preview:viewImage();
    const auto& items=batch?*circles:a.series;
    const int width=img.width,height=img.height;
    return makeExportDrawing(width,height,[&](HDC dc){
        BITMAPINFO info={};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=width;
        info.bmiHeader.biHeight=-height;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        SetDIBitsToDevice(dc,0,0,width,height,0,0,0,height,img.pixels.data(),&info,DIB_RGB_COLORS);
        for(size_t i=0;i<items.size();++i)
            selectionMark(dc,{0,0,width,height},batch?0:a.rotation,items[i],COLORS[i],sampleId(items[i].label),true,batch||i<a.plateCount,batch?batch->h:a.d.h);
    });
}

static std::shared_ptr<const Image> exportImage(){
    return a.rotation?std::make_shared<const Image>(viewImage()):a.image;
}
static bool writeExportImage(const wstring& path,const Image& image){
    return savePixelPNG(path,image.width,image.height,reinterpret_cast<const BYTE*>(image.pixels.data()));
}
struct ExportJob {
    HWND owner=nullptr;
    wstring parent,prefix,previewPath,folder,error;
    Dataset source;
    SnvRange range;
    bool reflectance=false,stats=true;
    std::vector<Spectrum> spectra;
    std::vector<SampleInfo> samples;
    std::shared_ptr<const Image> original;
    std::unique_ptr<ExportDrawing> curve,annotated,snvCurve;
};
static std::unique_ptr<ExportJob> prepareDataExport(const wstring& parent,const std::vector<SampleInfo>& samples){
    std::unique_ptr<ExportJob> job(new ExportJob);
    job->parent=parent;
    job->prefix=stem(basename(a.d.dataPath))+L"_光谱数据";
    job->reflectance=scaled();job->range=a.range;
    job->source=job->reflectance?a.refD:a.d;
    job->spectra=displayedSeries();
    job->samples=samples;
    job->original=exportImage();
    job->curve=drawExportCurve(samples);
    job->annotated=drawAnnotatedImage();
    if(a.snvEnabled)job->snvCurve=drawExportCurve(samples,true);
    return job;
}
static wstring writeDataFolder(const ExportJob& job) {
    const auto prefix=job.parent+L"\\"+job.prefix;
    wstring folder;
    for(unsigned suffix=1;;++suffix){
        folder=prefix+(suffix==1?wstring():L"_"+std::to_wstring(suffix));
        if(CreateDirectoryW(folder.c_str(),nullptr))break;
        const DWORD error=GetLastError();
        if(error!=ERROR_ALREADY_EXISTS&&error!=ERROR_FILE_EXISTS)
            throw std::runtime_error(u8"无法创建导出文件夹，请检查路径和写入权限。");
    }
    const wchar_t* names[]={L"光谱数据.csv",L"逐波段统计.csv",L"光谱曲线.png",L"选点标注图.png",L"原图.png",
                            L"光谱数据_SNV.csv",L"光谱曲线_SNV.png"};
    const auto dst=[&](int i){return folder+L"\\"+names[i];};
    try{
        exportSpectra(dst(0),job.source,job.spectra,job.reflectance,job.samples);
        if(job.stats)exportBandStatistics(dst(1),job.source,job.spectra,job.reflectance,job.samples);
        if(!job.curve->save(dst(2))||!job.annotated->save(dst(3))||!writeExportImage(dst(4),*job.original))
            throw std::runtime_error(u8"无法写入 PNG，请检查路径和剩余空间。");
        if(job.snvCurve){
            exportSpectra(dst(5),job.source,job.spectra,job.reflectance,job.samples,true,job.range);
            if(!job.snvCurve->save(dst(6)))throw std::runtime_error(u8"无法写入 SNV 曲线图，请检查路径和剩余空间。");
        }
    }catch(...){
        for(size_t i=0;i<sizeof(names)/sizeof(names[0]);++i)DeleteFileW(dst(int(i)).c_str());
        RemoveDirectoryW(folder.c_str());
        throw;
    }
    return folder;
}
static wstring saveDataFolder(const wstring& parent,const std::vector<SampleInfo>& samples) {
    return writeDataFolder(*prepareDataExport(parent,samples));
}
static DWORD WINAPI writeExport(void* raw){
    std::unique_ptr<ExportJob> job(static_cast<ExportJob*>(raw));
    const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    try{
        if(job->previewPath.empty())job->folder=writeDataFolder(*job);
        else if(!writeExportImage(job->previewPath,*job->original))
            throw std::runtime_error(u8"无法保存 PNG，请检查目录和剩余磁盘空间。");
    }catch(const std::exception& error){job->error=wide(error.what());}
    if(SUCCEEDED(com))CoUninitialize();
    if(PostMessageW(job->owner,EXPORT_DONE,0,(LPARAM)job.get()))job.release();
    return 0;
}
static void startExport(std::unique_ptr<ExportJob> job){
    job->owner=a.win;
    auto* raw=job.release();
    a.exportThread=CreateThread(nullptr,0,writeExport,raw,0,nullptr);
    if(!a.exportThread){delete raw;throw std::runtime_error(u8"无法启动导出线程。");}
    setBusy(a.busy);
    status(L"正在后台写入导出文件…");
}
static void finishExport(ExportJob* raw){
    std::unique_ptr<ExportJob> job(raw);
    WaitForSingleObject(a.exportThread,INFINITE);CloseHandle(a.exportThread);a.exportThread=nullptr;
    if(!job->error.empty())errorBox(job->error);
    else if(!job->previewPath.empty())status(L"已导出预览图："+job->previewPath);
    else{
        a.exportFolders.remember(job->parent);
        status(wstring(job->snvCurve?L"已导出 7 个文件到 ":L"已导出 5 个文件到 ")+job->folder);
    }
    if(a.closing){if(!a.busy)DestroyWindow(a.win);return;}
    setBusy(a.busy);
}
static void exportData() {
    if(!exportReady()||a.series.empty()||!editSampleInfo(true))return;
    const auto parent=chooseFolder(L"选择保存位置，程序会新建一个光谱数据文件夹",a.exportFolders);
    if(parent.empty())return;
    try{startExport(prepareDataExport(parent,orderedSampleInfo(a.series,savedSampleRows)));}
    catch(const std::exception& error){errorBox(wide(error.what()));}
}
