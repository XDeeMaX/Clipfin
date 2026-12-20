// Inline members of App. The meter and frame reader are dormant when hidden.
    wstring inputId,inputName=L"System audio";
    std::unique_ptr<Job> meter;
    std::thread listener,reader;
    int meterL=0,meterR=0;
    bool cutting=false,loading=false,queued=false;
    i64 from=0,to=0,position=0;
    FrameView frame,pending;
    wstring reading;
    ULONGLONG meterStart=0;
    void meterOff(){
        if(!meter)return;
        meter->cancel=true;
        if(listener.joinable())listener.join();
        meter.reset(); KillTimer(window,4);meterL=meterR=0;
    }
    void meterSwitch(){
        if(meter){meterOff();note(L"");return;}
        if(op!=idle)return;
        if(!audio){audio=true;writePref(L"Audio",L"1");}
        meter=std::make_unique<Job>();
        meterStart=GetTickCount64();
        listener=std::thread([this,src=inputId]{checkSignal(src,*meter);});
        SetTimer(window,4,80,nullptr);
        note(L"Play audio to check the stereo meter.");
    }
    void readLevels(Job* source){
        if(!source)return;
        meterL=std::max(source->left.exchange(0),meterL*3/4);
        meterR=std::max(source->right.exchange(0),meterR*3/4);
        invalidate();
        if(badge&&IsWindowVisible(badge))InvalidateRect(badge,nullptr,FALSE);
    }
    void meterTick(){
        if(!meter)return;
        if(meter->rate<0){auto error=meter->error;meterOff();report(error);return;}
        readLevels(meter.get());
        if(GetTickCount64()-meterStart>20000){
            bool heard=meter->signal;meterOff();
            note(heard?L"Audio detected":L"No sound detected. Try another source.",!heard);
        }
    }
    void pickDevice(){
        meterOff();
        auto devices=audioChoices();
        auto m=CreatePopupMenu();
        bool seenInputs=false;
        for(int i=0;i<int(devices.size());i++){
            auto& a=devices[i];
            if(i==2||(!a.id.empty()&&a.id[0]=='i'&&!seenInputs)){
                bool input=a.id[0]=='i';
                if(input)seenInputs=true;
                AppendMenuW(m,MF_SEPARATOR,0,nullptr);
                AppendMenuW(m,MF_STRING|MF_GRAYED,0,input?L"Recording inputs (includes microphones)":L"Windows playback devices");
            }
            auto label=i==0?wstring(L"System audio · default speakers"):i==1?wstring(L"Scarlett loopback · FL Studio / ASIO"):a.name;
            AppendMenuW(m,MF_STRING|(inputId==a.id?MF_CHECKED:0),i+1,label.c_str());
        }
        int index=popup(m,20,340)-1;
        if(index>=0){
            inputId=devices[index].id;inputName=devices[index].name;audio=true;
            writePref(L"Audio",L"1");writePref(L"Input",inputId);writePref(L"InputLabel",inputName);
            note(L"Use Test to check both channels before recording.");
        }
    }
    void levels(Draw& d,float x,float y,float width){
        for(int i=0;i<2;++i){
            float peak=float(i?meterR:meterL);
            float fraction=std::clamp(1.f+std::log10(std::max(1.f,peak)/32768.f)/3.f,0.f,1.f);
            d.box(x,y+i*7,width,4,2,edge);
            if(fraction>.01f)d.box(x,y+i*7,std::max(4.f,fraction*width),4,2,peak>32400?red:peak>27800?0xfac568:success);
        }
    }
    void audioRow(Draw& d,bool ready){
        d.symbol(audio?L"\uE767":L"\uE74F",30,325,17,audio?bright:dim);
        d.text(inputName,48,304,134,41,14,bright,true);
        d.symbol(L"\uE70D",193,325,12,muted);
        button(sourceBtn,20,304,188,41,ready);
        if(ready){
            d.box(214,312,51,26,7,fill(testBtn),edge);
            d.text(meter?L"End":L"Test",214,312,51,26,13,meter?accent:bright,true,1);
            button(testBtn,214,307,51,36);
        }else if(job&&audio&&op==recording&&job->rate>0)d.text(job->rate==44100?L"44.1k":L"48k",212,304,56,41,13,muted,true,1);
        if(meter||((op==recording||replay)&&audio))levels(d,274,319,56);
        else d.text(audio?L"On":L"Off",273,304,59,41,13,muted,false,2);
        d.box(344,314,40,22,11,audio?accent:(over==audioBtn?0x626873:0x454956));
        d.dot(audio?373.f:355.f,325,8,audio?dark:bright);
        button(audioBtn,271,305,113,40,ready);
    }
    void loadFrame(){
        if(!cutting)return;
        if(reader.joinable()){queued=true;return;}
        queued=false;loading=true;reading=chosen.path;
        reader=std::thread([this,file=reading,when=position]{
            pending=frameAt(file,when);PostMessageW(window,frameMsg,0,0);
        });
    }
    void frameReady(){
        if(!reader.joinable())return;
        reader.join();loading=false;
        if(!cutting)return;
        if(queued||reading!=chosen.path){loadFrame();return;}
        frame=std::move(pending);
        if(!to)to=frame.duration;
        if(!frame.duration)note(L"Couldn’t read this video.",true);
        invalidate();
    }
    void editCuts(){
        if(op!=idle)return;
        cutting=!cutting;focus=over=down=0;
        ShowWindow(edit,cutting?SW_HIDE:SW_SHOW);
        note(L"");frame={};from=to=position=0;
        if(cutting)loadFrame();
    }
    static wstring timeCode(i64 at) {
        return duration(int(at/10000000))+fmt(L".%d",int((at/1000000)%10));
    }
    void adjust(int id,i64 t) {
        if(!frame.duration)return;
        auto gap=std::min<i64>(frame.duration,2000000);
        if(id==inHandle){from=std::clamp<i64>(t,0,to-gap);position=from;}
        else{to=std::clamp<i64>(t,from+gap,frame.duration);position=std::max<i64>(0,to-333333);}
        SetTimer(window,5,150,nullptr);invalidate();
    }
    void seekAt(int id,int x) {
        auto time=i64(std::round(std::clamp((x/scale-32.)/340.,0.,1.)*frame.duration));
        adjust(id,time);
    }
    void drawCuts(Draw& d){
        d.symbol(L"\uE72B",34,33,19,bright);button(backBtn,14,12,43,42);
        d.text(L"Trim or split",65,12,250,40,21,bright,true);
        d.text(fmt(L"%d MB each",limit()),237,12,147,40,14,accent,true,2);
        d.box(20,67,364,199,12,0x0e1015,edge);
        if(frame.pixels.empty())d.text(loading?L"Loading preview…":L"Preview unavailable",20,67,364,199,15,muted,false,1);
        else{
            Bitmap picture(frame.width,frame.height,frame.width*4,PixelFormat32bppRGB,frame.pixels.data());
            float w=frame.width*.5f,h=frame.height*.5f;
            d.g.DrawImage(&picture,202-w/2,166-h/2,w,h);
        }
        d.text(L"Drag the handles to set the range",20,276,296,26,14,muted);
        d.text(L"Reset",315,276,69,26,14,accent,true,2);button(resetBtn,310,272,74,32);
        if(!frame.duration)return;
        auto ticks=std::max<i64>(1,frame.duration);
        float x0=32+340.f*float(double(from)/ticks),x1=32+340.f*float(double(to)/ticks);
        d.box(32,320,340,12,5,edge);
        d.box(x0,320,std::max(4.f,x1-x0),12,2,0xc65d4f);
        for(int i=0;i<2;i++){
            float x=i?x1:x0; int id=i?outHandle:inHandle;
            d.box(x-8,308,16,36,6,down==id?bright:accent);
            d.line(x,320,x,332,dark,2);
            button(id,int(x)-10,305,21,42,frame.duration>0);
            int base=i?208:20;
            d.text(i?L"End":L"Start",float(base),354,176,22,13,muted,true,1);
            d.box(float(base),380,176,40,10,card,edge);
            d.text(timeCode(i?to:from),float(base),380,176,40,16,bright,true,1);
            for(int k=0;k<2;k++){
                int edgeX=base+(k?136:0);
                int step=nudge0+i*2+k;
                d.text(k?L"+":L"−",float(edgeX),380,40,40,20,over==step?bright:accent,true,1);
                button(step,edgeX,380,40,40);
            }
        }
        d.box(20,438,364,46,11,over==rangeBtn?0xff9783:accent);
        d.text(L"Copy selection  ·  "+timeCode(to-from),20,438,364,46,16,dark,true,1);
        button(rangeBtn,20,438,364,46,to>from);
        d.line(20,503,384,503,edge,1);
        d.text(L"Split the full recording",20,512,364,28,16,bright,true);
        int count=splitCount(frame.duration,limit(),chosen.bytes);
        d.text(fmt(L"Save %d numbered MP4s up to %d MB each.",count,limit()),20,541,364,24,13.5f,muted);
        d.box(20,575,364,42,10,fill(partsBtn,0x343740),edge);
        d.text(L"Split into "+to_wstring(count)+L" parts",20,575,364,42,15,bright,true,1);
        button(partsBtn,20,575,364,42,count>1);
        d.text(notice.empty()?L"The original stays intact.   − / + adjusts by 0.1 s.":notice,14,623,376,26,12.5f,notice.empty()?dim:red,false,1);
    }
    void exportCuts(bool split) {
        if(op!=idle||!cutting||!to)return;
        Export e{chosen.path,dest,limit()};
        if(split)e.split=true;
        else {e.start=from;e.end=to;}
        editCuts();shorter=0;
        EnableWindow(edit,FALSE);SetFocus(window);
        runJob(encoding,[e](Job& j){compact(e,j);});
    }


