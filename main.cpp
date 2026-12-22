#include "common.h"
#include "files.h"
#include "paint.h"
#include "feedback.h"
#include "game_rules.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellscalingapi.h>
#include <cstdio>
#pragma comment(lib,"shcore.lib")

namespace {
constexpr int W=404,H=704;
constexpr auto className=L"Clipfin.Flyout.1";
constexpr UINT notifyMsg=WM_APP+1, showMsg=WM_APP+2, finishMsg=WM_APP+3,frameMsg=WM_APP+4;
enum Action {none,folderBtn,settingsBtn,monA,monB,resBtn,fps60,fps120,audioBtn,startBtn,prevBtn,nextBtn,
    playA,copyA,shareA,playB,copyB,shareB,backBtn,prepareBtn,limitBtn,keepFirst,keepLast,showFile,exitBtn,moreMon,permanentBtn,tempBtn,keepA,keepB,sourceBtn,testBtn,cutsBtn,resetBtn,inHandle,outHandle,rangeBtn,partsBtn,toggleReplay,replay30,replay60,saveReplayBtn,resumeBtn,discardBtn,autoBtn,nudge0=70,dest0=50};
struct Hit {int id,x,y,w,h;};
enum Operation {idle,recording,encoding,keeping};

struct App {
    HINSTANCE instance{}; HWND window{},edit{},badge{}; HFONT editFont{};
    HICON icon{},live{};
    UINT restart{}; bool trayAdded=false,panelKey=false,badgeOn=true;
    float scale=1, badgeScale=1;
    wstring folder,notice,selected;
    bool trouble=false;
    int selectedIndex=0, sizeKey=0, fps=60;
    bool audio=false,temporary=false,pruneFailed=false;
    wstring area;
    int tempCount=0,shiftY=0;
    vector<Display> screens;
    vector<std::pair<int,int>> sizes;
    vector<Clip> clips;
    size_t page=0;
    Operation op=idle;
    std::unique_ptr<Job> job;
    std::thread worker;
    bool quitAfter=false,stopping=false,busy=false,sharing=false;
    int over=0,down=0,focus=0;
    POINT dragStart{};
    int dest=0,shorter=0;
    Clip chosen;
    vector<Hit> hits;
    bool preview=false;
#include "extras.h"
#include "replay_ui.h"
    ULONGLONG lastTrayClick=0,lastHidden=0;

