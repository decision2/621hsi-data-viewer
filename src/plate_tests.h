// --self-test-plate <zkday1_pre> <new output directory> <PL01.csv>
// Uses only this process's windows and synthetic sample labels, never saves preferences.
static void plateSnapshot(HWND win,const wstring& file){
    RECT area={};GetClientRect(win,&area);
    RedrawWindow(win,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW|RDW_ALLCHILDREN);
    auto result=makeExportDrawing(area.right,area.bottom,[&](HDC dc){
        fill(dc,area,BG);
        if(!PrintWindow(win,dc,PW_CLIENTONLY))throw std::runtime_error("PrintWindow failed");
    });
    if(!result->save(file))throw std::runtime_error("Cannot save test snapshot");
}
static int plateRegression(const wstring& root,const wstring& out,const wstring& map){
    CreateDirectoryW(out.c_str(),nullptr);
    int checks=0;
    std::string phase="synthetic";
    try{
        auto check=[&](bool ok,const char* why){if(!ok)throw std::runtime_error(why);++checks;};
        auto idle=[](){waitForJob();waitForOperation([](){return a.atlasJob||a.atlasRequested;});};
        Image synthetic;synthetic.width=640;synthetic.height=460;
        synthetic.pixels.assign(640*460,0x171717);
        check(detectPlate(synthetic).empty(),"blank image");
        for(int i=0;i<12;i++){
            if(i==5)continue;
            for(int y=-22;y<=22;y++)for(int x=-22;x<=22;x++)if(x*x+y*y<=484)
                synthetic.pixels[(130+54*(i%4)+y)*640+263+56*(i/4)+x]=0xbebebe;
        }
        auto found=detectPlate(synthetic);
        check(found.size()==11&&found[4].id==5&&found[5].id==6&&found[6].id==8&&found[10].id==12,"interior gap");
        const auto rows=loadSampleInfo(map);
        check(rows.size()==12,"expected 12 map rows");
        SetWindowPos(a.win,nullptr,-30000,-30000,1260,1010,SWP_NOACTIVATE|SWP_NOZORDER);
        ShowWindow(a.win,SW_SHOWNOACTIVATE);
        for(int n=352;n<=355;++n){
            const wstring scene=L"0"+std::to_wstring(n),base=L"talc_PA66_"+scene;
            const wstring path=root+L"\\"+base+L"\\capture\\";
            phase=utf8(scene);int count=n==354?8:12;
            if(n==352)scanPath(root);
            else openPath(path+L"REFLECTANCE_"+base+L".hdr");
            idle();
            check(a.loaded&&scaled()&&basename(a.d.dataPath)==L"REFLECTANCE_"+base+L".dat","load reflectance");
            check(a.series.empty()&&!a.plateBackup,"clean state");
            check(int(detectPlate(sourceImage()).size())==count,"initial detection");
            SendMessageW(a.slider,TBM_SETPOS,TRUE,190);sliderChanged(TB_ENDTRACK);waitForJob();
            a.fit=false;a.zoom=1.3;a.panX=-29;a.panY=89;InvalidateRect(a.imageWin,nullptr,FALSE);
            check(a.shownBands[0]==189&&IsWindowEnabled(GetDlgItem(a.win,AUTO_PLATE)),"B190 button");
            PlatePreview d;check(setupPlate(d,detectPlate(sourceImage()))&&int(d.holes.size())==count,"detect");
            for(int k=1;k<count;++k){
                if(k%4==0)continue;
                bool goesUp=k>=5&&k<=7;
                check(goesUp?d.holes[k].y<d.holes[k-1].y:d.holes[k].y>d.holes[k-1].y,"well order");
            }
            HWND win=createPlateWindow(d);check(win!=nullptr,"open dialog");
            SetWindowPos(win,nullptr,-29000,-29000,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
            ShowWindow(win,SW_SHOWNOACTIVATE);sliderTestPump(sliderTestMillis()+140);
            for(int k=1;k<=12;++k)check(bool(IsWindowEnabled(GetDlgItem(win,PL_CHECK+k)))==(k<=count),"enable filled wells");
            SetDlgItemInt(win,PL_RADIUS,d.limit+1,FALSE);
            check(!IsWindowEnabled(GetDlgItem(win,IDOK)),"reject oversized radius");
            SetDlgItemInt(win,PL_RADIUS,0,FALSE);
            check(!IsWindowEnabled(GetDlgItem(win,IDOK)),"reject zero");
            SetDlgItemInt(win,PL_RADIUS,11,FALSE);
            check(SendMessageW(d.slider,TBM_GETPOS,0,0)==11,"edit to slider");
            SendMessageW(d.slider,TBM_SETPOS,TRUE,15);SendMessageW(win,WM_HSCROLL,TB_THUMBTRACK,LPARAM(d.slider));
            check(d.radius==15&&GetDlgItemInt(win,PL_RADIUS,nullptr,FALSE)==15,"slider to edit");
            auto click=[&](int k){SendDlgItemMessageW(win,PL_CHECK+k,BM_CLICK,0,0);};
            click(2);
            auto subset=selectedCircles(d);
            check(int(subset.ids.size())==count-1&&subset.ids[1]==3,"skip without renumbering");
            if(n==354){
                auto switchColumns=[&](int choice){
                    SendDlgItemMessageW(win,PL_COLUMNS,CB_SETCURSEL,choice,0);
                    SendMessageW(win,WM_COMMAND,MAKEWPARAM(PL_COLUMNS,CBN_SELCHANGE),0);
                    return selectedCircles(d);
                };
                auto shifted=switchColumns(1);
                check(shifted.ids.size()==7&&shifted.ids[0]==5&&shifted.ids[1]==6&&shifted.ids[2]==8&&shifted.ids.back()==12,"two-column correction");
                check(shifted.circles[0].y==subset.circles[2].y&&shifted.circles[3].y==subset.circles.back().y,"preserve physical wells");
                check(switchColumns(0).ids==subset.ids,"column restoration");
            }
            for(int k=1;k<=count;k++)if(k!=2)click(k);
            check(!IsWindowEnabled(GetDlgItem(win,IDOK)),"empty disabled");
            for(int k=1;k<=count;k++)click(k);
            sliderTestPump(sliderTestMillis()+110);
            if(n==352||n==354)plateSnapshot(win,out+L"\\"+scene+L"-plate.png");
            SendMessageW(win,WM_COMMAND,IDOK,0);check(d.confirmed,"confirmation");
            Job* j=new Job;j->type=Sample;j->d=a.d;j->x=222;j->y=160;start(j,L"test");waitForJob();
            check(a.series.size()==1,"seed manual point");
            PlatePreview cancel;check(setupPlate(cancel,d.holes),"cancel setup");
            SendMessageW(createPlateWindow(cancel),WM_COMMAND,IDCANCEL,0);
            check(!cancel.confirmed&&a.series.size()==1,"cancel dialog");
            startPlate(d.result);command(CANCEL,BN_CLICKED);waitForJob();
            check(a.series.size()==1&&a.series.front().label==L"P 1","cancel worker keeps prior point");
            startPlate(d.result);waitForJob();
            check(int(a.plateCount)==count&&int(a.series.size())==count&&int(a.refSeries.size())==count,"batch");
            auto effective=orderedSampleInfo(a.series,rows);
            for(int k=0;k<count;k++){
                auto& s=a.series[k];
                check(s.label==L"ROI "+std::to_wstring(k+1)&&effective[k].id==sampleId(s.label),"label");
                check(s.circle.radius==15&&s.mean.size()==224&&s.count.at(189)==709,"circle size and count");
            }
            if(n==352||n==354)plateSnapshot(a.win,out+L"\\"+scene+L"-result.png");
            InfoDialog ex=makeInfoDialog(true);
            check(openInfoSession(ex)!=nullptr,"export info");
            loadRowsIntoInfo(ex,rows,map);
            check(int(ex.rows.size())==count&&sessionRows(ex).size()==12,"preserve skipped labels");
            savedSampleRows=sessionRows(ex);
            closeInfoSession(ex);
            auto tap=[](POINT pt){
                LPARAM xy=MAKELPARAM(pt.x,pt.y);
                SendMessageW(a.plotWin,WM_LBUTTONDOWN,MK_LBUTTON,xy);
                SendMessageW(a.plotWin,WM_LBUTTONUP,0,xy);
            };
            auto legend=[&](int k){
                RECT rc;GetClientRect(a.plotWin,&rc);auto tag=legendBox(rc,k);
                tap({tag.left+5,tag.top+7});
            };
            auto summary=[](){wchar_t buf[1024]={};GetWindowTextW(curveSummary,buf,1024);return wstring(buf);};
            RedrawWindow(a.plotWin,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
            bool picked=false;
            const auto pathCopy=curvePaths.at(2);
            for(auto pt:pathCopy)if(nearestCurve(pt)==2){
                tap(pt);picked=activeCurve==2;break;
            }
            check(picked&&tableIndex()==2&&summary().find(rows[2].tube)!=wstring::npos,"line hit and tube");
            legend(1);check(activeCurve==1&&summary().find(rows[1].tube)!=wstring::npos,"legend switches sample");
            legend(2);
            wchar_t info[512]={},shortFile[512]={};
            GetWindowTextW(samplePanel,info,512);GetWindowTextW(a.meta,shortFile,512);
            check(wstring(info).find(rows[2].tube)!=wstring::npos&&wstring(info).find(L"文件信息")==wstring::npos,"sample panel");
            check(wstring(shortFile).find(L"224")!=wstring::npos&&wstring(shortFile).find(rows[2].tube)==wstring::npos&&fileDetails.find(a.d.dataPath)!=wstring::npos,"file panel");
            if(n==352)plateSnapshot(a.win,out+L"\\focus.png");
            command(PLOT_SNV,BN_CLICKED);
            check(a.tableSnv==standardNormalVariate(displayedSeries()[2].mean),"selected SNV");
            if(n==352){
                a.range.lo=990;a.range.hi=1700;
                SetWindowTextW(GetDlgItem(a.win,SNV_RANGE),snvCaption(a.range).c_str());
                updateTable();resetPlotView();
                int nfinite=0;
                for(int i=0;i<a.d.h.bands;++i){
                    bool inside=a.range.contains(a.d.h,i);
                    if(std::isfinite(a.tableSnv[i])!=inside)throw std::runtime_error("SNV range mask");
                    nfinite+=inside;
                }
                check(nfinite==202,"SNV 990-1700");
                plateSnapshot(a.win,out+L"\\snv-range.png");
                auto ranged=prepareDataExport(out,effective);
                a.range=SnvRange{};
                SetWindowTextW(GetDlgItem(a.win,SNV_RANGE),snvCaption(a.range).c_str());
                auto saved=writeDataFolder(*ranged);
                check(exists(saved+L"\\光谱数据_SNV.csv"),"SNV range snapshot");
            }
            command(PLOT_SNV,BN_CLICKED);
            SendMessageW(a.plotWin,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(120,120));
            SendMessageW(a.plotWin,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(144,120));
            SendMessageW(a.plotWin,WM_LBUTTONUP,0,MAKELPARAM(144,120));
            check(activeCurve==2,"drag does not select");
            RECT plotClient={};GetClientRect(a.plotWin,&plotClient);
            RECT graph=plotArea(plotClient);
            tap({graph.left+4,graph.bottom-4});check(activeCurve==-1&&tableIndex()==size_t(count-1),"blank resets focus");
            legend(2);
            wstring location=out+L"\\"+scene;CreateDirectoryW(location.c_str(),nullptr);
            saveDataFolder(location,effective);
            command(UNDO_SELECTION,BN_CLICKED);
            check(activeCurve==-1&&a.series.size()==1&&a.series[0].x==222&&a.serial==1&&a.roiSerial==0,"restore selections");
            if(n==352){
                startPlate(subset);waitForJob();
                legend(1);
                check(activeCurve==1&&summary().find(L"ROI3")==0&&summary().find(rows[2].tube)!=wstring::npos,"focus after gap");
                auto ordered=orderedSampleInfo(a.series,rows);
                check(ordered.size()==11&&ordered[1].id==L"ROI3"&&ordered[1].tube==rows[2].tube,"gap retained in mapping");
                command(UNDO_SELECTION,BN_CLICKED);
                openPath(path+base+L".hdr");idle();
                check(scaled()&&!a.refD.dataPath.empty(),"paired RAW");
                startPlate(d.result);waitForJob();
                check(a.series.size()==12&&a.refSeries.size()==12&&a.series[0].mean!=a.refSeries[0].mean,"paired RAW values");
                command(ROTATE,BN_CLICKED);
                check(a.rotation&&detectPlate(sourceImage()).size()==12,"view rotation");
            }
        }
        writeText(out+L"\\plate-test.txt","PASS "+std::to_string(checks)+" checks; PL01 = test fixtures only");
        return 0;
    } catch(const std::exception& e){
        writeText(out+L"\\plate-test.txt","FAILED "+phase+" after "+std::to_string(checks)+": "+e.what());return 1;
    }
}