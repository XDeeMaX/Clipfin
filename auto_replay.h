// Poll only a window handle while idle. Process enumeration is limited to
// starts and an existing game session. The capture thread also enforces focus.
    HWND gameForeground()const{
#ifdef CLIPFIN_PREVIEW
        if(isolated)return simulatedFront;
#endif
        return GetForegroundWindow();
    }
    wstring recorderBlocker()const{
#ifdef CLIPFIN_PREVIEW
        if(isolated)return simulatedRecorder;
#endif
        return gameRules::blocker();
    }
    gameRules::Game identifyGame(HWND w)const{
#ifdef CLIPFIN_PREVIEW
        if(isolated)return w==window?gameRules::Game{window,GetCurrentProcessId(),L"Test game"}:gameRules::Game{};
#endif
        return gameRules::identify(w);
    }
    void watchGames(){
        if(!autoEnabled||replayQuit||quitAfter)return;
        const auto now=GetTickCount64();
        const auto front=gameForeground();
        if(replay){
            if(!automatic||ending()||phase==pausing)return;
            const bool inGame=game.matches(front)&&(preview||(IsWindowVisible(front)&&!IsIconic(front)));
            if(!inGame&&phase==active){pauseReplay(L"Game lost focus");return;}
            if(!inGame&&resumeWanted&&!awaitReturn)cancelResume();
            if(inGame&&awaitReturn)awaitReturn=false;
            if(phase==paused&&!inGame&&!resumeWanted){
                const wstring next=game.matches(game.window)?L"Return to game":L"Game closed";
                if(reason!=next){reason=next;tray();invalidate();}
                inspectAfter=0;
                return;
            }
            if(now<inspectAfter)return;
            inspectAfter=now+750;
            auto block=recorderBlocker();
            const auto action=gameRules::decide(autoEnabled,phase==active,phase==paused,inGame,!block.empty(),resumeWanted);
            if(action==gameRules::Decision::pause){pauseReplay(block);return;}
            if(phase==paused){
                if(!block.empty())cancelResume();
                wstring why=!block.empty()?block:!game.matches(game.window)?L"Game closed":!inGame?L"Return to game":L"Ready to resume";
                if(why!=reason){
                    reason=why;tray();invalidate();
                    if(inGame&&block.empty()&&!resumeWanted&&!replay->replay.saving&&(!flashStart||flashInfo)){
                        bool saved=replay->replay.exactSaved();
                        status(L"Replay paused",!pauseKey?L"Resume from the tray":
                               saved||!availableSeconds()?L"F9 resumes":L"F9 saves & resumes");
                    }
                }
                if(action==gameRules::Decision::resume)continueReplay();
            }
            return;
        }
        if(front!=observed){
            observed=front;candidate=identifyGame(front);candidateSince=now;inspectAfter=now+3000;
            if(!candidate&&!reason.empty()){reason.clear();tray();}
            if(!suppressed.empty()){
                std::erase_if(suppressed,[](DWORD pid){
                    Handle process;process.h=OpenProcess(SYNCHRONIZE,FALSE,pid);
                    return process.h?WaitForSingleObject(process.h,0)==WAIT_OBJECT_0:GetLastError()==ERROR_INVALID_PARAMETER;
                });
            }
            if(candidate&&blockedSession(candidate.pid)&&reason.empty()){
                reason=L"Stopped for this game session";tray();invalidate();
            }
        }else if(!candidate&&now>=inspectAfter){
            inspectAfter=now+3000;candidate=identifyGame(front);candidateSince=now;
        }
        if(!candidate||blockedSession(candidate.pid)||!candidate.matches(front))return;
        if(op==recording){
            inhibit(candidate.pid);reason=L"Manual recording active";tray();return;
        }
        if(busy||sharing||op!=idle||meter||now-candidateSince<400)return;
        auto why=recorderBlocker();
        auto action=gameRules::decide(autoEnabled,false,false,true,!why.empty(),false);
        if(action==gameRules::Decision::block)rejectAuto(candidate,why);
        else if(action==gameRules::Decision::start)launchReplay(candidate);
    }
    HMENU gamePreferences(){
        auto settings=CreatePopupMenu();
        auto item=[&](int id,wstring label,bool enabled,bool checked){
            AppendMenuW(settings,MF_STRING|(enabled?MF_ENABLED:MF_GRAYED)|(checked?MF_CHECKED:0),id,label.c_str());
        };
        item(40,L"Auto Replay for recognized games",true,autoEnabled);
        item(41,L"Output: "+outputLabel+L"…",!automatic,false);
        item(42,L"Microphone: "+(micLabel.empty()?wstring(L"Choose input"):micLabel)+L"…",!automatic,false);
        item(43,L"Include microphone",!replay||automatic,autoMic);
        item(44,L"Game window only · no desktop fallback",false,false);
        return settings;
    }
    void chooseGameAudio(bool mic){
        auto devices=audioChoices();auto m=CreatePopupMenu();
        for(size_t i=0;i<devices.size();i++){
            auto& d=devices[i];bool playback=d.id.empty()||d.id[0]==L'r';
            if(mic?(d.id.empty()||d.id[0]!=L'i'):!playback)continue;
            AppendMenuW(m,MF_STRING|((mic?replayMic:replayOutput)==d.id?MF_CHECKED:0),i+1,
                        d.id.empty()?L"Default playback":d.name.c_str());
        }
        if(!GetMenuItemCount(m)){DestroyMenu(m);note(L"No microphone available.",true);return;}
        int i=popup(m,25,335)-1;
        if(i<0||i>=int(devices.size()))return;
        auto& d=devices[i];
        if(mic){
            replayMic=d.id;micLabel=d.name;
            writePref(L"GameMicId",replayMic);writePref(L"GameMicName",micLabel);
            // Choosing an input is distinct from consenting to use it.
            autoMic=false;writePref(L"GameMic",L"0");
        }else{
            replayOutput=d.id;outputLabel=d.id.empty()?L"Default playback":d.name;
            writePref(L"GameOutput",replayOutput);writePref(L"GameOutputName",outputLabel);
        }
        tray();invalidate();
    }
    void gameCommand(int id){
        if(id==40){
            autoEnabled=!autoEnabled;
            writePref(L"AutoReplay",autoEnabled?L"1":L"0");
            observed=nullptr;candidate={};reason.clear();autoTimer();
            if(!autoEnabled&&automatic)endReplay();
            if(autoEnabled)suppressed.clear();
            if(!replay)status(autoEnabled?L"Auto Replay ready":L"Auto Replay off",
                              autoEnabled?L"Waiting for a recognized game":L"Capture won’t start automatically");
        }
        if((id==41||id==42)&&!automatic)chooseGameAudio(id==42);
        if(id==43){
            if(replayMic.empty()){
                if(automatic){note(L"Choose a mic before starting Auto Replay.",true);return;}
                chooseGameAudio(true);if(replayMic.empty())return;
            }
            autoMic=!autoMic;writePref(L"GameMic",autoMic?L"1":L"0");
            if(automatic&&replay){
                micReported=false;
                replay->micFailed=false;replay->micWanted=autoMic;
            }
        }
        tray();invalidate();
    }
    wstring replayTip()const{
        if(!replay){
            if(!autoEnabled)return {};
            return L"\nAuto Replay · "+(reason.empty()?wstring(L"Waiting for game"):reason);
        }
        wstring t=L"\n"+liveState();
        if(!ending())t+=fmt(L" · %d s · %s",availableSeconds(),saveKeyName().c_str());
        if(replay->replay.saving)t+=L" · Saving";
        if(!reason.empty())t+=L"\n"+reason;
        if(automatic&&!ending()){
            t+=L"\n"+game.name.substr(0,22)+L" · "+playbackLabel().substr(0,25);
            if(replay->micLive)t+=L"\nMic: "+micLabel.substr(0,28);
        }
        return t;
    }
