// Members of App. Replay uses a separate job so its saved clips remain usable
// while capture continues. Only one display capture session runs at a time.
    std::unique_ptr<Job> replay;
    std::thread replayWorker;
    static constexpr UINT replayDone=WM_APP+5;
    int seconds=30,replayKey=0,overlayMode=1;
    bool stoppingReplay=false,bound=false,replayQuit=false;
    static constexpr UINT keys[]={VK_F8,VK_F9,VK_F10,'S'};
    static constexpr const wchar_t* labels[]={L"F8",L"F9",L"F10",L"Ctrl + Alt + S"};
    HWND light{};
    bool lightOK=false,timerOK=false,saveFeedback=true;
    float lightScale=1;
    enum LightKind { lightOff, replayRing, confirmation, savingDot, recordingDot };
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
        if(replay)return replayIcon?replayIcon:icon;
        return op==recording?live:icon;
    }
    ULONGLONG flashStart=0,busySince=0;
    i64 lastMissed=0;
    bool flashBad=false;
    wstring flashLabel,flashDetail;
    bool saveSound=true;
    static constexpr int toastWidth=220,toastHeight=52;
    static constexpr ULONGLONG holdMs=2850,finishMs=3200;
    void clearFlash(){
        flashStart=0;KillTimer(window,8);syncLight();
    }
    void saveOutcome(bool ok,wstring title,wstring detail){
        flashBad=!ok;
        flashLabel=std::move(title);flashDetail=std::move(detail);
        flashStart=GetTickCount64();
        SetTimer(window,8,40,nullptr);tray();syncLight();
        if(saveSound)clipSound::play(ok,!quitAfter&&!replayQuit);
    }
    void readReplayPrefs(){
        seconds=readPref(L"ReplaySeconds")==L"60"?60:30;
        replayKey=std::clamp(_wtoi(readPref(L"ReplayKey").c_str()),0,3);
        overlayMode=std::clamp(_wtoi(readPref(L"Overlay",badgeOn?L"1":L"0").c_str()),0,2);
        saveSound=readPref(L"SaveSound")!=L"0";
        saveFeedback=readPref(L"ReplayFeedback")!=L"0";
    }
    void drawReplay(Draw& d,bool ready){
        bool on=bool(replay);
        d.symbol(L"\uE72C",30,424,17,on?success:muted);
        d.text(L"Instant replay",48,406,124,36,14,bright,true);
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
        button(toggleReplay,338,405,50,38,(ready||on)&&!stoppingReplay);
        button(toggleReplay,20,405,172,38,(ready||on)&&!stoppingReplay);
    }
    void drawSave(Draw& d){
        auto& r=replay->replay;
        bool warm=replay->started&&r.bufferedMs>0;
        bool enabled=warm&&!stoppingReplay&&!r.saving;
        auto col=enabled?(over==saveReplayBtn?0xff9783:accent):0xac7569;
        d.box(20,354,364,51,12,col);
        d.symbol(L"\uE74E",46,379,19,dark);
        wstring title=stoppingReplay?L"Stopping replay…":!warm?L"Starting replay…":r.saving?L"Saving replay…":L"Save replay";
        d.text(title,66,354,182,51,17,dark,true);
        if(bound)d.text(labels[replayKey],247,354,117,51,14,0x552b25,true,2);
        button(saveReplayBtn,20,354,364,51,enabled);
    }
    void replayFooter(Draw& d){
        auto n=std::min(seconds,(replay->replay.bufferedMs.load()+500)/1000);
        bool silent=audio&&!replay->signal&&n>4;
        if(bound&&busySince&&GetTickCount64()-busySince<ULONGLONG(seconds)*1000){
            d.text(fmt(L"Skipped frames   ·   Try %s",fps==120?L"60 FPS":L"a lower resolution"),12,578,380,23,12.5f,accent,true,1);
            return;
        }
        auto status=fmt(L"%d / %d s   ·   Temporary   ·   %s",n,seconds,
            !bound?L"Shortcut unavailable":silent?L"No audio signal":L"Newest 10 kept");
        d.text(status,12,578,380,23,12.5f,silent||!bound?accent:muted,true,1);
    }
    void setShortcut(int i){
        if(bound){UnregisterHotKey(window,3);bound=false;}
        replayKey=i;
        if(replay&&!stoppingReplay){
            bound=RegisterHotKey(window,3,MOD_NOREPEAT|(i==3?MOD_CONTROL|MOD_ALT:0),keys[i])!=FALSE;
            if(!bound)note(L"Key in use. Choose a different replay shortcut.",true);
        }
    }
    void saveReplay(){
        if(!replay||stoppingReplay)return;
        if(!replay->started){note(L"Replay is starting…");return;}
        if(!replay->replay.request()){note(L"Finishing the previous replay…");return;}
        // Amber acknowledges the request. Confirm only after MP4 finalization.
        clearFlash();
        note(L"Saving replay to Temporary…");
    }
    void replayToggle(){
        if(replay){endReplay();return;}
        if(op!=idle||busy||sharing)return;
        refreshDisplays();
        if(screens.empty()||sizes.empty()||selected!=screens[selectedIndex].key){
            show();note(L"Select a connected display first.",true);return;
        }
        if(!ensureFolder(area)||!tempArea(area)){
            show();note(L"Temporary storage is unavailable.",true);return;
        }
        meterOff();meterL=meterR=0;
        auto [w,h]=sizes[sizeIndex()];
        Spec s{screens[selectedIndex],w,h,fps,audio,area,inputId,seconds};
#ifdef CLIPFIN_PREVIEW
        s.synthetic=true;
#endif
        clearFlash();lastMissed=0;busySince=0;
        replay=std::make_unique<Job>();stoppingReplay=false;
        try{
            replayWorker=std::thread([this,s]{
                capture(s,*replay);
                PostMessageW(window,replayDone,0,0);
            });
        }catch(...){replay.reset();show();note(L"Couldn’t start replay.",true);return;}
        note(L"");setShortcut(replayKey);
        if(!lightOK&&overlayMode)note(L"Light hidden. Windows couldn’t exclude it.",true);
        SetTimer(window,7,150,nullptr);tray();invalidate();
    }
    void endReplay(){
        if(!replay||stoppingReplay)return;
        stoppingReplay=true;
        setShortcut(replayKey);
        replay->cancel=true;
        syncLight();tray();invalidate();
    }
    void flushReplays(){
        if(!replay)return;
        for(auto& r:replay->replay.take()){
            bool ok=!r.path.empty()&&lengthOf(r.path);
            bool managed=ok&&rememberTemp(r.path);
            if(ok){
                page=0;refreshClips(r.path);
                if(!managed)note(L"Replay saved. Couldn’t register for cleanup.",true);
                else if(pruneFailed)note(L"Saved. Close the oldest clip to allow cleanup.",true);
                else note(fmt(L"Replay saved   ·   %d s   ·   Temporary",r.seconds));
            }else note(r.problem.empty()?L"Couldn’t save replay.":r.problem,true);
            saveOutcome(ok,ok?fmt(L"Replay saved  ·  %d s",r.seconds):L"Replay failed",
                ok?L"Temporary  ·  "+sizeText(lengthOf(r.path)):L"Open Clipfin for details");
        }
    }
    void replayFinished(){
        if(!replay)return;
        if(replayWorker.joinable())replayWorker.join();
        KillTimer(window,7);
        flushReplays();
        auto error=replay->error.empty()?replay->warning:replay->error;
        if(bound){UnregisterHotKey(window,3);bound=false;}
        replay.reset();stoppingReplay=false;
        syncLight();tray();invalidate();
        if(replayQuit){requestQuit();return;}
        if(!error.empty()){
            note(error,true);saveOutcome(false,L"Replay stopped",L"Open Clipfin for details");
        }else if(!trouble)note(L"Replay off. Unsaved buffer cleared.");
    }
    void replayTick(){
        if(!replay)return;
        auto skipped=replay->missed.load();
        if(lastMissed!=skipped){busySince=GetTickCount64();lastMissed=skipped;}
        flushReplays();syncLight();
        if(IsWindowVisible(window)&&!sharing){
            if(audio)readLevels(replay.get());
            else invalidate();
        }
    }
    void drawLight(HDC dc){
        Draw d(dc,lightScale);
        if(lightKind==replayRing){
            d.dot(5,5,4.1f,success);
            d.dot(5,5,2.05f,bg);
        }else if(lightKind==recordingDot||lightKind==savingDot){
            d.dot(5,5,3.6f,lightKind==savingDot?0xffcf86:coral);
        }else{
            const auto ink=flashBad?red:success;
            d.box(.5f,.5f,toastWidth-1.f,toastHeight-1.f,14,bg,flashBad?0x844a4a:0x346457);
            d.dot(24,26,12,ink);
            if(flashBad)d.text(L"!",13,13,22,26,16,dark,true,1);
            else {d.line(18.5f,26,22.5f,30,dark,2.3f);d.line(22.5f,30,29.5f,22,dark,2.3f);}
            d.text(flashLabel,46,5,168,22,14,ink,true);
            d.text(flashDetail,46,25,168,20,12.5f,bright);

        }
    }
    LightKind desiredLight()const{
        if(!lightOK||screens.empty()||selectedIndex>=int(screens.size()))return lightOff;
        if(flashStart&&saveFeedback)return confirmation;
        if(replay&&replay->started&&!stoppingReplay&&overlayMode!=0)
            return replay->replay.saving&&saveFeedback?savingDot:replayRing;
        if(op==recording&&job&&job->started&&!stopping&&overlayMode==1)return recordingDot;
        return lightOff;
    }
    void syncLight(){
        if(!light)return;
        auto age=flashStart?GetTickCount64()-flashStart:9999;
        if(flashStart&&age>=finishMs){flashStart=0;KillTimer(window,8);tray();}
        auto kind=desiredLight();
        if(kind==lightOff){
            if(lightKind!=lightOff)ShowWindow(light,SW_HIDE);
            lightKind=lightOff;return;
        }
        if(kind!=lightKind){
            auto r=screens[selectedIndex].rect;
            lightScale=monitorScale(MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST));
            int w=int((kind!=confirmation?10:toastWidth)*lightScale+.5f),h=int((kind!=confirmation?10:toastHeight)*lightScale+.5f);
            int pad=int(14*lightScale);
            ShowWindow(light,SW_HIDE);
            auto reg=kind!=confirmation?CreateEllipticRgn(0,0,w,h):CreateRoundRectRgn(0,0,w+1,h+1,int(28*lightScale),int(28*lightScale));
            if(!SetWindowRgn(light,reg,FALSE))DeleteObject(reg);
            lightKind=kind;
            SetLayeredWindowAttributes(light,0,kind!=confirmation?202:235,LWA_ALPHA);
            SetWindowPos(light,HWND_TOPMOST,r.right-w-pad,r.top+pad,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);
            InvalidateRect(light,nullptr,FALSE);UpdateWindow(light);
        }
        if(kind==confirmation){
            int alpha=age<110?116+int(age)*132/110:age<holdMs?248:std::max(0,248-int(age-holdMs)*248/int(finishMs-holdMs));
            SetLayeredWindowAttributes(light,0,BYTE(alpha),LWA_ALPHA);
            InvalidateRect(light,nullptr,FALSE);
        }
    }

    void replayMenu(HMENU m){
        auto item=[&](int id,wstring name,bool active,bool checked=false){
            AppendMenuW(m,MF_STRING|(active?0:MF_GRAYED)|(checked?MF_CHECKED:0),id,name.c_str());
        };
        item(10,L"Instant replay",replay?!stoppingReplay:op==idle&&!sharing,bool(replay));
        if(replay)item(11,wstring(L"Save replay")+(bound?wstring(L"\t")+labels[replayKey]:L""),!stoppingReplay);
        auto sub=CreatePopupMenu();
        for(int i=0;i<4;++i)AppendMenuW(sub,MF_STRING|(i==replayKey?MF_CHECKED:0),20+i,labels[i]);
        AppendMenuW(m,MF_POPUP,(UINT_PTR)sub,L"Save replay shortcut");
        auto overlay=CreatePopupMenu();
        const wchar_t* styles[]={L"No recording light",L"Coral dot for recording, mint ring for replay",L"Timer for recording, mint ring for replay"};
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
        if(id==10)replayToggle();
        if(id==11)saveReplay();
        if(id>=20&&id<24){
            note(L"");setShortcut(id-20);writePref(L"ReplayKey",to_wstring(replayKey));
            tray();invalidate();
        }
        if(id>=30&&id<=32){
            overlayMode=id-30;writePref(L"Overlay",to_wstring(overlayMode));
            indicator();
        }
        if(id==34){saveSound=!saveSound;writePref(L"SaveSound",saveSound?L"1":L"0");}
        if(id==35&&!clipSound::play(true))note(L"Couldn’t play sound. Check Windows audio.",true);
        if(id==33){saveFeedback=!saveFeedback;writePref(L"ReplayFeedback",saveFeedback?L"1":L"0");syncLight();}
    }
