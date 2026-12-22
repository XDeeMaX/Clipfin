#include "common.h"
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#ifdef CLIPFIN_QA
#include <d3dcompiler.h>
#include "fixture.h"
#endif
#include "nvEncodeAPI.h"
#include "vs.h"
#include "ps.h"

using Microsoft::WRL::ComPtr;
#include "sound.h"
#include "game_window.h"
vector<Display> displays() {
    vector<Display> ds;
    UINT n=0,m=0;
    GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&n,&m);
    vector<DISPLAYCONFIG_PATH_INFO> paths(n);
    vector<DISPLAYCONFIG_MODE_INFO> modes(m);
    if(QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&n,paths.data(),&m,modes.data(),nullptr)!=ERROR_SUCCESS)n=0;
    for(DWORD i=0;;i++) {
        DISPLAY_DEVICEW dd{sizeof(dd)};
        if(!EnumDisplayDevicesW(nullptr,i,&dd,0))break;
        if(!(dd.StateFlags & DISPLAY_DEVICE_ACTIVE))continue;
        DEVMODEW mode{}; mode.dmSize=sizeof(mode);
        if(!EnumDisplaySettingsW(dd.DeviceName,ENUM_CURRENT_SETTINGS,&mode))continue;
        Display d;
        d.device=dd.DeviceName; d.key=d.device;
        d.primary=(dd.StateFlags&DISPLAY_DEVICE_PRIMARY_DEVICE)!=0;
        d.number=_wtoi(d.device.c_str()+std::min<size_t>(d.device.size(),11));
        d.width=mode.dmPelsWidth; d.height=mode.dmPelsHeight;
        d.hz=mode.dmDisplayFrequency;
        d.rect={mode.dmPosition.x,mode.dmPosition.y,mode.dmPosition.x+d.width,mode.dmPosition.y+d.height};
        for(UINT p=0;p<n;++p) {
            auto& a=paths[p].sourceInfo; auto& b=paths[p].targetInfo;
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{{DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof(source),a.adapterId,a.id}};
            DISPLAYCONFIG_TARGET_DEVICE_NAME target{{DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,sizeof(target),b.adapterId,b.id}};
            if(DisplayConfigGetDeviceInfo(&source.header)==0 && d.device==source.viewGdiDeviceName &&
                DisplayConfigGetDeviceInfo(&target.header)==0) {
                d.name=target.monitorFriendlyDeviceName;
                DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO ci{{DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO,sizeof(ci),b.adapterId,b.id}};
                d.hdr=DisplayConfigGetDeviceInfo(&ci.header)==0 && ci.advancedColorEnabled;
                DISPLAYCONFIG_SDR_WHITE_LEVEL wl{{DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL,sizeof(wl),b.adapterId,b.id}};
                if(d.hdr && DisplayConfigGetDeviceInfo(&wl.header)==0&&wl.SDRWhiteLevel)d.white=wl.SDRWhiteLevel/1000.f;
                if(*target.monitorDevicePath)d.key=target.monitorDevicePath;
                auto hz=paths[p].targetInfo.refreshRate;
                if(hz.Denominator)d.hz=int(std::round(double(hz.Numerator)/hz.Denominator));
                break;
            }
        }
        if(d.name.empty())d.name=fmt(L"Display %d",d.number);
        ds.push_back(d);
    }
    std::sort(ds.begin(),ds.end(),[](auto& a,auto& b){return a.number<b.number;});
    return ds;
}

namespace {
i64 qpc() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
i64 frequency() { LARGE_INTEGER t; QueryPerformanceFrequency(&t); return t.QuadPart; }
constexpr i64 units=10000000;
i64 scaleTime(i64 ticks,i64 from,i64 to) { return (ticks/from)*to+(ticks%from)*to/from; }

struct Desktop {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGIOutputDuplication> dup;
    ComPtr<ID3D11Texture2D> last;
    ComPtr<ID3D11ShaderResourceView> image, cursor;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> cb;
    struct Params {float a=1,b=0,c=0,d=1,x=0,y=0,w=0,h=0,cx=0,cy=0,cw=0,ch=0,linear=0,white=1,coverX=1,coverY=1;} params;
    RECT bounds{};
#ifdef CLIPFIN_QA
    // Replay integration tests use a moving GPU-rendered frame counter, never
    // the user's desktop or their audio devices.
    ComPtr<ID3D11PixelShader> pattern;
    ComPtr<ID3D11RenderTargetView> offscreen;
    int tick=0;
    void fixture(const Spec& s){
        check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&ctx),L"QA GPU");
        ComPtr<ID3DBlob> code;
        check(D3DCompile(program,strlen(program),nullptr,nullptr,nullptr,"ps","ps_5_0",0,0,&code,nullptr),L"QA pattern");
        check(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&pattern),L"QA shader");
        D3D11_TEXTURE2D_DESC td{UINT(s.w),UINT(s.h),1,1,DXGI_FORMAT_B8G8R8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT,
            D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE};
        check(device->CreateTexture2D(&td,nullptr,&last),L"QA texture");
        check(device->CreateShaderResourceView(last.Get(),nullptr,&image),L"QA input");
        check(device->CreateRenderTargetView(last.Get(),nullptr,&offscreen),L"QA output");
    }
