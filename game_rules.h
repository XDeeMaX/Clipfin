#pragma once
#include <tlhelp32.h>

// Detection is local and opt-in. A foreground change invalidates the previous
// candidate. An arbitrary fullscreen window is never evidence of a game.
namespace gameRules {
struct Game {
    HWND window{};
    DWORD pid{};
    wstring name;
    explicit operator bool()const{return window&&pid;}
    bool matches(HWND w)const{
        DWORD owner{};
        return w&&w==window&&GetWindowThreadProcessId(w,&owner)&&owner==pid;
    }
};
inline wstring lower(wstring s){
    CharLowerBuffW(s.data(),DWORD(s.size()));
    return s;
}
inline bool recognized(const wstring& path,const wstring& cls){
    auto leaf=path.substr(path.find_last_of(L"\\/")+1);
    if(!leaf.ends_with(L".exe"))return false;
    for(auto bad:{L"launcher",L"updater",L"crashreport",L"bootstrapper",L"anticheat",L"editor.exe",
                  L"helper.exe",L"overlay.exe",L"wallpaper",L"benchmark",L"vrmonitor"})
        if(leaf.find(bad)!=wstring::npos)return false;
    // Explicit signatures for games with custom engines / classes.
    static constexpr const wchar_t* games[]={
        L"cs2.exe",L"csgo.exe",L"dota2.exe",L"valorant-win64-shipping.exe",
        L"fortniteclient-win64-shipping.exe",L"rocketleague.exe",L"league of legends.exe",
        L"r5apex.exe",L"r5apex_dx12.exe",L"overwatch.exe",L"destiny2.exe",
        L"gta5.exe",L"gta5_enhanced.exe",L"rdr2.exe",L"cyberpunk2077.exe",L"eldenring.exe",
        L"robloxplayerbeta.exe",L"minecraft.windows.exe",L"rainbowsix.exe",L"rainbowsix_vulkan.exe",
        L"rainbowsix_dx11.exe",L"tslgame.exe",L"aces.exe",L"forzahorizon5.exe",L"haloinfinite.exe",
        L"helldivers2.exe",L"bf2042.exe",L"cod.exe",L"rustclient.exe",L"deadbydaylight-win64-shipping.exe",
        L"diablo iv.exe",L"wow.exe",L"wowclassic.exe",L"skyrimse.exe",L"fallout4.exe",L"balatro.exe",
        L"terraria.exe",L"stardew valley.exe",L"sekiro.exe",L"witcher3.exe",L"bg3_dx11.exe",L"bg3.exe",
        L"eurotrucks2.exe",L"amtrucks.exe",L"beamng.drive.x64.exe",L"acs.exe",L"ffxiv_dx11.exe",
        L"baldur's gate 3.exe",L"genshinimpact.exe",L"starrail.exe",L"zenlesszonezero.exe",L"warframe.x64.exe",
        L"tarkov.exe",L"escapefromtarkov.exe",L"among us.exe",L"lethal company.exe",L"valheim.exe"
    };
    for(auto game:games)if(leaf==game)return true;
    if(leaf==L"javaw.exe")return cls==L"glfw30"&&path.find(L"minecraft")!=wstring::npos;
    if(cls==L"unrealwindow"&&(leaf.ends_with(L"-win64-shipping.exe")||leaf.ends_with(L"-wingdk-shipping.exe")))return true;
    const bool library=path.find(L"\\steamapps\\common\\")!=wstring::npos||
                       path.find(L"\\epic games\\")!=wstring::npos||path.find(L"\\xboxgames\\")!=wstring::npos||
                       path.find(L"\\gog galaxy\\games\\")!=wstring::npos;
    return library&&(cls==L"unitywndclass"||cls==L"unrealwindow"||cls==L"valve001"||cls==L"sdl_app");
}
inline Game identify(HWND w){
    if(!w||!IsWindowVisible(w)||IsIconic(w)||GetAncestor(w,GA_ROOT)!=w||
       (GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOOLWINDOW))return {};
    RECT r{};if(!GetClientRect(w,&r)||r.right<320||r.bottom<180)return {};
    DWORD pid{};
    if(!GetWindowThreadProcessId(w,&pid)||!pid||pid==GetCurrentProcessId())return {};
    Handle h;h.h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    wchar_t path[2048]{},cls[256]{};DWORD length=DWORD(std::size(path));
    if(!h.h||!QueryFullProcessImageNameW(h.h,0,path,&length)||!GetClassNameW(w,cls,256))return {};
    if(!recognized(lower(path),lower(cls)))return {};
    wstring name=path;name=name.substr(name.find_last_of(L"\\/")+1);name.resize(name.size()-4);
    return {w,pid,name};
}
inline const wchar_t* recorderName(const wchar_t* exe){
    static constexpr struct {const wchar_t* exe;const wchar_t* title;} supported[]={
        {L"obs64.exe",L"OBS Studio"},{L"obs32.exe",L"OBS Studio"},
        {L"Streamlabs OBS.exe",L"Streamlabs"},{L"Streamlabs Desktop.exe",L"Streamlabs"},
        {L"bdcam.exe",L"Bandicam"},{L"Medal.exe",L"Medal"},{L"MedalEncoder.exe",L"Medal"},
        {L"XSplit.Core.exe",L"XSplit"},
        {L"MirillisAction.exe",L"Action!"}
    };
    for(auto& r:supported)if(!_wcsicmp(exe,r.exe))return r.title;
    return nullptr;
}
// An empty reason means this check succeeded and found no supported recorder.
inline wstring blocker(){
    static constexpr auto unknown=L"Recorder check failed";
    DWORD own{};
    if(!ProcessIdToSessionId(GetCurrentProcessId(),&own))return unknown;
    Handle snapshot;snapshot.h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot.h==INVALID_HANDLE_VALUE)return unknown;
    PROCESSENTRY32W entry{sizeof(entry)};
    if(!Process32FirstW(snapshot.h,&entry))return unknown;
    do{
        if(auto name=recorderName(entry.szExeFile)){
            DWORD session{};
            if(!ProcessIdToSessionId(entry.th32ProcessID,&session))return unknown;
            if(session==own)return wstring(name)+L" is open";
        }
    }while(Process32NextW(snapshot.h,&entry));
    return GetLastError()==ERROR_NO_MORE_FILES?L"":unknown;
}
enum class Decision { wait, start, block, pause, hold, resume };
inline Decision decide(bool enabled,bool active,bool held,bool eligible,bool blocked,bool deliberate){
    if(held)return enabled&&eligible&&!blocked&&deliberate?Decision::resume:Decision::hold;
    if(active)return !enabled||!eligible||blocked?Decision::pause:Decision::wait;
    if(!enabled||!eligible)return Decision::wait;
    return blocked?Decision::block:Decision::start;
}
}
