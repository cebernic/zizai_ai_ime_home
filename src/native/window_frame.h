#pragma once
#include <d3d11.h>
#include <dwmapi.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#pragma comment(lib,"d3d11.lib")
#pragma comment(lib,"dwmapi.lib")

namespace zizai {
// Some composited windows return a successful BitBlt full of one colour.
// Sample across the client, not just the potentially empty text line.
inline bool flatFrame(const BYTE* bytes,int width,int height){
    if(width<1||height<1)return true;
    int different=0;
    for(int y=0;y<height;y+=3)for(int x=0;x<width;x+=3){
        const BYTE* p=bytes+4*(width*y+x);
        if((std::abs(p[0]-bytes[0])+std::abs(p[1]-bytes[1])+std::abs(p[2]-bytes[2]))>15&&++different>=12)
            return false;
    }
    return true;
}

inline bool capturePermitted(HWND window){
    DWORD pid=0,affinity=0;
    return GetWindowThreadProcessId(window,&pid)&&pid==GetCurrentProcessId()&&
        (!GetWindowDisplayAffinity(window,&affinity)||affinity==WDA_NONE);
}

enum class ClientFrame { Failed, Blank, Copied, Rendered };

// Read only a client crop from our own foreground window. PrintWindow
// is synchronous, so this must stay on the capture worker. Render at the
// real client size: some hosts reset the DC origin when painting WM_PRINT.
template<class Active>
ClientFrame clientFrame(HWND window,RECT crop,BYTE* bytes,Active active,bool render){
    RECT client{};
    if(!active()||!capturePermitted(window)||!GetClientRect(window,&client)||
       IsRectEmpty(&crop)||crop.left<0||crop.top<0||crop.right>client.right||
       crop.bottom>client.bottom||(render&&IsHungAppWindow(window)))return ClientFrame::Failed;
    int width=crop.right-crop.left,height=crop.bottom-crop.top;
    int w=render?client.right:width,h=render?client.bottom:height;
    if(w>8192||h>8192||w*h>20000000)return ClientFrame::Failed;
    HDC src=render?nullptr:GetDCEx(window,nullptr,DCX_CACHE|DCX_CLIPSIBLINGS);
    if(!render&&!src)return ClientFrame::Failed;
    HDC dst=CreateCompatibleDC(src);
    BITMAPINFO bi{};
    bi.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
    void* pixels=nullptr;
    HBITMAP bmp=dst?CreateDIBSection(dst,&bi,DIB_RGB_COLORS,&pixels,nullptr,0):nullptr;
    auto old=bmp?SelectObject(dst,bmp):nullptr;
    bool ok=false;
    if(old&&old!=HGDI_ERROR){
        memset(pixels,0,4*w*h);
        if(active()&&capturePermitted(window)){
            ok=render?PrintWindow(window,dst,PW_CLIENTONLY|PW_RENDERFULLCONTENT):
                BitBlt(dst,0,0,width,height,src,crop.left,crop.top,SRCCOPY);
            GdiFlush();
        }
        if(ok){
            auto first=static_cast<const BYTE*>(pixels)+(render?4*(crop.top*w+crop.left):0);
            for(int y=0;y<height;++y)memcpy(bytes+4*y*width,first+4*y*w,4*width);
        }
        SelectObject(dst,old);
    }
    if(bmp)DeleteObject(bmp);
    if(dst)DeleteDC(dst);
    if(src)ReleaseDC(window,src);
    if(!ok||!active()||!capturePermitted(window))return ClientFrame::Failed;
    if(flatFrame(bytes,width,height))return ClientFrame::Blank;
    return render?ClientFrame::Rendered:ClientFrame::Copied;
}

struct CaptureDevice {
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> context;
};

// One frame of this HWND only. Retain the OS capture indicator and copy
// only the requested client rectangle back from the GPU. Never fall back
// to monitor capture. All calls run on the background MTA.
template<class Active>
bool compositorFrame(HWND window,POINT screen,int width,int height,BYTE* bytes,Active active,CaptureDevice* shared=nullptr) noexcept try{
    namespace cap=winrt::Windows::Graphics::Capture;
    namespace dx=winrt::Windows::Graphics::DirectX;
    if(!active()||!capturePermitted(window)||!cap::GraphicsCaptureSession::IsSupported())return false;
    auto factory=winrt::get_activation_factory<cap::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
    cap::GraphicsCaptureItem item{nullptr};
    winrt::check_hresult(factory->CreateForWindow(window,winrt::guid_of<cap::GraphicsCaptureItem>(),winrt::put_abi(item)));
    auto size=item.Size();
    if(size.Width<width||size.Height<height||size.Width>8192||size.Height>8192)return false;
    RECT frame{},outer{};
    if(!GetWindowRect(window,&outer))return false;
    if(FAILED(DwmGetWindowAttribute(window,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame)))||
       (frame.right-frame.left!=size.Width||frame.bottom-frame.top!=size.Height))frame=outer;
    if(std::abs(frame.right-frame.left-size.Width)>2||std::abs(frame.bottom-frame.top-size.Height)>2)return false;
    int x=screen.x-frame.left,y=screen.y-frame.top;
    if(x<0||y<0||x+width>size.Width||y+height>size.Height)return false;
    CaptureDevice local;
    auto& resources=shared?*shared:local;
    auto& device=resources.device;
    auto& context=resources.context;
    if(!device||FAILED(device->GetDeviceRemovedReason())){
        context=nullptr;device=nullptr;
        winrt::check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,context.put()));
    }
    winrt::com_ptr<IInspectable> inspect;
    winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(),inspect.put()));
    auto d3d=inspect.as<dx::Direct3D11::IDirect3DDevice>();
    auto pool=cap::Direct3D11CaptureFramePool::CreateFreeThreaded(d3d,dx::DirectXPixelFormat::B8G8R8A8UIntNormalized,1,size);
    auto session=pool.CreateCaptureSession(item);
    if(auto v=session.try_as<cap::IGraphicsCaptureSession2>())v.IsCursorCaptureEnabled(false);
    if(!active()){session.Close();pool.Close();return false;}
    session.StartCapture();
    cap::Direct3D11CaptureFrame one{nullptr};
    auto until=GetTickCount64()+350;
    while(active()&&GetTickCount64()<until){
        one=pool.TryGetNextFrame();
        if(one)break;
        Sleep(5);
    }
    session.Close();
    if(!one||!active()||one.ContentSize().Width!=size.Width||one.ContentSize().Height!=size.Height){
        pool.Close();return false;
    }
    auto access=one.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
    winrt::com_ptr<ID3D11Texture2D> input,staging;
    winrt::check_hresult(access->GetInterface(IID_PPV_ARGS(input.put())));
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=width;desc.Height=height;desc.MipLevels=1;desc.ArraySize=1;
    desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
    desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    winrt::check_hresult(device->CreateTexture2D(&desc,nullptr,staging.put()));
    D3D11_BOX crop{UINT(x),UINT(y),0,UINT(x+width),UINT(y+height),1};
    context->CopySubresourceRegion(staging.get(),0,0,0,0,input.get(),0,&crop);
    one.Close();pool.Close();
    D3D11_MAPPED_SUBRESOURCE mapped{};
    winrt::check_hresult(context->Map(staging.get(),0,D3D11_MAP_READ,0,&mapped));
    for(int j=0;j<height;j++)memcpy(bytes+4*width*j,static_cast<const BYTE*>(mapped.pData)+j*mapped.RowPitch,4*width);
    context->Unmap(staging.get(),0);
    return active()&&!flatFrame(bytes,width,height);
}catch(...){return false;}
}