#endif
    std::unique_ptr<gameWindow::Source> game;
    float targetAspect{};
    bool held=false, hwCursor=false;
    HCURSOR icon{};
    POINT hotspot{};
    int iconW{},iconH{};
    ~Desktop(){if(held)dup->ReleaseFrame();}
    void init(const Spec& s) {
        bounds=s.monitor.rect;
        targetAspect=float(s.w)/s.h;
#ifdef CLIPFIN_QA
        if(s.synthetic)fixture(s);else
#endif
        if(s.game||s.gameMix){
            // Window capture and duplication are mutually exclusive, including on error.
            ComPtr<IDXGIFactory1> factory;
            check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),L"Graphics adapter");
            for(UINT i=0;!device;i++){
                ComPtr<IDXGIAdapter1> adapter;
                if(FAILED(factory->EnumAdapters1(i,&adapter)))throw wstring(L"No NVIDIA graphics device.");
                DXGI_ADAPTER_DESC1 desc{};
                if(FAILED(adapter->GetDesc1(&desc))||desc.VendorId!=0x10de)continue;
                check(D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                        nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&ctx),L"Game graphics device");
            }
            game=std::make_unique<gameWindow::Source>();
            game->open(s,device.Get());
            params.linear=s.monitor.hdr?1.f:0.f;
        }else{
            ComPtr<IDXGIFactory1> factory;
            check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),L"Display list");
            for(UINT i=0;!dup;i++){
                ComPtr<IDXGIAdapter1> adapter;
                if(FAILED(factory->EnumAdapters1(i,&adapter)))throw wstring(L"Display unavailable. Choose a connected monitor.");
                for(UINT j=0;;j++){
                    ComPtr<IDXGIOutput> base;
                    if(FAILED(adapter->EnumOutputs(j,&base)))break;
                    DXGI_OUTPUT_DESC info{}; base->GetDesc(&info);
                    if(!info.AttachedToDesktop||info.DeviceName!=s.monitor.device)continue;
                    check(D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                        nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&ctx),L"Graphics device");
                    ComPtr<IDXGIOutput1> output;
                    check(base.As(&output),L"Display output");
                    ComPtr<IDXGIOutput5> out5;
                    DXGI_FORMAT formats[]={DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_B8G8R8A8_UNORM};
                    if(s.monitor.hdr && SUCCEEDED(base.As(&out5)))out5->DuplicateOutput1(device.Get(),0,2,formats,&dup);
                    if(!dup)check(output->DuplicateOutput(device.Get(),&dup),L"Can’t capture this screen. Close other recorders and retry.");
                    break;
                }
            }
            DXGI_OUTDUPL_DESC desc{}; dup->GetDesc(&desc);
            switch(desc.Rotation){
            case DXGI_MODE_ROTATION_ROTATE90: params={0,1,-1,0,0,1}; break;
            case DXGI_MODE_ROTATION_ROTATE180: params={-1,0,0,-1,1,1}; break;
            case DXGI_MODE_ROTATION_ROTATE270: params={0,-1,1,0,1,0}; break;
            }
        }
        float aspect=float(s.w)*s.monitor.height/(float(s.h)*s.monitor.width);
        if(aspect>1.001f)params.coverX=aspect;
        else if(aspect<.999f)params.coverY=1.f/aspect;
        params.white=s.monitor.white; params.w=float(s.monitor.width); params.h=float(s.monitor.height);
        check(device->CreateVertexShader(screenVS,sizeof(screenVS),nullptr,&vs),L"Vertex shader");
        check(device->CreatePixelShader(screenPS,sizeof(screenPS),nullptr,&ps),L"Pixel shader");
        D3D11_BUFFER_DESC bd{sizeof(params),D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER};
        check(device->CreateBuffer(&bd,nullptr,&cb),L"Graphics options");
        D3D11_SAMPLER_DESC sd{};
        sd.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.ComparisonFunc=D3D11_COMPARISON_NEVER;
        check(device->CreateSamplerState(&sd,&sampler),L"Sampler");
        ctx->VSSetShader(vs.Get(),nullptr,0);
        ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->PSSetConstantBuffers(0,1,cb.GetAddressOf());
        ctx->PSSetSamplers(0,1,sampler.GetAddressOf());
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D11_VIEWPORT port{0,0,float(s.w),float(s.h),0,1};
        ctx->RSSetViewports(1,&port);
    }
    bool acquire(UINT timeout) {
#ifdef CLIPFIN_QA
        if(pattern)return true;
#endif
        if(game){
            if(!game->next(device.Get(),ctx.Get(),last,image)){
                if(!last&&timeout)Sleep(std::min(timeout,20u));
                return false;
            }
            params.w=float(game->size.Width);params.h=float(game->size.Height);
            const float aspect=targetAspect*params.h/params.w;
            params.coverX=std::max(1.f,aspect);params.coverY=std::max(1.f,1.f/aspect);
            return true;
        }
        if(held){dup->ReleaseFrame();held=false;}
        DXGI_OUTDUPL_FRAME_INFO fi{};
        ComPtr<IDXGIResource> r;
        HRESULT hr=dup->AcquireNextFrame(timeout,&fi,&r);
        if(hr==DXGI_ERROR_WAIT_TIMEOUT)return false;
        check(hr,L"Screen session changed. Start a new recording.");
        held=true;
        if(fi.LastMouseUpdateTime.QuadPart)hwCursor=fi.PointerPosition.Visible!=FALSE;
        if(fi.LastPresentTime.QuadPart||!last) {
            ComPtr<ID3D11Texture2D> t; check(r.As(&t),L"Screen texture");
            if(!last) {
                D3D11_TEXTURE2D_DESC td{}; t->GetDesc(&td);
                params.linear=td.Format==DXGI_FORMAT_R16G16B16A16_FLOAT?1.f:0.f;
                td.BindFlags=D3D11_BIND_SHADER_RESOURCE; td.MiscFlags=0;
                td.CPUAccessFlags=0; td.Usage=D3D11_USAGE_DEFAULT;
                check(device->CreateTexture2D(&td,nullptr,&last),L"Frame memory");
                check(device->CreateShaderResourceView(last.Get(),nullptr,&image),L"Screen view");
            }
            ctx->CopyResource(last.Get(),t.Get());
        }
        dup->ReleaseFrame(); held=false;
        return fi.LastPresentTime.QuadPart!=0;
    }
    void newIcon(HCURSOR h) {
        ICONINFO ii{}; if(!GetIconInfo(h,&ii))return;
        BITMAP bm{};
        GetObjectW(ii.hbmColor?ii.hbmColor:ii.hbmMask,sizeof(bm),&bm);
        int w=bm.bmWidth,ht=bm.bmHeight/(ii.hbmColor?1:2);
        if(ii.hbmColor)DeleteObject(ii.hbmColor);
        DeleteObject(ii.hbmMask);
        if(w<=0||ht<=0||w>512||ht>512)return;
        HDC dc=CreateCompatibleDC(nullptr);
        BITMAPINFO bi{}; bi.bmiHeader={sizeof(BITMAPINFOHEADER),w,-2*ht,1,32,BI_RGB};
        DWORD* bits{};
        HBITMAP bitmap=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,(void**)&bits,nullptr,0);
        if(bitmap) {
            auto prev=SelectObject(dc,bitmap);
            std::fill_n(bits,w*ht,0u); std::fill_n(bits+w*ht,w*ht,0xffffffffu);
            DrawIconEx(dc,0,0,h,w,ht,0,nullptr,DI_NORMAL);
            DrawIconEx(dc,0,ht,h,w,ht,0,nullptr,DI_NORMAL); GdiFlush();
            for(int i=0;i<w*ht;i++){
                int alpha=std::clamp(255-int(bits[i+w*ht]&255)+int(bits[i]&255),0,255);
                DWORD rgb=0;
                if(alpha)for(int shift:{0,8,16})rgb|=std::min<DWORD>(255u,((bits[i]>>shift)&255u)*255/alpha)<<shift;
                bits[i]=rgb|(DWORD(alpha)<<24);
            }
            D3D11_TEXTURE2D_DESC td{UINT(w),UINT(ht),1,1,DXGI_FORMAT_B8G8R8A8_UNORM,{1,0},D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE};
            D3D11_SUBRESOURCE_DATA data{bits,UINT(4*w)};
            ComPtr<ID3D11Texture2D> tex;
            cursor.Reset();
            if(SUCCEEDED(device->CreateTexture2D(&td,&data,&tex)) && SUCCEEDED(device->CreateShaderResourceView(tex.Get(),nullptr,&cursor))){
                icon=h; iconW=w; iconH=ht; hotspot={LONG(ii.xHotspot),LONG(ii.yHotspot)};
            }
            SelectObject(dc,prev); DeleteObject(bitmap);
        }
        DeleteDC(dc);
    }
    void draw(ID3D11RenderTargetView* target) {
#ifdef CLIPFIN_QA
        if(pattern){
            float v[sizeof(Params)/4]={tick*.018f,float(tick),params.w,params.h};++tick;
            ctx->UpdateSubresource(cb.Get(),0,nullptr,v,0,0);
            ctx->PSSetShader(pattern.Get(),nullptr,0);
            auto rt=offscreen.Get();
            ctx->OMSetRenderTargets(1,&rt,nullptr);ctx->Draw(3,0);
            ctx->PSSetShader(ps.Get(),nullptr,0);
        }
#endif
        params.cw=params.ch=0;
        CURSORINFO ci{sizeof(ci)};
        if(hwCursor&&GetCursorInfo(&ci)&&(ci.flags&CURSOR_SHOWING)) {
            if(ci.hCursor!=icon)newIcon(ci.hCursor);
            if(cursor) {
                params.cx=float(ci.ptScreenPos.x-bounds.left-hotspot.x);
                params.cy=float(ci.ptScreenPos.y-bounds.top-hotspot.y);
                params.cw=float(iconW); params.ch=float(iconH);
            }
        }
        ctx->UpdateSubresource(cb.Get(),0,nullptr,&params,0,0);
        ctx->OMSetRenderTargets(1,&target,nullptr);
        ID3D11ShaderResourceView* views[]={image.Get(),cursor.Get()};
        ctx->PSSetShaderResources(0,2,views);
        ctx->Draw(3,0);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ID3D11ShaderResourceView* none[]={nullptr,nullptr};
        ctx->PSSetShaderResources(0,2,none);
    }
};



