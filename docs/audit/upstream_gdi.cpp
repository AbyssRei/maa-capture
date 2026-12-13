// Fixed upstream GDI source with a test-only Mat shim versus local Manager.
#include "maa-capture/ScreencapMgr.h"
#include "GdiScreencap.h"
#include <windows.h>
#include <vector>
#include <cstdio>
#include <algorithm>
LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l) {
 if(m==WM_PAINT){ PAINTSTRUCT ps; auto dc=BeginPaint(h,&ps); RECT a{0,0,100,40},b{0,40,100,80}; auto red=CreateSolidBrush(RGB(255,0,0)); auto blue=CreateSolidBrush(RGB(0,0,255)); FillRect(dc,&a,red);FillRect(dc,&b,blue);DeleteObject(red);DeleteObject(blue);EndPaint(h,&ps);return 0;}
 return DefWindowProcW(h,m,w,l);
}
int main(){
 auto dpi=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
 WNDCLASSW c{};c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"MwsAuditGdiComparison";c.lpfnWndProc=proc;
 if(!RegisterClassW(&c)){std::printf("register failed %lu\n",GetLastError());return 2;}
 HWND h=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,c.lpszClassName,L"GDI audit",WS_POPUP,60,60,100,80,nullptr,nullptr,c.hInstance,nullptr);
 if(!h){std::printf("create failed %lu\n",GetLastError());return 3;}
 ShowWindow(h,SW_SHOWNOACTIVATE);UpdateWindow(h);
 int rc=0;
 auto previous_dpi=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
 if(!previous_dpi){std::printf("cannot establish DPI test context %lu\n",GetLastError());DestroyWindow(h);return 15;}
 const auto expected_dpi=GetThreadDpiAwarenessContext();
 {
  mws::ScreencapMgr mgr({mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(h),MAA_WS_PLATFORM_WINDOWS,GetCurrentProcessId()),mws::Method_GDI});
  const bool connected=mgr.connect();
  const bool connect_restored=AreDpiAwarenessContextsEqual(expected_dpi,GetThreadDpiAwarenessContext());
  std::printf("dpi_context_restored_after_connect=%d\n",connect_restored);
  if(!connect_restored)rc=16;
  if(!connected){std::printf("local connect failed code=%u message=%s\n",mgr.last_error().code,mgr.last_error().message);rc=4;}
  else if(auto f=mgr.screencap()) {
   if(f->image.cols!=100 || f->image.rows!=80 || f->image.channels()!=3){
    std::printf("unexpected local geometry %dx%d\n", f->image.cols, f->image.rows); DestroyWindow(h); return 7;
   }
   const auto upper_old_dpi=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
   upstream_audit::GdiScreencap upper(h);
   const auto reference=upper.screencap();
   upper.inactive();
   const auto upper_after_inactive=upper.screencap();
   if(upper_old_dpi)SetThreadDpiAwarenessContext(upper_old_dpi);
   if(!upper_after_inactive || upper_after_inactive->cols!=100 || upper_after_inactive->rows!=80)rc=18;
   else {
    const auto* pixel=upper_after_inactive->data+20*upper_after_inactive->step+50*3;
    std::printf("upstream GDI after inactive: size=%dx%d top_bgr=%u,%u,%u\n",upper_after_inactive->cols,upper_after_inactive->rows,pixel[0],pixel[1],pixel[2]);
    if(pixel[0]!=0 || pixel[1]!=0 || pixel[2]!=255)rc=19;
   }
   if(!reference || reference->cols!=100 || reference->rows!=80 || reference->image.channels()!=3)rc=8;
   else {
    size_t different=0;
    for(int y=0;y<80;++y)for(int x=0;x<100;++x)for(int k=0;k<3;++k)
      different+=f->image.data[y*f->image.step+x*3+k]!=reference->data[y*reference->step+x*3+k];
    const auto* local_top=f->image.data+20*f->image.step+50*3;
    const auto* upper_top=reference->data+20*reference->step+50*3;
    const auto* local_bottom=f->image.data+60*f->image.step+50*3;
    const auto* upper_bottom=reference->data+60*reference->step+50*3;
    std::printf("differing_BGR_channels=%zu/24000 local_top=%u,%u,%u upstream_top=%u,%u,%u local_bottom=%u,%u,%u upstream_bottom=%u,%u,%u\n",
       different,local_top[0],local_top[1],local_top[2],upper_top[0],upper_top[1],upper_top[2],
       local_bottom[0],local_bottom[1],local_bottom[2],upper_bottom[0],upper_bottom[1],upper_bottom[2]);
    if(different || local_top[0]!=0 || local_top[1]!=0 || local_top[2]!=255 || local_bottom[0]!=255 || local_bottom[1]!=0 || local_bottom[2]!=0)rc=9;
   }
  } else {std::printf("local capture failed code=%u message=%s\n",mgr.last_error().code,mgr.last_error().message);rc=5;}
  const bool capture_restored=AreDpiAwarenessContextsEqual(expected_dpi,GetThreadDpiAwarenessContext());
  std::printf("dpi_context_restored_after_capture=%d\n",capture_restored);
  if(!capture_restored && !rc)rc=17;
  mgr.inactive();
  const bool after_inactive_connected=mgr.connected();
  const auto after_inactive=mgr.screencap();
  const auto inactive_error=mgr.last_error().code;
  const bool reconnect=mgr.connect();
  const auto after_reconnect=reconnect ? mgr.screencap() : std::optional<mws::CaptureFrame>{};
  std::printf("local GDI after inactive: connected=%d capture=%d error=%u reconnect=%d capture_after_reconnect=%d\n",
      after_inactive_connected,after_inactive.has_value(),inactive_error,reconnect,after_reconnect.has_value());
  if(after_inactive_connected || after_inactive || inactive_error!=MAA_WS_INVALID_STATE || !reconnect || !after_reconnect)rc=20;
  mgr.inactive();
 }
 SetThreadDpiAwarenessContext(previous_dpi);
 DestroyWindow(h);UnregisterClassW(c.lpszClassName,c.hInstance);if(dpi)SetThreadDpiAwarenessContext(dpi);return rc;
}
