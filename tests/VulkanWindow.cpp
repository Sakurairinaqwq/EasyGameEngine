#include <EGE/Vulkan.h>
#include <iostream>
#include <memory>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>

int wmain() try {
    constexpr wchar_t className[]=L"EGEVulkanWindowTest";
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=className;
    wc.lpfnWndProc=DefWindowProcW;
    if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)
        throw std::runtime_error("RegisterClassW");
    HWND hwnd=CreateWindowExW(0,className,L"EGE Vulkan presentation test",WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,240,180,nullptr,nullptr,wc.hInstance,nullptr);
    if(!hwnd) throw std::runtime_error("CreateWindowExW");
    ShowWindow(hwnd,SW_SHOW);
    UpdateWindow(hwnd);
    std::cerr<<"window created\n";
    EGE::GraphicCanvas canvas(64,48);
    auto presenter=std::make_unique<EGE::VulkanPresenter>(hwnd,64,48);
    std::cerr<<"Vulkan presenter initialized\n";
    for(int frame=0;frame<12;++frame) {
        canvas.Clear(0xff203040u+unsigned(frame)*0x00010101u);
        canvas.FillRect(frame,frame,16,12,0xffed2451);
        presenter->Present(canvas);
        if(frame==2 && !SetWindowPos(hwnd,nullptr,0,0,340,240,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE))
            throw std::runtime_error("resize failed");
        if(frame==6) {ShowWindow(hwnd,SW_MINIMIZE);presenter->Present(canvas);ShowWindow(hwnd,SW_RESTORE);}
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(8);
    }
    std::cout<<canvas.DeviceName()<<" frames="<<presenter->FramesPresented()<<" swapchains="<<presenter->SwapchainGeneration()
             <<" readbacks="<<canvas.Stats().readbacks<<" draws="<<canvas.Stats().drawCalls<<'\n';
    if(presenter->FramesPresented()<10 || presenter->SwapchainGeneration()<2 || canvas.Stats().readbacks || canvas.Stats().drawCalls<10)
        throw std::runtime_error("incomplete Vulkan presentation or unexpected CPU readback");
    presenter.reset();
    DestroyWindow(hwnd);
    UnregisterClassW(className,wc.hInstance);
    std::cout<<"Vulkan Win32 swapchain present/resize passed\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Vulkan window test: "<<e.what()<<'\n';
    return 1;
}
#else
int main() {return 77;}
#endif