struct Movie {
    ReplayControl* rolling=nullptr;
#ifdef CLIPFIN_QA
    bool qaToneInBuffer=false;
#endif
    ComPtr<IMFSinkWriter> out;
    DWORD video=0,audio=0;
    void open(const Spec& s,const wstring& part,const vector<BYTE>& header,UINT rate,UINT hz,bool* owned=nullptr) {
        ComPtr<IMFAttributes> attr; check(MFCreateAttributes(&attr,4),L"MP4 settings");
        attr->SetGUID(MF_TRANSCODE_CONTAINERTYPE,MFTranscodeContainerType_MPEG4);
        attr->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING,TRUE);
        ComPtr<IMFByteStream> stream;
        check(MFCreateFile(MF_ACCESSMODE_WRITE,MF_OPENMODE_FAIL_IF_EXIST,MF_FILEFLAGS_NONE,part.c_str(),&stream),L"Create recording");
        if(owned)*owned=true;
        check(MFCreateSinkWriterFromURL(nullptr,stream.Get(),attr.Get(),&out),L"MP4 writer");
        ComPtr<IMFMediaType> v;
        check(MFCreateMediaType(&v),L"Video settings");
        v->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);
        v->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_H264);
        v->SetUINT32(MF_MT_AVG_BITRATE,rate);
        v->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive);
        MFSetAttributeSize(v.Get(),MF_MT_FRAME_SIZE,s.w,s.h);
        MFSetAttributeRatio(v.Get(),MF_MT_FRAME_RATE,s.fps,1);
        MFSetAttributeRatio(v.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1);
        v->SetBlob(MF_MT_MPEG_SEQUENCE_HEADER,header.data(),UINT(header.size()));
        check(out->AddStream(v.Get(),&video),L"MP4 video stream");
        check(out->SetInputMediaType(video,v.Get(),nullptr),L"H.264 input");
        if(s.audio) {
            ComPtr<IMFMediaType> a,pcm;
            check(MFCreateMediaType(&a),L"Audio settings");
            a->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio);
            a->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_AAC);
            a->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,hz);
            a->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16);
            a->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,2);
            a->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,24000);
            a->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE,0);
            a->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION,0x29);
            check(out->AddStream(a.Get(),&audio),L"AAC audio stream");
            WAVEFORMATEX wave{WAVE_FORMAT_PCM,2,hz,hz*4,4,16,0};
            check(MFCreateMediaType(&pcm),L"PCM settings");
            check(MFInitMediaTypeFromWaveFormatEx(pcm.Get(),&wave,sizeof(wave)),L"PCM format");
            check(out->SetInputMediaType(audio,pcm.Get(),nullptr),L"System audio input");
        }
        check(out->BeginWriting(),L"Start MP4");
    }
    void write(DWORD index, const void* data, DWORD size, i64 start, i64 end,bool key=false) {
        if(rolling){
            rolling->append(index==video, data, size, start, end, key);
            return;
        }
        ComPtr<IMFSample> sm; ComPtr<IMFMediaBuffer> b;
        check(MFCreateSample(&sm),L"Media sample");
        check(MFCreateMemoryBuffer(size,&b),L"Media buffer");
        BYTE* mem=nullptr;
        check(b->Lock(&mem,nullptr,nullptr),L"Media buffer lock");
        #if defined(CLIPFIN_QA) && !defined(TEST_AUDIO_PATH)
        if(index==audio && audio!=video && !qaToneInBuffer) {
            for(DWORD i=0;i<size/4;i++)((short*)mem)[2*i]=((short*)mem)[2*i+1]=short(3000*sin((start*48000/units+i)*0.0575958653));
        } else
#endif
        if(data)memcpy(mem,data,size);else memset(mem,0,size);
        b->Unlock(); b->SetCurrentLength(size);
        sm->AddBuffer(b.Get()); sm->SetSampleTime(start); sm->SetSampleDuration(end-start);
        if(key)sm->SetUINT32(MFSampleExtension_CleanPoint,TRUE);
        check(out->WriteSample(index,sm.Get()),L"Writing MP4. Check free space.");
    }
};

