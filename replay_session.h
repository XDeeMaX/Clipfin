// App members. Only the UI thread changes session state. Capture and file
// completion are independent: a stopped session can finish a single save.
    enum ReplayPhase { active, pausing, paused, stoppingCapture, retryOnly };
    ReplayPhase phase=active;
    bool automatic=false,autoEnabled=false,autoMic=false,announced=false,micReported=false;
    bool resumeWanted=false,awaitReturn=false;
    wstring replayOutput,replayMic,outputLabel=L"Default playback",micLabel,reason;
    gameRules::Game game,candidate;
    vector<DWORD> suppressed;
    ULONGLONG inspectAfter{},candidateSince{};
    HWND observed{};
    bool saveF8=false,saveF7=false;
    int traySeconds=-1;
    bool trayMic=false;
    bool stopKey=false,pauseKey=false;
    bool canSaveByKey()const{return saveF8||saveF7;}
    bool pausedState()const{return replay&&phase==paused;}
    bool ending()const{return replay&&(phase==stoppingCapture||phase==retryOnly);}
    int availableSeconds()const{
        auto ms=replay?replay->replay.bufferedMs.load():0;
        return ms>0?std::clamp((ms+500)/1000,1,seconds):0;
    }
    wstring saveKeyName()const{return saveF8?L"F8":saveF7?L"F7":L"Tray";}
    wstring shortHelp()const{
        auto text=canSaveByKey()?saveKeyName()+L" save":wstring(L"Tray to save");
        if(pauseKey)text+=L"   F9 pause";
        if(stopKey)text+=L"   F10 stop";
        return text;
    }
    const wstring& playbackLabel()const{
        // Capture publishes its resolved endpoint before setting started.
        if(automatic&&replay&&replay->started&&!replay->playbackName.empty())return replay->playbackName;
        return outputLabel;
    }
    wstring liveState()const{
        if(!replay||ending())return L"Capture off";
        if(phase==paused)return L"Replay paused";
        if(phase==pausing)return L"Pausing replay";
        return announced?L"Replay on":L"Starting replay";
    }
    void cancelResume(){resumeWanted=false;awaitReturn=false;}
    void inhibit(DWORD pid){
        if(!pid)return;
        if(std::find(suppressed.begin(),suppressed.end(),pid)==suppressed.end())suppressed.push_back(pid);
    }
    bool blockedSession(DWORD pid)const{
        return std::find(suppressed.begin(),suppressed.end(),pid)!=suppressed.end();
    }
    void autoTimer(){
        if(autoEnabled&&!preview)SetTimer(window,9,400,nullptr);
        else KillTimer(window,9);
    }
    bool bind(int id,UINT vk){
#ifdef CLIPFIN_PREVIEW
        if(isolated)return qaBind(id,0,vk);
#endif
        return RegisterHotKey(window,id,MOD_NOREPEAT,vk)!=FALSE;
    }
    void releaseKey(int id,bool& flag){
        if(!flag)return;
#ifdef CLIPFIN_PREVIEW
        if(!isolated)
#endif
        UnregisterHotKey(window,id);
        flag=false;
    }
    // Keep each function key's meaning stable, even when a game has
    // registered one of them. F7 is a second save path, never a toggle.
    void replayKeys(bool on){
        releaseKey(3,saveF8);releaseKey(8,saveF7);
        releaseKey(4,stopKey);releaseKey(7,pauseKey);
        if(!on)return;
        saveF8=bind(3,VK_F8);
        saveF7=bind(8,VK_F7);
        stopKey=bind(4,VK_F10);
        pauseKey=bind(7,VK_F9);
        if(!canSaveByKey())note(L"F8 and F7 busy · save from the tray",true);
        else if(!saveF8)note(L"F8 busy · F7 saves instead");
        else if(!stopKey)note(L"F10 busy · stop from the tray",true);
        else if(!pauseKey)note(L"F9 busy · pause from the tray",true);
    }
    void dispatchHotkey(WPARAM id,LPARAM details){
        if(LOWORD(details)&(MOD_CONTROL|MOD_SHIFT|MOD_ALT|MOD_WIN))return;
        const auto key=HIWORD(details);
        if(id==2&&panelKey&&key==VK_F6){toggle();return;}
        if(id==4&&stopKey&&key==VK_F10){
            if(replay&&!ending())endReplay();
            else if(op==recording)stop();
            return;
        }
        if(!replay||ending())return;
        if((id==3&&saveF8&&key==VK_F8)||(id==8&&saveF7&&key==VK_F7)){
            saveReplay();return;
        }
        if(id!=7||!pauseKey||key!=VK_F9)return;
        if(phase==active){pauseReplay(L"Paused by F9");return;}
        if(!pausedState())return;
        if(automatic&&!game.matches(gameForeground())){
            status(L"Replay paused",L"Return to the game to resume");return;
        }
        // F9 never discards history. The destructive choice stays explicit.
        resumeReplay(false);
    }
    void saveReplay(){
        if(!replay||phase==stoppingCapture)return;
        auto& r=replay->replay;
        if(r.saving)return;
        flushReplays();
        if((phase==paused||phase==pausing)&&r.exactSaved()){status(L"Already saved",L"Replay paused");return;}
        if(phase!=retryOnly&&!availableSeconds()){status(liveState(),L"No frames to save yet");return;}
        if(phase==retryOnly&&!r.retryable()){settleReplay();return;}
        if(!r.request(phase==retryOnly)){
            cancelResume();
            status(L"Couldn’t start save",L"Try again from the tray");return;
        }
        SetTimer(window,7,125,nullptr);
        clearFlash();note(L"Saving replay to Temporary…");tray();
    }
    void rejectAuto(const gameRules::Game& g,const wstring& why){
        inhibit(g.pid);reason=why;
        if(op!=recording)status(L"Replay off",why);
        else tray();
    }
    void launchReplay(const gameRules::Game& target={}){
        if(replay||op!=idle||busy||sharing||replayQuit||quitAfter)return;
        const bool isGame=bool(target);
        auto unavailable=[&](const wstring& why){
            if(isGame)rejectAuto(target,why);else{show();note(why,true);}
        };
        refreshDisplays();
        if(isGame){
            if(!autoEnabled||!target.matches(gameForeground()))return;
            auto block=recorderBlocker();
            if(!block.empty()){rejectAuto(target,block);return;}
            MONITORINFOEXW info{};info.cbSize=sizeof(info);
            if(!GetMonitorInfoW(MonitorFromWindow(target.window,MONITOR_DEFAULTTONULL),&info)){
                rejectAuto(target,L"Game display unavailable");return;
            }
            auto it=std::find_if(screens.begin(),screens.end(),[&](auto& d){return d.device==info.szDevice;});
            if(it==screens.end()){rejectAuto(target,L"Game display unavailable");return;}
            selectedIndex=int(it-screens.begin());
            int savedSize=sizeKey;updateSizes();sizeKey=savedSize;
        }
        if(screens.empty()||sizes.empty()||(!isGame&&selected!=screens[selectedIndex].key)){
            unavailable(L"Select a connected display first.");return;
        }
        if(!ensureFolder(area)||!tempArea(area)){unavailable(L"Temporary storage unavailable.");return;}
        meterOff();meterL=meterR=0;
        auto [w,h]=sizes[sizeIndex()];
        Spec s{screens[selectedIndex],w,h,fps,isGame||audio,area,isGame?replayOutput:inputId,seconds};
        if(isGame){
            s.game=target.window;s.gamePid=target.pid;s.gameMix=true;s.micId=replayMic;
        }
#ifdef CLIPFIN_PREVIEW
        s.synthetic=true;
        if(isolated){s.game=nullptr;s.gamePid=0;s.w=960;s.h=540;s.writerDelay=qaDelay;s.monitor.width=s.w;s.monitor.height=s.h;s.monitor.white=1;}
#endif
        clearFlash();lastMissed=0;busySince=0;traySeconds=-1;trayMic=false;
        replay=std::make_unique<Job>();replay->micWanted=isGame&&autoMic;
        phase=active;game=target;automatic=isGame;reason.clear();announced=false;micReported=false;
        cancelResume();
        try{
            replayWorker=std::thread([this,s,task=replay.get()]{
                capture(s,*task);
                PostMessageW(window,replayDone,0,0);
            });
        }catch(...){
            replay.reset();automatic=false;game={};unavailable(L"Couldn’t start replay.");return;
        }
        note(L"");replayKeys(true);
        if(!lightOK&&overlayMode)note(L"Overlay hidden · check status in tray",true);
        SetTimer(window,7,125,nullptr);tray();invalidate();
    }
    void replayToggle(){
        if(replay){endReplay();return;}
        launchReplay();
    }
    void pauseReplay(wstring why){
        if(!replay||ending())return;
        cancelResume();reason=std::move(why);
        if(phase!=active){tray();return;}
        phase=pausing;replay->cancel=true;replay->replay.freeze(false);
        clearFlash();tray();invalidate();
    }
    void resumeReplay(bool discard){
        if(!pausedState()||replay->replay.saving)return;
        flushReplays();
        auto& r=replay->replay;
        if(automatic){
            auto block=recorderBlocker();
            if(!block.empty()){reason=block;status(L"Replay paused",block);return;}
            if(!game.matches(game.window)){status(L"Game closed",L"Save the play or stop replay");return;}
        }
        resumeWanted=true;awaitReturn=automatic&&!game.matches(gameForeground());
        SetTimer(window,7,125,nullptr);
        if(!discard&&availableSeconds()&&!r.exactSaved()){
            saveReplay();return;
        }
        if(discard){r.freeze(true);r.dropFailed();}
        continueReplay();
    }
    void continueReplay(){
        if(!pausedState()||!resumeWanted||replay->replay.saving||busy||sharing||op!=idle)return;
        // A foreground change can arrive before the next completion tick.
        flushReplays();
        if(!resumeWanted)return;
        if(automatic){
            if(!autoEnabled||!game.matches(game.window)){cancelResume();return;}
            auto why=recorderBlocker();
            if(!why.empty()){reason=why;cancelResume();return;}
            if(!game.matches(gameForeground())){
                if(!awaitReturn)cancelResume();
                else{reason=L"Return to the game to resume";tray();invalidate();}
                return;
            }
        }
        const bool saved=flashStart&&!flashBad&&!flashInfo&&replay->replay.exactSaved();
        auto label=flashLabel;
        auto target=game;
        releaseReplay();
        launchReplay(target);
        if(saved&&replay){
            flashBad=flashInfo=false;flashStart=GetTickCount64();
            flashLabel=label;flashDetail=L"Temporary  ·  Restarting replay";
            SetTimer(window,8,40,nullptr);syncLight();
        }
    }
    void endReplay(){
        if(!replay)return;
        if(automatic)inhibit(game.pid);
        cancelResume();replayKeys(false);
        const bool discard=phase==retryOnly&&!replay->replay.saving&&replay->replay.retryable();
        if(discard)replay->replay.dropFailed();
        reason=discard?L"Unsaved clip discarded":L"";
        phase=stoppingCapture;replay->cancel=true;replay->replay.freeze(true);
        if(flashInfo||flashBad)clearFlash();
        else if(flashStart){flashDetail=L"Capture off  ·  Temporary";syncLight();}
        else syncLight();
        tray();invalidate();
        settleReplay();
    }
    void releaseReplay(){
        KillTimer(window,7);replayKeys(false);cancelResume();
        replay.reset();automatic=false;phase=active;game={};meterL=meterR=0;
        reason.clear();observed=nullptr;candidate={};
        refreshDisplays();syncLight();tray();invalidate();
    }
    void flushReplays(){
        if(!replay)return;
        auto& state=replay->replay;
        for(auto& r:state.take()){
            bool ok=!r.path.empty()&&lengthOf(r.path);
            if(!ok)cancelResume();
            if(ok){
                bool managed=rememberTemp(r.path);
                page=0;refreshClips(r.path);
                if(!managed)note(L"Saved · couldn’t register for cleanup",true);
                else if(pruneFailed)note(L"Saved · close oldest clip for cleanup",true);
                else note(fmt(L"Replay saved   ·   %d s   ·   Temporary",r.seconds));
            }else{
                note(r.problem.empty()?L"Couldn’t save replay.":r.problem,true);
                if(!ending())state.dropFailed();
            }
            auto next=liveState();
            if(phase==active&&replay->micLive)next+=L" · MIC";
            saveOutcome(ok,ok?fmt(L"%d s saved",r.seconds):L"Save failed",
                        next+(ok?L"  ·  Temporary":L"  ·  Retry"));
        }
    }
    void settleReplay(){
        if(!replay||replayWorker.joinable())return;
        if(phase!=stoppingCapture&&phase!=retryOnly)return;
        if(replay->replay.saving)return;
        flushReplays();
        if(!replayQuit&&replay->replay.retryable()){
            phase=retryOnly;reason=L"Unsaved clip in memory · Retry or discard";
            KillTimer(window,7);
            syncLight();tray();invalidate();return;
        }
        bool feedbackShown=flashStart!=0;
        auto msg=reason;
        releaseReplay();
        if(replayQuit){requestQuit();return;}
        if(!feedbackShown)status(L"Capture off",msg.empty()?L"Unsaved history cleared":msg);
    }
    void replayFinished(){
        if(!replay)return;
        if(replayWorker.joinable())replayWorker.join();
        replay->replay.freeze(false);
        auto error=replay->error.empty()?replay->warning:replay->error;
        if(phase==active){
            phase=pausing;
            reason=!error.empty()?error:replay->focusLost?L"Game lost focus":L"Capture interrupted";
        }
        if(phase==pausing&&availableSeconds()){
            phase=paused;meterL=meterR=0;
            if(!error.empty())reason=error;
            status(L"Replay paused",pauseKey&&!automatic?L"F9 saves & resumes":reason+L"  ·  "+saveKeyName()+L" to save");
        }else{
            if(automatic)inhibit(game.pid);
            phase=stoppingCapture;replayKeys(false);replay->replay.freeze(true);
            if(!error.empty())reason=error;
            if(replay->replay.saving)status(L"Capture off",L"Finishing requested clip…");
        }
        flushReplays();settleReplay();
        if(!replay)return;
        syncLight();tray();invalidate();
    }
    void replayTick(){
        if(!replay)return;
        auto skipped=replay->missed.load();
        if(lastMissed!=skipped){lastMissed=skipped;busySince=GetTickCount64();}
        if(phase==active&&availableSeconds()&&!announced){
            if(automatic){
                auto why=recorderBlocker();
                if(!game.matches(gameForeground())||!why.empty()){
                    if(!why.empty()){endReplay();reason=why;}else pauseReplay(L"Game lost focus");return;
                }
            }
            announced=true;
            if(flashStart&&!flashInfo&&!flashBad){
                flashDetail=L"Replay on  ·  Temporary";syncLight();
            }else status(replay->micLive?L"Replay on  ·  MIC":L"Replay on",shortHelp());
        }
        if(phase==active&&replay->micFailed&&!micReported){
            micReported=true;
            status(L"Mic unavailable",L"Playback audio only");
        }
        if(!((phase==stoppingCapture||phase==pausing)&&replayWorker.joinable()))flushReplays();
        if(ending()){settleReplay();if(!replay)return;}
        if(resumeWanted&&!awaitReturn&&!replay->replay.saving){continueReplay();if(!replay)return;}
        if(traySeconds!=availableSeconds()||trayMic!=replay->micLive){
            traySeconds=availableSeconds();trayMic=replay->micLive.load();tray();
        }
        if(phase==paused&&!resumeWanted&&replay->replay.settled())KillTimer(window,7);
        syncLight();
        if(IsWindowVisible(window)&&!sharing){
            if(phase==active&&(automatic||audio))readLevels(replay.get());
            else invalidate();
        }
    }
