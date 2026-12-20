#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <algorithm>
#include <atomic>
#include <memory>
#include <cmath>
#include <cstdint>
#include <utility>
#include <thread>
#include <functional>
#include <mutex>
#include <deque>

using std::wstring;
using std::vector;
using std::to_wstring;
using i64 = long long;

template<class... Args> wstring fmt(const wchar_t* form, Args... args) {
    wchar_t buf[1024]{};
    _snwprintf_s(buf, _countof(buf), _TRUNCATE, form, args...);
    return buf;
}
inline void check(HRESULT hr, const wchar_t* where) {
    if (FAILED(hr)) throw fmt(L"%s (0x%08X)", where, (unsigned)hr);
}
struct Handle {
    HANDLE h{};
    Handle() = default;
    Handle(const Handle&) = delete;
    ~Handle() { if (h && h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
};
struct Display {
    wstring device, key, name;
    RECT rect{};
    int width{}, height{}, hz{}, number{};
    bool primary{}; float white=1; bool hdr=false;
};
struct Spec {
    Display monitor;
    int w=0,h=0,fps=60;
    bool audio=false;
    wstring path;
    wstring audioId;
    int replaySeconds=0;
#ifdef CLIPFIN_QA
    bool synthetic=false;
#endif
};
struct ReplayResult {
    wstring path, problem;
    int seconds=0;
};
struct ReplayControl {
    // Only one snapshot at a time. The encoder never waits for MP4 output.
    std::atomic<bool> saving{},requested{};
    std::atomic<int> bufferedMs{};
    std::atomic<size_t> bytes{};
    std::mutex lock;
    vector<ReplayResult> results;
    bool request(){
        if(saving.exchange(true))return false;
        requested=true;return true;
    }
    void complete(ReplayResult result){
        std::lock_guard guard(lock);
        results.push_back(std::move(result));
        saving=false;
    }
    vector<ReplayResult> take(){
        std::lock_guard guard(lock);
        vector<ReplayResult> out;out.swap(results);return out;
    }
};
struct Job {
    ReplayControl replay;
    std::atomic_bool cancel{}, started{};
    std::atomic<ULONGLONG> startTime{};
    std::atomic<int> progress{},left{},right{},rate{};
    std::atomic<bool> signal{};
    std::atomic<i64> count{}, missed{}, changes{};
    wstring error, warning, result;
    int shorter=0;
    std::atomic<int> part{},parts{};
    vector<wstring> outputs;
};
vector<Display> displays();
void capture(const Spec& s, Job& job);
struct AudioChoice { wstring id,name; };
vector<AudioChoice> audioChoices();
void checkSignal(const wstring& id, Job& job);
struct Destination { const wchar_t *name; int mb; const wchar_t *note; };
inline constexpr Destination choices[]={
    {L"Custom",30,L"Enter the size limit shown by your app."},
    {L"Email",20,L"Leaves room for mail overhead. Check your provider."},
    {L"Gmail",25,L"Personal Gmail · total across all attachments."},
    {L"ChatGPT",512,L"Video support depends on your account and app."},
    {L"YouTube",256000,L"Over 15 min needs verification. Maximum 12 hours."},
    {L"Facebook",4000,L"4 GB target for Reels. Posting limits may vary."}
};
struct Export { wstring path; int dest=0, mb=30, seconds=0; bool fromEnd=false;
    i64 start=0,end=0;
    bool split=false;
};
struct FrameView { i64 duration=0; int width=0,height=0; vector<BYTE> pixels; };
FrameView frameAt(const wstring& path,i64 when);
inline int splitCount(i64 length,int mb,uint64_t bytes){
    if(!mb||length<=0)return 0;
    double span=length/1e7;
    double available=mb*1e6;
    double n=std::min(double(bytes),span*5500000./8.)/(available*.82);
    return std::max({2,int(std::ceil(n)),int(std::ceil(span/43200.))});
}
void compact(const Export& e, Job& job);
inline wstring duration(int secs) {
    if(secs>=3600)return fmt(L"%d:%02d:%02d",secs/3600,(secs/60)%60,secs%60);
    return fmt(L"%d:%02d",secs/60,secs%60);
}
inline uint64_t lengthOf(const wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA f{};
    if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&f)) return 0;
    return ((uint64_t)f.nFileSizeHigh << 32) + f.nFileSizeLow;
}
inline bool hasSpace(wstring file, uint64_t bytes) {
    ULARGE_INTEGER space{};
    return GetDiskFreeSpaceExW(file.substr(0,file.rfind(L'\\')+1).c_str(),&space,nullptr,nullptr)
           && space.QuadPart > bytes;
}
inline wstring uniquePath(wstring stem) {
    for (int i=0; i<1000; ++i) {
        wstring name=stem+(i?fmt(L" (%d)",i+1):L"")+L".mp4";
        if(GetFileAttributesW(name.c_str())==INVALID_FILE_ATTRIBUTES &&
           GetFileAttributesW((name+L".partial").c_str())==INVALID_FILE_ATTRIBUTES) return name;
    }
    throw wstring(L"Couldn’t find a free filename.");
}




