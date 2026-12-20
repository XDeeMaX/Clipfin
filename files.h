#pragma once
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <propkey.h>
using Microsoft::WRL::ComPtr;

inline constexpr auto prefs=L"Software\\Clipfin";
inline constexpr auto login=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline wstring readPref(const wchar_t* name,wstring fallback={},const wchar_t* sub=prefs){
    wchar_t data[2048]{};DWORD len=sizeof(data);
    if(RegGetValueW(HKEY_CURRENT_USER,sub,name,RRF_RT_REG_SZ,nullptr,data,&len)!=ERROR_SUCCESS)return fallback;
    return data;
}
inline bool writePref(const wchar_t* name,const wstring& value,const wchar_t* sub=prefs) {
    return RegSetKeyValueW(HKEY_CURRENT_USER,sub,name,REG_SZ,value.c_str(),DWORD((value.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}
inline bool launchAtLogin(){return !readPref(L"Clipfin",L"",login).empty();}
inline bool changeLogin(){
    if(launchAtLogin())return RegDeleteKeyValueW(HKEY_CURRENT_USER,login,L"Clipfin")==ERROR_SUCCESS;
    wchar_t exe[2048]{};GetModuleFileNameW(nullptr,exe,_countof(exe));
    return writePref(L"Clipfin",fmt(L"\"%s\" --tray",exe),login);
}
inline wstring defaultFolder(){
    PWSTR raw=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_Videos,KF_FLAG_CREATE,nullptr,&raw)))return {};
    wstring out=raw;CoTaskMemFree(raw);
    return out+L"\\Clipfin";
}
inline bool ensureFolder(wstring path) {
    if(path.empty())return false;
    if(PathIsDirectoryW(path.c_str()))return true;
    return SHCreateDirectoryExW(nullptr,path.c_str(),nullptr)==ERROR_SUCCESS;
}
inline wstring pickFolder(HWND owner,const wstring& folder){
    ComPtr<IFileOpenDialog> dlg;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg))))return {};
    DWORD options=0;dlg->GetOptions(&options);
    dlg->SetOptions(options|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Choose a folder for Clipfin recordings");
    ComPtr<IShellItem> dir,item;
    if(SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(),nullptr,IID_PPV_ARGS(&dir))))dlg->SetFolder(dir.Get());
    if(FAILED(dlg->Show(owner))||FAILED(dlg->GetResult(&item)))return {};
    PWSTR name=nullptr;
    if(FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&name)))return {};
    wstring result=name;CoTaskMemFree(name);return result;
}
inline wstring newName(const wstring& folder,int number,int fps){
    SYSTEMTIME t{};GetLocalTime(&t);
    return uniquePath(folder+fmt(L"\\Clipfin %04d-%02d-%02d %02d%02d%02d-%03d D%d %dfps",
        t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,number,fps));
}
inline wstring sizeText(uint64_t bytes){
    if(bytes<1000000)return fmt(L"%.0f KB",bytes/1000.);
    if(bytes>=1000000000)return fmt(L"%.2f GB",bytes/1000000000.);
    return fmt(L"%.2f MB",bytes/1e6);
}
struct Clip {
    wstring path,title,meta;
    uint64_t bytes=0;
    FILETIME time{};
    bool derived=false;
    uint64_t group=0;
};
inline vector<Clip> listClips(const wstring& folder) {
    vector<Clip> clips;
    if(folder.empty())return clips;
    WIN32_FIND_DATAW info{};
    auto h=FindFirstFileW((folder+L"\\Clipfin *.mp4").c_str(),&info);
    if(h==INVALID_HANDLE_VALUE)return clips;
    do{
        if(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))continue;
        Clip c;
        wstring file=info.cFileName;
        c.time=info.ftLastWriteTime;
        c.bytes=((uint64_t)info.nFileSizeHigh<<32)+info.nFileSizeLow;
        if(!c.bytes)continue;
        c.path=folder+L"\\"+file;
        SYSTEMTIME date{},today{}; FILETIME local{};
        FileTimeToLocalFileTime(&c.time,&local);FileTimeToSystemTime(&local,&date);GetLocalTime(&today);
        bool same=date.wYear==today.wYear&&date.wMonth==today.wMonth&&date.wDay==today.wDay;
        auto idx=file.find(L" - ");c.derived=idx!=wstring::npos;
        auto label=c.derived?file.substr(idx+3,file.find(L' ',idx+3)-idx-3):wstring(L"Original");
        auto fpsAt=file.rfind(L"fps");
        if(!c.derived && fpsAt!=wstring::npos){
            auto start=file.rfind(L' ',fpsAt);
            if(start!=wstring::npos)label=file.substr(start+1,fpsAt-start-1)+L" FPS";
        }
        c.title=(same?wstring(L"Today"):fmt(L"%02d/%02d",date.wMonth,date.wDay))+fmt(L"  ·  %02d:%02d:%02d",date.wHour,date.wMinute,date.wSecond);
        if(!c.derived&&file.starts_with(L"Clipfin Replay "))c.title=fmt(L"Replay  ·  %02d:%02d:%02d",date.wHour,date.wMinute,date.wSecond);
        int part=0,total=0;
        if(c.derived&&swscanf_s(label.c_str(),L"Part%d-of-%d",&part,&total)==2) {
            c.title=fmt(L"Part %d/%d  ·  %02d:%02d",part,total,date.wHour,date.wMinute);
            label=L"Split";
        }else if(c.derived)c.title=label+fmt(L"  ·  %02d:%02d",date.wHour,date.wMinute);
        c.meta=sizeText(c.bytes)+L"   ·   "+label;
        clips.push_back(std::move(c));
    }while(FindNextFileW(h,&info));
    FindClose(h);
    std::sort(clips.begin(),clips.end(),[](auto& a,auto& b){return CompareFileTime(&a.time,&b.time)>0;});
    return clips;
}
inline HGLOBAL fileDrop(const wstring& path){
    HGLOBAL h=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof(DROPFILES)+(path.size()+2)*sizeof(wchar_t));
    if(!h)return nullptr;
    auto data=(DROPFILES*)GlobalLock(h);
    if(!data){GlobalFree(h);return nullptr;}
    data->pFiles=sizeof(DROPFILES); data->fWide=TRUE;
    memcpy(data+1,path.c_str(),path.size()*sizeof(wchar_t)); GlobalUnlock(h);return h;
}
inline bool copyFileToClipboard(HWND window,const wstring& path){
    if(!lengthOf(path))return false;
    auto h=fileDrop(path);if(!h)return false;
    if(!OpenClipboard(window)){GlobalFree(h);return false;}
    bool ok=EmptyClipboard()&&SetClipboardData(CF_HDROP,h);
    if(!ok)GlobalFree(h);
    CloseClipboard();return ok;
}
inline HRESULT dragObject(const wstring& path,IDataObject** data) {
    ComPtr<IShellItem> item;
    auto hr=SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&item));
    if(FAILED(hr))return hr;
    return item->BindToHandler(nullptr,BHID_DataObject,IID_PPV_ARGS(data));
}
inline bool dragFile(HWND window,const wstring& path) {
    ComPtr<IDataObject> data; DWORD effect=0;
    if(!lengthOf(path)||FAILED(dragObject(path,&data)))return false;
    return SUCCEEDED(SHDoDragDrop(window,data.Get(),nullptr,DROPEFFECT_COPY,&effect));
}


