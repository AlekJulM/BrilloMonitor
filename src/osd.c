#include "brillo.h"
#include <dbt.h>

static const WCHAR cls[]=L"BrilloMonitor.Indicador";
static const GUID monitorInterface={0xe6f07b5f,0xee97,0x4a90,{0xb0,0x76,0x33,0xf5,0x7b,0xf4,0xea,0xa7}};
typedef struct Overlay {
    struct Overlay *next;
    HMONITOR mon; HWND hwnd; HFONT font;
    HDC dc; HGDIOBJ oldFont;
    int value, dpi, width, height; BOOL relative, keep;
} Overlay;
static Overlay *overlays;
static HWND listener;
static HDEVNOTIFY notification;
static HBRUSH dcBrush;
static __typeof__(&GetDpiForWindow) windowDpi;
static int px(int v,int dpi) { return MulDiv(v,dpi,96); }
static void fill(HDC dc,RECT r,COLORREF color) {
    SetDCBrushColor(dc,color); FillRect(dc,&r,dcBrush);
}
static void paint(Overlay *o,HDC dc,BOOL full) {
    const COLORREF background=RGB(32,36,42);
    int pad=px(16,o->dpi),top=px(10,o->dpi);
    if (full) {
        RECT r={0,0,o->width,o->height}; fill(dc,r,background);
        SetBkMode(dc,TRANSPARENT); SetTextAlign(dc,TA_LEFT|TA_TOP); SetTextColor(dc,RGB(216,221,227));
        ExtTextOutW(dc,pad,top,0,NULL,L"Brillo",6,NULL);
    }
    WCHAR value[24]; int len=wsprintfW(value,o->relative && o->value>=0?L"+%d%%":L"%d%%",o->value);
    RECT number={o->width/2,top,o->width-pad+1,px(35,o->dpi)};
    SetBkColor(dc,background); SetTextColor(dc,RGB(255,255,255)); SetTextAlign(dc,TA_RIGHT|TA_TOP);
    ExtTextOutW(dc,o->width-pad,top,ETO_OPAQUE|ETO_CLIPPED,&number,value,(UINT)len,NULL);
    RECT track={pad,px(40,o->dpi),o->width-pad,px(45,o->dpi)};
    fill(dc,track,RGB(72,78,85));
    if (!o->relative) { track.right=track.left+MulDiv(track.right-track.left,o->value,100); fill(dc,track,RGB(109,218,211)); }
}
static LRESULT CALLBACK window_proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    Overlay *o=(Overlay*)GetWindowLongPtrW(h,GWLP_USERDATA);
    if (msg==WM_NCCREATE) {
        o=(Overlay*)((CREATESTRUCTW*)l)->lpCreateParams;
        SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)o);
    }
    if (h==listener && msg==WM_POWERBROADCAST &&
        (w==PBT_APMSUSPEND || w==PBT_APMRESUMESUSPEND || w==PBT_APMRESUMEAUTOMATIC || w==PBT_APMRESUMECRITICAL)) {
        power_changed(w==PBT_APMSUSPEND); return TRUE;
    }
    if (h==listener && (msg==WM_DISPLAYCHANGE ||
        (msg==WM_DEVICECHANGE && (w==DBT_DEVNODES_CHANGED || w==DBT_DEVICEARRIVAL || w==DBT_DEVICEREMOVECOMPLETE)))) {
        topology_changed(); return TRUE;
    }
    if (msg==WM_NCHITTEST && o) return HTTRANSPARENT;
    if (msg==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_PAINT && o) {
        PAINTSTRUCT ps; HDC dc=BeginPaint(h,&ps);
        HGDIOBJ old=SelectObject(dc,o->font); paint(o,dc,TRUE); SelectObject(dc,old);
        EndPaint(h,&ps); return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
BOOL osd_init(void) {
    HMODULE user=GetModuleHandleW(L"user32.dll");
    dcBrush=(HBRUSH)GetStockObject(DC_BRUSH);
    windowDpi=(__typeof__(windowDpi))GetProcAddress(user,"GetDpiForWindow");
    WNDCLASSW c={.lpfnWndProc=window_proc,.hInstance=GetModuleHandleW(NULL),.lpszClassName=cls};
    if (!RegisterClassW(&c)) return FALSE;
    return TRUE;
}
void osd_listen(void) {
    listener=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,cls,L"",WS_POPUP,0,0,0,0,NULL,NULL,GetModuleHandleW(NULL),NULL);
    if (!listener) return;
    DEV_BROADCAST_DEVICEINTERFACE_W filter={.dbcc_size=sizeof(filter),.dbcc_devicetype=DBT_DEVTYP_DEVICEINTERFACE,.dbcc_classguid=monitorInterface};
    notification=RegisterDeviceNotificationW(listener,&filter,DEVICE_NOTIFY_WINDOW_HANDLE);
}
void osd_begin(void) { for (Overlay *o=overlays;o;o=o->next) o->keep=FALSE; }
void osd_show(HMONITOR mon,int value,BOOL relative) {
    for (Overlay *o=overlays;o;o=o->next) if (o->mon==mon) {
        if (o->keep) return; /* cloned targets share the same desktop rectangle */
        o->keep=TRUE;
        if (o->value!=value || o->relative!=relative) {
            o->value=value; o->relative=relative;
            if (o->dc) paint(o,o->dc,FALSE);
            else { InvalidateRect(o->hwnd,NULL,FALSE); UpdateWindow(o->hwnd); }
        }
        return;
    }
    MONITORINFO mi={.cbSize=sizeof(mi)};
    if (!GetMonitorInfoW(mon,&mi)) { mon=cursor_monitor(); if (!GetMonitorInfoW(mon,&mi)) return; }
    Overlay *o=alloc(sizeof(*o)); if (!o) return;
    o->mon=mon; o->value=value; o->relative=relative; o->keep=TRUE; o->dpi=96;
    o->hwnd=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT,cls,L"Brillo",
                            WS_POPUP,mi.rcWork.left,mi.rcWork.top,1,1,NULL,NULL,GetModuleHandleW(NULL),o);
    if (!o->hwnd) { release(o); return; }
    if (windowDpi) { UINT dpi=windowDpi(o->hwnd); if (dpi) o->dpi=(int)dpi; }
    int width=px(208,o->dpi),height=px(60,o->dpi),rad=px(18,o->dpi);
    o->width=width; o->height=height;
    o->font=CreateFontW(-px(16,o->dpi),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    HRGN region=CreateRoundRectRgn(0,0,width+1,height+1,rad,rad);
    if (region && !SetWindowRgn(o->hwnd,region,FALSE)) DeleteObject(region);
    SetWindowPos(o->hwnd,HWND_TOPMOST,mi.rcWork.left+(mi.rcWork.right-mi.rcWork.left-width)/2,
                 mi.rcWork.bottom-height-px(32,o->dpi),width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    InvalidateRect(o->hwnd,NULL,FALSE); UpdateWindow(o->hwnd);
    o->dc=GetDC(o->hwnd);
    if (o->dc) o->oldFont=SelectObject(o->dc,o->font);
    o->next=overlays; overlays=o; InterlockedIncrement(&info->windows);
}
void osd_end(void) {
    Overlay **link=&overlays;
    while (*link) {
        Overlay *o=*link;
        if (o->keep) { link=&o->next; continue; }
        *link=o->next;
        if (o->dc) { if (o->oldFont) SelectObject(o->dc,o->oldFont); ReleaseDC(o->hwnd,o->dc); }
        DestroyWindow(o->hwnd); if (o->font) DeleteObject(o->font);
        release(o); InterlockedDecrement(&info->windows);
    }
}
void osd_clear(void) { osd_begin(); osd_end(); }
void osd_shutdown(void) {
    osd_clear();
    if (notification) UnregisterDeviceNotification(notification);
    if (listener) DestroyWindow(listener);
    UnregisterClassW(cls,GetModuleHandleW(NULL));
}