    int px(int x)const{return int(std::round(x*scale));}
    void invalidate(){ InvalidateRect(window,nullptr,FALSE); }
    void note(const wstring& value,bool error=false) {
        notice=value;trouble=error; KillTimer(window,2);
        if(!error&&!value.empty())SetTimer(window,2,6500,nullptr);
        invalidate();
    }
    void refreshClips(wstring prefer={}) {
        clips=listClips(folder);
        bool failed=false;
        auto temp=temporaryClips(area,op==idle&&!sharing&&!busy,failed);
        pruneFailed=failed;
        vector<uint64_t> groups;
        for(auto& c:temp)if(c.group&&std::find(groups.begin(),groups.end(),c.group)==groups.end())groups.push_back(c.group);
        tempCount=int(groups.size());
        clips.insert(clips.end(),temp.begin(),temp.end());
        std::sort(clips.begin(),clips.end(),[](auto& a,auto& b){return CompareFileTime(&a.time,&b.time)>0;});
        if(!prefer.empty()){
            auto it=std::find_if(clips.begin(),clips.end(),[&](auto& c){return c.path==prefer;});
            if(it!=clips.end())std::rotate(clips.begin(),it,it+1);
            page=0;
        }
        if(page>=clips.size())page=0;
    }
    void updateSizes(){
        sizes.clear();
        if(screens.empty())return;
        auto& d=screens[selectedIndex];
        int shorterAxis=std::min(d.width,d.height);
        auto add=[&](int w,int h){
            if(w>=2&&h>=2&&w<=d.width&&h<=d.height&&!(w%2)&&!(h%2)
                && w<=4096&&h<=4096)
                sizes.emplace_back(w,h);
        };
        add(d.width&~1,d.height&~1);
        for(int a:{2160,1800,1600,1440,1200,1080,900,720,540,480}){
            if(a<shorterAxis)add(2*int(std::round(double(d.width)*a/shorterAxis/2)),2*int(std::round(double(d.height)*a/shorterAxis/2)));
        }
        DEVMODEW dm{};dm.dmSize=sizeof(dm);
        for(int i=0;EnumDisplaySettingsW(d.device.c_str(),i,&dm);i++){
            int w=dm.dmPelsWidth,h=dm.dmPelsHeight;
            if((w<h)!=(d.width<d.height))std::swap(w,h);
            if(std::min(w,h)>=360&&dm.dmBitsPerPel>=24)add(w,h);
        }
        std::sort(sizes.begin(),sizes.end(),std::greater<>());
        sizes.erase(std::unique(sizes.begin(),sizes.end()),sizes.end());
        if(sizeIndex()==0)sizeKey=0;
    }
    int sizeIndex()const{
        for(int i=0;i<int(sizes.size());i++)if((std::min(sizes[i].first,sizes[i].second)*10000+std::max(sizes[i].first,sizes[i].second))==sizeKey)return i;
        return 0;
    }
    int tile(int i)const{
        if(i==1&&selectedIndex>1)return selectedIndex;
        return i;
    }
    void refreshDisplays() {
        if(op==recording||replay)return;
        screens=displays();selectedIndex=0;int match=-1;
        for(int i=0;i<int(screens.size());i++){
            if(screens[i].primary)selectedIndex=i;
            if(screens[i].key==selected)match=i;
        }
        if(match>=0)selectedIndex=match;
        if(!screens.empty()&&selected.empty())selected=screens[selectedIndex].key;
        updateSizes();
    }
    void choose(int index) {
        if(replay||op!=idle||index<0||index>=int(screens.size()))return;
        selectedIndex=index; selected=screens[index].key;
        writePref(L"Display",selected);updateSizes();note(L"");
    }
    void initPrefs(){
        selected=readPref(L"Display");
        folder=readPref(L"Folder",defaultFolder()); area=tempFolder();
        if(!_wcsicmp(folder.c_str(),area.c_str()))folder=defaultFolder();
        temporary=readPref(L"Temporary")==L"1";
        fps=readPref(L"Rate")==L"120"?120:60;
        sizeKey=_wtoi(readPref(L"SizeKey").c_str());
        inputId=readPref(L"Input");inputName=readPref(L"InputLabel",L"System audio");
        audio=readPref(L"Audio",L"1")==L"1";badgeOn=readPref(L"Indicator")!=L"0";
        readReplayPrefs();
        dest=std::clamp(_wtoi(readPref(L"Target").c_str()),0,int(std::size(choices)-1));
        refreshDisplays();refreshClips();
    }
    void button(int id,int x,int y,int w,int h,bool active=true){
        if(active)hits.push_back({id,x,y+shiftY,w,h});
    }
    int at(POINT pt)const{
        int x=int(pt.x/scale),y=int(pt.y/scale);
        for(auto& b:hits)if(x>=b.x&&x<b.x+b.w&&y>=b.y&&y<b.y+b.h)return b.id;
        return none;
    }
    uiColor fill(int id,uiColor regular=card)const{return id==down?0x40434d:id==over?hover:regular;}
    wstring elapsed()const {
        auto stamp=job?job->startTime.load():0;
        return duration(stamp?int((GetTickCount64()-stamp)/1000):0);
    }
    void headline(Draw& d) {
        d.mark(33,32); d.text(L"Clipfin",56,12,164,38,22,bright,true);
        d.box(275,15,65,34,9,fill(folderBtn,bg));
        d.symbol(L"\uE8B7",289,32,16,muted);d.text(L"Files",304,14,44,35,14,muted,true);
        button(folderBtn,273,13,69,38);
        d.box(348,15,36,34,8,fill(settingsBtn,bg));
        for(int i:{-6,0,6})d.dot(366.f+i,32,1.6f,bright);
        button(settingsBtn,348,13,36,38);
    }
    void displayTile(Draw& d,int i) {
        int index=tile(i);if(index>=int(screens.size()))return;
        auto& screen=screens[index];int id=monA+i;
        bool current=index==selectedIndex;
        int left=20+188*i;
        d.box(left+.5f,93.5f,175,123,13,current?0x302729:fill(id),current?accent:edge,current?1.6f:1);
        d.text(to_wstring(screen.number),left+12.f,99,24,24,14,current?accent:muted,true);
        if(current){
            d.dot(left+155.f,113,8.5f,accent);d.tick(left+155.f,113,dark);
        }
        d.monitor(left+88.f,131,screen.width<screen.height,i==0);
        d.text(screen.name,left+6.f,164,164,24,14,bright,true,1);
        d.text(fmt(L"%d × %d  ·  %d Hz",screen.width,screen.height,screen.hz),left+3.f,187,170,21,12.5f,muted,false,1);
        button(id,left,93,176,124,op==idle&&!replay);
    }
    void drawHome(Draw& d) {
        headline(d);
        bool ready=op==idle&&!replay;
        if(ready){
            d.box(142,17,128,30,9,fill(autoBtn),edge);
            d.text(autoEnabled?L"Auto Replay · On":L"Auto Replay · Off",142,17,128,30,13,autoEnabled?success:muted,true,1);
            button(autoBtn,142,17,128,30);
        }
        if(automatic){
            d.text(L"Game window only",20,57,350,28,15,bright,true);
            d.box(20,93,364,124,13,card,edge);
            d.text(game.name,35,104,330,30,17,bright,true);
            d.text(playbackLabel(),35,137,330,23,14,muted);
            d.text(replay->micLive?L"MIC · "+micLabel:replay->micFailed?L"Mic unavailable":phase==paused?L"All audio paused":L"Mic off",35,162,330,23,13,muted);
            const auto state=ending()?liveState():liveState()+L"  ·  "+saveKeyName();
            d.text(state,35,186,330,24,13,ending()?muted:phase==active?success:0xffcf86,true);
        }else{
        d.text(L"Display",20,57,170,28,15,bright,true);
        if(screens.size()>2) {
            d.text(L"All displays  ▾",200,57,184,28,13,accent,true,2);button(moreMon,241,57,143,28,ready);
        }else if(!screens.empty())d.text(screens[selectedIndex].primary?L"Main display selected":L"Secondary display selected",153,57,231,28,13,muted,false,2);
        displayTile(d,0);displayTile(d,1);
        if(screens.empty())d.text(L"Connect a display to record.",20,93,364,124,15,muted,false,1);
        }
        d.text(L"Resolution",20,228,180,24,14,muted,true);
        d.text(L"Frame rate",214,228,160,24,14,muted,true);
        d.box(20,258,182,40,10,fill(resBtn),edge);
        if(!sizes.empty()){
            auto [w,h]=sizes[sizeIndex()];
            d.text(fmt(L"%s%d × %d",sizeIndex()==0?L"Native  ":L"",w,h),32,258,143,40,14,bright,true);
            d.symbol(L"\uE70D",182,279,12,muted);button(resBtn,20,258,182,40,ready);
        }
        d.box(214,258,170,40,10,card,edge);
        for(int i=0;i<2;i++){
            int x=217+i*82,rate=60+i*60,act=fps60+i;
            if(fps==rate)d.box(float(x),261,82,34,8,0x474a55);
            else if(over==act)d.box(float(x),261,82,34,8,hover);
            d.text(to_wstring(rate)+L" FPS",float(x),261,82,34,14,fps==rate?bright:muted,true,1);
            button(act,x,258,82,40,ready);
        }
        if(automatic){
            d.text(L"Auto Replay",20,304,170,41,14,bright,true);
            d.text(ending()?L"Off":phase==paused?L"Paused":L"Stereo playback",180,304,204,41,14,muted,true,2);
        }else audioRow(d,ready);
        d.box(20,349,364,38,10,card,edge);
        for(int i=0;i<2;i++){
            int x=23+i*179;
            bool current=i==int(temporary||replay);
            if(current||over==permanentBtn+i)d.box(float(x),352,179,32,8,current?0x454955:hover);
            d.text(i?fmt(L"Temporary  ·  %d / 10",tempCount):wstring(L"Permanent"),float(x),352,179,32,14,current?bright:muted,true,1);
            button(permanentBtn+i,x,349,179,38,ready);
        }
        drawReplay(d,ready);
        d.g.TranslateTransform(0,94);shiftY=94;
        bool liveNow=op==recording;
        if(replay)drawSave(d);
        else {
            uiColor mainCol=liveNow?0x39252a:(over==startBtn?0xff9783:accent);
            if(!ready&&!liveNow)mainCol=0xa8786b;
            d.box(20,354,364,51,12,mainCol,liveNow?coral:0);
            if(liveNow)d.box(40,373,13,13,3,coral);
            else {d.dot(46,379.5f,9,dark);d.dot(46,379.5f,6,mainCol);d.dot(46,379.5f,4,dark);}
            d.text(liveNow?(stopping?L"Saving…":(job->started?L"Stop recording":L"Starting…")):L"Start recording",
                66,354,194,51,17,liveNow?bright:dark,true);
            if(liveNow)d.text(elapsed(),232,354,128,51,18,accent,true,2);
            else if(ready)d.text(L"F5",226,354,138,51,13,0x552b25,true,2);
            button(startBtn,20,354,364,51,(liveNow&&!stopping)||ready);
        }
        d.line(20,425,384,425,edge,1);
        d.text(L"Recent clips",20,434,155,28,15,bright,true);
        if(clips.size()>2){
            d.text(fmt(L"%zu / %zu",page/2+1,(clips.size()+1)/2),203,434,109,28,13,muted,false,2);
            for(int i=0;i<2;i++){
                bool enabled=i==0?page>0:page+2<clips.size();
                d.symbol(i?L"\uE76C":L"\uE76B",334.f+36*i,448,14,enabled?bright:edge);
                button(prevBtn+i,319+i*36,432,30,32,enabled);
            }
        }else if(clips.size())d.text(L"Drag a clip to attach",166,434,218,28,12.5f,muted,false,2);
        if(clips.empty()){
            d.box(20,469,364,101,12,0x1d2027,edge);
            d.symbol(L"\uE714",202,493,23,dim);
            d.text(L"Your recordings will appear here",26,511,352,24,15,bright,true,1);
            d.text(L"Drag, copy or resize them for sharing.",26,535,352,22,13,muted,false,1);
        }
        for(int i=0;i<2&&page+i<clips.size();++i)drawClip(d,i);
        if(!notice.empty())d.text(notice,14,578,376,23,12.5f,trouble?red:success,true,1);
        else if(replay)replayFooter(d);
        else if(liveNow)d.text(L"Recording display "+to_wstring(screens[selectedIndex].number)+(stopKey?L"   ·   F10 to stop":L"   ·   Stop in tray"),12,578,380,23,13,accent,true,1);
        else if(autoEnabled)d.text(reason.empty()?L"Auto Replay ready  ·  Waiting for game":L"Replay off  ·  "+reason,14,578,376,23,12.5f,muted,true,1);
        else if(pruneFailed)d.text(L"Close the oldest clip so Clipfin can remove it.",12,578,380,23,12,accent,false,1);
        else if(temporary)d.text(L"Only the 10 newest temporary recordings are kept.",12,578,380,23,12.5f,accent,false,1);
        else if(!screens.empty()&&screens[selectedIndex].hz+1<fps)d.text(L"Distinct frames are limited by this display’s refresh rate.",12,578,380,23,12,accent,false,1);
        else d.text(clips.empty()?L"MP4   ·   NVIDIA hardware encoding":L"Click a clip to play  ·  Share to set a file size",12,578,380,23,12.5f,dim,false,1);
    }
    void drawClip(Draw& d,int i){
        auto& c=clips[page+i];int y=466+56*i;
        int id=playA+3*i;
        float top=float(y);
        d.box(20,top,364,51,10,fill(id,0x20232a));
        for(int a:{0,1})for(int b:{0,1,2})d.dot(30.f+4*a,top+20+5*b,1.1f,dim);
        uiColor ink=c.derived?success:accent;
        d.box(44,top+11,34,29,6,c.derived?0x22413f:0x422f31);d.play(61,top+25.5f,ink);
        d.text(c.title,88,top+4,145,22,14,bright,true);
        if(c.group){
            d.text(sizeText(c.bytes)+L" · Temp",88,top+25,102,20,11.8f,muted);
            d.text(L"Keep",188,top+23,40,23,12.5f,success,true,1);
            button(keepA+i,186,y+22,45,28,op==idle);
        }else d.text(c.meta,88,top+25,146,20,12.5f,muted);
        button(id,20,y,215,51);
        d.box(237,top+9,61,33,8,fill(id+1,0x323540));
        d.text(L"Copy",237,top+9,61,33,13.5f,bright,true,1);
        button(id+1,237,y+6,61,39);
        d.box(304,top+9,72,33,8,fill(id+2,0x423031));
        d.text(L"Share",304,top+9,72,33,13.5f,accent,true,1);
        button(id+2,304,y+6,72,39,op==idle);
    }