// Shared Windows playback, a user-selected input, or direct Scarlett loopback.
struct Sound {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> source;
    std::unique_ptr<Scarlett> studio;
    i64 samples=0, origin=0;
    UINT hz=48000;
    Job* state=nullptr;
    bool metering=false;
    ~Sound(){if(client)client->Stop();}
    void init(const wstring& id,Job& j,bool preview=false,UINT targetRate=0,bool describeOutput=false) {
        state=&j;metering=preview;
        if(id==L"asio"){
            studio=std::make_unique<Scarlett>();studio->init();hz=studio->hz;return;
        }
        ComPtr<IMMDeviceEnumerator> devices;ComPtr<IMMDevice> dev;
        check(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&devices)),L"Audio devices");
        if(id.empty())check(devices->GetDefaultAudioEndpoint(eRender,eConsole,&dev),L"No default playback device.");
        else check(devices->GetDevice(id.c_str()+1,&dev),L"Audio device unavailable. Choose another.");
        if(describeOutput){
            ComPtr<IPropertyStore> props;
            PROPVARIANT name{};
            if(SUCCEEDED(dev->OpenPropertyStore(STGM_READ,&props))&&
               SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName,&name))&&name.vt==VT_LPWSTR)
                j.playbackName=name.pwszVal;
            PropVariantClear(&name);
        }
        check(dev->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)&client),L"Audio device");
        WAVEFORMATEX* mix=nullptr;
        if(SUCCEEDED(client->GetMixFormat(&mix))){
            if(mix->nSamplesPerSec==44100)hz=44100;
            CoTaskMemFree(mix);
        }
        if(targetRate)hz=targetRate;
        WAVEFORMATEX wave{WAVE_FORMAT_PCM,2,hz,hz*4,4,16,0};
        DWORD flags=AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if(id.empty()||id[0]=='r')flags|=AUDCLNT_STREAMFLAGS_LOOPBACK;
        check(client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,2000000,0,&wave,nullptr),L"Can’t capture sound. Try a different device.");
        check(client->GetService(IID_PPV_ARGS(&source)),L"Audio input");
    }
    void begin(){
        if(studio)studio->begin();
        else check(client->Start(),L"Start sound");
        state->rate=hz;
    }
    void add(Movie& m,BYTE* data,i64 n) {
        if(n<=0)return;
        if(data){
            auto pcm=(const short*)data;int l=0,r=0;
            for(int i=0;i<n;i++){
                l=std::max(l,abs(int(pcm[i*2])));r=std::max(r,abs(int(pcm[i*2+1])));
            }
            state->left=std::max(l,state->left.load());state->right=std::max(r,state->right.load());
            if(std::max(l,r)>10)state->signal=true;
        }
        if(!metering)m.write(m.audio,data,DWORD(n*4),samples*units/hz,(samples+n)*units/hz);
        samples+=n;
    }
    void fill(Movie& m,i64 to) {
        while(samples<to)add(m,nullptr,std::min<i64>(to-samples,4800));
    }
    void poll(Movie& m,i64 until,bool finish) {
        i64 goal=until*hz/units;
#ifdef CLIPFIN_QA
        if(!client&&!studio){
            while(samples<goal){
                short pcm[4800*2];
                int n=int(std::min<i64>(goal-samples,4800));
                for(int i=0;i<n;i++)pcm[2*i]=pcm[2*i+1]=short(3800*sin((samples+i)*.0575958653));
                add(m,(BYTE*)pcm,n);
            }
            return;
        }
#endif
        if(studio) {
            if(studio->failed)throw wstring(L"Scarlett clock or buffer changed. Start a new recording.");
            auto r=studio->read.load();
            auto w=studio->written.load();
            if(goal>i64(w)+hz/2)throw wstring(L"Scarlett stopped delivering audio. Check your driver.");
            while(r<w&&samples<goal) {
                size_t start=r&(Scarlett::capacity-1);
                size_t n=std::min<size_t>({w-r,Scarlett::capacity-start,size_t(goal-samples)});
                add(m,(BYTE*)(studio->pcm.data()+start*2),n);r+=n;
            }
            studio->read=r;
            if(finish)fill(m,goal);
            return;
        }
        for(;;) {
            BYTE* data; UINT n; DWORD flags; UINT64 stamp=0;
            auto hr=source->GetBuffer(&data,&n,&flags,nullptr,&stamp);
            if(hr==AUDCLNT_S_BUFFER_EMPTY)break;
            check(hr,L"Audio device disconnected");
            i64 pos=(flags&AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)?samples:((i64(stamp)-origin)*hz/units);
            pos=std::min(pos,goal);
            if(pos>samples+240)fill(m,pos);
            i64 skip=(pos<samples-240)?std::min<i64>(samples-pos,n):0;
            i64 len=std::min<i64>(n-skip,goal-samples);
            add(m,(flags&AUDCLNT_BUFFERFLAGS_SILENT)?nullptr:data+skip*4,len);
            source->ReleaseBuffer(n);
        }
        fill(m,finish?goal:goal-hz/10);
    }
};

