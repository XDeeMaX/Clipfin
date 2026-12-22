// Compiled only into preview.exe. No desktop frames, microphone, playback
// devices, real foreground events, global hotkeys, tray or personal media.
int sessionTests(App& a){
    namespace fs=std::filesystem;
    a.preview=a.isolated=true;
    a.saveSound=false;
    a.autoEnabled=true;
    a.autoMic=true;
    a.replayMic=L"iFixture";
    a.micLabel=L"Test microphone";
    a.outputLabel=L"Test headphones";
    a.qaDelay=550;
    if(!fs::is_empty(fs::current_path()))return 2;
    std::ofstream log("session.log");
    int failures=0;
    auto test=[&](bool ok,const char* name){
        log<<(ok?"PASS ":"FAIL ")<<name<<std::endl;
        if(!ok)failures++;
    };
    auto pump=[&](int duration){
        auto end=GetTickCount64()+duration;
        do{
            MSG msg{};
            while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
                TranslateMessage(&msg);DispatchMessageW(&msg);
            }
            Sleep(3);
        }while(GetTickCount64()<end);
    };
    auto until=[&](auto predicate,int limit=6500){
        auto start=GetTickCount64();
        while(!predicate()&&GetTickCount64()-start<ULONGLONG(limit))pump(12);
        return predicate();
    };
    auto keys=[&](int id,int mod,int vk){
        SendMessageW(a.window,WM_HOTKEY,id,MAKELPARAM(mod,vk));
    };
    auto save=[&]{keys(3,0,VK_F8);};
    auto pauseResume=[&]{keys(7,0,VK_F9);};
    auto backup=[&]{keys(8,0,VK_F7);};
    auto stop=[&]{keys(4,0,VK_F10);};
    auto rebind=[&]{a.note(L"");a.replayKeys(true);};
    auto inspect=[&](HWND front,wstring recorder=L""){
        a.simulatedFront=front;a.simulatedRecorder=recorder;a.inspectAfter=0;
        a.watchGames();a.candidateSince=0;a.inspectAfter=0;a.watchGames();
    };
    auto warm=[&](){return until([&]{return a.replay&&a.phase==App::active&&a.replay->replay.bufferedMs>=730&&a.announced;});};
    auto idleNow=[&](){return until([&]{return !a.replay;});};
    auto still=[&](){return until([&]{return a.pausedState();});};
    auto clearBlock=[&]{a.suppressed.clear();a.candidate={};a.observed=nullptr;};
    auto clean=[&]{
        if(a.replay){
            a.endReplay();until([&]{return !a.replay||a.phase==App::retryOnly;});
            if(a.phase==App::retryOnly)a.endReplay();
        }
        for(auto& clip:listClips(a.area))forgetTemp(clip.path);
        DestroyWindow(a.window);
        log<<failures<<" failures"<<std::endl;
        return failures?1:0;
    };
    a.folder=(fs::current_path()/L"unused").wstring();
    a.area=(fs::current_path()/L"fixture").wstring();
    fs::create_directory(a.folder);fs::create_directory(a.area);
    a.qaBind=[](int,UINT,UINT){return true;};
    a.refreshDisplays();
    retentionTests(test);
    test(a.lightOK,"Windows accepted overlay exclusion on hidden window");
    test(SendMessageW(a.light,WM_NCHITTEST,0,0)==HTTRANSPARENT&&
         SendMessageW(a.light,WM_MOUSEACTIVATE,0,0)==MA_NOACTIVATE,"overlay is click-through and cannot take focus");
    {
        Job rejected;Spec spec{};
        spec.synthetic=true;spec.game=a.window;spec.gamePid=GetCurrentProcessId();spec.gameMix=true;
        spec.replaySeconds=30;spec.audio=true;spec.w=960;spec.h=540;
        capture(spec,rejected);
        test(rejected.focusLost&&rejected.sourcesClosed&&!rejected.started&&!rejected.count,
             "nonforeground target rejected before any device or encoder opens");
    }
    a.autoEnabled=false;
    inspect(a.window);
    test(!a.replay,"disabled Auto Replay never starts");
    snapshot(a,L"idle.png");
    test(!a.key(VK_F5)&&!a.job&&!a.replay,"F5 cannot start recording in the background");
    stop();pauseResume();save();backup();
    test(!a.job&&!a.replay,"idle replay shortcuts never start capture");
    // A mock job exercises Stop without opening any capture devices.
    a.op=recording;a.job=std::make_unique<Job>();a.stopKey=true;
    save();pauseResume();
    test(!a.job->cancel&&!a.replay,"replay keys cannot switch a manual job to replay");
    stop();stop();
    test(a.job->cancel&&a.stopping&&!a.replay,"F10 stops the manual job and cannot restart it");
    a.job.reset();a.stopKey=false;a.stopping=false;a.op=idle;
    test(a.at({185,30})==autoBtn&&a.at({360,425})==toggleReplay&&a.at({80,473})==startBtn,
         "game settings, display replay and recording have separate controls");
    a.autoEnabled=true;
    test(!gameRules::recognized(L"c:\\apps\\notepad.exe",L"unrealwindow")&&
         !gameRules::recognized(L"c:\\steamapps\\common\\game\\launcher.exe",L"unitywndclass")&&
         gameRules::recognized(L"c:\\steamapps\\common\\game\\example.exe",L"unitywndclass")&&
         gameRules::recognized(L"c:\\custom\\cs2.exe",L"valve001"),"only game signatures, no launcher or arbitrary fullscreen");
    test(gameRules::recorderName(L"obs64.exe")&&gameRules::recorderName(L"BDCAM.EXE")&&
         !gameRules::recorderName(L"obs-browser-page.exe")&&!gameRules::recorderName(L"nvcontainer.exe"),"recorder process names, helpers ignored");
    inspect(nullptr);test(!a.replay,"no game, no auto start");
    a.op=recording;inspect(a.window);a.op=idle;inspect(a.window);
    test(!a.replay,"manual recording takes priority, no queued start");
    clearBlock();inspect(a.window,L"OBS Studio is open");inspect(a.window);
    test(!a.replay,"open recorder blocked startup, closing it did not rearm");
    clearBlock();inspect(a.window,L"Recorder check failed");
    test(!a.replay,"recorder check failed closed");
    clearBlock();inspect(a.window);
    test(warm(),"first eligible game starts synthetic replay");
    if(!a.replay)return clean();
    auto* original=a.replay.get();inspect(a.window);
    test(original==a.replay.get()&&a.saveF8&&a.saveF7&&a.stopKey&&a.pauseKey&&a.replay->micLive,"start is idempotent; save, stop and mic active");
    keys(4,MOD_ALT,VK_F10);keys(4,0,VK_F9);keys(7,MOD_SHIFT,VK_F9);
    test(a.phase==App::active&&!a.replay->cancel,"only bare matching keys trigger pause and stop");
    test(a.shortHelp()==L"F8 save   F9 pause   F10 stop","game hint lists simple function keys");
    snapshot(a,L"game.png");
    a.clearFlash();
    test(a.describeLight().title.find(L"MIC")!=wstring::npos,"MIC shown when input active");
    a.replay->micWanted=false;
    test(until([&]{return !a.replay->micLive;}),"mic disable while playback continues");
    auto runtime=a.replay->count.load();pump(150);
    test(a.replay->count>runtime,"playback continues after mic disable");
    a.qaBind=[](int id,UINT,UINT vk){return id!=3||vk!=VK_F8;};
    rebind();
    test(!a.saveF8&&a.saveF7&&a.saveKeyName()==L"F7"&&a.pauseKey&&a.stopKey,"F8 conflict keeps F7 save, F9 pause and F10 stop distinct");
    save();test(!a.replay->replay.saving,"stale F8 ignored after rebind");
    a.qaBind=[](int id,UINT,UINT){return id!=3&&id!=8;};rebind();
    test(!a.canSaveByKey()&&a.saveKeyName()==L"Tray","all keys busy, tray still available");
    a.qaBind=[](int,UINT,UINT){return true;};rebind();
    test(!a.trouble&&a.notice.empty()&&a.canSaveByKey(),"conflict cleared when key available again");
    keys(3,MOD_SHIFT,VK_F8);test(!a.replay->replay.saving,"wrong modifiers ignored");
    inspect(nullptr);test(still(),"focus loss pauses and releases capture worker");
    if(!a.replay)return clean();
    auto endpoint=a.replay->replay.end.load();
    test(endpoint>0&&a.replay->sourcesClosed&&a.canSaveByKey()&&!a.replay->micLive,"sources closed with F8 still bound");
    pauseResume();
    test(a.pausedState()&&!a.resumeWanted&&a.replay->replay.end==endpoint,"F9 outside the game cannot lose a play");
    inspect(nullptr,L"OBS Studio is open");inspect(a.window,L"OBS Studio is open");
    pauseResume();
    test(a.pausedState()&&a.replay->replay.end==endpoint,"second blocker preserves same play; resume refused");
    inspect(a.window);
    test(a.pausedState()&&a.replay->replay.end==endpoint,"no silent restart on focus return");
    snapshot(a,L"paused.png",1.25f);
    test(a.at({a.px(92),a.px(472)})==resumeBtn&&a.at({a.px(312),a.px(472)})==discardBtn,
         "both paused buttons work at 125 percent scaling");
    save();save();
    test(a.replay->replay.saving,"F8 through WM_HOTKEY accepted");
    test(until([&]{return a.tempCount==1;})&&a.pausedState()&&a.replay->replay.exactSaved(),"single save while paused, still paused");
    pauseResume();
    test(warm()&&a.tempCount==1,"saved play resumes once with no duplicate file");
    if(!a.replay)return clean();
    inspect(a.window,L"OBS Studio is open");test(still(),"recorder opening during game pauses");
    inspect(a.window);a.action(discardBtn);
    test(warm()&&a.tempCount==1,"discard and resume starts a fresh history");
    if(!a.replay)return clean();
    pauseResume();test(still(),"pause shortcut");
    pauseResume();
    inspect(nullptr);inspect(a.window);
    test(until([&]{return a.tempCount==2;})&&a.pausedState(),"interruption cancels delayed resume");
    pauseResume();
    if(!warm()){test(false,"resume after interruption");return clean();}
    keys(3,MOD_CONTROL|MOD_ALT,'S');
    test(!a.replay->replay.saving,"old chord cannot fire a new command");
    backup();
    test(a.replay->replay.saving,"F7 saves even with F8 available");
    stop();
    test(until([&]{return a.replay&&a.replay->sourcesClosed&&a.replay->replay.saving;}),
         "stop releases inputs before writer finishes");
    test(idleNow()&&a.tempCount==3&&!a.canSaveByKey()&&!a.stopKey,"finish one clip and release keys");
    inspect(a.window);test(!a.replay,"stop suppresses same game");
    clearBlock();inspect(a.window);
    if(!warm()){test(false,"fresh game");return clean();}
    rebind();
    {std::lock_guard guard(a.replay->replay.lock);a.replay->replay.settings.path=a.area+L"\\missing";}
    save();stop();
    test(until([&]{return a.replay&&a.phase==App::retryOnly;}),"failed save after stop is retryable");
    if(a.replay&&a.phase==App::retryOnly){
        auto& r=a.replay->replay;
        test(!a.canSaveByKey()&&!a.stopKey&&r.bytes==0&&r.retryable()&&a.flashBad,"failed clip held alone, no success feedback");
        snapshot(a,L"retry.png");
        {std::lock_guard guard(r.lock);r.failed->settings.path=a.area;}
        a.action(resumeBtn);test(idleNow()&&a.tempCount==4,"retry writes once and remains off");
    }
    clearBlock();inspect(a.window);
    if(warm()){
        stop();test(idleNow()&&a.tempCount==4,"stop without save creates nothing");
    }else test(false,"last session");
    a.autoMic=false;
    a.qaBind=[](int id,UINT,UINT vk){return id!=3||vk!=VK_F8;};
    clearBlock();inspect(a.window);
    if(!warm()){test(false,"fresh game with playback only");return clean();}
    test(!a.replay->micLive&&a.saveKeyName()==L"F7","mic starts off, F7 available");
    backup();
    test(a.replay->replay.saving&&!a.flashStart&&a.tempCount==4,"F7 saves with no premature confirmation");
    pump(205);
    inspect(nullptr);
    test(still()&&until([&]{return a.tempCount==5;})&&!a.replay->replay.exactSaved(),
         "earlier F7 clip does not mark a newer held play as saved");
    inspect(a.window);
    a.qaBind=[](int,UINT modifiers,UINT vk){return !modifiers&&vk>=VK_F7&&vk<=VK_F10;};
    rebind();save();
    test(a.replay->replay.saving,"F8 saves while paused after binding recovers");
    // Simulate input arriving before the next UI completion tick.
    KillTimer(a.window,7);
    auto deadline=GetTickCount64()+5000;
    while(a.replay->replay.saving&&GetTickCount64()<deadline)Sleep(10);
    pauseResume();
    test(warm()&&a.tempCount==6,"fast resume registers the completed clip once");
    if(!a.replay)return clean();
    inspect(nullptr);if(!still()){test(false,"pause before queued resume");return clean();}
    a.action(resumeBtn);
    test(until([&]{return a.tempCount==7;})&&a.pausedState()&&a.awaitReturn,
         "save from panel waits for original game to regain focus");
    inspect(a.window);
    test(warm()&&a.tempCount==7,"save and resume starts fresh without duplicating");
    if(!a.replay)return clean();
    a.qaBind=[](int,UINT,UINT){return true;};rebind();
    inspect(nullptr);if(!still()){test(false,"pause before error");return clean();}
    {std::lock_guard guard(a.replay->replay.lock);a.replay->replay.settings.path=a.area+L"\\missing";}
    inspect(a.window);pauseResume();
    test(until([&]{return !a.resumeWanted&&a.flashBad;})&&a.pausedState()&&a.availableSeconds()&&!a.replay->replay.exactSaved(),
         "failed save and resume keeps the unsaved play paused");
    save();stop();
    test(until([&]{return a.phase==App::retryOnly;}),"second stop failure exposes discard");
    if(a.phase==App::retryOnly)a.action(discardBtn);
    test(idleNow()&&a.tempCount==7,"discard releases failed snapshot and leaves every completed file");
    test(!a.canSaveByKey()&&!a.stopKey&&!a.pauseKey,"all bindings released");
    test(!IsWindowVisible(a.light)&&!IsWindowVisible(a.window),"all UI stayed hidden");
    return clean();
}
