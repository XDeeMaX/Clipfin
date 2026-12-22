#pragma once
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <d3d11_4.h>

namespace gameWindow {
namespace gc=winrt::Windows::Graphics::Capture;
namespace dx=winrt::Windows::Graphics::DirectX;

// Bind once to a particular HWND + process. Losing it can never select a monitor.
inline bool focused(const Spec& s){
    DWORD pid=0;
    return s.game && s.gamePid && GetForegroundWindow()==s.game &&
        GetWindowThreadProcessId(s.game,&pid) && pid==s.gamePid &&
        IsWindowVisible(s.game)&&!IsIconic(s.game);
}
struct Source {
    gc::GraphicsCaptureItem item{nullptr};
    gc::Direct3D11CaptureFramePool pool{nullptr};
    gc::GraphicsCaptureSession session{nullptr};
    std::shared_ptr<std::atomic_bool> closed=std::make_shared<std::atomic_bool>(false);
    dx::Direct3D11::IDirect3DDevice gpu{nullptr};
    dx::DirectXPixelFormat format{};
    winrt::Windows::Graphics::SizeInt32 size{};
    ~Source(){close();}
    void close()noexcept{
        try{if(session)session.Close();}catch(...){}
        try{if(pool)pool.Close();}catch(...){}
        session=nullptr;pool=nullptr;item=nullptr;gpu=nullptr;
    }
    void open(const Spec& s,ID3D11Device* device){
        if(!focused(s))throw wstring(L"Game is no longer in front.");
        try{
            if(!gc::GraphicsCaptureSession::IsSupported())throw wstring(L"Window capture unavailable.");
            auto factory=winrt::get_activation_factory<gc::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
            winrt::check_hresult(factory->CreateForWindow(s.game,winrt::guid_of<gc::GraphicsCaptureItem>(),winrt::put_abi(item)));
            item.Closed([flag=closed](auto&&,auto&&){*flag=true;});
            size=item.Size();
            if(size.Width<1||size.Height<1)throw wstring(L"Game window is minimized.");
            // The free-threaded pool and the encoder use the same device.
            ComPtr<ID3D11Multithread> lock;
            if(SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&lock))))lock->SetMultithreadProtected(TRUE);
            winrt::com_ptr<IDXGIDevice> dxgi;
            winrt::check_hresult(device->QueryInterface(IID_PPV_ARGS(dxgi.put())));
            winrt::com_ptr<IInspectable> d;
            winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(),d.put()));
            gpu=d.as<dx::Direct3D11::IDirect3DDevice>();
            format=s.monitor.hdr?dx::DirectXPixelFormat::R16G16B16A16Float:dx::DirectXPixelFormat::B8G8R8A8UIntNormalized;
            pool=gc::Direct3D11CaptureFramePool::CreateFreeThreaded(gpu,format,2,size);
            session=pool.CreateCaptureSession(item);
            session.IsCursorCaptureEnabled(false);
            if(!focused(s))throw wstring(L"Game is no longer in front.");
            session.StartCapture();
        }catch(const winrt::hresult_error&){throw wstring(L"Cannot isolate the game window.");}
    }

    bool next(ID3D11Device* device,ID3D11DeviceContext* ctx,ComPtr<ID3D11Texture2D>& last,
              ComPtr<ID3D11ShaderResourceView>& image){
        try{
            if(*closed)throw wstring(L"Game window closed.");
            auto frame=pool.TryGetNextFrame();
            if(!frame)return false;
            if(auto newer=pool.TryGetNextFrame()){frame.Close();frame=std::move(newer);}
            auto actual=frame.ContentSize();
            if(actual.Width<=0||actual.Height<=0)throw wstring(L"Game window unavailable.");
            if(actual.Width!=size.Width||actual.Height!=size.Height){
                frame.Close();size=actual;
                pool.Recreate(gpu,format,2,size);
                return false;
            }
            auto surface=frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
            ComPtr<ID3D11Texture2D> tex;
            winrt::check_hresult(surface->GetInterface(IID_PPV_ARGS(&tex)));
            D3D11_TEXTURE2D_DESC desc{},prior{};
            tex->GetDesc(&desc);
            if(last)last->GetDesc(&prior);
            if(!last||desc.Width!=prior.Width||desc.Height!=prior.Height||desc.Format!=prior.Format){
                desc.MiscFlags=0;desc.Usage=D3D11_USAGE_DEFAULT;
                desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;desc.CPUAccessFlags=0;
                check(device->CreateTexture2D(&desc,nullptr,last.ReleaseAndGetAddressOf()),L"Game texture");
                check(device->CreateShaderResourceView(last.Get(),nullptr,image.ReleaseAndGetAddressOf()),L"Game view");
            }
            ctx->CopyResource(last.Get(),tex.Get());
            frame.Close();
            return true;
        }catch(const winrt::hresult_error&){throw wstring(L"Lost the game window.");}
    }
};
}
