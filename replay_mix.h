// Two independent device clocks share a QPC timeline. Keep only a short
// alignment window. Late inputs can never shift the other channel in time.
struct AudioLane {
    static constexpr unsigned mask=16383;
    struct Stereo {short left,right;};
    vector<Stereo> queue=vector<Stereo>(mask+1);
    i64 next=0;
    void push(const short* pcm,UINT n,i64 pos,i64 from){
        if(std::abs(pos-next)<12)pos=next;
        next=pos+n;
        if(!pcm)return;
        const auto first=std::max<i64>(0,from-pos);
        const auto limit=std::min<i64>(n,from+mask+1-pos);
        for(i64 j=first;j<limit;++j)queue[(pos+j)&mask]={pcm[2*j],pcm[2*j+1]};
    }
    Stereo consume(i64 index){
        auto& s=queue[index&mask];auto value=s;s={};return value;
    }
    void collect(Sound& in,i64 from){
        for(;;){
            BYTE* data=nullptr;UINT n=0;DWORD flags=0;UINT64 stamp=0;
            auto hr=in.source->GetBuffer(&data,&n,&flags,nullptr,&stamp);
            if(hr==AUDCLNT_S_BUFFER_EMPTY)break;
            check(hr,L"Audio device disconnected");
            auto pos=(flags&AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)?std::max(next,from):
                (i64(stamp)-in.origin)*in.hz/units;
            push((flags&AUDCLNT_BUFFERFLAGS_SILENT)?nullptr:reinterpret_cast<const short*>(data),n,pos,from);
            in.source->ReleaseBuffer(n);
        }
    }
};
struct ReplayMix {
    AudioLane output,mic;
    std::unique_ptr<Sound> voice;
    void closeVoice(Job& j){
        j.micLive=false;
        if(voice){
            voice.reset();
            std::fill(mic.queue.begin(),mic.queue.end(),AudioLane::Stereo{});
            mic.next=0;
        }
    }
    void updateVoice(const Spec& s,Sound& playback,Job& j){
        if(!j.micWanted||j.cancel){closeVoice(j);return;}
        if(voice||j.micFailed)return;
        try{
            if(s.micId.size()<2||s.micId.front()!=L'i')throw wstring(L"Choose a microphone.");
            voice=std::make_unique<Sound>();
            voice->init(s.micId,j,false,playback.hz);
            voice->origin=playback.origin;
            if(!j.micWanted||j.cancel||(s.game&&!gameWindow::focused(s))){closeVoice(j);return;}
            voice->begin();
            j.micLive=true;
        }catch(...){closeVoice(j);j.micFailed=true;}
    }
    static short sum(short a,short b){
        // Leave normal levels intact, compress peaks smoothly before clipping.
        int v=int(a)+b,absV=std::abs(v);
        if(absV<=24576)return short(v);
        int over=absV-24576;
        return short((v<0?-1:1)*(24576+8191*over/(8191+over)));
    }
    void poll(Movie& movie,const Spec& s,Job& j,Sound& playback,i64 until,bool final){
        auto target=until*playback.hz/units;
#ifdef CLIPFIN_QA
        if(s.synthetic){
            j.micLive=j.micWanted.load();
            // Generate independent packets through the same alignment queues
            // as the endpoint clients, with a slightly delayed mic.
            auto tones=[&](AudioLane& lane,i64 to,int left,int right){
                while(lane.next<to){
                    short block[960];
                    UINT count=UINT(std::min<i64>(480,to-lane.next));
                    for(UINT i=0;i<count;++i){
                        auto t=6.283185307179586*(lane.next+i)/playback.hz;
                        block[i*2]=short(4200*sin(left*t));block[i*2+1]=short(4200*sin(right*t));
                    }
                    lane.push(block,count,lane.next,playback.samples);
                }
            };
            tones(output,target,440,660);
            if(j.micLive)tones(mic,target-playback.hz/100,880,880);
            else{
                mic.next=target;
            }
        }else
#endif
        {
            if(!final)updateVoice(s,playback,j);
            output.collect(playback,playback.samples);
            if(voice){
                try{mic.collect(*voice,playback.samples);}
                catch(...){closeVoice(j);j.micFailed=true;}
            }
        }
        // Leave 32 ms for independently scheduled WASAPI packets to arrive.
        if(!final)target-=playback.hz*32/1000;
        while(playback.samples<target){
            short mixed[2048];
            const int count=int(std::min<i64>(1024,target-playback.samples));
            const bool includeMic=j.micLive.load();
            for(int i=0;i<count;i++){
                auto base=output.consume(playback.samples+i);
                auto v=mic.consume(playback.samples+i);
                mixed[2*i]=includeMic?sum(base.left,v.left):base.left;
                mixed[2*i+1]=includeMic?sum(base.right,v.right):base.right;
            }
            playback.add(movie,reinterpret_cast<BYTE*>(mixed),count);
        }
    }
};
