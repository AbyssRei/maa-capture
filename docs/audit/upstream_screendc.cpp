// Fixed upstream ScreenDC source (with test-only image/log shims) versus the
// actual local Manager. --offscreen checks window repositioning side effects.
#define NOMINMAX
#include "maa-capture/ScreencapMgr.h"
#include "ScreenDCScreencap.h"
#include <windows.h>
#include <cstdio>
#include <string_view>

LRESULT CALLBACK fixture_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps{}; HDC dc=BeginPaint(hwnd,&ps);
        RECT top{0,0,100,40},bottom{0,40,100,80};
        HBRUSH red=CreateSolidBrush(RGB(255,0,0)), blue=CreateSolidBrush(RGB(0,0,255));
        FillRect(dc,&top,red); FillRect(dc,&bottom,blue); DeleteObject(red); DeleteObject(blue);
        EndPaint(hwnd,&ps); return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
void pump() {
    const auto end=GetTickCount64()+300;
    while(GetTickCount64()<end) {
        MSG msg{}; while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {TranslateMessage(&msg);DispatchMessageW(&msg);}
        Sleep(2);
    }
}
int main(int argc,char** argv) {
    if(argc>2 || (argc==2 && std::string_view(argv[1])!="--offscreen")) return 64;
    const bool offscreen=argc==2;
    const auto dpi=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    POINT zero{0,0}; const HMONITOR monitor=MonitorFromPoint(zero,MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{};info.cbSize=sizeof(info);
    if(!monitor || !GetMonitorInfoW(monitor,&info)) return 2;
    const int x=offscreen ? info.rcWork.right-30 : info.rcWork.left+60;
    const int y=info.rcWork.top+60;
    WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=fixture_proc;cls.lpszClassName=L"MwsScreenDcAudit";
    if(!RegisterClassW(&cls)) return 3;
    HWND hwnd=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,cls.lpszClassName,L"ScreenDC audit",WS_POPUP,x,y,100,80,nullptr,nullptr,cls.hInstance,nullptr);
    if(!hwnd) return 4;
    ShowWindow(hwnd,SW_SHOW);UpdateWindow(hwnd);pump();
    RECT before{},after_local{},after_upstream{};GetWindowRect(hwnd,&before);
    int result=0;
    {
        mws::ScreencapMgr manager({mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(hwnd),MAA_WS_PLATFORM_WINDOWS,GetCurrentProcessId()),mws::Method_ScreenDC});
        const bool connected=manager.connect();
        const auto local_error=manager.last_error();
        auto local=connected ? manager.screencap() : std::optional<mws::CaptureFrame>{};
        GetWindowRect(hwnd,&after_local);
        upstream_audit::ScreenDCScreencap upper(hwnd);
        auto upstream=upper.screencap();
        pump(); GetWindowRect(hwnd,&after_upstream);
        std::printf("offscreen=%d local_connect=%d local_error=%u upper_frame=%d local_moved=%d upper_moved=%d before=(%ld,%ld,%ld,%ld) after_upper=(%ld,%ld,%ld,%ld)\n",
            offscreen,connected,local_error.code,upstream.has_value(),!EqualRect(&before,&after_local),!EqualRect(&after_local,&after_upstream),
            before.left,before.top,before.right,before.bottom,after_upstream.left,after_upstream.top,after_upstream.right,after_upstream.bottom);
        if(offscreen) {
            if(connected || !EqualRect(&before,&after_local) || EqualRect(&after_local,&after_upstream)) result=5;
        } else if(!local || !upstream || local->image.cols!=100 || local->image.rows!=80 || upstream->cols!=100 || upstream->rows!=80) result=6;
        else {
            size_t different=0;
            for(int row=0;row<80;++row)for(int col=0;col<100;++col)for(int c=0;c<3;++c)
                different+=local->image.data[row*local->image.step+col*3+c]!=upstream->data[row*upstream->step+col*3+c];
            const auto* top=local->image.data+20*local->image.step+50*3;
            const auto* bottom=local->image.data+60*local->image.step+50*3;
            std::printf("differing_BGR_channels=%zu/24000 top=%u,%u,%u bottom=%u,%u,%u\n",different,top[0],top[1],top[2],bottom[0],bottom[1],bottom[2]);
            if(different || top[0]!=0 || top[1]!=0 || top[2]!=255 || bottom[0]!=255 || bottom[1]!=0 || bottom[2]!=0) result=7;
        }
        manager.inactive();
    }
    DestroyWindow(hwnd);UnregisterClassW(cls.lpszClassName,cls.hInstance);if(dpi)SetThreadDpiAwarenessContext(dpi);
    return result;
}
