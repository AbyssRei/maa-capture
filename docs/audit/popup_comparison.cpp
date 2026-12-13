// Differential popup audit: local Manager versus a reconstruction of upstream's
// GetLastActivePopup + PrintWindow/GetDIBits + client-area overlay algorithm.
// This does not link or execute the upstream binary.
#define NOMINMAX
#include "maa-capture/ScreencapMgr.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

bool keyed_popup = false;

LRESULT CALLBACK fixture_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto paint = [&](HDC dc) {
        RECT rect{};
        GetClientRect(hwnd, &rect);
        const bool popup = GetWindow(hwnd, GW_OWNER) != nullptr;
        const auto color = popup ? (keyed_popup ? RGB(0, 0, 0) : RGB(0, 255, 0)) : RGB(255, 0, 0);
        const HBRUSH brush = CreateSolidBrush(color);
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
        if (popup && keyed_popup) {
            RECT center{5, 5, 35, 25};
            HBRUSH green = CreateSolidBrush(RGB(0, 255, 0));
            FillRect(dc, &center, green);
            DeleteObject(green);
        }
    };
    if (msg == WM_PAINT) { PAINTSTRUCT ps{}; HDC dc=BeginPaint(hwnd,&ps); paint(dc); EndPaint(hwnd,&ps); return 0; }
    if (msg == WM_PRINT || msg == WM_PRINTCLIENT) { paint(reinterpret_cast<HDC>(wp)); return 0; }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

struct Raw { int width=0, height=0; std::vector<unsigned char> pixels; };
std::optional<Raw> upstream_capture(HWND hwnd) {
    RECT rect{};
    if (!IsWindow(hwnd) || !GetClientRect(hwnd,&rect)) return {};
    Raw image; image.width=rect.right-rect.left; image.height=rect.bottom-rect.top;
    if (image.width<=0 || image.height<=0) return {};
    HDC dc=GetDC(hwnd); if(!dc) return {};
    HDC mem=CreateCompatibleDC(dc); if(!mem) { ReleaseDC(hwnd,dc); return {}; }
    HBITMAP bitmap=CreateCompatibleBitmap(dc,image.width,image.height);
    if(!bitmap) { DeleteDC(mem); ReleaseDC(hwnd,dc); return {}; }
    HGDIOBJ old=SelectObject(mem,bitmap);
    if(!old || old==HGDI_ERROR) { DeleteObject(bitmap); DeleteDC(mem); ReleaseDC(hwnd,dc); return {}; }
    const bool painted=PrintWindow(hwnd,mem,PW_CLIENTONLY | 2);
    BITMAPINFO bmi{}; bmi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth=image.width; bmi.bmiHeader.biHeight=-image.height;
    bmi.bmiHeader.biPlanes=1; bmi.bmiHeader.biBitCount=32; bmi.bmiHeader.biCompression=BI_RGB;
    image.pixels.resize(static_cast<size_t>(image.width)*image.height*4);
    const int lines=painted ? GetDIBits(mem,bitmap,0,image.height,image.pixels.data(),&bmi,DIB_RGB_COLORS) : 0;
    SelectObject(mem,old); DeleteObject(bitmap); DeleteDC(mem); ReleaseDC(hwnd,dc);
    // This fixture requires complete data. Upstream accepts any nonzero line count.
    if(lines!=image.height) return {};
    return image;
}

