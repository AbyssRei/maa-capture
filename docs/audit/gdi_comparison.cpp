// One-window Windows audit fixture; see UPSTREAM_DIFFERENCE_AUDIT.md, W08.
// The comparison path reproduces upstream Win32 calls, not the upstream binary.
#include "maa-capture/ScreencapMgr.h"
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
   HDC dc=GetDC(h); if(!dc){std::printf("GetDC failed\n");DestroyWindow(h);return 8;}
   HDC mem=CreateCompatibleDC(dc); if(!mem){ReleaseDC(h,dc);DestroyWindow(h);return 9;}
   HBITMAP bitmap=CreateCompatibleBitmap(dc,100,80); if(!bitmap){DeleteDC(mem);ReleaseDC(h,dc);DestroyWindow(h);return 10;}
   HGDIOBJ old=SelectObject(mem,bitmap); if(!old || old==HGDI_ERROR){DeleteObject(bitmap);DeleteDC(mem);ReleaseDC(h,dc);DestroyWindow(h);return 11;}
   BOOL blt=BitBlt(mem,0,0,100,80,dc,0,0,SRCCOPY);
   std::vector<unsigned char> pixels(100*80*4,0); LONG bytes=GetBitmapBits(bitmap,LONG(pixels.size()),pixels.data());
   BITMAP meta{}; GetObjectW(bitmap,sizeof(meta),&meta);
   size_t different=0;for(int y=0;y<80;++y)for(int x=0;x<100;++x)for(int k=0;k<3;++k)if(f->image.data[y*f->image.step+x*3+k]!=pixels[(y*100+x)*4+k])++different;
   auto show=[&](int x,int y){auto a=f->image.data+y*f->image.step+x*3; auto b=&pixels[(y*100+x)*4];std::printf("point=%d,%d local=%u,%u,%u upstream_api=%u,%u,%u\n",x,y,a[0],a[1],a[2],b[0],b[1],b[2]);};
   std::printf("bitblt=%d bitmap_depth=%u bytes=%ld differing_BGR_channels=%zu/%d local_size=%dx%d\n",blt,meta.bmBitsPixel,bytes,different,100*80*3,f->image.cols,f->image.rows);
   show(50,20);show(50,60);
   SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);ReleaseDC(h,dc);
   if(!blt || bytes != LONG(pixels.size()))rc=6;
   else if(meta.bmBitsPixel != 32)rc=12; // raw BGRA interpretation below assumes 32-bit DDB
   else if(different)rc=13;
   else {
    const auto* top=f->image.data+20*f->image.step+50*3;
    const auto* bottom=f->image.data+60*f->image.step+50*3;
    if(top[0]!=0 || top[1]!=0 || top[2]!=255 || bottom[0]!=255 || bottom[1]!=0 || bottom[2]!=0)rc=14;
   }
  } else {std::printf("local capture failed code=%u message=%s\n",mgr.last_error().code,mgr.last_error().message);rc=5;}
  const bool capture_restored=AreDpiAwarenessContextsEqual(expected_dpi,GetThreadDpiAwarenessContext());
  std::printf("dpi_context_restored_after_capture=%d\n",capture_restored);
  if(!capture_restored && !rc)rc=17;
  mgr.inactive();
 }
 SetThreadDpiAwarenessContext(previous_dpi);
 DestroyWindow(h);UnregisterClassW(c.lpszClassName,c.hInstance);if(dpi)SetThreadDpiAwarenessContext(dpi);return rc;
}