// Retention is based on successful temporary recordings. A share copy
// inherits the recording's group, so it never pushes another clip out.
// Only app-registered, unchanged files in the private folder are eligible.
#ifdef CLIPFIN_PREVIEW
inline constexpr auto temporaryList=L"Software\\ClipfinQA.1.0\\Temporary";
#else
inline constexpr auto temporaryList=L"Software\\Clipfin\\Temporary";
#endif
inline wstring tempFolder(){
    PWSTR raw=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&raw)))return {};
    wstring out=raw;CoTaskMemFree(raw);return out+L"\\Clipfin\\Temporary";
}
inline wstring identity(HANDLE h) {
    BY_HANDLE_FILE_INFORMATION f{};
    if(!GetFileInformationByHandle(h,&f)||(f.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))return {};
    return fmt(L"%08X%08X%08X-%08X%08X-%08X%08X-%08X%08X",f.dwVolumeSerialNumber,f.nFileIndexHigh,
        f.nFileIndexLow,f.ftCreationTime.dwHighDateTime,f.ftCreationTime.dwLowDateTime,
        f.ftLastWriteTime.dwHighDateTime,f.ftLastWriteTime.dwLowDateTime,f.nFileSizeHigh,f.nFileSizeLow);
}
inline bool tempArea(const wstring& path){
    if(path.empty())return false;
    DWORD attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY)&&!(attr&FILE_ATTRIBUTE_REPARSE_POINT);
}
inline wstring openIdentity(const wstring& path) {
    Handle f;f.h=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    return identity(f.h);
}
inline bool rememberTemp(const wstring& path,uint64_t group=0) {
    auto id=openIdentity(path);
    if(id.empty())return false;
    if(!group){
        FILETIME now{};GetSystemTimePreciseAsFileTime(&now);
        group=((uint64_t)now.dwHighDateTime<<32)+now.dwLowDateTime;
    }
    return writePref(PathFindFileNameW(path.c_str()),fmt(L"%llu ",group)+id,temporaryList);
}
inline void forgetTemp(const wstring& path){
    RegDeleteKeyValueW(HKEY_CURRENT_USER,temporaryList,PathFindFileNameW(path.c_str()));
}
inline uint64_t tempGroup(const wstring& path) {
    auto key=readPref(PathFindFileNameW(path.c_str()),L"",temporaryList);
    auto pos=key.find(L' ');
    if(pos==wstring::npos || pos+1>=key.size() || key.substr(pos+1)!=openIdentity(path))return 0;
    return _wcstoui64(key.c_str(),nullptr,10);
}
inline bool removeRegistered(const Clip& c) {
    Handle f;f.h=CreateFileW(c.path.c_str(),FILE_READ_ATTRIBUTES|DELETE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    auto id=identity(f.h);
    if(id.empty()||!c.group||readPref(PathFindFileNameW(c.path.c_str()),L"",temporaryList)!=fmt(L"%llu ",c.group)+id)return false;
    FILE_DISPOSITION_INFO del{TRUE};
    if(!SetFileInformationByHandle(f.h,FileDispositionInfo,&del,sizeof(del)))return false;
    forgetTemp(c.path);return true;
}
inline vector<Clip> temporaryClips(const wstring& area,bool prune,bool& failed) {
    vector<Clip> results;
    if(!tempArea(area))return results;
    auto all=listClips(area);
    vector<uint64_t> groups;
    for(auto& c:all) {
        c.group=tempGroup(c.path);
        if(c.group)groups.push_back(c.group);
    }
    std::sort(groups.begin(),groups.end(),std::greater<>());
    groups.erase(std::unique(groups.begin(),groups.end()),groups.end());
    for(auto& c:all){
        if(prune&&groups.size()>10&&c.group&&c.group<groups[9]){
            if(removeRegistered(c))continue;
            failed=true;
        }
        if(!c.group)c.meta=sizeText(c.bytes)+L"  ·  Unmanaged";
        results.push_back(std::move(c));
    }
    return results;
}
inline void keepFile(const Clip& c,const wstring& folder,Job& j){
    try {
        if(!ensureFolder(folder)||tempGroup(c.path)!=c.group||!c.group)throw wstring(L"Can’t find this temporary recording.");
        auto stem=folder+L"\\"+PathFindFileNameW(c.path.c_str());
        stem.resize(stem.size()-4);
        auto name=uniquePath(stem);
        if(!MoveFileExW(c.path.c_str(),name.c_str(),MOVEFILE_COPY_ALLOWED|MOVEFILE_WRITE_THROUGH))
            throw wstring(L"Couldn’t keep the file. Close any player and try again.");
        forgetTemp(c.path);j.result=name;
    }catch(const wstring& e){j.error=e;}
    catch(...){j.error=L"Couldn’t keep this clip.";}
}