    int limit()const {
        wchar_t value[32]{};GetWindowTextW(edit,value,32);return _wtoi(value);
    }
    void positionEdit(){
        if(!edit)return;
        MoveWindow(edit,px(260),px(401),px(76),px(26),TRUE);
        auto font=CreateFontW(-px(16),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        SendMessageW(edit,WM_SETFONT,(WPARAM)font,TRUE);
        if(editFont)DeleteObject(editFont);editFont=font;
    }
    void setDestination(int target){
        dest=target;shorter=0;note(L"");focus=0;
        auto value=dest?to_wstring(choices[dest].mb):readPref(L"CustomMB",L"30");
        SetWindowTextW(edit,value.c_str());
        if(!dest&&op==idle){SetFocus(edit);SendMessageW(edit,EM_SETSEL,0,-1);}
        else SetFocus(window);
    }
    void drawShare(Draw& d) {
        bool active=op==encoding;
        d.box(17,16,34,34,8,fill(backBtn,bg));
        d.symbol(L"\uE72B",34,33,19,active?dim:bright);
        button(backBtn,14,12,42,42,!active);
        d.text(L"Prepare to share",65,12,205,40,20,bright,true);
        if(!active){
            d.box(270,15,114,36,9,fill(cutsBtn,0x3d2e30));
            d.text(L"Trim / split",270,15,114,36,14,accent,true,1);
            button(cutsBtn,270,15,114,36);
        }
        d.box(20,68,364,62,12,card);
        d.box(33,81,43,36,8,0x453030); d.play(54,99,accent);
        d.text(chosen.title,89,75,270,24,15,bright,true);
        d.text(chosen.meta+L"   ·   MP4",89,99,270,22,13,muted);
        d.text(L"Destination",20,145,266,28,15,bright,true);
        for(int i=0;i<int(std::size(choices));i++){
            int x=20+(i%2)*187,y=183+(i/2)*49;
            bool selectedDest=i==dest;
            d.box(float(x),float(y),177,40,10,selectedDest?0x372b2b:fill(dest0+i),selectedDest?accent:edge);
            d.text(choices[i].name,x+14.f,float(y),137,40,14.5f,selectedDest?accent:bright,true);
            if(selectedDest){d.dot(x+156.f,y+20.f,8,accent);d.tick(x+156.f,y+20.f,dark);}
            button(dest0+i,x,y,177,40,!active);
        }
        d.text(L"Maximum file size",20,346,221,40,15,bright,true);
        d.box(243,345,141,42,9,card,GetFocus()==edit?accent:edge);
        d.text(L"MB",345,345,33,42,14,muted,true);
        button(limitBtn,243,345,141,42,!active);
        if(preview)d.text(to_wstring(limit()),258,345,77,42,16,bright,true,2);
        d.text(choices[dest].note,20,394,364,23,12.6f,muted);
        d.line(20,430,384,430,edge,1);
        int mb=limit();bool fits=mb>0&&chosen.bytes<=uint64_t(mb)*1000000;
        if(active) {
            int prog=job->progress;
            d.text(job->parts?fmt(L"Saving part %d of %d",job->part.load(),job->parts.load()):fmt(L"Preparing copy   ·   Pass %lld",std::max<i64>(1,job->count)),20,447,285,28,15,bright,true);
            d.text(fmt(L"%d%%",prog),300,447,84,28,15,accent,true,2);
            d.box(20,487,364,6,3,edge);
            d.box(20,487,std::max(6.f,3.64f*prog),6,3,accent);
        }else if(shorter) {
            d.text(L"This clip needs to be shorter",20,440,364,27,16,accent,true);
            d.text(fmt(L"Try %s or less, or raise the file size limit.",duration(shorter).c_str()),20,467,364,26,14,bright);
            d.text(L"The original will stay intact.",20,492,364,24,13,muted);
        }else {
            auto head=(mb<1||mb>256000)?L"Enter a size from 1 to 256000 MB":fits?L"Original fits · full recording quality":L"Make a smaller MP4";
            d.text(head,20,444,364,26,15,fits?success:bright,true);
            d.text(fits?L"Clipfin will copy the original file as it is.":L"Resolution, detail or FPS may decrease.",20,471,364,22,13.5f,muted);
            d.text(fits?L"No re-encoding or upload.":L"Your original stays in the recording folder.",20,493,364,22,13.5f,muted);
        }
        if(shorter&&!active) {
            for(int i=0;i<2;i++){
                int x=20+i*187;d.box(float(x),528,177,46,11,over==keepFirst+i?0xff9783:accent);
                d.text((i?L"Last ":L"First ")+duration(shorter)+L" + copy",float(x),528,177,46,15,dark,true,1);
                button(keepFirst+i,x,528,177,46);
            }
        }else{
            d.box(20,528,364,46,11,active?hover:over==prepareBtn?0xff9783:accent);
            d.text(active?(stopping?L"Cancelling…":L"Cancel export"):fits?L"Copy original":L"Prepare & copy",
                20,528,364,46,16,active?bright:dark,true,1);
            button(prepareBtn,20,528,364,46,!stopping);
        }
        d.text(notice.empty()?L"Paste with Ctrl + V or drag from Recent clips":notice,12,578,380,23,12.5f,notice.empty()?dim:trouble?red:success,false,1);
    }
    void draw(HDC dc,bool mini){
        Draw d(dc,mini?badgeScale:scale);
        if(mini){
            d.box(11,10,12,12,3,coral);
            d.text(elapsed(),27,0,74,32,14,bright,true,1);
            if(audio){
                if(job&&!job->signal&&job->startTime&&GetTickCount64()-job->startTime>4000)d.text(L"Silent",97,0,53,32,12,accent,true,1);
                else levels(d,102,10,41);
            }
            return;
        }
        hits.clear();shiftY=0;
        if(cutting){d.g.TranslateTransform(0,24);shiftY=24;drawCuts(d);}
        else if(sharing){
            d.g.TranslateTransform(0,47);shiftY=47; drawShare(d);
        }else drawHome(d);
        d.g.TranslateTransform(0,float(-shiftY));shiftY=0;
        if(focus)for(auto& b:hits)if(b.id==focus)d.box(b.x+1.f,b.y+1.f,b.w-2.f,b.h-2.f,8,0,success,1.5f);
    }
    void paint(HWND h,HDC dc) {
        RECT rect{};GetClientRect(h,&rect);
        HDC mem=CreateCompatibleDC(dc);
        auto bmp=CreateCompatibleBitmap(dc,rect.right,rect.bottom);
        auto original=SelectObject(mem,bmp);
        if(h==light)drawLight(mem);else draw(mem,h==badge);
        BitBlt(dc,0,0,rect.right,rect.bottom,mem,0,0,SRCCOPY);
        SelectObject(mem,original);DeleteObject(bmp);DeleteDC(mem);
    }



    void tray(bool add=false){
#ifdef CLIPFIN_PREVIEW
        if(isolated)return;
#endif
        NOTIFYICONDATAW n{sizeof(n)};n.hWnd=window;n.uID=1;n.uCallbackMessage=notifyMsg;
        n.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP;
        n.hIcon=trayIcon();
        wstring tip=L"Clipfin";
        if(op==recording)tip+=L"   •   Recording "+elapsed();
        else if(op==encoding)tip+=fmt(L"   •   Preparing %d%%",job->progress.load());
        tip+=replayTip();
        if(op==recording&&stopKey)tip+=L"\nF10 to stop";
        else if(!replay&&panelKey)tip+=L"\nF6 opens Clipfin";
        if(flashStart)tip+=L"\n"+flashLabel;
        wcsncpy_s(n.szTip,tip.c_str(),_TRUNCATE);
        if(Shell_NotifyIconW(add?NIM_ADD:NIM_MODIFY,&n)){
            trayAdded=true;
            if(add){n.uVersion=NOTIFYICON_VERSION_4;Shell_NotifyIconW(NIM_SETVERSION,&n);}
        }
    }
    void destroyTray(){
        NOTIFYICONDATAW n{sizeof(n)};n.hWnd=window;n.uID=1;
        if(trayAdded)Shell_NotifyIconW(NIM_DELETE,&n);
    }
    static float monitorScale(HMONITOR monitor) {
        UINT x=96,y=96;GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&x,&y);return x/96.f;
    }
    void locate(){
        NOTIFYICONIDENTIFIER item{sizeof(item),window,1};RECT r{};
        if(FAILED(Shell_NotifyIconGetRect(&item,&r)))r={0,0,1,1};
        auto monitor=MonitorFromRect(&r,MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO m{sizeof(m)};GetMonitorInfoW(monitor,&m);
        auto areaRect=m.rcWork;
        scale=std::min({monitorScale(monitor),(areaRect.bottom-areaRect.top-22)/float(H),(areaRect.right-areaRect.left-22)/float(W)});
        SetWindowPos(window,HWND_TOPMOST,areaRect.right-px(W)-10,areaRect.bottom-px(H)-10,px(W),px(H),SWP_NOACTIVATE);
        positionEdit();
    }
    void show(bool activate=true){
        if(busy)return;
        refreshDisplays();
        if(op==idle&&!sharing)refreshClips();
        over=down=focus=0;
        locate();invalidate();
        ShowWindow(window,activate?SW_SHOW:SW_SHOWNOACTIVATE);
        if(activate){SetForegroundWindow(window);SetFocus(window);}
    }
    void hide(){if(!busy){meterOff();ShowWindow(window,SW_HIDE);}}
    void toggle(){if(IsWindowVisible(window))hide();else show();}
    void indicator(){
        syncLight();
        if(!showingTimer()){ShowWindow(badge,SW_HIDE);return;}
        if(!IsWindowVisible(badge)){
            auto r=screens[selectedIndex].rect;
            badgeScale=monitorScale(MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST));
            SetWindowPos(badge,HWND_TOPMOST,r.right-int((audio?168:124)*badgeScale),r.top+int(14*badgeScale),
                int((audio?152:108)*badgeScale),int(32*badgeScale),SWP_SHOWWINDOW|SWP_NOACTIVATE);
        }
        InvalidateRect(badge,nullptr,FALSE);
    }
    void report(const wstring& message,bool error=true) {
        busy=true;
        MessageBoxW(window,message.c_str(),L"Clipfin",MB_OK|(error?MB_ICONWARNING:MB_ICONINFORMATION));
        busy=false;
    }
    void copy(const wstring& path,const wstring& label=L"Copied") {
        if(copyFileToClipboard(window,path))note(label+L"  ·  Paste with Ctrl + V");
        else note(L"Copy failed. Retry or drag the clip.",true);
    }
    void goHome(){
        sharing=false;cutting=false;frame={};shorter=0;focus=down=over=0;ShowWindow(edit,SW_HIDE);SetFocus(window);note(L"");
    }
    void stop(){
        if(op==idle||op==keeping||stopping)return;
        stopping=true; job->cancel=true;indicator();invalidate();
    }
    template<typename Fn> void runJob(Operation what,Fn fn){
        job=std::make_unique<Job>();op=what;stopping=false;
        try {
            worker=std::thread([this,fn=std::move(fn)]{
                try { fn(*job); }catch(...){job->error=L"Clipfin couldn’t finish this operation.";}
                PostMessageW(window,finishMsg,0,0);
            });
        }catch(...){
            op=idle;job.reset();show();note(L"Couldn’t start the task.",true);return;
        }
        if(op==recording){
            stopKey=bind(4,VK_F10);
            if(!stopKey)status(L"F10 busy",L"Stop recording from the tray");
        }
        SetTimer(window,1,250,nullptr);if(audio&&op==recording)SetTimer(window,6,80,nullptr);tray();invalidate();
    }
    void recordToggle() {
        if(busy)return;
        if(replay){status(liveState(),L"Stop replay before recording");return;}
        if(op==recording){stop();return;}
        if(op!=idle){show();note(L"Finish the current task before recording.",true);return;}
        refreshDisplays();
        if(screens.empty()||sizes.empty()){show();report(L"Choose a connected NVIDIA display.");return;}
        if(selected!=screens[selectedIndex].key){
            show();report(L"The selected monitor disconnected. Select a display again to record.");return;
        }
        auto path=temporary?area:folder;
        if(!ensureFolder(path)||(temporary&&!tempArea(area))){show();report(L"Couldn’t access the recording folder.");return;}
        auto& d=screens[selectedIndex];
        auto [w,h]=sizes[sizeIndex()];
        Spec s{d,w,h,fps,audio,{},inputId};meterOff();meterL=meterR=0;
        try{s.path=newName(path,d.number,fps);}catch(const wstring& err){report(err);return;}
        if(sharing)goHome();
        clearFlash();notice.clear();hide();page=0;
        runJob(recording,[s](Job& j){capture(s,j);});
    }
    void prepare(int trim=0,bool end=false) {
        if(op==encoding){stop();return;}
        if(op!=idle||!sharing)return;
        auto mb=limit();
        if(mb<1||mb>256000){note(L"Choose a limit from 1 to 256000 MB.",true);SetFocus(edit);return;}
        writePref(L"Target",to_wstring(dest));
        if(!dest)writePref(L"CustomMB",to_wstring(mb));
        Export e{chosen.path,dest,mb,trim,end};
        shorter=0;notice.clear();EnableWindow(edit,FALSE);SetFocus(window);
        runJob(encoding,[e](Job& j){compact(e,j);});
    }
    void completed(){
        if(!worker.joinable())return;
        worker.join();KillTimer(window,1);KillTimer(window,6);meterL=meterR=0;
        auto finished=op;op=idle;stopping=false;
        if(finished==recording)releaseKey(4,stopKey);
        auto result=job->result;auto err=job->error;auto warning=job->warning;
        bool successFile=!result.empty()&&lengthOf(result)>0;
        if(!job->outputs.empty()&&chosen.group){
            for(auto& path:job->outputs)if(!rememberTemp(path,chosen.group))warning=L"Couldn’t register one or more parts for cleanup.";
        }else if(successFile&&((finished==recording&&temporary)||(finished==encoding&&chosen.group&&result!=chosen.path))){
            if(!rememberTemp(result,finished==encoding?chosen.group:0))warning=L"This file couldn’t be registered for automatic cleanup. It will remain in Temporary.";
        }
        tray();indicator();EnableWindow(edit,TRUE);refreshClips(result);
        if(finished==recording){
            saveOutcome(successFile,successFile?L"Recording saved":L"Recording failed",
                successFile?wstring(temporary?L"Temporary":L"Permanent")+L"  ·  "+sizeText(lengthOf(result)):L"Open Clipfin for details");
        }
        if(quitAfter){requestQuit();return;}
        if(finished==encoding&&job->parts>0){
            auto n=job->outputs.size();bool complete=n==size_t(job->parts);
            goHome();show();refreshClips(n?job->outputs.front():L"");
            if(complete){
                size_t order=0;
                for(auto& path:job->outputs){
                    auto it=std::find_if(clips.begin()+order,clips.end(),[&](auto& c){return c.path==path;});
                    if(it!=clips.end()){std::rotate(clips.begin()+order,it,it+1);order++;}
                }
                note(fmt(L"Saved %zu parts. Drag or copy each file.",n));
            }else if(job->cancel)note(fmt(L"Cancelled. %zu completed parts kept.",n));
            else report(fmt(L"Saved %zu parts before stopping. %s",n,err.c_str()));
            if(!warning.empty())report(warning,false);
        }else if(finished==encoding&&job->shorter){
            shorter=job->shorter;show();note(L"Choose which part of the video to keep.",true);
        }else if(!err.empty()){
            show();report(err);
        }else if(successFile){
            goHome();show();refreshClips(result);
            if(finished==recording)note((temporary?L"Temporary saved  ·  ":L"Saved  ·  ")+sizeText(lengthOf(result)));
            else if(finished==keeping)note(L"Saved to your permanent folder");
            else copy(result,result==chosen.path?L"Original copied":sizeText(lengthOf(result))+L" copied");
            if(!warning.empty()&&finished!=encoding)report(warning,false);
            if(finished==encoding&&warning.find(L"cleanup")!=wstring::npos)report(warning,false);
        }else note(L"Export cancelled.");
        job.reset();invalidate();
    }
    void requestQuit(){
        if(replay){replayQuit=true;endReplay();return;}
        if(op==idle)DestroyWindow(window);
        else{quitAfter=true;stop();}
    }
    int popup(HMENU menu,int x,int y,bool fromTray=false) {
        POINT pt{px(x),px(y)};
        if(fromTray)GetCursorPos(&pt);else ClientToScreen(window,&pt);
        busy=true;SetForegroundWindow(window);
        int id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON|(fromTray?TPM_RIGHTALIGN:TPM_LEFTALIGN),
                            pt.x,pt.y,0,window,nullptr);
        DestroyMenu(menu);PostMessageW(window,WM_NULL,0,0);busy=false;
        return id;
    }
    void openFolder(const wstring& dir){
        if(!ensureFolder(dir)){note(L"Can’t open the recording folder.",true);return;}
        ShellExecuteW(window,L"open",dir.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
    }
    void menu(bool fromTray) {
        HMENU m=CreatePopupMenu();
        auto add=[&](int cmd,wstring title,bool enabled=true,bool checked=false){
            AppendMenuW(m,MF_STRING|(enabled?MF_ENABLED:MF_GRAYED)|(checked?MF_CHECKED:0),cmd,title.c_str());
        };
        auto sep=[&]{AppendMenuW(m,MF_SEPARATOR,0,nullptr);};
        if(fromTray){
            add(1,L"Open Clipfin"+(panelKey?wstring(L"\tF6"):wstring()));
            add(2,(op==recording?L"Stop and save":L"Start recording")+(op==recording&&stopKey?wstring(L"\tF10"):wstring()),!replay&&(op==recording||op==idle));sep();
        }
        add(3,L"Permanent recordings");add(4,L"Temporary recordings");add(5,L"Change permanent folder…",op==idle);
        sep();replayMenu(m);sep();
        add(7,L"Start with Windows",true,launchAtLogin());
        add(8,L"Shortcuts and help");sep();
        add(9,op==recording?L"Save and quit":op==encoding?L"Cancel export and quit":L"Quit Clipfin");
        int cmd=popup(m,197,48,fromTray);
        switch(cmd){
        case 1:show();break;
        case 2:recordToggle();break;
        case 3:openFolder(folder);break;
        case 4:openFolder(area);break;
        case 5:{
            busy=true;auto path=pickFolder(window,folder);busy=false;
            if(!path.empty()){
                if(!_wcsicmp(path.c_str(),area.c_str())){report(L"Choose a folder outside Clipfin’s temporary folder.");break;}
                if(!writePref(L"Folder",path)){report(L"Couldn’t save the folder setting.");break;}
                folder=path;refreshClips();note(L"Permanent folder updated.");
            }
            break;
        }
        default:handleReplayMenu(cmd);break;
        case 7:if(!changeLogin())report(L"Couldn’t change the Windows startup setting.");break;
        case 8:report(wstring(L"F8 saves a replay. F7 is a backup. F9 pauses or saves and resumes. F10 stops replay or a recording.")+
            L"\nDiscard & Resume is in the panel. F5 starts manual recording only with this panel in front. Check the tray for available keys."+
            (panelKey?L"\nF6 opens or hides Clipfin.":L"")+
            L"\n\nClick a clip to play it. Drag it to attach it, or use Copy and paste with Ctrl + V. Share prepares a file locally. Upload and paste support varies by app."
            L"\n\nTemporary keeps the newest 10 temporary recordings. Older ones and their temporary copies are deleted automatically. Keep moves that file to your permanent folder."
            L"\n\nAuto Replay captures recognized game windows, playback and the optional mic. Switching apps pauses capture. Display replay captures the selected display."
            L"\n\nThe timer stops recording when clicked. Choose the same playback device as your DAW or use Scarlett loopback for FL Studio. Test checks levels for 20 seconds. Windows recording inputs can include a microphone."
            L"\n\nPermanent folder\n"+folder,false);break;
        case 9:requestQuit();break;
        }
    }


    void action(int id){
        if(busy||!id)return;
        focus=over=0;
        if(id>=nudge0&&id<=nudge0+3){
            int k=id-nudge0;
            adjust(k<2?inHandle:outHandle,(k<2?from:to)+(k%2?1:-1)*1000000LL);return;
        }
        if(id>=dest0&&id<dest0+int(std::size(choices))){setDestination(id-dest0);return;}
        if(id>=playA&&id<=shareB) {
            size_t index=page+(id-playA)/3;
            if(index>=clips.size())return;
            auto c=clips[index];
            if(!lengthOf(c.path)){refreshClips();note(L"This clip has moved.",true);return;}
            switch((id-playA)%3){
            case 0:ShellExecuteW(window,L"open",c.path.c_str(),nullptr,nullptr,SW_SHOWNORMAL);break;
            case 1:copy(c.path);break;
            case 2:
                if(op==idle){
                    meterOff();chosen=c;sharing=true;ShowWindow(edit,SW_SHOW);
                    setDestination(dest);invalidate();
                }
                break;
            }
            return;
        }
        switch(id){
        case settingsBtn:menu(false);break;
        case autoBtn:gameCommand(popup(gamePreferences(),142,48));break;
        case folderBtn:openFolder((temporary||replay)?area:folder);break;
        case toggleReplay:replayToggle();break;
        case replay30:case replay60:
            if(!replay){seconds=id==replay60?60:30;writePref(L"ReplaySeconds",to_wstring(seconds));}
            break;
        case saveReplayBtn:saveReplay();break;
        case resumeBtn:if(phase==retryOnly)saveReplay();else resumeReplay(false);break;
        case discardBtn:if(phase==retryOnly)endReplay();else resumeReplay(true);break;
        case monA:case monB:choose(tile(id-monA));break;
        case moreMon:{
            auto m=CreatePopupMenu();
            for(int i=0;i<int(screens.size());i++)AppendMenuW(m,MF_STRING|(i==selectedIndex?MF_CHECKED:0),i+1,
                    fmt(L"%d  %s",screens[i].number,screens[i].name.c_str()).c_str());
            choose(popup(m,200,80)-1);break;
        }
        case resBtn:{
            auto m=CreatePopupMenu();
            for(int i=0;i<int(sizes.size());i++)AppendMenuW(m,MF_STRING|(i==sizeIndex()?MF_CHECKED:0),i+1,
                    fmt(L"%s%d × %d",i==0?L"Native   ":L"",sizes[i].first,sizes[i].second).c_str());
            int i=popup(m,20,298)-1;
            if(i>=0){sizeKey=i?std::min(sizes[i].first,sizes[i].second)*10000+std::max(sizes[i].first,sizes[i].second):0;writePref(L"SizeKey",to_wstring(sizeKey));}
            break;
        }
        case fps60:case fps120:fps=id==fps120?120:60;writePref(L"Rate",to_wstring(fps));break;
        case sourceBtn:pickDevice();break;
        case testBtn:meterSwitch();break;
        case cutsBtn:if(limit()<1||limit()>256000)note(L"Enter a valid size first.",true);else editCuts();break;
        case rangeBtn:exportCuts(false);break;
        case partsBtn:exportCuts(true);break;
        case resetBtn:from=position=0;to=frame.duration;loadFrame();break;
        case audioBtn:meterOff();audio=!audio;writePref(L"Audio",audio?L"1":L"0");break;
        case permanentBtn:case tempBtn:
            temporary=id==tempBtn;writePref(L"Temporary",temporary?L"1":L"0");note(L"");break;
        case startBtn:recordToggle();break;
        case prevBtn:if(page>=2)page-=2;break;
        case nextBtn:if(page+2<clips.size())page+=2;break;
        case backBtn:if(cutting)editCuts();else{goHome();refreshClips();}break;
        case limitBtn:SetFocus(edit);SendMessageW(edit,EM_SETSEL,0,-1);break;
        case prepareBtn:prepare();break;
        case keepFirst:case keepLast:prepare(shorter,id==keepLast);break;
        case keepA:case keepB:{
            size_t i=page+id-keepA;
            if(i<clips.size()&&op==idle){
                auto c=clips[i];auto target=folder;
                note(L"Moving to permanent recordings…");
                runJob(keeping,[c,target](Job& j){keepFile(c,target,j);});
            }
            break;
        }
        }
        invalidate();
    }
    bool key(int keycode) {
        // A game or a background app must never start a recording with F5.
        if(keycode==VK_F5&&!replay&&op==idle&&!sharing&&!busy&&
           IsWindowVisible(window)&&GetForegroundWindow()==window&&GetFocus()==window&&
           !((GetKeyState(VK_CONTROL)|GetKeyState(VK_SHIFT)|GetKeyState(VK_MENU)|
              GetKeyState(VK_LWIN)|GetKeyState(VK_RWIN))&0x8000)){
            recordToggle();return true;
        }
        if(keycode==VK_ESCAPE){if(sharing&&op==idle)action(backBtn);else hide();return true;}
        if(keycode==VK_TAB && !hits.empty()){
            int count=int(hits.size());int i=0;
            while(i<count&&hits[i].id!=focus)i++;
            bool reverse=(GetKeyState(VK_SHIFT)&0x8000)!=0;
            i=i==count?(reverse?count-1:0):(i+(reverse?-1:1)+count)%count;
            focus=hits[i].id;
            if(focus==limitBtn){SetFocus(edit);SendMessageW(edit,EM_SETSEL,0,-1);}else SetFocus(window);
            invalidate();return true;
        }
        if(keycode==VK_RETURN||keycode==VK_SPACE){
            if(GetFocus()==edit&&keycode==VK_RETURN){if(!shorter)prepare();return true;}
            if(focus){action(focus);return true;}
        }
        if(!sharing&&keycode=='C'&&(GetKeyState(VK_CONTROL)&0x8000)&&page<clips.size()){copy(clips[page].path);return true;}
        return false;
    }
    LRESULT proc(HWND h,UINT msg,WPARAM w,LPARAM l){
        if(msg==WM_PAINT){PAINTSTRUCT p{};auto dc=BeginPaint(h,&p);paint(h,dc);EndPaint(h,&p);return 0;}
        if(msg==WM_ERASEBKGND)return 1;
        if(h==light){
            if(msg==WM_NCHITTEST)return HTTRANSPARENT;
            if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
            return DefWindowProcW(h,msg,w,l);
        }
        if(h==badge){
            if(msg==WM_LBUTTONUP){stop();return 0;}
            if(msg==WM_SETCURSOR){SetCursor(LoadCursorW(nullptr,IDC_HAND));return 1;}
            return DefWindowProcW(h,msg,w,l);
        }
        if(restart&&msg==restart){tray(true);return 0;}
        POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        switch(msg){
        case WM_ACTIVATE:if(LOWORD(w)==WA_INACTIVE&&!busy){
            if(IsWindowVisible(window))lastHidden=GetTickCount64();
            hide();
        }return 0;
        case WM_DISPLAYCHANGE:
            if(replay){if(automatic)pauseReplay(L"Display changed");else endReplay();}
            if(op==recording)stop();else{refreshDisplays();if(IsWindowVisible(window))locate();invalidate();}return 0;
        case WM_HOTKEY:dispatchHotkey(w,l);return 0;
        case showMsg:show();return 0;
        case finishMsg:completed();return 0;
        case replayDone:replayFinished();return 0;
        case frameMsg:frameReady();return 0;
        case notifyMsg:
            switch(LOWORD(l)){
            case NIN_SELECT:case NIN_KEYSELECT:case WM_LBUTTONUP:{
                auto now=GetTickCount64();
                if(now-lastTrayClick>230&&now-lastHidden>180)toggle();
                lastTrayClick=now;break;
            }
            case WM_CONTEXTMENU:menu(true);break;
            }
            return 0;
        case WM_TIMER:
            if(w==9)watchGames();
            if(w==7)replayTick();
            if(w==8||w==10)syncLight();
            if(w==4)meterTick();
            if(w==5){KillTimer(window,5);loadFrame();}
            if(w==6&&job&&op==recording)readLevels(job.get());
            if(w==1){indicator();tray();if(IsWindowVisible(window))invalidate();}
            if(w==2){notice.clear();KillTimer(window,2);invalidate();}
            return 0;
        case WM_COMMAND:
            if(HWND(l)==edit && HIWORD(w)==EN_CHANGE){shorter=0;notice.clear();invalidate();}
            if(HWND(l)==edit && (HIWORD(w)==EN_SETFOCUS||HIWORD(w)==EN_KILLFOCUS))invalidate();
            return 0;
        case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:
            SetBkColor((HDC)w,RGB(35,38,46));SetTextColor((HDC)w,RGB(249,249,249));
            SetDCBrushColor((HDC)w,RGB(35,38,46));return (LRESULT)GetStockObject(DC_BRUSH);
        case WM_MOUSEMOVE:{
            if(down==inHandle||down==outHandle){seekAt(down,pt.x);return 0;}
            if((down==playA||down==playB)&&((abs(pt.x-dragStart.x)>px(4))||(abs(pt.y-dragStart.y)>px(4)))) {
                auto i=page+(down-playA)/3;down=over=0;ReleaseCapture();
                if(i<clips.size()){
                    auto path=clips[i].path;busy=true;
                    if(!dragFile(window,path))note(L"Can’t drag this clip. Try Copy.",true);
                    busy=false;if(GetForegroundWindow()!=window)hide();
                }
                return 0;
            }
            TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,h,0};TrackMouseEvent(&t);
            int id=at(pt);if(id!=over){over=id;invalidate();}
            SetCursor(LoadCursorW(nullptr,over?(over==playA||over==playB?IDC_SIZEALL:IDC_HAND):IDC_ARROW));
            return 0;
        }
        case WM_MOUSELEAVE:over=0;invalidate();return 0;
        case WM_LBUTTONDOWN:
            SetFocus(window);focus=0;down=at(pt);dragStart=pt;SetCapture(window);invalidate();return 0;
        case WM_CAPTURECHANGED:down=0;invalidate();return 0;
        case WM_LBUTTONUP:{
            int id=down;down=0;ReleaseCapture();if(id&&at(pt)==id)action(id);invalidate();return 0;
        }
        case WM_CLOSE:hide();return 0;
        case WM_QUERYENDSESSION:endReplay();stop();return TRUE;
        case WM_ENDSESSION:if(w)requestQuit();return 0;
        case WM_DESTROY:
            destroyTray();replayKeys(false);releaseKey(2,panelKey);PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(h,msg,w,l);
    }
    static LRESULT CALLBACK wndproc(HWND h,UINT msg,WPARAM w,LPARAM l){
        auto a=(App*)GetWindowLongPtrW(h,GWLP_USERDATA);
        if(msg==WM_NCCREATE){
            a=(App*)((CREATESTRUCT*)l)->lpCreateParams;
            SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)a);
        }
        if(a&&a->window)return a->proc(h,msg,w,l);
        return DefWindowProcW(h,msg,w,l);
    }
    bool corners(HWND h) {
        DWORD darkMode=1,value=2;
        DwmSetWindowAttribute(h,20,&darkMode,sizeof(darkMode));
        DwmSetWindowAttribute(h,33,&value,sizeof(value));
        return SetWindowDisplayAffinity(h,WDA_EXCLUDEFROMCAPTURE)!=FALSE;
    }
    bool init(HINSTANCE mod){
        instance=mod;
        icon=(HICON)LoadImageW(mod,MAKEINTRESOURCEW(1),IMAGE_ICON,0,0,LR_DEFAULTSIZE|LR_SHARED);
        replayIcon=makeReplayIcon();
        live=(HICON)LoadImageW(mod,MAKEINTRESOURCEW(2),IMAGE_ICON,0,0,LR_DEFAULTSIZE|LR_SHARED);
        WNDCLASSEXW wc{sizeof(wc)};wc.hInstance=mod;wc.hIcon=icon;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.lpfnWndProc=wndproc;wc.lpszClassName=className;wc.style=CS_DROPSHADOW;
        if(!RegisterClassExW(&wc))return false;
        DWORD ex=WS_EX_TOPMOST|WS_EX_TOOLWINDOW;
        window=CreateWindowExW(ex,className,L"Clipfin",WS_POPUP|WS_CLIPCHILDREN,0,0,W,H,nullptr,nullptr,mod,this);
        if(!window)return false;
        badge=CreateWindowExW(ex|WS_EX_NOACTIVATE|WS_EX_LAYERED,className,L"Clipfin timer",WS_POPUP,0,0,108,32,nullptr,nullptr,mod,this);
        setOpacity(badge,badgeAlpha,255);
        corners(window);timerOK=corners(badge);
        wc.style=0;wc.lpszClassName=L"Clipfin.ReplayLight";
        if(RegisterClassExW(&wc)){
            light=CreateWindowExW(ex|WS_EX_NOACTIVATE|WS_EX_LAYERED|WS_EX_TRANSPARENT,wc.lpszClassName,
                L"Clipfin light",WS_POPUP,0,0,10,10,nullptr,nullptr,mod,this);
            if(light){
                setOpacity(light,lightAlpha,242);
                DWORD affinity=0;
                lightOK=SetWindowDisplayAffinity(light,WDA_EXCLUDEFROMCAPTURE)&&
                    GetWindowDisplayAffinity(light,&affinity)&&affinity==WDA_EXCLUDEFROMCAPTURE;
            }
        }
        edit=CreateWindowExW(0,L"EDIT",L"30",WS_CHILD|ES_RIGHT|ES_NUMBER|ES_AUTOHSCROLL,0,0,0,0,window,(HMENU)123,mod,nullptr);
        SendMessageW(edit,EM_SETLIMITTEXT,6,0);
        return edit&&badge;
    }
    void start(bool hidden){
        initPrefs();restart=RegisterWindowMessageW(L"TaskbarCreated");
        panelKey=bind(2,VK_F6);
        autoTimer();tray(true);
        ShowWindow(window,SW_HIDE);
        if(!hidden||!trayAdded)show();
        MSG msg{};
        while(GetMessageW(&msg,nullptr,0,0)>0){
            if(msg.message==WM_KEYDOWN&&!(msg.lParam&(1u<<30))&&key(int(msg.wParam)))continue;
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        if(replayWorker.joinable()){replay->cancel=true;replayWorker.join();}
        if(worker.joinable()){job->cancel=true;worker.join();}
    }
    ~App(){if(replayIcon)DestroyIcon(replayIcon);if(light)DestroyWindow(light);meterOff();if(reader.joinable())reader.join();if(badge)DestroyWindow(badge);if(editFont)DeleteObject(editFont);}
};
}
#ifdef CLIPFIN_PREVIEW
#include "preview.h"
#include "session_tests.h"
#endif
int WINAPI wWinMain(HINSTANCE mod,HINSTANCE,PWSTR args,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#ifndef CLIPFIN_PREVIEW
    Handle single;
    single.h=CreateMutexW(nullptr,FALSE,L"Local\\Clipfin.ScreenRecorder.1");
    if(single.h&&GetLastError()==ERROR_ALREADY_EXISTS){
        if(auto win=FindWindowW(className,L"Clipfin")){
            DWORD pid=0;GetWindowThreadProcessId(win,&pid);AllowSetForegroundWindow(pid);PostMessageW(win,showMsg,0,0);
        }
        return 0;
    }
#endif
    int result=0;
    OleInitialize(nullptr);
    GdiplusStartupInput input;ULONG_PTR token{};GdiplusStartup(&token,&input,nullptr);
    {
        App app;
        if(app.init(mod)){
#ifdef CLIPFIN_PREVIEW
            if(wstring(args)==L"--session-tests")result=sessionTests(app);
            else if(wstring(args)==L"--lights-only")result=previewLights(app);
            else previewApp(app);
#else
            app.start(wstring(args)==L"--tray");
#endif
        }else MessageBoxW(nullptr,L"Couldn’t create the Clipfin panel.",L"Clipfin",MB_OK|MB_ICONERROR);
    }
    GdiplusShutdown(token);OleUninitialize();return result;
}