#include "replay_mix.h"

struct Encoder {
    static constexpr int ring=5;
    struct Slot {
        ComPtr<ID3D11Texture2D> tex;
        ComPtr<ID3D11RenderTargetView> target;
        NV_ENC_REGISTERED_PTR reg{};
        NV_ENC_INPUT_PTR mapped{};
        NV_ENC_OUTPUT_PTR bits{};
        Handle ready;
        bool registered=false;
        i64 index{};
    } slots[ring];
    HMODULE dll{};
    NV_ENCODE_API_FUNCTION_LIST api{NV_ENCODE_API_FUNCTION_LIST_VER};
    void* enc{};
    i64 sent=0,received=0;
    UINT w=0,h=0,fps=0,rate=0;
    vector<BYTE> header;
    ~Encoder() {
        if(enc) {
            for(auto& f:slots){
                if(f.mapped)api.nvEncUnmapInputResource(enc,f.mapped);
                if(f.reg)api.nvEncUnregisterResource(enc,f.reg);
                if(f.bits)api.nvEncDestroyBitstreamBuffer(enc,f.bits);
                if(f.registered){
                    NV_ENC_EVENT_PARAMS ev{NV_ENC_EVENT_PARAMS_VER}; ev.completionEvent=f.ready.h;
                    api.nvEncUnregisterAsyncEvent(enc,&ev);
                }
            }
            api.nvEncDestroyEncoder(enc);
        }
        if(dll)FreeLibrary(dll);
    }
    void ok(NVENCSTATUS r,const wchar_t* action) {
        if(r!=NV_ENC_SUCCESS)throw fmt(L"NVENC %s failed (%d). Check your NVIDIA driver or close other recorders.",action,int(r));
    }
    void init(ID3D11Device* device,const Spec& s) {
        w=s.w; h=s.h; fps=s.fps;
        dll=LoadLibraryExW(L"nvEncodeAPI64.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto create=dll?reinterpret_cast<decltype(&NvEncodeAPICreateInstance)>(GetProcAddress(dll,"NvEncodeAPICreateInstance")):nullptr;
        if(!create)throw wstring(L"NVIDIA hardware encoder unavailable.");
        ok(create(&api),L"driver");
        NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS op{NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER};
        op.deviceType=NV_ENC_DEVICE_TYPE_DIRECTX; op.device=device; op.apiVersion=NVENCAPI_VERSION;
        ok(api.nvEncOpenEncodeSessionEx(&op,&enc),L"session");
        NV_ENC_INITIALIZE_PARAMS p{NV_ENC_INITIALIZE_PARAMS_VER};
        p.encodeGUID=NV_ENC_CODEC_H264_GUID;
        p.presetGUID=(s.replaySeconds||fps>60) ? NV_ENC_PRESET_P1_GUID : NV_ENC_PRESET_P3_GUID;
        p.tuningInfo=NV_ENC_TUNING_INFO_LOW_LATENCY;
        p.encodeWidth=p.darWidth=w; p.encodeHeight=p.darHeight=h;
        p.frameRateNum=fps; p.frameRateDen=1; p.enablePTD=1; p.enableEncodeAsync=1;
        NV_ENC_PRESET_CONFIG preset{NV_ENC_PRESET_CONFIG_VER}; preset.presetCfg.version=NV_ENC_CONFIG_VER;
        ok(api.nvEncGetEncodePresetConfigEx(enc,p.encodeGUID,p.presetGUID,p.tuningInfo,&preset),L"preset");
        auto& cfg=preset.presetCfg;
        cfg.profileGUID=NV_ENC_H264_PROFILE_HIGH_GUID; cfg.gopLength=s.replaySeconds?fps/2:fps*2; cfg.frameIntervalP=1;
        auto& rc=cfg.rcParams;
        rc.rateControlMode=NV_ENC_PARAMS_RC_VBR; rc.multiPass=NV_ENC_MULTI_PASS_DISABLED;
        rate=std::clamp(UINT(w*double(h)*(fps==120?12:8)),5000000u,85000000u);
        rc.averageBitRate=rate; rc.maxBitRate=rate*2;
        rc.targetQuality=18; rc.enableLookahead=0; rc.lookaheadDepth=0;
        if(s.replaySeconds){
            // Single pass, no lookahead. Bound the amount of compressed video kept in RAM.
            rate=std::clamp(UINT(w*double(h)*(fps==120?9:6)),5000000u,32000000u);
            rc.averageBitRate=rate; rc.maxBitRate=rate*5/4; rc.targetQuality=0;
        }
        auto& avc=cfg.encodeCodecConfig.h264Config;
        avc.idrPeriod=cfg.gopLength; avc.repeatSPSPPS=1;
        avc.chromaFormatIDC=1; avc.enableFillerDataInsertion=0;
        avc.sliceMode=3; avc.sliceModeData=1;
        auto& vui=avc.h264VUIParameters;
        vui.videoSignalTypePresentFlag=1; vui.colourDescriptionPresentFlag=1; vui.videoFullRangeFlag=0;
        vui.colourPrimaries=NV_ENC_VUI_COLOR_PRIMARIES_BT709;
        vui.transferCharacteristics=NV_ENC_VUI_TRANSFER_CHARACTERISTIC_BT709;
        vui.colourMatrix=NV_ENC_VUI_MATRIX_COEFFS_BT709;
        p.encodeConfig=&cfg;
        ok(api.nvEncInitializeEncoder(enc,&p),L"settings");
        header.resize(4096); UINT bytes=0;
        NV_ENC_SEQUENCE_PARAM_PAYLOAD payload{NV_ENC_SEQUENCE_PARAM_PAYLOAD_VER};
        payload.inBufferSize=UINT(header.size()); payload.spsppsBuffer=header.data(); payload.outSPSPPSPayloadSize=&bytes;
        ok(api.nvEncGetSequenceParams(enc,&payload),L"H.264 header"); header.resize(bytes);
        for(auto& f:slots) {
            D3D11_TEXTURE2D_DESC td{w,h,1,1,DXGI_FORMAT_B8G8R8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT,
                                  D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE};
            check(device->CreateTexture2D(&td,nullptr,&f.tex),L"Encoder memory");
            check(device->CreateRenderTargetView(f.tex.Get(),nullptr,&f.target),L"Encoder texture");
            NV_ENC_REGISTER_RESOURCE rr{NV_ENC_REGISTER_RESOURCE_VER};
            rr.resourceType=NV_ENC_INPUT_RESOURCE_TYPE_DIRECTX; rr.resourceToRegister=f.tex.Get();
            rr.width=w; rr.height=h; rr.bufferFormat=NV_ENC_BUFFER_FORMAT_ARGB; rr.bufferUsage=NV_ENC_INPUT_IMAGE;
            ok(api.nvEncRegisterResource(enc,&rr),L"register"); f.reg=rr.registeredResource;
            NV_ENC_CREATE_BITSTREAM_BUFFER bb{NV_ENC_CREATE_BITSTREAM_BUFFER_VER};
            ok(api.nvEncCreateBitstreamBuffer(enc,&bb),L"buffer"); f.bits=bb.bitstreamBuffer;
            f.ready.h=CreateEventW(nullptr,FALSE,FALSE,nullptr);
            NV_ENC_EVENT_PARAMS ev{NV_ENC_EVENT_PARAMS_VER}; ev.completionEvent=f.ready.h;
            ok(api.nvEncRegisterAsyncEvent(enc,&ev),L"event"); f.registered=true;
        }
    }
    void submit(Desktop& desk,i64 frame) {
        auto& f=slots[sent%ring]; f.index=frame;
        desk.draw(f.target.Get());
        NV_ENC_MAP_INPUT_RESOURCE map{NV_ENC_MAP_INPUT_RESOURCE_VER};
        map.registeredResource=f.reg;
        ok(api.nvEncMapInputResource(enc,&map),L"map"); f.mapped=map.mappedResource;
        NV_ENC_PIC_PARAMS pic{NV_ENC_PIC_PARAMS_VER};
        pic.inputBuffer=f.mapped; pic.bufferFmt=map.mappedBufferFmt; pic.inputWidth=w; pic.inputHeight=h;
        pic.outputBitstream=f.bits; pic.pictureStruct=NV_ENC_PIC_STRUCT_FRAME;
        pic.completionEvent=f.ready.h; pic.inputTimeStamp=frame; pic.inputDuration=1;
        auto result=api.nvEncEncodePicture(enc,&pic);
        if(result!=NV_ENC_ERR_NEED_MORE_INPUT)ok(result,L"encode");
        ++sent;
    }
    void drain(Movie& m,bool all) {
        if(all && sent) {
            NV_ENC_EVENT_PARAMS ev{NV_ENC_EVENT_PARAMS_VER};
            Handle end; end.h=CreateEventW(nullptr,FALSE,FALSE,nullptr);
            ev.completionEvent=end.h;
            ok(api.nvEncRegisterAsyncEvent(enc,&ev),L"flush event");
            NV_ENC_PIC_PARAMS eos{NV_ENC_PIC_PARAMS_VER}; eos.encodePicFlags=NV_ENC_PIC_FLAG_EOS;
            eos.completionEvent=end.h;
            auto status=api.nvEncEncodePicture(enc,&eos);
            if(status==NV_ENC_SUCCESS)WaitForSingleObject(end.h,4000);
            api.nvEncUnregisterAsyncEvent(enc,&ev);
            ok(status,L"finish");
        }
        while(received<sent) {
            auto& f=slots[received%ring];
            auto wait=WaitForSingleObject(f.ready.h,all||sent-received>=ring?4000:0);
            if(wait==WAIT_TIMEOUT&&!all&&sent-received<ring)break;
            if(wait!=WAIT_OBJECT_0)throw wstring(L"The GPU took too long. Try a lower frame rate.");
            NV_ENC_LOCK_BITSTREAM b{NV_ENC_LOCK_BITSTREAM_VER}; b.outputBitstream=f.bits;
            ok(api.nvEncLockBitstream(enc,&b),L"packet");
            auto next=received+1<sent?slots[(received+1)%ring].index:f.index+1;
            try {
                m.write(m.video,b.bitstreamBufferPtr,b.bitstreamSizeInBytes,f.index*units/fps,next*units/fps,b.pictureType==NV_ENC_PIC_TYPE_IDR);
            } catch(...) { api.nvEncUnlockBitstream(enc,f.bits); throw; }
            api.nvEncUnlockBitstream(enc,f.bits);
            api.nvEncUnmapInputResource(enc,f.mapped); f.mapped=nullptr;
            ++received;
        }
    }
};


struct Runtime {
    Runtime(bool sta=false) {
        check(CoInitializeEx(nullptr,sta?COINIT_APARTMENTTHREADED:COINIT_MULTITHREADED),L"Media runtime");
        check(MFStartup(MF_VERSION),L"Windows Media Foundation");
    }
    ~Runtime(){ MFShutdown(); CoUninitialize(); }
};

#include "replay_writer.h"

void record(const Spec& s, Job& job, const wstring& part) {
#ifdef CLIPFIN_QA
    if(!s.synthetic)
#endif
    if(s.gameMix&&(!s.game||!s.gamePid))throw wstring(L"Game window unavailable.");
    auto inFront=[&]{
        if(!s.game||gameWindow::focused(s))return true;
        job.focusLost=true;job.cancel=true;job.replay.freeze(false);
        return false;
    };
    if(!inFront()||job.cancel)return;
    if(s.gameMix&&(!s.audio||(!s.audioId.empty()&&s.audioId.front()!=L'r')))
        throw wstring(L"Replay needs a playback device.");
    Runtime runtime(s.audioId==L"asio");
    Desktop desktop; desktop.init(s);
    if(s.replaySeconds){
        // Leave headroom for the foreground game under contention.
        ComPtr<IDXGIDevice> dxgi;
        if(SUCCEEDED(desktop.device.As(&dxgi)))dxgi->SetGPUThreadPriority(-1);
    }
    if(s.game&&(job.cancel||!inFront()))return;
    Encoder enc; enc.init(desktop.device.Get(),s);
    Sound sound;
    std::unique_ptr<ReplayMix> mix;
    if(s.gameMix)mix=std::make_unique<ReplayMix>();
#ifdef CLIPFIN_QA
    if(s.synthetic)sound.state=&job;else
#endif
    if(s.audio)sound.init(s.audioId,job,false,0,s.gameMix);
    Movie movie;
    if(s.replaySeconds){
        job.replay.configure(s,enc.header,enc.rate,sound.hz);
        movie.rolling=&job.replay;movie.audio=1;
    }
    else movie.open(s,part,enc.header,enc.rate,sound.hz);
    Handle timer; timer.h=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    if(!timer.h)timer.h=CreateWaitableTimerW(nullptr,FALSE,nullptr);
    auto freq=frequency();
    for(int i=0;i<(s.game?120:24)&&!job.cancel&&!desktop.last&&inFront();i++)desktop.acquire(100);
    if(!inFront())return;
    if(job.cancel&&s.replaySeconds)return;
    if(!desktop.last)throw wstring(s.game?L"No game frames received.":L"No picture received. Check that the display is awake.");
#ifdef CLIPFIN_QA
    if(!s.synthetic)
#endif
    if(s.audio)sound.begin();
    i64 t0=qpc(); sound.origin=scaleTime(t0,freq,units);
    job.startTime=GetTickCount64(); job.started=true;
    i64 frame=0;
    try {
        do {
            i64 deadline=t0+frame*freq/s.fps, delay=deadline-qpc();
            if(delay>0){
                LARGE_INTEGER due; due.QuadPart=-std::max<i64>(1,delay*units/freq);
                if(timer.h&&SetWaitableTimer(timer.h,&due,0,nullptr,nullptr,FALSE))WaitForSingleObject(timer.h,25);
                else Sleep(DWORD(delay*1000/freq));
            }
            if((job.cancel&&(s.replaySeconds||frame))||!inFront())break;
            auto now=(qpc()-t0)*s.fps/freq;
            // Never slow down the clip if the GPU is overloaded.
            if(now>frame+3){ job.missed+=now-frame; frame=now; }
            if(!frame||desktop.acquire(1))job.changes++;
            if(s.game&&(job.cancel||!inFront()))break;
            enc.submit(desktop,frame);
            ++frame; ++job.count;
            enc.drain(movie,false);
            if(s.game&&(job.cancel||!inFront()))break;
            if(mix)mix->poll(movie,s,job,sound,frame*units/s.fps,false);
            else if(s.audio)sound.poll(movie,frame*units/s.fps,false);
            if(!s.replaySeconds&&frame%s.fps==0&&!hasSpace(part,256ull*1024*1024)) {
                job.warning=L"Stopped early to leave space for saving.";break;
            }
        }while(!job.cancel);
    } catch(const wstring& err) {job.warning=err;if(s.game)job.replay.freeze(false);}
    // Cut off all live inputs before waiting for the encoder or disk.
    if(s.replaySeconds){
        if(desktop.game)desktop.game->close();
        if(sound.client)sound.client->Stop();
        if(mix&&mix->voice&&mix->voice->client)mix->voice->client->Stop();
        job.micLive=false;
    }
    try {
        enc.drain(movie,true);
        if(mix)mix->poll(movie,s,job,sound,frame*units/s.fps,true);
        else if(s.audio)sound.poll(movie,frame*units/s.fps,true);
    }catch(const wstring& err){job.warning=err;}
    if(s.replaySeconds)return;
    check(movie.out->Finalize(),L"Saving recording");
    if(!enc.received)throw job.warning.empty()?wstring(L"No video frames were saved."):job.warning;
    if(s.audio&&!job.signal&&frame>s.fps*3&&job.warning.empty())job.warning=L"No audio signal detected. Play sound and check the meter or switch sources.";
    if(job.missed>0&&job.warning.empty())job.warning=fmt(L"GPU busy. Skipped %lld frames. Try a lower frame rate.",job.missed.load());
}
} // namespace

