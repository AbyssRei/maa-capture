// Runs unmodified fixed upstream DXGI source with Mat/log/base shims in a
// separate process. The upstream source reads a Mat view after Unmap: this
// isolated probe can fail or crash depending on the graphics driver.
#define NOMINMAX
#include "maa-capture/ScreencapMgr.h"
#include "DesktopDupScreencap.h"
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <thread>
#include <string_view>

LRESULT CALLBACK fixture_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);
        RECT top{0,0,100,40},bottom{0,40,100,80};
        auto red=CreateSolidBrush(RGB(255,0,0)),blue=CreateSolidBrush(RGB(0,0,255));
        FillRect(dc,&top,red);FillRect(dc,&bottom,blue);DeleteObject(red);DeleteObject(blue);EndPaint(hwnd,&ps);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
class DiagnosticUpper : public upstream_audit::DesktopDupScreencap {
public:
    using DesktopDupScreencap::DesktopDupScreencap;
    void report_adapters() const {
        if (!d3d_device_ || !dxgi_adapter_) { std::printf("adapter_probe_unavailable\n"); return; }
        IDXGIDevice* device=nullptr;
        IDXGIAdapter* adapter=nullptr;
        if (FAILED(d3d_device_->QueryInterface(__uuidof(IDXGIDevice),reinterpret_cast<void**>(&device))) || !device) {
            std::printf("device_adapter_query_failed\n"); return;
        }
        const HRESULT hr=device->GetAdapter(&adapter);
        device->Release();
        if (FAILED(hr) || !adapter) { std::printf("device_adapter_get_failed=%ld\n",hr); return; }
        DXGI_ADAPTER_DESC first{},second{};
        const HRESULT a=adapter->GetDesc(&first),b=dxgi_adapter_->GetDesc(&second);
        adapter->Release();
        if (FAILED(a) || FAILED(b)) { std::printf("adapter_description_failed\n"); return; }
        const bool same=first.AdapterLuid.HighPart==second.AdapterLuid.HighPart && first.AdapterLuid.LowPart==second.AdapterLuid.LowPart;
        std::printf("device_and_output_adapter_same=%d device_luid=%08lx:%08lx output_luid=%08lx:%08lx\n",same,
            static_cast<unsigned long>(first.AdapterLuid.HighPart),first.AdapterLuid.LowPart,
            static_cast<unsigned long>(second.AdapterLuid.HighPart),second.AdapterLuid.LowPart);
    }
};
int main(int argc,char** argv) {
    if(argc>2 || (argc==2 && std::string_view(argv[1])!="--overlap" && std::string_view(argv[1])!="--local-overlap"))return 64;
    const bool overlap=argc==2 && std::string_view(argv[1])=="--overlap";
    const bool local_overlap=argc==2 && std::string_view(argv[1])=="--local-overlap";
    std::printf("simultaneous_duplication=%d local_overlap=%d\n",overlap,local_overlap);
    auto dpi=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    POINT zero{0,0};auto monitor=MonitorFromPoint(zero,MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{};info.cbSize=sizeof(info);if(!monitor || !GetMonitorInfoW(monitor,&info))return 2;
    MaaWSError error{};auto snapshot=mws::MonitorSnapshot::create(error);if(!snapshot)return 3;
    const MaaWSMonitorInfo* selected=nullptr;
    for(const auto& m:snapshot->items) if(m.native_id==reinterpret_cast<uintptr_t>(monitor))selected=&m;
    if(!selected)return 4;
    WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=fixture_proc;cls.lpszClassName=L"MwsDxgiAudit";
    if(!RegisterClassW(&cls))return 5;
    const int x=info.rcMonitor.left+60,y=info.rcMonitor.top+60;
    HWND hwnd=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,cls.lpszClassName,L"DXGI audit",WS_POPUP,x,y,100,80,nullptr,nullptr,cls.hInstance,nullptr);
    if(!hwnd)return 6;
    ShowWindow(hwnd,SW_SHOWNOACTIVATE);UpdateWindow(hwnd);
    int result=0;
    {
        std::jthread pulse([&](std::stop_token stop) {
            unsigned n=0;
            while(!stop.stop_requested()) {
                HDC dc=GetDC(hwnd);if(dc){SetPixel(dc,0,0,RGB((++n)%255,0,0));ReleaseDC(hwnd,dc);}
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
            }
        });
        mws::ScreencapMgr manager({mws::CaptureTarget::monitor(selected->monitor_key),mws::Method_DXGI_DesktopDup});
        const bool connected=manager.connect();
        auto local=connected ? manager.screencap() : std::optional<mws::CaptureFrame>{};
        std::printf("local_connect=%d local_frame=%d error=%u\n",connected,local.has_value(),manager.last_error().code);std::fflush(stdout);
        if(local_overlap) {
            mws::ScreencapMgr second({mws::CaptureTarget::monitor(selected->monitor_key),mws::Method_DXGI_DesktopDup});
            const bool while_active=second.connect();
            const auto conflict=second.last_error();
            manager.inactive();
            const bool after_release=second.connect();
            const bool second_frame=after_release && second.screencap().has_value();
            std::printf("second_while_active=%d error=%u native=%lld second_after_release=%d frame_after_release=%d\n",
                        while_active,conflict.code,conflict.native_code,after_release,second_frame);
            if(!local || while_active || !after_release || !second_frame)result=9;
            second.inactive();
        } else {
        // Default releases the first duplication; --overlap keeps it alive to probe contention.
        if(!overlap) manager.inactive();
        DiagnosticUpper upper(hwnd);
        auto upstream=upper.screencap();
        std::printf("upstream_source_frame=%d\n",upstream.has_value());
        upper.report_adapters();std::fflush(stdout);
        const int left=x-info.rcMonitor.left,top=y-info.rcMonitor.top;
        if(!local || !upstream || local->image.cols!=upstream->cols || local->image.rows!=upstream->rows ||
           left<0 || top<0 || left+100>upstream->cols || top+80>upstream->rows) result=7;
        else {
            size_t different=0;
            for(int row=0;row<80;++row)for(int col=0;col<100;++col) {
                if(row==0 && col==0)continue;
                for(int c=0;c<3;++c)different+=local->image.data[(top+row)*local->image.step+(left+col)*3+c]!=upstream->data[(top+row)*upstream->step+(left+col)*3+c];
            }
            const auto* a=local->image.data+(top+20)*local->image.step+(left+50)*3;
            const auto* b=upstream->data+(top+20)*upstream->step+(left+50)*3;
            std::printf("different_fixture_BGR_channels=%zu/23997 local_top=%u,%u,%u upstream_top=%u,%u,%u\n",different,a[0],a[1],a[2],b[0],b[1],b[2]);
            if(different || a[0]!=0 || a[1]!=0 || a[2]!=255)result=8;
        }
        }
        manager.inactive();pulse.request_stop();
    }
    DestroyWindow(hwnd);UnregisterClassW(cls.lpszClassName,cls.hInstance);if(dpi)SetThreadDpiAwarenessContext(dpi);return result;
}
