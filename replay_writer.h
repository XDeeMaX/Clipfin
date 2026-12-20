// Runs on the capture thread. MP4 construction, AAC and disk I/O run on a
// separate thread. A second request cannot queue an unbounded number of clips.
void ReplayBuffer::tick(bool final){
    control.bytes=used;
    control.bufferedMs=video.empty()?0:int((video.back()->end-video.front()->start)/10000);
    if(!control.requested.load())return;
    if(video.empty()&&!final)return;
    if(!control.requested.exchange(false))return;
    if(video.empty()){
        control.complete({{},L"Replay was still starting."});return;
    }
    try{
        if(writer.joinable())writer.join();
        ReplaySnapshot snap;
        snap.video.assign(video.begin(),video.end());
        snap.audio.assign(audio.begin(),audio.end());
        snap.bytes=used;
        writer=std::thread([this,clip=std::move(snap)]() mutable {
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
            ReplayResult result;
            try {save(clip,result);}
            catch(const wstring& message){result.problem=message;}
            catch(...){result.problem=L"Couldn’t write replay. Check memory and free space.";}
            clip={};
            control.complete(std::move(result));
        });
    }catch(...){control.complete({{},L"Couldn’t start the replay writer."});}
}

void ReplayBuffer::save(ReplaySnapshot& clip,ReplayResult& result){
    Runtime runtime;
    SYSTEMTIME t{};GetLocalTime(&t);
    auto path=uniquePath(settings.path+fmt(L"\\Clipfin Replay %04d-%02d-%02d %02d%02d%02d-%03d D%d %dfps",
        t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,settings.monitor.number,settings.fps));
    auto part=path+L".partial";
    if(!hasSpace(path,clip.bytes+32ull*1024*1024))throw wstring(L"Not enough free space for replay.");
    const i64 start=clip.video.front()->start,end=clip.video.back()->end;
    bool owned=false;
    try{
        {
            Movie mp4;
#ifdef CLIPFIN_QA
            mp4.qaToneInBuffer=true;
#endif
            mp4.open(settings,part,header,rate,hz,&owned);
            size_t ai=0;
            i64 pcm=0,total=(end-start)*hz/units;
            auto sound=[&](const BYTE* data,i64 n){
                if(n<=0)return;
                mp4.write(mp4.audio,data,DWORD(n*4),pcm*units/hz,(pcm+n)*units/hz);
                pcm+=n;
            };
            auto pad=[&](i64 target){
                while(pcm<target)sound(nullptr,std::min<i64>(target-pcm,4800));
            };
            for(const auto& frame:clip.video){
                mp4.write(mp4.video,frame->data.data(),(DWORD)frame->data.size(),
                    frame->start-start,frame->end-start,frame->key);
                while(ai<clip.audio.size()&&clip.audio[ai]->start<frame->end){
                    auto& p=clip.audio[ai++];
                    // A PCM block can straddle either boundary. Rebase at sample
                    // precision instead of discarding the whole block.
                    i64 first=std::llround(double(p->start-start)*hz/units);
                    pad(std::min(first,total));
                    i64 skip=pcm-first;
                    i64 n=std::min<i64>(i64(p->data.size()/4)-skip,total-pcm);
                    if(n>0)sound(p->data.data()+4*skip,n);
                }
            }
            if(settings.audio)pad(total);
            check(mp4.out->Finalize(),L"Finishing replay");
        }
        if(!MoveFileW(part.c_str(),path.c_str()))throw wstring(L"Couldn’t finish the replay file.");
        owned=false;
        result.path=std::move(path);
        result.seconds=std::max(1,int((end-start+units/2)/units));
    }catch(...){if(owned)DeleteFileW(part.c_str());throw;}
}