bool ReplayControl::request(bool retry){
    if(saving.exchange(true))return false;
    if(writer.joinable())writer.join();
    std::shared_ptr<ReplaySnapshot> clip;
    try{
        // Pin the eligible packets at F8, never during a later encoder drain.
        // Only references are copied. The writer crops audio to the last frame.
        {
            std::lock_guard guard(lock);
            if(retry)clip=std::move(failed);
            else if(!video.empty()){
                clip=std::make_shared<ReplaySnapshot>();
                clip->settings=settings;clip->header=header;clip->rate=rate;clip->hz=hz;
                clip->video.assign(video.begin(),video.end());
                for(auto& p:audio){
                    if(p->start>=video.back()->end)break;
                    clip->audio.push_back(p);
                }
                clip->version=version.load();
                clip->bytes=used;
                failed.reset();
            }
        }
        if(!clip){saving=false;return false;}
        writer=std::thread([this,clip]{
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
            ReplayResult r;
            try {writeReplay(*clip,r);}
            catch(const wstring& err){r.problem=err;}
            catch(...){r.problem=L"Couldn’t write replay.";}
            std::lock_guard guard(lock);
            if(!r.path.empty())savedVersion=clip->version;
            else failed=clip;
            results.push_back(std::move(r));
            saving=false;
        });
        return true;
    }catch(...){
        std::lock_guard guard(lock);
        if(retry)failed=clip;
        saving=false;
        return false;
    }
}

