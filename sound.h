#pragma once
#include <functiondiscoverykeys_devpkey.h>
#include "asio/iasiodrv.h"

vector<AudioChoice> audioChoices() {
    vector<AudioChoice> results={{L"",L"System audio"},{L"asio",L"Scarlett loopback"}};
    ComPtr<IMMDeviceEnumerator> devices;
    if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&devices))))return results;
    for(auto flow:{eRender,eCapture}) {
        ComPtr<IMMDeviceCollection> items;
        if(FAILED(devices->EnumAudioEndpoints(flow,DEVICE_STATE_ACTIVE,&items)))continue;
        UINT count=0;items->GetCount(&count);
        for(UINT i=0;i<count;++i){
            ComPtr<IMMDevice> item;ComPtr<IPropertyStore> props;
            if(FAILED(items->Item(i,&item))||FAILED(item->OpenPropertyStore(STGM_READ,&props)))continue;
            PROPVARIANT name{};LPWSTR id=nullptr;
            if(SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName,&name))&&name.vt==VT_LPWSTR&&SUCCEEDED(item->GetId(&id))){
                if(!wcsstr(name.pwszVal,L"DO NOT SELECT"))
                    results.push_back({wstring(flow==eRender?L"r":L"i")+id,name.pwszVal});
                CoTaskMemFree(id);
            }
            PropVariantClear(&name);
        }
    }
    return results;
}

namespace {
// Only the Scarlett stereo loopback pair is opened. Never change the clock,
// buffer size or active channels in the DAW. The callback does no I/O.
struct Scarlett {
    ComPtr<IASIO> device;
    ASIOBufferInfo inputs[2]{};
    ASIOCallbacks callbacks{};
    long block=0;
    int hz=0;
    bool configured=false,started=false;
    static constexpr size_t capacity=1<<18;
    vector<short> pcm;
    std::atomic<uint64_t> written{},read{};
    std::atomic<bool> failed{};
    static inline std::atomic<Scarlett*> current{};
    ~Scarlett(){
        if(started)device->stop();
        if(configured)device->disposeBuffers();
        Scarlett* self=this;current.compare_exchange_strong(self,nullptr);
    }
    static void process(long idx,ASIOBool){
        auto self=current.load();if(!self||idx<0||idx>1)return;
        auto w=self->written.load(std::memory_order_relaxed);
        if(w+self->block>self->read.load()+capacity){self->failed=true;return;}
        auto l=(const int32_t*)self->inputs[0].buffers[idx];
        auto r=(const int32_t*)self->inputs[1].buffers[idx];
        for(long i=0;i<self->block;i++){
            auto j=((w+i)&(capacity-1))*2;
            self->pcm[j]=short(l[i]>>16);self->pcm[j+1]=short(r[i]>>16);
        }
        self->written.store(w+self->block,std::memory_order_release);
    }
    static void rateChanged(ASIOSampleRate rate){ auto p=current.load();if(p&&int(rate)!=p->hz)p->failed=true; }
    static long onMessage(long code,long val,void*,double*) {
        if(code==kAsioSelectorSupported)return val==kAsioEngineVersion||val==kAsioResetRequest;
        if(code==kAsioEngineVersion)return 2;
        if(code==kAsioResetRequest){if(auto p=current.load())p->failed=true;return 1;}
        return 0;
    }
    void init(){
        CLSID id{};
        CLSIDFromString(L"{AC4D0455-50D7-4498-B3CD-9A41D130B759}",&id);
        check(CoCreateInstance(id,nullptr,CLSCTX_INPROC_SERVER,id,(void**)device.GetAddressOf()),L"Focusrite USB driver");
        if(!device->init(GetDesktopWindow()))throw wstring(L"Scarlett is busy or disconnected. Try System audio.");
        long in=0,out=0,min=0,max=0,step=0;double rate=0;
        if(device->getChannels(&in,&out)!=ASE_OK||device->getSampleRate(&rate)!=ASE_OK||
           device->getBufferSize(&min,&max,&block,&step)!=ASE_OK||block<1||block>16384)
            throw wstring(L"Couldn’t read Scarlett settings.");
        hz=int(rate);
        if(hz!=44100&&hz!=48000)throw wstring(L"Use 44.1 or 48 kHz for direct Scarlett loopback, or select Windows playback.");
        for(int i=0;i<2;i++) {
            ASIOChannelInfo ch{};ch.channel=i+2;ch.isInput=ASIOTrue;
            if(in<4||device->getChannelInfo(&ch)!=ASE_OK||ch.type!=ASIOSTInt32LSB||
                _stricmp(ch.name,i?"Loopback 2":"Loopback 1")!=0)throw wstring(L"Scarlett loopback 1 + 2 unavailable. Choose another source.");
            inputs[i].isInput=ASIOTrue;inputs[i].channelNum=i+2;
        }
        pcm.resize(capacity*2);callbacks={process,rateChanged,onMessage,nullptr};
        Scarlett* vacant=nullptr;
        if(!current.compare_exchange_strong(vacant,this))throw wstring(L"Loopback already in use.");
        if(device->createBuffers(inputs,2,block,&callbacks)!=ASE_OK)throw wstring(L"Couldn’t open Scarlett loopback. Try FL Studio ASIO and System audio.");
        configured=true;
    }
    void begin(){
        if(device->start()!=ASE_OK)throw wstring(L"Couldn’t start Scarlett loopback. Check driver availability.");
        started=true;
    }
};
} // namespace
