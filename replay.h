// Included inside capture.cpp's private namespace. Each sample owns its bytes
// after NVENC/WASAPI release their buffers. Snapshots only retain references.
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
};
struct ReplayBuffer {
    const Spec& settings;
    ReplayControl& control;
    const vector<BYTE>& header;
    UINT rate,hz;
    std::deque<ReplaySample> video,audio;
    size_t used=0;
    std::thread writer;
    ReplayBuffer(const Spec& s,ReplayControl& c,const vector<BYTE>& h,UINT br,UINT sampleRate):
        settings(s),control(c),header(h),rate(br),hz(sampleRate){}
    ~ReplayBuffer(){if(writer.joinable())writer.join();}
    void drop(std::deque<ReplaySample>& q){
        used-=q.front()->data.size();q.pop_front();
    }
    void append(bool picture,const void* src,DWORD size,i64 from,i64 to,bool key){
        if(picture&&video.empty()&&!key)return;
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
    }
    void tick(bool final=false);
    void save(ReplaySnapshot& clip,ReplayResult& result);
};
