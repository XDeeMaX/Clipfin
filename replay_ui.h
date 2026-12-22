// Members of App. Replay uses a separate job so its saved clips remain usable
// while capture continues. Only one display capture session runs at a time.
    std::unique_ptr<Job> replay;
    std::thread replayWorker;
    static constexpr UINT replayDone=WM_APP+5;
    int seconds=30,overlayMode=1;
    bool replayQuit=false;
#ifdef CLIPFIN_PREVIEW
    bool isolated=false;
    HWND simulatedFront{};
    wstring simulatedRecorder;
    unsigned qaDelay=0;
    std::function<bool(int,UINT,UINT)> qaBind;
#endif
#include "replay_session.h"
#include "auto_replay.h"
    HWND light{};
    bool lightOK=false,timerOK=false,saveFeedback=true;
    float lightScale=1;
    enum LightKind { lightOff, replayRing, confirmation, savingDot, recordingDot, pausedLight, failedLight };
    LightKind lightKind=lightOff;
    HICON replayIcon{};
    static HICON makeReplayIcon(){
        Bitmap bmp(32,32,PixelFormat32bppARGB);
        {
            Graphics g(&bmp);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.Clear(Color(0,0,0,0));
            SolidBrush base(color(bg)),mint(color(success));
            g.FillEllipse(&base,0,0,32,32);
            g.FillEllipse(&mint,3,3,26,26);
            g.FillEllipse(&base,10,10,12,12);
        }
        HICON out{};
        bmp.GetHICON(&out);
        return out;
    }
    HICON trayIcon()const{
        if(replay&&!ending())return replayIcon?replayIcon:icon;
        return op==recording?live:icon;
    }
    ULONGLONG flashStart=0,busySince=0;
    i64 lastMissed=0;
    bool flashBad=false,flashInfo=false;
    void status(wstring title,wstring detail){
        flashLabel=std::move(title);flashDetail=std::move(detail);flashInfo=true;flashBad=false;
        flashStart=GetTickCount64();SetTimer(window,8,40,nullptr);tray();syncLight();invalidate();
    }
    wstring flashLabel,flashDetail;
    bool saveSound=true;
    static constexpr int toastWidth=267,toastHeight=52;
    static constexpr ULONGLONG holdMs=2850,finishMs=3200;
    void clearFlash(){
        flashStart=0;KillTimer(window,8);syncLight();
    }
    void saveOutcome(bool ok,wstring title,wstring detail){
        flashBad=!ok;flashInfo=false;
        flashLabel=std::move(title);flashDetail=std::move(detail);
        flashStart=GetTickCount64();
        SetTimer(window,8,40,nullptr);tray();syncLight();
        if(saveSound)clipSound::play(ok,!quitAfter&&!replayQuit);
    }
    void readReplayPrefs(){
        autoEnabled=readPref(L"AutoReplay")==L"1";
        replayOutput=readPref(L"GameOutput");
        outputLabel=readPref(L"GameOutputName",L"Default playback");
        replayMic=readPref(L"GameMicId");micLabel=readPref(L"GameMicName");
        autoMic=!replayMic.empty()&&readPref(L"GameMic")==L"1";
        seconds=readPref(L"ReplaySeconds")==L"60"?60:30;
        overlayMode=std::clamp(_wtoi(readPref(L"Overlay",badgeOn?L"1":L"0").c_str()),0,2);
        saveSound=readPref(L"SaveSound")!=L"0";
        saveFeedback=readPref(L"ReplayFeedback")!=L"0";
    }
    void drawReplay(Draw& d,bool ready){
        bool on=replay&&!ending();
        d.symbol(L"\uE72C",30,424,17,on?success:muted);
        d.text(phase==retryOnly?L"Unsaved clip":phase==paused?L"Replay paused":automatic?L"Game replay":L"Display replay",48,406,148,36,14,bright,true);
        d.box(201,407,127,34,9,card,edge);
        for(int i=0;i<2;++i){
            float x=204.f+i*61;
            bool current=seconds==(i?60:30);
            if(current||(over==replay30+i&&ready))d.box(x,410,60,28,7,current?0x454955:hover);
            d.text(i?L"60 s":L"30 s",x,409,60,30,13,current?bright:muted,true,1);
            button(replay30+i,int(x),406,61,36,ready);
        }
        d.box(344,413,40,22,11,on?success:(over==toggleReplay?0x626873:0x454956));
        d.dot(on?373.f:355.f,424,8,on?dark:bright);
        button(toggleReplay,338,405,50,38,ready||on);
        button(toggleReplay,20,405,172,38,ready||on);
    }

    void drawSave(Draw& d){
        bool saving=replay->replay.saving;
        if((phase==paused||phase==retryOnly)&&!saving){
            bool retry=phase==retryOnly;
            bool simple=!retry&&(replay->replay.exactSaved()||!availableSeconds());
            int width=simple?364:179;
            d.box(20,354,float(width),51,11,over==resumeBtn?0xff9783:accent);
            wstring primary=retry?L"Retry save":simple?L"Resume":L"Save & resume";
            if(!retry&&pauseKey)primary+=L"   F9";
            d.text(primary,20,354,float(width),51,14,dark,true,1);
            button(resumeBtn,20,354,width,51);
            if(!simple){
                d.box(205,354,179,51,11,fill(discardBtn),edge);
                d.text(retry?L"Discard clip":L"Discard & resume",205,354,179,51,14,bright,true,1);
                button(discardBtn,205,354,179,51);
            }
            return;
        }
        bool warm=replay->started&&availableSeconds();
        bool enabled=warm&&phase==active&&!saving;
        d.box(20,354,364,51,12,enabled?(over==saveReplayBtn?0xff9783:accent):0xac7569);
        d.symbol(L"\uE74E",46,379,19,dark);
        wstring title=saving?L"Saving replay…":ending()?L"Stopping…":phase==pausing?L"Pausing…":!warm?L"Starting replay…":L"Save replay";
        d.text(title,66,354,182,51,17,dark,true);
        if(canSaveByKey())d.text(saveKeyName(),247,354,117,51,14,0x552b25,true,2);
        button(saveReplayBtn,20,354,364,51,enabled);
    }
    void replayFooter(Draw& d){
        auto n=availableSeconds();
        if(ending()||phase==paused||phase==pausing){
            d.text(ending()?liveState()+L" · "+reason:fmt(L"%d s held · %s · %s",n,saveKeyName().c_str(),reason.c_str()),
                   14,578,376,23,12.5f,phase==retryOnly?red:muted,true,1);return;
        }
        bool silent=(automatic||audio)&&!replay->signal&&n>4;
        if(canSaveByKey()&&busySince&&GetTickCount64()-busySince<ULONGLONG(seconds)*1000){
            d.text(L"Frames skipped · Check GPU load",12,578,380,23,12.5f,accent,true,1);
            return;
        }
        auto detail=!canSaveByKey()?L"Save in tray":silent?L"No audio signal":pauseKey?L"F9 pause":L"Pause in tray";
        d.text(fmt(L"%d / %d s  ·  %s  ·  %s",n,seconds,detail,stopKey?L"F10 stop":L"Stop in tray"),
               12,578,380,23,12.5f,silent||!canSaveByKey()?accent:muted,true,1);
    }


    struct LightText {
        LightKind kind=lightOff;
        wstring title,detail;
        int width=0,height=0;
        bool operator==(const LightText&)const=default;
    };
    LightText visibleLight;
    HMONITOR lightMonitor{};
    LightKind desiredLight()const{
        if(!lightOK||screens.empty()||selectedIndex>=int(screens.size()))return lightOff;
        if(flashStart&&(flashInfo?overlayMode!=0:saveFeedback))return confirmation;
        if(!overlayMode)return lightOff;
        if(replay){
            if(phase==retryOnly)return failedLight;
            if(phase==stoppingCapture)return savingDot;
            if(phase==pausing||phase==paused)return pausedLight;
            if(replay->replay.saving&&saveFeedback)return savingDot;
            if(replay->started)return replayRing;
        }
        if(op==recording&&job&&job->started&&!stopping&&overlayMode==1)return recordingDot;
        return lightOff;
    }
    LightText describeLight()const{
        LightText c;c.kind=desiredLight();c.height=30;c.width=160;
        auto n=availableSeconds();
        switch(c.kind){
        case replayRing:
            c.title=n&&announced?fmt(L"Replay  ·  %d s",n):L"Starting replay…";
            if(n&&announced){
                if(replay->micLive)c.title+=L"  ·  MIC";
                c.title+=L"  ·  "+saveKeyName();
            }
            c.width=167+(replay->micLive?37:0);
            break;
        case recordingDot:c.title=L"REC  ·  "+elapsed();c.width=128;break;
        case pausedLight:
            c.title=phase==pausing?L"Pausing…":fmt(L"Paused  ·  %d s",n);
            if(replay->replay.saving)c.title+=L"  ·  Saving";
            else if(awaitReturn)c.title=L"Paused · Return to game";
            else if(replay->replay.exactSaved())c.title+=L"  ·  Saved";
            else if(phase==paused&&n)c.title+=L"  ·  "+saveKeyName();
            c.width=184;break;
        case savingDot:
            c.title=phase==stoppingCapture?(replayWorker.joinable()?L"Stopping capture…":L"Capture off · Finishing clip"):
                    replay->micLive?L"Saving…  ·  Replay  ·  MIC":L"Saving…  ·  Replay on";
            c.width=218;break;
        case failedLight:c.title=replay->replay.saving?L"Capture off · Retrying":L"Off · Unsaved clip in tray";c.width=213;break;
        case confirmation:c.title=flashLabel;c.detail=flashDetail;c.width=toastWidth;c.height=toastHeight;break;
        default:break;
        }
        return c;
    }
    void drawLight(HDC dc){
        Draw d(dc,lightScale);
        auto c=visibleLight;
        if(lightKind==confirmation){
            auto ink=flashBad?red:(flashInfo?bright:success);
            d.box(.5f,.5f,toastWidth-1.f,toastHeight-1.f,12,bg,flashBad?0x844a4a:flashInfo?edge:0x346457);
            d.dot(24,26,11,ink);
            if(flashBad||flashInfo)d.text(flashBad?L"!":L"i",13,13,22,26,15,dark,true,1);
            else{d.line(18.5f,26,22.5f,30,dark,2.3f);d.line(22.5f,30,29.5f,22,dark,2.3f);}
            d.text(flashLabel,45,5,toastWidth-57.f,22,14,ink,true);
            d.text(flashDetail,45,25,toastWidth-57.f,20,12.5f,bright);return;
        }
        auto ink=lightKind==replayRing?success:lightKind==recordingDot?coral:lightKind==failedLight?red:0xffcf86;
        d.box(.5f,.5f,c.width-1.f,29,9,bg,0x41454c);
        if(lightKind==pausedLight){
            d.box(11,10,3,10,1,ink);d.box(17,10,3,10,1,ink);
        }else{
            d.dot(16,15,5,ink);
            if(lightKind==replayRing)d.dot(16,15,2.5f,bg);
        }
        d.text(c.title,29,0,c.width-36.f,30,13,ink,true);
    }
    bool showingTimer()const{
        return op==recording&&overlayMode==2&&timerOK&&job&&job->started&&!stopping;
    }
    int lightAlpha=-1,badgeAlpha=-1;
    bool fading=false;
    static void setOpacity(HWND h,int& previous,int alpha){
        if(previous!=alpha&&SetLayeredWindowAttributes(h,0,BYTE(alpha),LWA_ALPHA))previous=alpha;
    }
    void syncOpacity(LightKind kind,ULONGLONG now){
        constexpr ULONGLONG hold=3000,fade=600;
        constexpr int settledAlpha=170;
        bool timer=showingTimer();
        auto source=timer||kind==recordingDot?job.get():kind==replayRing&&announced?replay.get():nullptr;
        auto start=source?source->startTime.load():0;
        auto elapsedMs=start&&now>start?now-start:0;
        // The normal capture ticks start this short animation. No extra wakeups once settled.
        bool moving=elapsedMs>=hold&&elapsedMs<hold+fade;
        if(moving&&!fading)fading=SetTimer(window,10,33,nullptr)!=0;
        if(!moving&&fading){KillTimer(window,10);fading=false;}
        int alpha=timer?255:242;
        if(elapsedMs>=hold+fade)alpha=settledAlpha;
        else if(moving){
            double t=double(elapsedMs-hold)/fade;
            alpha-=int((alpha-settledAlpha)*t*t*(3-2*t)+.5);
        }
        if(timer)setOpacity(badge,badgeAlpha,alpha);
        if(kind==lightOff)return;
        if(kind==confirmation){
            auto age=now-flashStart,end=flashInfo?2150ull:finishMs;
            alpha=age<100?140+int(age)*106/100:age+260<end?246:int(end-age)*246/260;
        }
        setOpacity(light,lightAlpha,alpha);
    }
    void syncLight(ULONGLONG now=GetTickCount64()){
        auto age=flashStart?now-flashStart:9999;
        if(flashStart&&age>=(flashInfo?2150:finishMs)){
            flashStart=0;KillTimer(window,8);tray();
        }
        auto next=describeLight();
        syncOpacity(next.kind,now);
#ifdef CLIPFIN_PREVIEW
        if(isolated){visibleLight=next;lightKind=next.kind;return;}
#endif
        if(next.kind==lightOff){
            if(lightKind!=lightOff)ShowWindow(light,SW_HIDE);
            visibleLight=next;lightKind=lightOff;return;
        }
        auto r=screens[selectedIndex].rect;
        auto monitor=automatic&&game.matches(game.window)?MonitorFromWindow(game.window,MONITOR_DEFAULTTONEAREST)
                                                        :MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST);
        if(next!=visibleLight||monitor!=lightMonitor){
            MONITORINFO info{sizeof(info)};
            if(GetMonitorInfoW(monitor,&info))r=info.rcMonitor;
            lightScale=monitorScale(monitor);
            int w=int(next.width*lightScale+.5f),h=int(next.height*lightScale+.5f);
            int pad=int(14*lightScale),rad=int(20*lightScale);
            const bool reflow=visibleLight.width!=next.width||visibleLight.height!=next.height||lightKind==lightOff||monitor!=lightMonitor;
            if(reflow){
                auto region=CreateRoundRectRgn(0,0,w+1,h+1,rad,rad);
                if(region&&!SetWindowRgn(light,region,FALSE))DeleteObject(region);
            }
            lightMonitor=monitor;
            lightKind=next.kind;visibleLight=std::move(next);
            if(reflow){
                SetWindowPos(light,HWND_TOPMOST,r.right-w-pad,r.top+pad,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);
            }
            InvalidateRect(light,nullptr,FALSE);UpdateWindow(light);
        }
    }

    void replayMenu(HMENU m){
        auto item=[&](int id,wstring name,bool active,bool checked=false){
            AppendMenuW(m,MF_STRING|(active?0:MF_GRAYED)|(checked?MF_CHECKED:0),id,name.c_str());
        };
        AppendMenuW(m,MF_POPUP,UINT_PTR(gamePreferences()),autoEnabled?L"Auto Replay · On":L"Auto Replay · Off");
        item(10,replay?wstring(L"Stop replay")+(stopKey?L"\tF10":L""):L"Display replay · selected display",
             replay?!ending():op==idle&&!sharing);
        if(replay){
            if(phase==active)item(12,pauseKey?L"Pause replay\tF9":L"Pause replay",true);
            if(phase==paused||phase==retryOnly){
                bool retry=phase==retryOnly,can=!replay->replay.saving;
                bool simple=!retry&&(replay->replay.exactSaved()||!availableSeconds());
                item(13,wstring(retry?L"Retry save":simple?L"Resume":L"Save && Resume")+(!retry&&pauseKey?L"\tF9":L""),can);
                if(!simple)item(14,wstring(retry?L"Discard clip":L"Discard && Resume"),can);
            }
            if(!ending())item(11,wstring(L"Save replay")+(canSaveByKey()?wstring(L"\t")+saveKeyName():L""),
                               !replay->replay.saving&&availableSeconds()&&!replay->replay.exactSaved());
            if(automatic)item(16,L"Game: "+game.name+L" · "+playbackLabel(),false);
            if(!reason.empty())item(17,reason,false);
            if(!ending()&&saveF7&&saveF8)item(18,L"Backup save key\tF7",false);
            else if(!ending()&&!saveF8)item(18,saveF7?L"F8 busy · F7 saves":L"Save keys busy · use the tray",false);
        }else if(autoEnabled&&!reason.empty())item(17,reason,false);
        auto overlay=CreatePopupMenu();
        const wchar_t* styles[]={L"No status overlay",L"Compact labels and time",L"Recording timer and replay label"};
        for(int i=0;i<3;++i)AppendMenuW(overlay,MF_STRING|(overlayMode==i?MF_CHECKED:0),30+i,styles[i]);

        AppendMenuW(m,MF_POPUP,(UINT_PTR)overlay,L"Recording overlay");
        auto feedback=CreatePopupMenu();
        AppendMenuW(feedback,MF_STRING|(saveFeedback?MF_CHECKED:0),33,L"Show save confirmation");
        AppendMenuW(feedback,MF_STRING|(saveSound?MF_CHECKED:0),34,L"Play save sound");
        AppendMenuW(feedback,MF_SEPARATOR,0,nullptr);
        AppendMenuW(feedback,MF_STRING,35,L"Test save sound");
        AppendMenuW(m,MF_POPUP,(UINT_PTR)feedback,L"Save feedback");
    }
    void handleReplayMenu(int id){
        if(id>=40&&id<=43)gameCommand(id);
        if(id==10)replayToggle();
        if(id==12)pauseReplay(L"Paused by player");
        if(id==13)action(resumeBtn);
        if(id==14)action(discardBtn);
        if(id==11)saveReplay();
        if(id>=30&&id<=32){
            overlayMode=id-30;writePref(L"Overlay",to_wstring(overlayMode));
            indicator();
        }
        if(id==34){saveSound=!saveSound;writePref(L"SaveSound",saveSound?L"1":L"0");}
        if(id==35&&!clipSound::play(true))note(L"Couldn’t play sound. Check Windows audio.",true);
        if(id==33){saveFeedback=!saveFeedback;writePref(L"ReplayFeedback",saveFeedback?L"1":L"0");syncLight();}
    }
