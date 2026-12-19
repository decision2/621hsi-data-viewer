// Exercises label selection in real Win32 editor controls and exports its data.
static int checkBoardMaps(const wstring& folder,const wstring& report) {
    try {
        std::set<wstring> tubes;
        for(int i=1;i<=32;++i){
            const auto board=i<=29?(i<10?L"PL0":L"PL")+std::to_wstring(i):L"YPL"+std::to_wstring(i-29);
            const auto rows=loadSampleInfo(folder+L"\\"+board+L".csv");
            if(rows.size()!=12)throw std::runtime_error("Board must have 12 wells: "+utf8(board));
            for(size_t well=0;well<rows.size();++well){
                const auto& row=rows[well];
                if(row.id!=L"ROI"+std::to_wstring(well+1)||row.tube.empty()||!tubes.insert(row.tube).second)
                    throw std::runtime_error("Unexpected well or tube: "+utf8(board));
            }
        }
        writeText(report,"PASS: 32 board maps, 384 ordered wells and 384 unique tube numbers.\n");
        return 0;
    }catch(const std::exception& error){
        writeText(report,error.what());
        return 1;
    }
}

static int flourLabelRegression(const wstring& out,const wstring& example) {
    try {
        std::vector<std::string> checks;
        auto check=[&](bool ok,const std::string& name) {
            if(!ok)throw std::runtime_error(name);
            checks.push_back(name);
        };
        auto change=[](HWND parent,HWND child,int notification) {
            SendMessageW(parent,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(child),notification),(LPARAM)child);
        };
        auto search=[&](HWND parent,HWND combo,const wstring& query) {
            SetWindowTextW(combo,query.c_str());
            change(parent,combo,CBN_EDITCHANGE);
            return SendMessageW(combo,CB_GETCOUNT,0,0);
        };
        const auto& catalog=flourLabels();
        std::wstring table=L"袋号,品牌,种类,原格式,袋号加名称,仅袋号\r\n";
        for(const auto& label:catalog)
            table+=csvInfoQuote(label.bag)+L","+csvInfoQuote(label.brand)+L","+csvInfoQuote(label.kind)+L","+
                   csvInfoQuote(flourLabelText(label,LabelFormat::Name))+L","+
                   csvInfoQuote(flourLabelText(label,LabelFormat::BagAndName))+L","+
                   csvInfoQuote(flourLabelText(label,LabelFormat::BagOnly))+L"\r\n";
        writeText(out+L"\\label-catalog.csv","\xef\xbb\xbf"+utf8(table));

        a.d.dataPath=L"label-demo.raw";a.d.h.bands=3;a.d.h.wavelengths={900,910,920};
        a.loaded=true;
        for(auto id:{L"P 1",L"ROI 1",L"P 2"}){
            Spectrum s;s.label=id;s.width=1;s.height=1;s.mean={0.1,0.3,0.4};s.sd={0,0,0};s.count={1,1,1};
            if(s.label==L"ROI 1"){s.width=2;s.height=2;s.count={4,4,4};}
            a.series.push_back(s);
        }
        InfoDialog editor=makeInfoDialog(true);
        const HWND win=createInfoWindow(editor);
        check(win&&editor.edits.size()==3,"native_editor");
        const auto format=GetDlgItem(win,INFO_LABEL_FORMAT);
        check(SendMessageW(format,CB_GETCOUNT,0,0)==3,"three_native_modes");
        const HWND content=editor.edits[0].content;
        check(!SendMessageW(content,CB_GETCOUNT,0,0),"content_list_lazy");
        change(win,content,CBN_DROPDOWN);
        const auto itemCount=SendMessageW(content,CB_GETCOUNT,0,0);
        check(itemCount==42,"native_content_catalog_count");
        wstring contentCSV=L"内容\r\n";
        for(LRESULT i=0;i<itemCount;++i){
            wchar_t value[101]={};
            const auto size=SendMessageW(content,CB_GETLBTEXTLEN,i,0);
            check(size>0&&size<101,"content_option_display_"+std::to_string(i));
            SendMessageW(content,CB_GETLBTEXT,i,(LPARAM)value);
            contentCSV+=csvInfoQuote(value)+L"\r\n";
        }
        writeText(out+L"\\content-catalog.csv","\xef\xbb\xbf"+utf8(contentCSV));
        check(search(win,content,L"测试加标 5")==1,"content_filters_prefix");
        commitInfoCombo(win,content);
        check(infoWindowText(content)==L"测试加标 5%","content_honors_selection");
        SetWindowTextW(editor.edits[1].content,L"核查面粉");
        SetWindowTextW(editor.edits[2].brand,L"自定义品牌");
        SetWindowTextW(editor.edits[2].kind,L"中筋");
        SetWindowTextW(editor.edits[2].content,L"自定义内容");

        for(int mode=0;mode<3;++mode) {
            SendMessageW(format,CB_SETCURSEL,mode,0);
            change(win,format,CBN_SELCHANGE);
            const HWND combo=editor.edits[0].label;
            const std::string suffix=std::to_string(mode);
            change(win,combo,CBN_DROPDOWN);
            check(SendMessageW(combo,CB_GETCOUNT,0,0)==catalog.size(),"full_catalog_"+suffix);
            check(search(win,combo,L"金龙鱼")==3,"search_brand_"+suffix);
            check(search(win,combo,L"不存在")==0,"search_missing_"+suffix);
            for(const auto& label:catalog){
                const auto key=utf8(label.bag)+"_"+suffix;
                check(search(win,combo,lower(label.bag))==1,"search_bag_"+key);
                if(mode==1){
                    SendMessageW(combo,CB_SETCURSEL,0,0);
                    change(win,combo,CBN_SELENDOK);
                }else commitInfoCombo(win,combo);
                collectInfo(editor);
                const auto& row=editor.rows[0];
                check(infoWindowText(combo)==label.bag&&row.id==L"P1"&&row.bag==label.bag&&
                      row.brand==label.brand&&row.kind==label.kind&&row.content==L"测试加标 5%","choose_bag_"+key);
            }
            change(win,combo,CBN_KILLFOCUS);
            check(infoWindowText(combo)==L"K61","blur_keeps_chosen_bag_"+suffix);
            SendMessageW(editor.confirm,BM_SETCHECK,BST_CHECKED,0);change(win,editor.confirm,BN_CLICKED);
            search(win,combo,L"金龙鱼");
            commitInfoCombo(win,combo);
            check(editor.rows[0].bag==L"K61","ambiguous_prefix_does_not_guess_"+suffix);
            change(win,combo,CBN_SELENDCANCEL);
            check(infoWindowText(combo)==L"K61"&&
                  infoWindowText(editor.edits[0].content)==L"测试加标 5%"&&checked(editor.confirm),"cancel_keeps_committed_bag_"+suffix);
            search(win,combo,L"01h");
            commitInfoCombo(win,combo);
            check(!IsWindowEnabled(GetDlgItem(win,IDOK)),"selection_requires_review_"+suffix);
            HWND control=editor.edits[1].label;
            search(win,control,L"k61");commitInfoCombo(win,control);
            SendMessageW(editor.confirm,BM_SETCHECK,BST_CHECKED,0);change(win,editor.confirm,BN_CLICKED);
            validateInfoDialog(editor);
            const auto samples=orderedSampleInfo(a.series,editor.rows);
            const auto ending=std::to_wstring(mode)+L".csv";
            exportSpectra(out+L"\\labels-export-"+ending,a.d,a.series,false,samples);
            exportBandStatistics(out+L"\\labels-stats-"+ending,a.d,a.series,false,samples);
            exportSpectra(out+L"\\labels-snv-"+ending,a.d,a.series,false,samples,true);
            savedLabelFormat=editor.labelFormat;
            check(curveLegendLine(samples[0],savedLabelFormat)==
                  (mode==0?L"金龙鱼 高筋 测试加标 5%":mode==1?L"01H 金龙鱼高筋 测试加标 5%":L"01H 测试加标 5%"),"matched_legend_"+suffix);
            check(curveLegendLine(samples[2],savedLabelFormat)==L"自定义品牌 中筋 自定义内容","manual_legend_"+suffix);
            check(saveCurvePNG(out+L"\\labels-curve-"+std::to_wstring(mode)+L".png",samples),"curve_png_"+suffix);
        }
        const auto samplePath=out+L"\\sample-map.csv";
        saveSampleInfo(samplePath,editor.rows);
        auto rows=loadSampleInfo(samplePath);
        check(rows[0].bag==L"01H"&&rows[1].bag==L"K61"&&rows[2].bag.empty(),"round_trip_optional_bag");
        std::reverse(rows.begin(),rows.end());
        loadRowsIntoInfo(editor,rows,samplePath);
        check(infoWindowText(editor.edits[0].label)==L"01H"&&!IsWindowEnabled(GetDlgItem(win,IDOK)),"load_matches_sample_id");
        change(win,editor.edits[1].copy,BN_CLICKED);
        collectInfo(editor);
        check(editor.rows[1].id==L"ROI1"&&editor.rows[1].bag==L"01H"&&editor.rows[1].content==L"测试加标 5%","copy_bag_keeps_roi_number");
        SetWindowTextW(editor.edits[1].kind,L"低筋");
        change(win,editor.edits[1].kind,CBN_EDITCHANGE);
        collectInfo(editor);
        check(editor.rows[1].bag.empty()&&editor.rows[1].kind==L"低筋"&&infoWindowText(editor.edits[1].label).empty(),"manual_correction_clears_old_bag");
        DestroyWindow(win);

        auto rejects=[](const std::vector<SampleInfo>& invalid){
            try{validateSampleInfo(invalid);return false;}catch(const std::exception&){return true;}
        };
        check(rejects({{L"P1",L"金龙鱼",L"低筋",L"0",L"01H"}}),"reject_mismatched_grade");
        check(rejects({{L"P1",L"金龙鱼",L"高筋",L"0",L"99H"}}),"reject_unknown_bag");
        check(rejects({{L"P1",L"金龙鱼",L"高筋",L"",L"01H"}}),"require_content");
        const auto legacy=out+L"\\legacy-map.csv";
        writeText(legacy,"\xef\xbb\xbf"+utf8(L"样本编号,品牌,种类,目标值\r\nP1,金龙鱼,高筋,0.5\r\n"));
        const auto legacyRows=loadSampleInfo(legacy);
        check(legacyRows.front().bag.empty()&&legacyRows.front().content==L"0.5","legacy_four_column_import");
        writeText(legacy,"\xef\xbb\xbf"+utf8(L"样本编号,品牌,种类,目标值,袋号\r\nP1,金龙鱼,高筋,0.5,01H\r\n"));
        check(loadSampleInfo(legacy).front().bag==L"01H","legacy_five_column_import");
        if(!example.empty()){
            InfoDialog plate;
            plate.rows=loadSampleInfo(example);
            check(plate.rows.size()==12&&plate.rows[0].bag==L"K61","native_pl01_import");
            const auto start=GetTickCount();
            HWND view=createInfoWindow(plate);
            const auto loadMs=GetTickCount()-start;
            check(view&&plate.edits.size()==10&&infoWindowText(plate.edits[9].id)==L"ROI10","pl01_first_ten_rows");
            SetWindowTextW(plate.edits[9].content,L"测试加标 5%");
            check(infoWindowText(plate.edits[0].tube)==L"K-0013","pl01_first_tube");
            check(!SendMessageW(plate.edits[0].label,CB_GETCOUNT,0,0)&&
                  !SendMessageW(plate.edits[0].content,CB_GETCOUNT,0,0),"pl01_open_defers_dropdown_lists");
            SetWindowTextW(plate.edits[9].tube,L"N-TEST");
            const auto flip=GetTickCount();
            change(view,GetDlgItem(view,INFO_NEXT),BN_CLICKED);
            const auto flipMs=GetTickCount()-flip;
            check(plate.page==1&&plate.edits.size()==2&&infoWindowText(plate.edits[0].id)==L"ROI11"&&
                  infoWindowText(plate.edits[1].id)==L"ROI12","pl01_last_two_rows");
            change(view,GetDlgItem(view,INFO_PREV),BN_CLICKED);
            check(plate.edits.size()==10&&infoWindowText(plate.edits[9].content)==L"测试加标 5%","pl01_page_switch_preserves_content");
            check(infoWindowText(plate.edits[9].tube)==L"N-TEST","pl01_page_switch_preserves_tube");
            saveSampleInfo(out+L"\\tube-map.csv",plate.rows);
            check(loadSampleInfo(out+L"\\tube-map.csv")[9].tube==L"N-TEST","import_saved_tube");
            auto tubeSamples=rows;
            tubeSamples[0].tube=L"N-0022";
            const auto path=out+L"\\tube-export.csv";
            exportSpectra(path,a.d,a.series,false,tubeSamples);
            check(readText(path).find(utf8(L"管编号"))!=std::string::npos&&
                  readText(path).find("N-0022")!=std::string::npos,"export_tube_number");
            writeText(out+L"\\dialog-timing.txt",std::to_string(loadMs)+" ms open, "+std::to_string(flipMs)+" ms flip\n");
            DestroyWindow(view);
        }
        std::ostringstream report;
        report<<"{\"count\":"<<checks.size()<<",\"checks\":[";
        for(size_t i=0;i<checks.size();++i){if(i)report<<',';report<<'"'<<checks[i]<<'"';}
        report<<"]}";
        writeText(out+L"\\checks.json",report.str());
        return 0;
    }catch(const std::exception& error){
        writeText(out+L"\\label-error.txt",error.what());
        return 1;
    }
}