void capture(const Spec& s,Job& job) {
    struct Closed {Job& job; ~Closed(){job.micLive=false;job.sourcesClosed=true;}} closed{job};
    if(s.replaySeconds){
        try {record(s,job,{});}
        catch(const wstring& err){job.error=err;}
        catch(...){job.error=L"Instant replay stopped. Check available memory.";}
        return;
    }
    auto part=s.path+L".partial";
    bool freeName=GetFileAttributesW(part.c_str())==INVALID_FILE_ATTRIBUTES;
    try {
        if(!freeName)throw wstring(L"Recording name already in use.");
        if(!hasSpace(part,300ull*1024*1024))throw wstring(L"Free at least 300 MB on the recording drive.");
        record(s,job,part);
        if(!MoveFileW(part.c_str(),s.path.c_str()))throw wstring(L"Recording saved as .partial. Couldn’t rename it.");
        job.result=s.path;
    }catch(const wstring& err){ job.error=err; }
    catch(...){job.error=L"Recording failed. Check your graphics driver and free space.";}
    if(freeName && !job.count && !job.error.empty())DeleteFileW(part.c_str());
}







void checkSignal(const wstring& id,Job& job) {
    try{
        Runtime rt(id==L"asio"); Movie empty; Sound sound;sound.init(id,job,true);sound.begin();
        auto freq=frequency(),t0=qpc();sound.origin=scaleTime(t0,freq,units);
        job.started=true;
        while(!job.cancel) {
            Sleep(14);sound.poll(empty,scaleTime(qpc()-t0,freq,units),false);
        }
    }catch(const wstring& e){job.error=e;job.rate=-1;}
    catch(...){job.error=L"Audio unavailable.";job.rate=-1;}
}


