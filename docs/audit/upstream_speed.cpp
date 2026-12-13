// Exact upstream speed_test body (extracted after hash validation) with the two
// unmodified upstream DXGI source files and minimal Mat/base/logger shims.
#define NOMINMAX
#include "audit_manager.hpp"
#include "DesktopDupScreencap.h"
#include "DesktopDupWindowScreencap.h"
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
#include <string_view>
#include <unordered_map>

LRESULT CALLBACK fixture_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_PAINT){PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);RECT r{0,0,100,80};HBRUSH b=CreateSolidBrush(RGB(255,0,0));FillRect(dc,&r,b);DeleteObject(b);EndPaint(hwnd,&ps);return 0;}
    return DefWindowProcW(hwnd,msg,wp,lp);
}
struct Traced final : upstream_audit::ScreencapBase {
    const char* name; std::shared_ptr<upstream_audit::ScreencapBase> inner; int calls=0,successes=0;
    Traced(const char* n,std::shared_ptr<upstream_audit::ScreencapBase> p):name(n),inner(std::move(p)){}
    std::optional<cv::Mat> screencap() override {
        ++calls;auto frame=inner->screencap();successes+=frame.has_value();
        std::printf("candidate=%s call=%d success=%d\n",name,calls,frame.has_value());std::fflush(stdout);return frame;
    }
};
struct Timed final : upstream_audit::ScreencapBase {
    std::chrono::microseconds delay{0};
    std::chrono::nanoseconds measured{0};
    int calls=0;
    cv::Mat frame{1,1,CV_8UC4};
    std::optional<cv::Mat> screencap() override {
        ++calls;
        const auto start=std::chrono::steady_clock::now();
        while(std::chrono::steady_clock::now()-start < delay) {}
        measured=std::chrono::steady_clock::now()-start;
        return frame;
    }
};
int test_tie() {
    using M=upstream_audit::Win32ControlUnitMgr::ScreencapMethod;
    auto a=std::make_shared<Timed>(),b=std::make_shared<Timed>();
    std::unordered_map<M,std::shared_ptr<upstream_audit::ScreencapBase>> units;
    units.emplace(M::GDI,a);units.emplace(M::PrintWindow,b);
    auto first=std::static_pointer_cast<Timed>(units.begin()->second);
    auto second=first==a?b:a;
    first->delay=std::chrono::microseconds(600);
    second->delay=std::chrono::microseconds(100);
    upstream_audit::Win32ControlUnitMgr manager;
    const auto selected=manager.speed_test(units);
    std::printf("first_ns=%lld second_ns=%lld selected_first=%d first_calls=%d second_calls=%d\n",
       first->measured.count(),second->measured.count(),selected==first,first->calls,second->calls);
    if(first->measured>=std::chrono::milliseconds(1) || second->measured>=std::chrono::milliseconds(1))return 6;
    if(first->measured<=second->measured || selected!=first || first->calls!=2 || second->calls!=2)return 7;
    return 0;
}
int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--tie")return test_tie();
    if(argc!=1)return 64;
    auto dpi=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    POINT zero{0,0};auto mon=MonitorFromPoint(zero,MONITOR_DEFAULTTOPRIMARY);MONITORINFO mi{};mi.cbSize=sizeof(mi);if(!mon||!GetMonitorInfoW(mon,&mi))return 2;
    WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=fixture_proc;cls.lpszClassName=L"MwsUpperSpeedAudit";
    if(!RegisterClassW(&cls))return 3;
    HWND hwnd=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,cls.lpszClassName,L"upstream speed audit",WS_POPUP,mi.rcWork.left+60,mi.rcWork.top+60,100,80,nullptr,nullptr,cls.hInstance,nullptr);
    if(!hwnd)return 4;
    ShowWindow(hwnd,SW_SHOW);UpdateWindow(hwnd);
    int result=0;
    {
        std::jthread pulse([&](std::stop_token stop){unsigned n=0;while(!stop.stop_requested()){auto dc=GetDC(hwnd);if(dc){SetPixel(dc,0,0,RGB((++n)%255,0,0));ReleaseDC(hwnd,dc);}std::this_thread::sleep_for(std::chrono::milliseconds(16));}});
        using M=upstream_audit::Win32ControlUnitMgr::ScreencapMethod;
        auto full=std::make_shared<Traced>("full",std::make_shared<upstream_audit::DesktopDupScreencap>(hwnd));
        auto window=std::make_shared<Traced>("window",std::make_shared<upstream_audit::DesktopDupWindowScreencap>(hwnd));
        std::unordered_map<M,std::shared_ptr<upstream_audit::ScreencapBase>> units;
        units.emplace(M::DXGI_DesktopDup,full);units.emplace(M::DXGI_DesktopDup_Window,window);
        upstream_audit::Win32ControlUnitMgr manager;
        const auto selected=manager.speed_test(units);
        std::printf("selected=%s full_calls=%d full_successes=%d window_calls=%d window_successes=%d\n",
          selected==full?"full":selected==window?"window":"none",full->calls,full->successes,window->calls,window->successes);
        if(!selected || full->calls!=2 || window->calls!=2 || (full->successes>0 && window->successes>0))result=5;
        pulse.request_stop();
    }
    DestroyWindow(hwnd);UnregisterClassW(cls.lpszClassName,cls.hInstance);if(dpi)SetThreadDpiAwarenessContext(dpi);return result;
}
