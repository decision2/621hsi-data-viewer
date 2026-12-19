// Exercise the real slider notifications without moving the user's mouse.
static double sliderTestMillis() {
    static const double frequency = []() {
        LARGE_INTEGER value;
        QueryPerformanceFrequency(&value);
        return double(value.QuadPart);
    }();
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return 1000.0 * counter.QuadPart / frequency;
}

static void sliderTestPump(double until) {
    MSG message;
    do {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (sliderTestMillis() >= until) break;
        Sleep(1);
    } while (true);
}

static int profileSlider(const wstring& input, const wstring& output, bool requirePreviews) {
    CreateDirectoryW(output.c_str(), nullptr);
    try {
        const double opening = sliderTestMillis();
        openPath(input);
        waitForJob();
        if (!a.loaded || a.d.h.bands < 2) throw std::runtime_error("Could not open a multi-band image");
        const double openMs = sliderTestMillis() - opening;
        double firstDragMs = -1;
        bool firstDragWhilePreparing = false;
        if (a.atlasJob) {
            const int target = (a.shownBands[0] + a.d.h.bands/2) % a.d.h.bands;
            const unsigned before = a.renderStarts;
            const double firstDrag = sliderTestMillis();
            SendMessageW(a.slider, TBM_SETPOS, TRUE, target+1);
            SendMessageW(a.win, WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, target+1), (LPARAM)a.slider);
            while (a.shownBands[0] != target && sliderTestMillis()-firstDrag < 10000) {
                sliderTestPump(sliderTestMillis()+2);
            }
            const unsigned allowedFallback=a.d.h.interleave=="bil"?1:0;
            if (a.shownBands[0] != target || a.renderStarts > before+allowedFallback)
                throw std::runtime_error("The requested band was not prioritized during preview preparation");
            firstDragMs = sliderTestMillis()-firstDrag;
            firstDragWhilePreparing = bool(a.atlasJob);
        }
        while (a.atlasJob || a.atlasRequested) {
            if (sliderTestMillis() - opening > 60000) throw std::runtime_error("Band preview build timed out");
            sliderTestPump(sliderTestMillis() + 15);
        }
        const double readyMs = sliderTestMillis() - opening;
        if (a.bandDragging) {
            SendMessageW(a.win, WM_HSCROLL, MAKEWPARAM(TB_ENDTRACK, 0), (LPARAM)a.slider);
            waitForJob();
        }
        const int events = std::min(48, a.d.h.bands);
        std::ostringstream report;
        report.imbue(std::locale::classic());
        report << std::fixed << std::setprecision(2)
               << "{\"layout\":\"" << a.d.h.interleave << "\",\"open_ms\":" << openMs
               << ",\"previews_ready_ms\":" << readyMs
               << ",\"first_requested_preview_ms\":" << firstDragMs
               << ",\"first_preview_before_full_cache\":" << (firstDragWhilePreparing ? "true" : "false")
               << ",\"atlas_bytes\":" << a.atlas.tones.size()*sizeof(a.atlas.tones[0])
               << ",\"bands\":" << a.d.h.bands << ",\"sweeps\":[";

        for (int stretch = 0; stretch < 2; ++stretch) {
            SendMessageW(a.stretch, CB_SETCURSEL, stretch, 0);
            command(STRETCH, CBN_SELCHANGE);
            waitForJob();
            const unsigned before = a.renderStarts;
            int immediate = 0, withinFrame = 0;
            double handlerTotal = 0;
            for (int i = 0; i < events; ++i) {
                const double started = sliderTestMillis();
                const int band = i * (a.d.h.bands - 1) / (events - 1);
                SendMessageW(a.slider, TBM_SETPOS, TRUE, band + 1);
                SendMessageW(a.win, WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, band + 1), (LPARAM)a.slider);
                if (a.shownBands[0] == band) ++immediate;
                handlerTotal += sliderTestMillis() - started;
                sliderTestPump(started + 16.67);
                if (a.shownBands[0] == band) ++withinFrame;
            }
            const unsigned dragRenders = a.renderStarts - before;
            if (requirePreviews) {
                if (immediate != events || dragRenders || a.shownMaxSide != PreviewAtlas::MaxSide)
                    throw std::runtime_error("A drag event required a disk render or missed its requested band");
                if (!savePNG(output + L"\\drag-stretch-" + std::to_wstring(stretch) + L".png"))
                    throw std::runtime_error("Could not save the sampled drag preview");
            }
            const int lastBand = a.d.h.bands - 1;
            const double startRelease = sliderTestMillis();
            SendMessageW(a.win, WM_HSCROLL, MAKEWPARAM(TB_ENDTRACK, 0), (LPARAM)a.slider);
            waitForJob();
            const double releaseMs = sliderTestMillis() - startRelease;
            const int step = (std::max(a.d.h.samples, a.d.h.lines) + 2047) / 2048;
            if (a.shownBands[0] != lastBand || a.shownMaxSide != 2048 ||
                sourceImage().width != (a.d.h.samples + step - 1) / step ||
                sourceImage().height != (a.d.h.lines + step - 1) / step) {
                throw std::runtime_error("Slider release did not show the latest full preview");
            }
            if (stretch) report << ',';
            report << "{\"stretch\":" << stretch << ",\"events\":" << events
                   << ",\"immediate\":" << immediate << ",\"within_frame\":" << withinFrame
                   << ",\"disk_renders_during_drag\":" << dragRenders
                   << ",\"mean_handler_ms\":" << handlerTotal / events
                   << ",\"release_ms\":" << releaseMs << '}';
        }
        report << "]}";
        writeText(output + L"\\slider-report.json", report.str());
        return 0;
    } catch (const std::exception& error) {
        writeText(output + L"\\slider-error.txt", error.what());
        return 1;
    }
}