int main(int argc, char** argv) {
    if (argc > 2 || (argc == 2 && std::string_view(argv[1]) != "--keyed")) return 64;
    keyed_popup = argc == 2;
    auto dpi=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW cls{}; cls.hInstance=GetModuleHandleW(nullptr); cls.lpfnWndProc=fixture_proc; cls.lpszClassName=L"MwsPopupAudit";
    if(!RegisterClassW(&cls)) return 2;
    HWND main=CreateWindowExW(WS_EX_TOOLWINDOW,cls.lpszClassName,L"popup audit main",WS_POPUP,60,60,100,80,nullptr,nullptr,cls.hInstance,nullptr);
    if(!main) return 3;
    HWND popup=CreateWindowExW(WS_EX_TOOLWINDOW,cls.lpszClassName,L"popup audit owned",WS_POPUP,90,80,40,30,main,nullptr,cls.hInstance,nullptr);
    if(!popup) {DestroyWindow(main);return 4;}
    if(keyed_popup) {
        SetWindowLongPtrW(popup,GWL_EXSTYLE,GetWindowLongPtrW(popup,GWL_EXSTYLE)|WS_EX_LAYERED);
        if(!SetLayeredWindowAttributes(popup,RGB(0,0,0),255,LWA_COLORKEY)) {DestroyWindow(popup);DestroyWindow(main);return 10;}
    }
    ShowWindow(main,SW_SHOW); UpdateWindow(main);
    ShowWindow(popup,SW_SHOW); SetForegroundWindow(popup); SetActiveWindow(popup); UpdateWindow(popup);
    const HWND last=GetLastActivePopup(GetAncestor(main,GA_ROOTOWNER));
    const bool selected=last==popup && IsWindowVisible(popup);
    std::printf("owned_popup_selected=%d\n",selected);
    int result=0;
    if(!selected) result=5;
    else {
        mws::ScreencapMgr manager({mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(main),MAA_WS_PLATFORM_WINDOWS,GetCurrentProcessId()),mws::Method_PrintWindow});
        if(!manager.connect()) { std::printf("local connect failed %u %s\n",manager.last_error().code,manager.last_error().message); result=6; }
        else if(auto frame=manager.screencap()) {
            auto under=upstream_capture(main); auto overlay=upstream_capture(popup);
            POINT origin{0,0}, popup_origin{0,0};
            const bool still_selected=GetLastActivePopup(GetAncestor(main,GA_ROOTOWNER))==popup && IsWindowVisible(popup);
            std::printf("owned_popup_still_selected=%d\n",still_selected);
            if(!under || !overlay || !still_selected || !ClientToScreen(main,&origin) || !ClientToScreen(popup,&popup_origin) || frame->image.cols!=100 || frame->image.rows!=80 || frame->image.channels()!=3) result=7;
            else {
                const int ox=popup_origin.x-origin.x, oy=popup_origin.y-origin.y;
                for(int y=std::max(0,oy);y<std::min(under->height,oy+overlay->height);++y)
                    for(int x=std::max(0,ox);x<std::min(under->width,ox+overlay->width);++x)
                        for(int channel=0;channel<4;++channel)
                            under->pixels[(y*under->width+x)*4+channel]=overlay->pixels[((y-oy)*overlay->width+x-ox)*4+channel];
                size_t different=0;
                for(int y=0;y<under->height;++y) for(int x=0;x<under->width;++x) for(int c=0;c<3;++c)
                    different+=frame->image.data[y*frame->image.step+x*3+c]!=under->pixels[(y*under->width+x)*4+c];
                const auto* a=frame->image.data+30*frame->image.step+50*3;
                const auto* b=under->pixels.data()+(30*under->width+50)*4;
                std::printf("offset=%d,%d local_bgr=%u,%u,%u reconstructed_bgr=%u,%u,%u differing_channels=%zu\n",ox,oy,a[0],a[1],a[2],b[0],b[1],b[2],different);
                if(ox!=30 || oy!=20 || a[0]!=0 || a[1]!=0 || a[2]!=255 || b[0]!=0 || b[1]!=255 || b[2]!=0 || different!=(keyed_popup ? 1800u : 2400u)) result=8;
                if(keyed_popup) {
                    const int x=31,y=21;
                    const auto* local=frame->image.data+y*frame->image.step+x*3;
                    const auto* reconstructed=under->pixels.data()+(y*under->width+x)*4;
                    Sleep(100);
                    HDC screen=GetDC(nullptr);
                    const auto visible=screen ? GetPixel(screen,origin.x+x,origin.y+y) : CLR_INVALID;
                    const auto visible_center=screen ? GetPixel(screen,origin.x+50,origin.y+30) : CLR_INVALID;
                    if(screen) ReleaseDC(nullptr,screen);
                    std::printf("keyed_edge_local_bgr=%u,%u,%u reconstructed_bgr=%u,%u,%u screen_rgb=%u,%u,%u valid=%d\n",
                        local[0],local[1],local[2],reconstructed[0],reconstructed[1],reconstructed[2],
                        GetRValue(visible),GetGValue(visible),GetBValue(visible),visible!=CLR_INVALID);
                    std::printf("keyed_center_screen_rgb=%u,%u,%u valid=%d\n",
                        GetRValue(visible_center),GetGValue(visible_center),GetBValue(visible_center),visible_center!=CLR_INVALID);
                    if(local[0]!=0 || local[1]!=0 || local[2]!=255 || reconstructed[0]!=0 || reconstructed[1]!=0 || reconstructed[2]!=0) result=11;
                    else if(visible!=RGB(255,0,0) || visible_center!=RGB(0,255,0)) result=12;
                }
            }
        } else result=9;
        manager.inactive();
    }
    DestroyWindow(popup); DestroyWindow(main); UnregisterClassW(cls.lpszClassName,cls.hInstance);
    if(dpi) SetThreadDpiAwarenessContext(dpi);
    return result;
}
