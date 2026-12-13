// Fixed upstream FramePool source, using Mat/log/base/time shims, compared to
// the local Manager. Both capture an owned fixture window in the same process.
#define NOMINMAX
#include "maa-capture/ScreencapMgr.h"
#include "FramePoolScreencap.h"
#include "framepool_access.hpp"
#include <DispatcherQueue.h>
#include <windows.h>
#include <dwmapi.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.System.h>
#include <chrono>
#include <cstdio>
#include <limits>
#include <string_view>
#include <thread>

LRESULT CALLBACK fixture_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps{};HDC dc=BeginPaint(hwnd,&ps);RECT r{};GetClientRect(hwnd,&r);
        HBRUSH b=CreateSolidBrush(GetWindow(hwnd,GW_OWNER)?RGB(0,255,0):RGB(255,0,0));
        FillRect(dc,&r,b);DeleteObject(b);EndPaint(hwnd,&ps);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
int main(int argc,char** argv) {
    if(argc>2 || (argc==2 && std::string_view(argv[1])!="--popup" && std::string_view(argv[1])!="--static" && std::string_view(argv[1])!="--resize" && std::string_view(argv[1])!="--resize-cloak" && std::string_view(argv[1])!="--teardown" && std::string_view(argv[1])!="--timestamp" && std::string_view(argv[1])!="--no-dispatcher"))return 64;
    const bool popup_mode=argc==2 && std::string_view(argv[1])=="--popup";
    const bool static_mode=argc==2 && std::string_view(argv[1])=="--static";
    const bool resize_mode=argc==2 && (std::string_view(argv[1])=="--resize" || std::string_view(argv[1])=="--resize-cloak");
    const bool cloak_mode=argc==2 && std::string_view(argv[1])=="--resize-cloak";
    const bool teardown_mode=argc==2 && std::string_view(argv[1])=="--teardown";
    const bool timestamp_mode=argc==2 && std::string_view(argv[1])=="--timestamp";
    const bool no_dispatcher_mode=argc==2 && std::string_view(argv[1])=="--no-dispatcher";
    auto dpi=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    DispatcherQueueOptions opts{sizeof(opts),DQTYPE_THREAD_CURRENT,DQTAT_COM_NONE};
    ABI::Windows::System::IDispatcherQueueController* queue=nullptr;
    const HRESULT queue_result=no_dispatcher_mode ? S_OK : CreateDispatcherQueueController(opts,&queue);
    std::printf("dispatcher_created=%d dispatcher_result=0x%08lx\n",queue!=nullptr,static_cast<unsigned long>(queue_result));
    if(FAILED(queue_result))return 2;
    WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=fixture_proc;cls.lpszClassName=L"MwsFramePoolAudit";
    if(!RegisterClassW(&cls))return 3;
    HWND main=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,cls.lpszClassName,L"framepool audit",WS_POPUP,60,60,100,80,nullptr,nullptr,cls.hInstance,nullptr);
    if(!main)return 4;
    HWND popup=nullptr;
    if(popup_mode) {
        popup=CreateWindowExW(WS_EX_TOOLWINDOW,cls.lpszClassName,L"owned popup audit",WS_POPUP,90,80,40,30,main,nullptr,cls.hInstance,nullptr);
        if(!popup){DestroyWindow(main);return 5;}
    }
    ShowWindow(main,SW_SHOW);UpdateWindow(main);
    if(popup){ShowWindow(popup,SW_SHOW);SetForegroundWindow(popup);UpdateWindow(popup);}
    const bool supported=winrt::Windows::Foundation::Metadata::ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession",L"IncludeSecondaryWindows");
    std::printf("popup_mode=%d property_present=%d\n",popup_mode,supported);std::fflush(stdout);
    int result=0;
    {
        std::jthread pulse([&](std::stop_token stop){unsigned n=0;while(!stop.stop_requested()){
            HDC dc=GetDC(main);if(dc){SetPixel(dc,0,0,RGB((++n)%255,0,0));ReleaseDC(main,dc);}
            std::this_thread::sleep_for(std::chrono::milliseconds(16));}});
        mws::ScreencapMgr manager({mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(main),MAA_WS_PLATFORM_WINDOWS,GetCurrentProcessId()),mws::Method_FramePool});
        const bool connected=manager.connect();auto local=connected?manager.screencap():std::optional<mws::CaptureFrame>{};
        std::printf("local_connect=%d local_frame=%d error=%u\n",connected,local.has_value(),manager.last_error().code);std::fflush(stdout);
        std::printf("dispatcher_current_before_upstream=%d\n",bool(winrt::Windows::System::DispatcherQueue::GetForCurrentThread()));std::fflush(stdout);
        upstream_audit::FramePoolScreencap upper(main);
        const auto initial_conversions=cv::audit_conversion_count.load();
        auto upstream=upper.screencap();
        const auto converted_first=cv::audit_conversion_count.load()-initial_conversions;
        std::printf("upstream_source_frame=%d initial_conversions=%llu\n",upstream.has_value(),converted_first);std::fflush(stdout);
        if(!local || !upstream || converted_first!=1 || local->image.cols!=100 || local->image.rows!=80 || upstream->cols!=100 || upstream->rows!=80)result=6;
        else {
            const auto* a=local->image.data+30*local->image.step+50*3;
            const auto* b=upstream->data+30*upstream->step+50*3;
            HDC screen=GetDC(nullptr);const COLORREF visible=screen?GetPixel(screen,110,90):CLR_INVALID;if(screen)ReleaseDC(nullptr,screen);
            size_t different=0;for(int y=0;y<80;++y)for(int x=0;x<100;++x){if(y==0 && x==0)continue;for(int c=0;c<3;++c)different+=local->image.data[y*local->image.step+x*3+c]!=upstream->data[y*upstream->step+x*3+c];}
            std::printf("local_center_bgr=%u,%u,%u upstream_center_bgr=%u,%u,%u screen_rgb=%u,%u,%u screen_valid=%d differing_BGR=%zu/23997\n",
                a[0],a[1],a[2],b[0],b[1],b[2],GetRValue(visible),GetGValue(visible),GetBValue(visible),visible!=CLR_INVALID,different);
            if(!popup_mode && (different || a[0]!=0 || a[1]!=0 || a[2]!=255))result=7;
        }
        if(teardown_mode && local && upstream) {
            const auto cache=member(audit_access::Cache{});
            const auto device=member(audit_access::Device{});
            const auto context=member(audit_access::Context{});
            const auto swap=member(audit_access::Swap{});
            const bool cache_before=!(upper.*cache).empty(), device_before=bool(upper.*device);
            (upper.*member(audit_access::Uninit{}))();
            const bool cache_after=!(upper.*cache).empty(), device_after=bool(upper.*device);
            const bool context_after=bool(upper.*context), swap_after=bool(upper.*swap);
            std::printf("upper_cache_before=%d cache_after=%d device_before=%d device_after=%d context_after=%d swap_after=%d cache_size=%dx%d\n",
                cache_before,cache_after,device_before,device_after,context_after,swap_after,(upper.*cache).cols,(upper.*cache).rows);
            if(!cache_before || !cache_after || !device_before || !device_after || !context_after || !swap_after)result=9;
            mws::FramePoolScreencap local_backend(mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(main),MAA_WS_PLATFORM_WINDOWS,GetCurrentProcessId()));
            const auto direct_frame=local_backend.screencap();
            const auto local_device=member(audit_access::LocalDevice{});
            const auto local_context=member(audit_access::LocalContext{});
            const bool local_device_before=bool(local_backend.*local_device),local_context_before=bool(local_backend.*local_context);
            local_backend.inactive();
            const bool local_device_after=bool(local_backend.*local_device),local_context_after=bool(local_backend.*local_context);
            std::printf("local_direct_frame=%d local_device_before=%d local_device_after=%d local_context_before=%d local_context_after=%d\n",
                direct_frame.has_value(),local_device_before,local_device_after,local_context_before,local_context_after);
            if(!direct_frame || !local_device_before || local_device_after || !local_context_before || local_context_after)result=10;
        }
        if(timestamp_mode && local && upstream) {
            mws::FramePoolScreencap local_backend(mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(main),MAA_WS_PLATFORM_WINDOWS,GetCurrentProcessId()));
            auto initial=local_backend.screencap();
            const auto time_member=member(audit_access::LocalNativeTime{});
            const auto initial_time=local_backend.*time_member;
            // No cache worker refresh is enabled. The previous call has returned;
            // force the next real native timestamp to be <= the stored value.
            local_backend.*time_member=std::numeric_limits<int64_t>::max();
            auto rejected=local_backend.screencap();
            const auto rejection=local_backend.last_error();
            auto upper_after=upper.screencap();
            local_backend.*time_member=0;
            auto recovered=local_backend.screencap();
            std::printf("timestamp_initial_frame=%d initial_positive=%d injected_max rejected_frame=%d error=%u message=%s upstream_frame=%d recovered_frame=%d\n",
                initial.has_value(),initial_time>0,rejected.has_value(),rejection.code,rejection.message,upper_after.has_value(),recovered.has_value());
            if(!initial || initial_time<=0 || rejected || rejection.code!=MAA_WS_TIMEOUT ||
               std::string_view(rejection.message)!="FramePool had no newer native sample" || !upper_after || !recovered)result=11;
            local_backend.inactive();
        }
        if(resize_mode && local && upstream) {
            pulse.request_stop();pulse.join();Sleep(300);
            if(!SetWindowPos(main,nullptr,0,0,120,90,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE))result=8;
            else {
                UpdateWindow(main);
                if(cloak_mode) {
                    BOOL cloak=TRUE;const auto hr=DwmSetWindowAttribute(main,DWMWA_CLOAK,&cloak,sizeof(cloak));
                    DWORD state=0;const auto read_hr=DwmGetWindowAttribute(main,DWMWA_CLOAKED,&state,sizeof(state));
                    std::printf("cloak_set=0x%08lx cloak_query=0x%08lx cloak_state=%lu visible=%d\n",
                        static_cast<unsigned long>(hr),static_cast<unsigned long>(read_hr),state,IsWindowVisible(main));
                }
                Sleep(300);
                RECT current{};GetClientRect(main,&current);
                const auto before=cv::audit_conversion_count.load();
                auto start=std::chrono::steady_clock::now();
                auto upper_after=upper.screencap();
                const auto upper_ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
                const auto converted=cv::audit_conversion_count.load()-before;
                start=std::chrono::steady_clock::now();
                auto local_after=manager.screencap();
                const auto local_ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
                std::printf("resize_client=%ldx%ld upper_frame=%d upper_size=%dx%d upper_wait_ms=%lld conversions=%llu local_frame=%d local_size=%dx%d local_wait_ms=%lld local_error=%u\n",
                    current.right-current.left,current.bottom-current.top,upper_after.has_value(),upper_after?upper_after->cols:0,upper_after?upper_after->rows:0,
                    upper_ms,converted,local_after.has_value(),local_after?local_after->image.cols:0,local_after?local_after->image.rows:0,local_ms,manager.last_error().code);
            }
        }
        if(static_mode && local && upstream) {
            pulse.request_stop();pulse.join();Sleep(300);
            const auto conversions_before=cv::audit_conversion_count.load();
            auto start=std::chrono::steady_clock::now();
            auto upper_again=upper.screencap();
            const auto upper_ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
            const auto new_conversions=cv::audit_conversion_count.load()-conversions_before;
            size_t changed=0;
            if(upper_again && upper_again->cols==upstream->cols && upper_again->rows==upstream->rows) {
                for(int y=0;y<upstream->rows;++y)for(int x=0;x<upstream->cols;++x){
                    if(y==0 && x==0)continue;
                    for(int c=0;c<3;++c)changed+=upstream->data[y*upstream->step+x*3+c]!=upper_again->data[y*upper_again->step+x*3+c];
                }
            }
            std::printf("static_upper_frame=%d upper_wait_ms=%lld new_conversions=%llu stable_channels_changed=%zu\n",
                upper_again.has_value(),upper_ms,new_conversions,changed);
            for(int attempt=0;attempt<3;++attempt) {
                start=std::chrono::steady_clock::now();
                auto local_again=manager.screencap();
                const auto local_ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
                std::printf("static_local_attempt=%d frame=%d wait_ms=%lld error=%u\n",attempt+1,local_again.has_value(),local_ms,manager.last_error().code);
                if(!local_again)break;
            }
        }
        if(cloak_mode) { BOOL cloak=FALSE;DwmSetWindowAttribute(main,DWMWA_CLOAK,&cloak,sizeof(cloak)); }
        manager.inactive();pulse.request_stop();
    }
    if(popup)DestroyWindow(popup);DestroyWindow(main);UnregisterClassW(cls.lpszClassName,cls.hInstance);
    if(queue)queue->Release();winrt::uninit_apartment();if(dpi)SetThreadDpiAwarenessContext(dpi);return result;
}