#ifdef CLIPFIN_PREVIEW
// Compare just the center pixel over the fixed calibration patch. No screen
// images are read back to CPU memory or saved by this probe.
bool lightProbe(const Display& screen,int x,int y){
    Spec s{screen,screen.width,screen.height};
    Desktop d;d.init(s);
    for(int i=0;i<15;i++){d.acquire(16);Sleep(5);}
    if(!d.last)return false;
    D3D11_TEXTURE2D_DESC td{};d.last->GetDesc(&td);
    td.Width=td.Height=1;td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;
    td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> pixel;
    check(d.device->CreateTexture2D(&td,nullptr,&pixel),L"QA readback");
    UINT dx=UINT(x-screen.rect.left),dy=UINT(y-screen.rect.top);
    D3D11_BOX rect{dx,dy,0,dx+1,dy+1,1};
    d.ctx->CopySubresourceRegion(pixel.Get(),0,0,0,0,d.last.Get(),0,&rect);
    D3D11_MAPPED_SUBRESOURCE view{};
    check(d.ctx->Map(pixel.Get(),0,D3D11_MAP_READ,0,&view),L"QA map");
    auto rgba=(const unsigned short*)view.pData;
    auto bgra=(const unsigned char*)view.pData;
    bool white=td.Format==DXGI_FORMAT_R16G16B16A16_FLOAT?
        rgba[0]>0x3700&&abs(int(rgba[0])-rgba[1])<30&&abs(int(rgba[1])-rgba[2])<30:
        bgra[0]>226&&bgra[1]>226&&bgra[2]>226;
    d.ctx->Unmap(pixel.Get(),0);
    return white;
}
#endif
