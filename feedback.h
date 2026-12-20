#pragma once
#include <mmsystem.h>
#pragma comment(lib,"winmm.lib")

// A short, tapered two-note cue. Build each WAV only on first use.
// Static lifetime keeps the memory valid for asynchronous WinMM playback.
namespace clipSound {
inline vector<BYTE> makeWave(bool ok){
    constexpr int rate=24000,count=rate*39/100;
    vector<BYTE> bytes(44+count*2);
    auto put=[&](int index,DWORD n,int len=4){memcpy(bytes.data()+index,&n,len);};
    memcpy(bytes.data(),"RIFF",4);put(4,36+2*count);
    memcpy(bytes.data()+8,"WAVEfmt ",8);put(16,16);put(20,1,2);put(22,1,2);
    put(24,rate);put(28,2*rate);put(32,2,2);put(34,16,2);
    memcpy(bytes.data()+36,"data",4);put(40,2*count);
    auto note=[](double t,double hz,double decay){
        if(t<=0)return 0.;
        double p=t*hz*6.283185307179586;
        return (1-std::exp(-t*500))*std::exp(-t*decay)*
            (std::sin(p)+.17*std::sin(2.002*p)+.05*std::sin(3*p));
    };
    for(int i=0;i<count;i++){
        double t=i/double(rate);
        double x=ok?.82*note(t,659.255,15)+note(t-.089,987.767,11):
                  note(t,392,15)+note(t-.105,246.942,13);
        short sample=short(7200*x*std::min(1.,(count-1-i)/480.));
        memcpy(bytes.data()+44+i*2,&sample,2);
    }
    return bytes;
}
inline const vector<BYTE>& wave(bool ok){
    if(ok){static const auto up=makeWave(true);return up;}
    static const auto down=makeWave(false);return down;
}
inline bool play(bool ok,bool async=true){
    const auto& bytes=wave(ok);
    return PlaySoundW(reinterpret_cast<LPCWSTR>(bytes.data()),nullptr,
        SND_MEMORY|SND_NODEFAULT|(async?SND_ASYNC:SND_SYNC))!=FALSE;
}
}
