static bool saveDrawing(const wstring& path,int width,int height,const std::function<void(HDC)>& draw) {
    HDC canvas=CreateCompatibleDC(nullptr);
    if(!canvas)return false;
    BITMAPINFO info={};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width;
    info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    void* pixels=nullptr;
    HBITMAP bitmap=CreateDIBSection(canvas,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!bitmap){DeleteDC(canvas);return false;}
    const auto previous=SelectObject(canvas,bitmap);
    bool saved=false;
    try {
        draw(canvas);
        GdiFlush();
        saved=savePixelPNG(path,width,height,static_cast<BYTE*>(pixels));
    } catch (...) {
        SelectObject(canvas,previous);
        DeleteObject(bitmap);
        DeleteDC(canvas);
        throw;
    }
    SelectObject(canvas,previous);
    DeleteObject(bitmap);
    DeleteDC(canvas);
    return saved;
}

static wstring curveLegendLine(const SampleInfo& sample) {
    return sample.brand+L" "+sample.kind+L" "+sample.target;
}

static bool saveCurvePNG(const wstring& path,const std::vector<SampleInfo>& samples,bool snv=false) {
    std::vector<wstring> lines;
    int legendWidth=300;
    HDC measure=CreateCompatibleDC(nullptr);
    if(!measure)return false;
    HGDIOBJ previous=SelectObject(measure,a.font);
    for(const auto& sample:samples){
        lines.push_back(curveLegendLine(sample));
        SIZE size={};
        GetTextExtentPoint32W(measure,lines.back().c_str(),int(lines.back().size()),&size);
        legendWidth=std::max(legendWidth,int(size.cx)+106);
    }
    SelectObject(measure,previous);
    DeleteDC(measure);
    const int width=std::max(1900,legendWidth+48),plotHeight=720,legendTop=plotHeight+8;
    const int height=legendTop+34+int(lines.size())*24;
    return saveDrawing(path,width,height,[&](HDC dc){
        fill(dc,{0,0,width,height},RGB(255,255,255));
        paintPlot(dc,{0,0,width,plotHeight},true,snv);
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

static bool saveAnnotatedPNG(const wstring& path) {
    const int width=a.rotated.width,height=a.rotated.height;
    return saveDrawing(path,width,height,[&](HDC dc){
        BITMAPINFO info={};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=width;
        info.bmiHeader.biHeight=-height;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        SetDIBitsToDevice(dc,0,0,width,height,0,0,0,height,a.rotated.pixels.data(),&info,DIB_RGB_COLORS);
        for(size_t i=0;i<a.series.size();++i)
            selectionMark(dc,{0,0,width,height},a.rotation,a.series[i],COLORS[i],sampleId(a.series[i].label),true);
    });
}

static wstring saveDataFolder(const wstring& parent,const std::vector<SampleInfo>& samples) {
    const auto prefix=parent+L"\\"+stem(basename(a.d.dataPath))+L"_光谱数据";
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
        const bool reflectance=scaled();
        const auto& source=reflectance?a.refD:a.d;
        const auto& spectra=displayedSeries();
        exportSpectra(dst(0),source,spectra,reflectance,samples);
        exportBandStatistics(dst(1),source,spectra,reflectance,samples);
        if(!saveCurvePNG(dst(2),samples)||!saveAnnotatedPNG(dst(3))||!savePNG(dst(4)))
            throw std::runtime_error(u8"无法写入 PNG，请检查路径和剩余空间。");
        if(a.snvEnabled){
            exportSpectra(dst(5),source,spectra,reflectance,samples,true);
            if(!saveCurvePNG(dst(6),samples,true))
                throw std::runtime_error(u8"无法写入 SNV 曲线图，请检查路径和剩余空间。");
        }
    }catch(...){
        for(size_t i=0;i<sizeof(names)/sizeof(names[0]);++i)DeleteFileW(dst(int(i)).c_str());
        RemoveDirectoryW(folder.c_str());
        throw;
    }
    return folder;
}

static void exportData() {
    if(!a.loaded||a.series.empty()||!editSampleInfo(true))return;
    const auto parent=chooseFolder(L"选择保存位置，程序会新建一个光谱数据文件夹",a.exportFolders);
    if(parent.empty())return;
    try{
        const auto folder=saveDataFolder(parent,orderedSampleInfo(a.series,savedSampleRows));
        a.exportFolders.remember(parent);
        status(wstring(a.snvEnabled?L"已导出 7 个文件到 ":L"已导出 5 个文件到 ")+folder);
    }catch(const std::exception& e){errorBox(wide(e.what()));}
}
