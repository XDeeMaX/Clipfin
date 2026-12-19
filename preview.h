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
void previewApp(App& a){
    namespace fs=std::filesystem;
    a.audio=true;a.preview=true;a.refreshDisplays();a.hotkey=true;a.panelKey=true;
    std::ofstream log("preview.log");
    int failures=0;for(auto [w,h]:a.sizes)log<<"mode "<<w<<"x"<<h<<std::endl;
    auto test=[&](bool b,const char* name){log<<(b?"PASS ":"FAIL ")<<name<<std::endl;if(!b)++failures;};
    a.tray(true);
    test(a.trayAdded,"notification icon accepted by Explorer");
    test(RegisterHotKey(a.window,1,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'R')!=FALSE,"record shortcut available");
    test(RegisterHotKey(a.window,2,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_F9)!=FALSE,"flyout shortcut available");
    UnregisterHotKey(a.window,1);UnregisterHotKey(a.window,2);a.destroyTray();
    snapshot(a,L"empty.png");
    test(a.at({80,425})==startBtn&&a.at({315,363})==tempBtn,"capture button hits");
    a.clips={{L"",L"Today  ·  12:41:07",L"33.84 MB   ·   120 FPS",33840000,{},false,12},
             {L"",L"Today  ·  12:35:24",L"24.95 MB   ·   Custom",24949810,{},true}};
    a.temporary=true;a.tempCount=7;a.fps=120;a.audio=true;
    snapshot(a,L"home.png");snapshot(a,L"large.png",1.5f);
    test(a.at({a.px(205),a.px(549)})==keepA&&a.at({a.px(335),a.px(540)})==shareA,"scaled clip button hits");
    a.sharing=true;a.chosen=a.clips[0];a.dest=0;
    snapshot(a,L"share.png");a.shorter=35;snapshot(a,L"trim.png");
    a.shorter=0;a.cutting=true;
    std::thread([&]{a.frame=frameAt((std::filesystem::current_path()/L"master.mp4").wstring(),12000000);}).join();
    log<<"frame "<<a.frame.width<<" x "<<a.frame.height<<" time "<<a.frame.duration<<std::endl;
    a.from=12000000;a.to=48000000;
    test(a.frame.width>0&&a.frame.duration>59000000,"trim frame read");
    snapshot(a,L"cut.png");a.cutting=false;
    a.inputName=L"Scarlett loopback";
    a.sharing=false;a.selectedIndex=1;a.temporary=false;a.clips.clear();a.over=0;a.down=0;
    snapshot(a,L"portrait.png");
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
    RegDeleteKeyW(HKEY_CURRENT_USER,temporaryList);
    RegDeleteKeyW(HKEY_CURRENT_USER,L"Software\\ClipfinQA.1.0");
    log<<failures<<" failures"<<std::endl;
    DestroyWindow(a.window);
}




