#pragma once
// The job owns the compressed packets. Capture devices can close independently
// of a held play or a slow MP4 writer. Only the UI requests saves.
struct ReplayPacket {
    i64 start,end;
    bool key;
    vector<BYTE> data;
    ReplayPacket(i64 a,i64 b,bool k,const void* src,DWORD size):start(a),end(b),key(k),data(size){
        if(src && size)memcpy(data.data(),src,size);
    }
};
using ReplaySample=std::shared_ptr<const ReplayPacket>;
struct ReplaySnapshot {
    vector<ReplaySample> video,audio;
    size_t bytes=0;
    uint64_t version=0;
    Spec settings;
    vector<BYTE> header;
    UINT rate{},hz{};
};
struct ReplayControl {
    static constexpr i64 units=10000000;
    std::atomic_bool saving{};
    std::atomic<int> bufferedMs{};
    std::atomic<size_t> bytes{};
    std::atomic<i64> end{};
    std::atomic<uint64_t> version{},savedVersion{};
    std::mutex lock;
    vector<ReplayResult> results;
    std::shared_ptr<ReplaySnapshot> failed;
    std::thread writer;
    Spec settings;
    vector<BYTE> header;
    UINT rate{},hz{};
    std::deque<ReplaySample> video,audio;
    size_t used=0;
    bool frozen=false;

    ~ReplayControl(){if(writer.joinable())writer.join();}
    bool exactSaved()const{return end>0&&version.load()==savedVersion.load();}
    void configure(const Spec& s,const vector<BYTE>& h,UINT br,UINT sampleRate){
        std::lock_guard guard(lock);
        settings=s;header=h;rate=br;hz=sampleRate;
    }
    void freeze(bool clear){
        std::lock_guard guard(lock);
        frozen=true;
        if(clear){video.clear();audio.clear();used=0;end=0;bytes=0;bufferedMs=0;}
    }
    vector<ReplayResult> take(){
        std::lock_guard guard(lock);
        vector<ReplayResult> out;out.swap(results);return out;
    }
    bool retryable(){
        std::lock_guard guard(lock);
        return bool(failed);
    }
    bool settled(){
        std::lock_guard guard(lock);
        return !saving&&results.empty();
    }
    void dropFailed(){
        std::lock_guard guard(lock);
        failed.reset();
    }
    bool request(bool retry=false);
    void drop(std::deque<ReplaySample>& q){
        used-=q.front()->data.size();q.pop_front();
    }
    void append(bool picture,const void* src,DWORD size,i64 from,i64 to,bool key){
        std::lock_guard guard(lock);
        if(frozen||(picture&&video.empty()&&!key))return;
        auto& q=picture?video:audio;
        q.push_back(std::make_shared<ReplayPacket>(from,to,key,src,size));
        used+=size;
        // Start at a clean IDR within the requested time window. Also guard
        // against encoder overshoot and clock discontinuities on slow hardware.
        const size_t limit=size_t(settings.replaySeconds)*6*1024*1024;
        while(!video.empty()&&(!video.front()->key ||
              video.back()->end-video.front()->start>settings.replaySeconds*units || used>limit)){
            drop(video);
            while(!video.empty()&&!video.front()->key)drop(video);
            while(!audio.empty()&&(video.empty()||audio.front()->end<=video.front()->start))drop(audio);
        }
        if(!video.empty()){
            while(!audio.empty()&&audio.front()->end<=video.front()->start)drop(audio);
        }else while(!audio.empty()&&(used>limit||audio.back()->end-audio.front()->start>units))drop(audio);
        bytes=used;
        end=video.empty()?0:video.back()->end;
        // Identically long plays can have different frames. A late audio packet
        // within the same video bounds can also change what would be saved.
        if(picture||from<end)++version;
        bufferedMs=video.empty()?0:int((video.back()->end-video.front()->start)/10000);
    }
};
