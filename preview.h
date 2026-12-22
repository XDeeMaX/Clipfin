#include <filesystem>
#include <fstream>
void snapshot(App& a,const wchar_t* path,float scale=1){
    a.scale=scale;
    auto dc=GetDC(nullptr);auto mem=CreateCompatibleDC(dc);
    HBITMAP bmp=CreateCompatibleBitmap(dc,a.px(W),a.px(H));
    auto old=SelectObject(mem,bmp);
    a.draw(mem,false);
    SelectObject(mem,old);
    {
        Bitmap b(bmp,nullptr);
        CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
        b.Save(path,&png);
    }
    DeleteObject(bmp);DeleteDC(mem);ReleaseDC(nullptr,dc);
}
// Offscreen regression checks. Safe alongside an active recording. No hotkeys,
// live desktop capture, audio device, tray notification, or visible overlay.
int previewLights(App& a){
    std::ofstream log("lights.log");
    int failures=0;
    auto checkState=[&](bool good,const char* label){
        log<<(good?"PASS ":"FAIL ")<<label<<std::endl;if(!good)++failures;
    };
    a.preview=a.isolated=true;
    a.screens.push_back(Display{});
    checkState(a.lightOK&&a.desiredLight()==App::lightOff&&a.trayIcon()==a.icon,"idle");
    a.replay=std::make_unique<Job>();a.replay->started=true;
    checkState(a.desiredLight()==App::replayRing&&a.trayIcon()==a.replayIcon&&a.replayIcon&&a.replayIcon!=a.live,"replay and tray ring");
    a.overlayMode=0;checkState(a.desiredLight()==App::lightOff,"disabled replay overlay");
    a.overlayMode=2;checkState(a.desiredLight()==App::replayRing,"replay in timer mode");
    a.overlayMode=1;a.replay->replay.saving=true;
    checkState(a.desiredLight()==App::savingDot,"saving");
    a.replay->replay.saving=false;a.flashStart=1;
    checkState(a.desiredLight()==App::confirmation,"confirmation");
    a.flashStart=0;checkState(a.desiredLight()==App::replayRing,"returns to replay ring");
    // Inspect the real layered windows while hidden. Advance only the overlay clock.
    auto alpha=[](HWND h){
        BYTE value=0;DWORD flags=0;
        return GetLayeredWindowAttributes(h,nullptr,&value,&flags)&&(flags&LWA_ALPHA)?int(value):-1;
    };
    DWORD affinity=0;
    checkState(a.timerOK&&GetWindowDisplayAffinity(a.badge,&affinity)&&affinity==WDA_EXCLUDEFROMCAPTURE,
               "layered timer retains capture exclusion");
    auto t=GetTickCount64();
    a.replay->startTime=t;
    a.syncLight(t+4000);
    checkState(alpha(a.light)==242&&!a.fading,"starting replay stays bright until ready");
    a.announced=true;a.replay->replay.bufferedMs=2000;
    a.syncLight(t+2999);
    checkState(alpha(a.light)==242&&!a.fading,"replay holds for three seconds");
    a.syncLight(t+3300);
    checkState(alpha(a.light)==206&&a.fading,"replay fades even with unchanged label");
    a.syncLight(t+3600);
    checkState(alpha(a.light)==170&&!a.fading,"replay settles and stops animation timer");
    a.replay->replay.bufferedMs=30000;a.syncLight(t+60000);
    checkState(alpha(a.light)==170&&!a.fading,"replay time updates stay translucent");
    a.replay->replay.saving=true;a.syncLight(t+60100);
    checkState(alpha(a.light)==242,"saving stays bright");
    a.replay->replay.saving=false;a.flashStart=t+60200;a.syncLight(t+60500);
    checkState(alpha(a.light)==246,"save confirmation restores brightness");
    a.syncLight(t+60200+App::finishMs);
    checkState(alpha(a.light)==170&&a.lightKind==App::replayRing,"confirmation returns to dimmed replay");
    a.phase=App::paused;a.syncLight(t+64000);
    checkState(alpha(a.light)==242,"paused replay stays bright");
    a.phase=App::active;a.replay->startTime=t+65000;a.syncLight(t+65001);
    checkState(alpha(a.light)==242,"resumed replay starts bright");
    a.syncLight(t+68300);a.phase=App::retryOnly;a.syncLight(t+68400);
    checkState(alpha(a.light)==242&&!a.fading,"failure interrupts fade immediately");
    a.phase=App::active;
    a.replay.reset();a.op=recording;a.job=std::make_unique<Job>();a.job->started=true;
    checkState(a.desiredLight()==App::recordingDot&&a.trayIcon()==a.live,"manual dot and tray stop");
    a.job->startTime=t;a.syncLight(t);
    checkState(alpha(a.light)==242,"manual recording starts bright");
    a.syncLight(t+3600);
    checkState(alpha(a.light)==170&&!a.fading,"manual recording fades");
    a.overlayMode=2;checkState(a.desiredLight()==App::lightOff,"no dot over manual timer");
    a.syncLight(t+5000);
    checkState(alpha(a.badge)==170,"switching to timer keeps elapsed fade");
    a.job->startTime=t+6000;a.syncLight(t+6001);
    checkState(alpha(a.badge)==255,"new timer starts bright");
    a.syncLight(t+9300);
    checkState(alpha(a.badge)==212&&a.fading,"clickable timer fades");
    a.overlayMode=0;checkState(a.desiredLight()==App::lightOff,"disabled recording overlay");
    a.syncLight(t+9400);
    checkState(!a.fading&&!IsWindowVisible(a.badge)&&!IsWindowVisible(a.light),"disabled overlay stops animation and stays hidden");
    a.op=idle;a.job.reset();
    // Test the renderer in a fixed 32-bit buffer, independent of the desktop
    // pixel format or any HDR/display color conversion during readback.
    auto dc=CreateCompatibleDC(nullptr);
    BITMAPINFO format{};
    format.bmiHeader={sizeof(BITMAPINFOHEADER),2200,-300,1,32,BI_RGB};
    void* pixels=nullptr;
    auto image=CreateDIBSection(dc,&format,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!image||!pixels){DeleteDC(dc);log<<"FAIL bitmap"<<std::endl;return 1;}
    auto old=SelectObject(dc,image);
    auto sample=[&](int x,int y){
        DWORD bgr=static_cast<DWORD*>(pixels)[2200*y+x];
        return RGB(GetBValue(bgr),GetGValue(bgr),GetRValue(bgr));
    };
    for(float scale:{1.f,1.25f,1.5f,2.f,8.f}){
        a.lightScale=scale;
        for(auto kind:{App::replayRing,App::recordingDot,App::savingDot}){
            a.visibleLight={kind,L"Replay · 24 s · F8",{},180,30};
            a.lightKind=kind;a.drawLight(dc);
            GdiFlush();
            auto mid=sample(int(16*scale),int(15*scale));
            auto edgePixel=sample(int(19.3f*scale),int(15*scale));
            log<<"scale="<<scale<<" kind="<<int(kind)<<" center="<<std::hex<<mid<<" edge="<<edgePixel<<std::dec<<" ";
            if(kind==App::replayRing)checkState(GetGValue(mid)<65&&GetGValue(edgePixel)>165&&GetRValue(edgePixel)<160,"mint ring with dark center");
            if(kind==App::recordingDot)checkState(GetRValue(mid)>220&&GetGValue(mid)<155,"solid coral");
            if(kind==App::savingDot)checkState(GetRValue(mid)>220&&GetGValue(mid)>180,"amber");
        }
    }
    SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);
    // Exercise the real label layout with offscreen data.
    a.overlayMode=1;a.replay=std::make_unique<Job>();a.replay->started=true;
    a.replay->replay.bufferedMs=24000;a.replay->micLive=true;a.saveF8=true;a.announced=true;
    for(int i=0;i<5;i++){
        if(i==1){a.replay->micLive=false;a.phase=App::paused;}
        if(i==2){a.phase=App::active;a.replay->replay.saving=true;}
        if(i==3){a.phase=App::stoppingCapture;}
        if(i==4){a.replay.reset();a.phase=App::active;a.op=recording;
            a.job=std::make_unique<Job>();a.job->started=true;a.job->startTime=GetTickCount64()-102000;}
        a.visibleLight=a.describeLight();a.lightKind=a.visibleLight.kind;a.lightScale=2;
        auto text=a.visibleLight.title;
        checkState(!text.empty()&&(i!=0||text.find(L"MIC")!=wstring::npos)
                    &&(i!=1||text.find(L"Paused")!=wstring::npos)
                    &&(i!=3||text.find(L"Capture off")!=wstring::npos),"readable label");
        HDC screen=GetDC(nullptr);HDC m=CreateCompatibleDC(screen);
        auto bitmap=CreateCompatibleBitmap(screen,2*a.visibleLight.width,2*a.visibleLight.height);
        auto prior=SelectObject(m,bitmap);a.drawLight(m);SelectObject(m,prior);
        {
            Bitmap img(bitmap,nullptr);
            CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
            img.Save(fmt(L"label-%d.png",i).c_str(),&png);
        }
        DeleteObject(bitmap);DeleteDC(m);ReleaseDC(nullptr,screen);
    }
    a.job.reset();a.op=idle;a.saveF8=false;a.overlayMode=0;
    for(bool ok:{false,true}){
        const auto& wave=clipSound::wave(ok);
        checkState(wave.size()==18764&&!memcmp(wave.data(),"RIFF",4)&&!memcmp(wave.data()+8,"WAVE",4),"valid PCM cue");
        std::ofstream wav(ok?"saved.wav":"failed.wav",std::ios::binary);
        wav.write(reinterpret_cast<const char*>(wave.data()),wave.size());
        a.lightScale=2;a.lightKind=App::confirmation;a.flashBad=!ok;
        a.flashLabel=ok?L"24 s saved":L"Save failed";
        a.flashDetail=ok?L"Capture off  ·  Temporary":L"Capture off  ·  Retry";
        HDC screen=GetDC(nullptr);HDC m=CreateCompatibleDC(screen);
        auto bitmap=CreateCompatibleBitmap(screen,2*App::toastWidth,2*App::toastHeight);
        auto prior=SelectObject(m,bitmap);a.drawLight(m);SelectObject(m,prior);
        {
            Bitmap img(bitmap,nullptr);
            CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
            img.Save(ok?L"saved.png":L"failed.png",&png);
        }
        DeleteObject(bitmap);DeleteDC(m);ReleaseDC(nullptr,screen);
    }
    checkState(clipSound::wave(true)!=clipSound::wave(false),"success and error have different cues");
    a.flashStart=GetTickCount64();a.saveFeedback=false;
    checkState(a.desiredLight()==App::lightOff,"banner disabled separately from sound");
    log<<failures<<" failures"<<std::endl;
    DestroyWindow(a.window);
    return failures?1:0;
}
std::filesystem::path retentionTests(auto& test){
    namespace fs=std::filesystem;
    auto qa=fs::current_path()/L"retention";
    fs::create_directories(qa);
    auto permanent=qa/L"Permanent";fs::create_directories(permanent);
    auto make=[](const fs::path& name){std::ofstream f(name);f<<"qa";f.close();return name.wstring();};
    auto permanentClip=make(permanent/L"Clipfin permanent.mp4");
    auto other=make(qa/L"Clipfin foreign.mp4");
    auto replaced=make(qa/L"Clipfin changed.mp4");rememberTemp(replaced,1);
    {std::ofstream f(replaced);f<<"changed";f.close();}
    auto first=make(qa/L"Clipfin 1.mp4");
    bool failed=false;
    test(rememberTemp(first,1),"register temporary recording");
    auto copy=make(qa/L"Clipfin 1 - Custom 10MB.mp4");rememberTemp(copy,1);
    for(int i=2;i<=10;i++)rememberTemp(make(qa/fmt(L"Clipfin %d.mp4",i)),i);
    temporaryClips(qa.wstring(),true,failed);
    test(!failed&&lengthOf(first)&&lengthOf(copy),"no deletion after ten recordings plus share");
    auto eleventh=make(qa/L"Clipfin 11.mp4");rememberTemp(eleventh,11);
    auto items=temporaryClips(qa.wstring(),true,failed);
    test(!failed&&!lengthOf(first)&&!lengthOf(copy)&&lengthOf(eleventh),"evict oldest recording + linked share");
    test(lengthOf(other)&&lengthOf(replaced)&&lengthOf(permanentClip),"retain unmanaged, changed and permanent files");
    Job j;for(auto& c:items)if(c.group==2)keepFile(c,permanent.wstring(),j);
    test(lengthOf(j.result)&&!lengthOf((qa/L"Clipfin 2.mp4").wstring()),"promote file to permanent folder");
    for(int i=12;i<=13;i++)rememberTemp(make(qa/fmt(L"Clipfin %d.mp4",i)),i);
    items=temporaryClips(qa.wstring(),true,failed);
    test(!failed&&lengthOf(j.result)&&!lengthOf((qa/L"Clipfin 3.mp4").wstring())&&items.size()==12,"repeated rollover keeps promoted file");
    auto drop=fileDrop(permanentClip);
    wchar_t value[MAX_PATH]{};
    test(DragQueryFileW((HDROP)drop,0,value,MAX_PATH)&&value==permanentClip,"clipboard DROPFILES round-trip");
    GlobalFree(drop);
    ComPtr<IDataObject> data;
    FORMATETC format{CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};STGMEDIUM med{};
    bool good=SUCCEEDED(dragObject(permanentClip,&data))&&SUCCEEDED(data->GetData(&format,&med));
    value[0]=0;
    test(good&&DragQueryFileW((HDROP)med.hGlobal,0,value,MAX_PATH)&&value==permanentClip,"OLE drag contains real file path");
    if(good)ReleaseStgMedium(&med);
    for(auto& clip:listClips(qa.wstring()))forgetTemp(clip.path);
    return permanent;
}
void previewApp(App& a){
    namespace fs=std::filesystem;
    a.saveSound=false;a.audio=true;a.preview=true;a.refreshDisplays();a.panelKey=true;
    std::ofstream log("preview.log");
    int failures=0;for(auto [w,h]:a.sizes)log<<"mode "<<w<<"x"<<h<<std::endl;
    auto test=[&](bool b,const char* name){log<<(b?"PASS ":"FAIL ")<<name<<std::endl;if(!b)++failures;};
    a.tray(true);
    test(a.trayAdded,"notification icon accepted by Explorer");
    a.destroyTray();
    test(a.lightOK,"capture exclusion accepted by Windows");
    snapshot(a,L"empty.png");
    test(a.at({80,473})==startBtn&&a.at({360,425})==toggleReplay&&a.at({300,420})==replay60&&a.at({315,363})==tempBtn,"capture button hits");
    a.clips={{L"",L"Today  ·  12:41:07",L"33.84 MB   ·   120 FPS",33840000,{},false,12},
             {L"",L"Today  ·  12:35:24",L"24.95 MB   ·   Custom",24949810,{},true}};
    a.temporary=true;a.tempCount=7;a.fps=120;a.audio=true;
    snapshot(a,L"home.png");snapshot(a,L"large.png",1.5f);
    test(a.at({a.px(205),a.px(597)})==keepA&&a.at({a.px(335),a.px(588)})==shareA,"scaled clip button hits");
    a.replay=std::make_unique<Job>();a.replay->started=true;a.replay->replay.bufferedMs=25000;
    a.saveF8=true;a.replay->signal=true;a.meterL=15500;a.meterR=7200;
    snapshot(a,L"replay.png");
    test(a.at({80,473})==saveReplayBtn&&a.at({360,425})==toggleReplay,"replay save and stop targets");
    a.replay.reset();a.saveF8=false;
    a.sharing=true;a.chosen=a.clips[0];a.dest=0;
    snapshot(a,L"share.png");a.shorter=35;snapshot(a,L"trim.png");
    a.shorter=0;a.cutting=true;
    std::thread([&]{a.frame=frameAt((std::filesystem::current_path()/L"master.mp4").wstring(),12000000);}).join();
    log<<"frame "<<a.frame.width<<" x "<<a.frame.height<<" time "<<a.frame.duration<<std::endl;
    a.from=12000000;a.to=48000000;
    test(a.frame.width>0&&a.frame.duration>59000000,"trim frame read");
    snapshot(a,L"cut.png");a.cutting=false;
    a.inputName=L"Scarlett loopback";
    a.sharing=false;a.selectedIndex=a.screens.size()>1?1:0;a.temporary=false;a.clips.clear();a.over=0;a.down=0;
    snapshot(a,L"portrait.png");
    auto permanent=retentionTests(test);
    if(!a.screens.empty()){
        a.fps=60;a.seconds=30;a.selectedIndex=0;a.selected=a.screens.front().key;
        a.area=(fs::current_path()/L"local-replay").wstring();a.folder=permanent.wstring();
        fs::create_directories(a.area);
        auto beforeCount=listClips(a.area).size();
        a.replayToggle();
        auto pump=[&](int ms){
            auto deadline=GetTickCount64()+ms;
            while(GetTickCount64()<deadline){
                MSG msg{};
                while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
                Sleep(4);
            }
        };
        pump(3050);
        test(a.replay&&a.replay->started&&a.canSaveByKey(),"replay armed with global save shortcut");
        test(a.lightKind==App::replayRing&&IsWindowVisible(a.light),"light shown on active display");
        DWORD affinity=0;
        test(GetWindowDisplayAffinity(a.light,&affinity)&&affinity==WDA_EXCLUDEFROMCAPTURE,"visible light is capture excluded");
        if(a.lightKind==App::replayRing&&a.screens.front().width>a.screens.front().height){
            RECT r{};GetWindowRect(a.light,&r);
            int x=(r.left+r.right)/2,y=(r.top+r.bottom)/2;
            auto patch=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"",
                WS_POPUP|SS_WHITERECT,x-10,y-10,20,20,nullptr,nullptr,a.instance,nullptr);
            SetWindowPos(patch,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
            UpdateWindow(patch);
            auto pdc=GetDC(patch);RECT cell{0,0,20,20};FillRect(pdc,&cell,(HBRUSH)GetStockObject(WHITE_BRUSH));ReleaseDC(patch,pdc);
            RECT pr{};GetWindowRect(patch,&pr);
            log<<"corner probe "<<pr.left<<","<<pr.top<<" visible="<<IsWindowVisible(patch)<<" center "<<x<<","<<y<<std::endl;
            SetWindowPos(a.light,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
            try{
                extern bool lightProbe(const Display&,int,int);
                ShowWindow(a.light,SW_HIDE);UpdateWindow(patch);DwmFlush();Sleep(80);
                test(lightProbe(a.screens.front(),x,y),"known patch alone");
                ShowWindow(a.light,SW_SHOWNOACTIVATE);UpdateWindow(a.light);DwmFlush();Sleep(80);
                test(lightProbe(a.screens.front(),x,y),"default affinity before changes");
                // Positive control, then restore the production affinity.
                SetWindowDisplayAffinity(a.light,WDA_NONE);InvalidateRect(a.light,nullptr,FALSE);UpdateWindow(a.light);DwmFlush();Sleep(100);
                test(!lightProbe(a.screens.front(),x,y),"DXGI sees unprotected test light");
                SetWindowDisplayAffinity(a.light,WDA_EXCLUDEFROMCAPTURE);InvalidateRect(a.light,nullptr,FALSE);UpdateWindow(a.light);DwmFlush();Sleep(100);
                test(lightProbe(a.screens.front(),x,y),"DXGI sees only background through excluded light");
            }catch(...){test(false,"DXGI light readback");}
            DestroyWindow(patch);
        }
        a.overlayMode=0;a.syncLight();
        test(!IsWindowVisible(a.light),"light toggle off");
        a.overlayMode=1;a.syncLight();

        test(listClips(a.area).size()==beforeCount,"no file before replay save");
        if(a.canSaveByKey())SendMessageW(a.window,WM_HOTKEY,a.saveF8?3:8,MAKELPARAM(0,a.saveF8?VK_F8:VK_F7));
        for(int i=0;i<160&&!a.flashStart;i++)pump(20);
        test(a.replay&&a.replay->started&&a.tempCount>0&&a.flashStart&&!a.flashBad,"hotkey saved a registered replay without stopping");
        test(a.lightKind==App::confirmation&&GetForegroundWindow()!=a.light&&GetForegroundWindow()!=a.window,"save confirmation keeps foreground");
        test(GetWindowDisplayAffinity(a.light,&affinity)&&affinity==WDA_EXCLUDEFROMCAPTURE,"confirmation stays out of capture");
        if(a.lightKind==App::confirmation&&a.screens.front().width>a.screens.front().height){
            RECT r{};GetWindowRect(a.light,&r);
            int x=(r.left+r.right)/2,y=(r.top+r.bottom)/2;
            auto patch=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"",
                WS_POPUP|SS_WHITERECT,x-10,y-10,20,20,nullptr,nullptr,a.instance,nullptr);
            ShowWindow(patch,SW_SHOWNOACTIVATE);UpdateWindow(patch);
            SetWindowPos(a.light,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
            DwmFlush();
            try{
                extern bool lightProbe(const Display&,int,int);
                test(lightProbe(a.screens.front(),x,y),"DXGI sees only background through confirmation");
            }catch(...){test(false,"DXGI confirmation probe");}
            DestroyWindow(patch);
        }
        pump(int(App::finishMs)+150);test(a.lightKind==App::replayRing,"confirmation returns to light");
        a.endReplay();
        for(int i=0;i<120&&a.replay;i++)pump(25);
        pump(2300);test(!a.replay&&!a.canSaveByKey()&&!IsWindowVisible(a.light),"stop frees hotkey and hides light");
        a.destroyTray();
    }
    RegDeleteKeyW(HKEY_CURRENT_USER,temporaryList);
    RegDeleteKeyW(HKEY_CURRENT_USER,L"Software\\ClipfinQA.1.0");
    log<<failures<<" failures"<<std::endl;
    DestroyWindow(a.window);
}




