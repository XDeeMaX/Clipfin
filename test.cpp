#include "common.h"
#include <cstdio>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#pragma comment(lib,"d3dcompiler.lib")
using Microsoft::WRL::ComPtr;
#include "fixture.h"
#include "feedback.h"
#include "game_rules.h"
void run(Spec s,int duration,Job& j) {
    RECT r=s.monitor.rect; int width=r.right-r.left, height=r.bottom-r.top;
    auto win=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",L"Clipfin calibration",WS_POPUP,
        r.left,r.top,width,height,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferDesc.Width=width;desc.BufferDesc.Height=height;
    desc.BufferDesc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.BufferCount=2;desc.SampleDesc.Count=1;
    desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.OutputWindow=win;desc.Windowed=TRUE;
    desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ComPtr<ID3D11Device> d; ComPtr<ID3D11DeviceContext> c; ComPtr<IDXGISwapChain> swap;
    check(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&desc,&swap,&d,nullptr,&c),L"Test device");
    ComPtr<ID3D11Texture2D> tex; swap->GetBuffer(0,IID_PPV_ARGS(&tex));
    ComPtr<ID3D11RenderTargetView> rt; d->CreateRenderTargetView(tex.Get(),nullptr,&rt);
    ComPtr<ID3DBlob> v,p; ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps;
    check(D3DCompile(program,strlen(program),nullptr,nullptr,nullptr,"vs","vs_5_0",0,0,&v,nullptr),L"Test vs");
    check(D3DCompile(program,strlen(program),nullptr,nullptr,nullptr,"ps","ps_5_0",0,0,&p,nullptr),L"Test ps");
    d->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs);
    d->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps);
    ComPtr<ID3D11Buffer> cb; D3D11_BUFFER_DESC bd{16,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER};
    d->CreateBuffer(&bd,nullptr,&cb);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->VSSetShader(vs.Get(),nullptr,0);c->PSSetShader(ps.Get(),nullptr,0);c->PSSetConstantBuffers(0,1,cb.GetAddressOf());
    D3D11_VIEWPORT vp{0,0,float(width),float(height),0,1};c->RSSetViewports(1,&vp);
    ShowWindow(win,SW_SHOWNOACTIVATE);
    ULONGLONG before=GetTickCount64(); std::atomic_bool done=false;
    std::thread worker;int i=0;
    while(!done && GetTickCount64()-before<duration+8000){
        MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE))DispatchMessageW(&msg);
        float data[]={float(i)/s.monitor.hz,float(i),float(width),float(height)};
        c->UpdateSubresource(cb.Get(),0,nullptr,data,0,0);
        c->OMSetRenderTargets(1,rt.GetAddressOf(),nullptr); c->Draw(3,0); swap->Present(1,0);i++;
        if(i==20)worker=std::thread([&]{capture(s,j);done=true;});
        if(j.started && GetTickCount64()-j.startTime>=duration)j.cancel=true;
    }
    j.cancel=true;
    if(worker.joinable())worker.join();
    DestroyWindow(win);
    wprintf(L"source=%d frames=%lld skipped=%lld presents=%lld\n",i,j.count.load(),j.missed.load(),j.changes.load());
}
int wmain(int argc,wchar_t** argv) {
    if(argc==2 && wstring(argv[1])==L"--offline"){
        using namespace gameRules;
        if(!recognized(L"cs2.exe",L"") || recognized(L"editor.exe",L"unitywndclass") ||
           recognized(L"browser.exe",L"") || !recorderName(L"OBS64.exe") ||
           recorderName(L"clipfin.exe"))return 1;
        for(bool ok:{true,false}){
            auto& cue=clipSound::wave(ok);
            if(cue.size()!=18764 || memcmp(cue.data(),"RIFF",4) || memcmp(cue.data()+8,"WAVE",4))return 1;
        }
        if(clipSound::wave(true)==clipSound::wave(false))return 1;
        puts("Game recognition, recorder detection and save cues passed.");
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto ds=displays();
    for(auto& d:ds)wprintf(L"%d %ls %ls %dx%d %d Hz HDR %d white %f\n",d.number,d.device.c_str(),d.name.c_str(),d.width,d.height,d.hz,d.hdr,d.white);
    if(argc<4)return 0;
    Job j;
    try {
        if(wstring(argv[1])==L"replay"){
            if(argc<9)return 2;
            Spec s{ds.at(0),_wtoi(argv[4]),_wtoi(argv[5]),_wtoi(argv[6]),_wtoi(argv[7])!=0,argv[2]};
            s.synthetic=true;
            // 2 = stereo playback, 3 = stereo + mic. All audio is generated.
            s.gameMix=_wtoi(argv[7])>=2;j.micWanted=_wtoi(argv[7])==3;
            s.replaySeconds=_wtoi(argv[3]);s.monitor.width=s.w;s.monitor.height=s.h;s.monitor.white=1;
            std::atomic_bool done=false;
            std::thread worker([&]{capture(s,j);done=true;});
            int index=8,saved=0;bool failed=false;
            auto start=GetTickCount64();
            while(!done && GetTickCount64()-start<ULONGLONG(_wtoi(argv[argc-1]))+15000){
                if(j.started && index<argc && GetTickCount64()-j.startTime>=ULONGLONG(_wtoi(argv[index]))){
                    bool accepted=j.replay.request();
                    wprintf(L"save @%d ms available=%d pool=%zu accepted=%d\n",_wtoi(argv[index]),j.replay.bufferedMs.load(),j.replay.bytes.load(),int(accepted));
                    if(!accepted||j.replay.request())failed=true;
                    ++index;fflush(stdout);
                }
                for(auto& c:j.replay.take()){
                    wprintf(L"saved %ds %s %s\n",c.seconds,c.path.c_str(),c.problem.c_str());
                    if(c.problem.size()||!lengthOf(c.path))failed=true;
                    else {++saved;j.result=c.path;}
                    fflush(stdout);
                }
                if(index==argc && saved==argc-8)break;
                Sleep(5);
            }
            j.cancel=true;worker.join();
            wprintf(L"frames=%lld missed=%lld saved=%d\n",j.count.load(),j.missed.load(),saved);
            if((failed||saved!=argc-8||!j.warning.empty())&&j.error.empty())j.error=L"Replay QA failed.";
        }else if(wstring(argv[1])==L"meter"){
            std::atomic<bool> done=false;
            std::thread m([&]{checkSignal(argv[2],j);done=true;});
            auto tick=GetTickCount64();while(!done&&GetTickCount64()-tick<(unsigned)_wtoi(argv[3]))Sleep(50);
            j.cancel=true; m.join();
            wprintf(L"rate %d signal %d\n",j.rate.load(),int(j.signal.load()));
        }else if(wstring(argv[1])==L"parts"||wstring(argv[1])==L"trim"){
            Export e{argv[2],0,_wtoi(argv[3])};
            if(wstring(argv[1])==L"parts")e.split=true;
            else {e.start=12500000;e.end=40000000;}
            compact(e,j);wprintf(L"%zu parts\n",j.outputs.size());
        }else if(wstring(argv[1])==L"export")compact({argv[2],argc>4?_wtoi(argv[4]):0,_wtoi(argv[3]),argc>5?_wtoi(argv[5]):0,argc>6},j);
        else {
            auto d=ds.at(_wtoi(argv[1])-1);
            Spec s{d,d.width,d.height,_wtoi(argv[2]),argc>5&&_wtoi(argv[5])!=0,uniquePath(argv[3])};
            if(argc>6){s.w=s.w*3/4; s.h=s.h*3/4;} if(argc>7)s.audioId=argv[7];
            run(s,argc>4?_wtoi(argv[4]):2000,j);
        }
    }catch(const wstring& e){j.error=e;}
    wprintf(L"result=%ls size=%llu warning=%ls error=%ls\n",j.result.c_str(),lengthOf(j.result),j.warning.c_str(),j.error.c_str());
    return j.error.empty()?0:1;
}





