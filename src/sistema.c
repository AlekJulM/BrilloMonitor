#include "brillo.h"

Config cfg;
Shared *info;
DWORD uiTid;
static WCHAR shortExe[MAX_PATH+1];
WCHAR *exePath=shortExe;

void *alloc(SIZE_T n) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n); }
void release(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }
void copy_text(WCHAR *d, UINT cap, const WCHAR *s) {
    if (!cap) return;
    while (--cap && *s) *d++ = *s++;
    *d = 0;
}
BOOL eq(const WCHAR *a, const WCHAR *b) { return lstrcmpiW(a,b)==0; }
BOOL parse_int(const WCHAR *s, int *out) {
    BOOL neg = *s == L'-';
    if (neg || *s == L'+') s++;
    if (!*s) return FALSE;
    unsigned v=0;
    for (; *s; s++) {
        if (*s < L'0' || *s > L'9' || v > 214748364u) return FALSE;
        unsigned digit = (unsigned)(*s-L'0');
        if (v==214748364u && digit > 7u + (unsigned)neg) return FALSE;
        v = 10*v + digit;
    }
    *out = neg ? (int)(0u-v) : (int)v;
    return TRUE;
}
static WCHAR *sibling(const WCHAR *name) {
    if (!*exePath) {
        DWORD n=GetModuleFileNameW(NULL,shortExe,MAX_PATH+1);
        if (n>=MAX_PATH+1) {
            WCHAR *full=alloc(32768*sizeof(WCHAR));
            if (!full) return NULL;
            n=GetModuleFileNameW(NULL,full,32768);
            if (!n || n>=32768) { release(full); return NULL; }
            exePath=full;
        } else if (!n) return NULL;
    }
    DWORD n=(DWORD)lstrlenW(exePath);
    while (n && exePath[n-1]!=L'\\') --n;
    DWORD length=n+(DWORD)lstrlenW(name)+1;
    if (length>32768) return NULL;
    WCHAR *dest=alloc(length*sizeof(WCHAR));
    if (!dest) return NULL;
    for (DWORD i=0;i<n;i++) dest[i]=exePath[i];
    copy_text(dest+n,length-n,name);
    return dest;
}
static UINT keycode(const WCHAR *s) {
    if (!s[1] && ((*s>=L'A' && *s<=L'Z') || (*s>=L'0' && *s<=L'9'))) return *s;
    if (!s[1] && *s>=L'a' && *s<=L'z') return *s-32;
    int num;
    if ((*s==L'F'||*s==L'f') && parse_int(s+1,&num) && num>=1 && num<=24) return VK_F1+num-1;
    if (s[0]==L'0' && (s[1]==L'x'||s[1]==L'X')) {
        unsigned v=0;
        for (s+=2; *s; ++s) {
            int d=(*s>=L'0'&&*s<=L'9')?*s-L'0':((*s|32)>=L'a'&&(*s|32)<=L'f'?(*s|32)-L'a'+10:-1);
            if (d<0 || v>15) return 0;
            v=v*16+(UINT)d;
        }
        return v;
    }
    return 0;
}
static void read_key(const WCHAR *text, Key *k) {
    WCHAR buf[80]; copy_text(buf,80,text);
    copy_text(k->label,80,buf);
    k->mods=MOD_NOREPEAT; k->vk=0;
    WCHAR *p=buf;
    while (*p) {
        WCHAR *part=p;
        while (*p && *p!=L'+') ++p;
        BOOL more=*p!=0;
        if (more) *p++=0;
        if (!more) { k->vk=keycode(part); break; }
        if (eq(part,L"Ctrl") || eq(part,L"Control")) k->mods|=MOD_CONTROL;
        else if (eq(part,L"Alt")) k->mods|=MOD_ALT;
        else if (eq(part,L"Win")) k->mods|=MOD_WIN;
        else if (eq(part,L"Shift")) k->mods|=MOD_SHIFT;
        else break;
    }
}
const WCHAR *mode_name(int mode) {
    return mode==ALL ? L"All" : mode==EXTERNAL_FIRST ? L"ExternalFirst" : L"Cursor";
}
static WCHAR *strip(WCHAR *s) {
    while (*s==L' ' || *s==L'\t') ++s;
    int n=lstrlenW(s);
    while (n && (s[n-1]==L' ' || s[n-1]==L'\t' || s[n-1]==L'\r')) s[--n]=0;
    return s;
}
static void option(WCHAR *key,WCHAR *value) {
    int v;
    if (eq(key,L"HotkeyDown")) read_key(value,&cfg.down);
    else if (eq(key,L"HotkeyUp")) read_key(value,&cfg.up);
    else if (eq(key,L"TargetMode")) cfg.mode=eq(value,L"All")?ALL:eq(value,L"ExternalFirst")?EXTERNAL_FIRST:CURSOR;
    else if (parse_int(value,&v)) {
        if (eq(key,L"Step") && v>=1 && v<=100) cfg.step=v;
        if (eq(key,L"ShowOSD")) cfg.osd=!!v;
        if (eq(key,L"EnableLog")) cfg.log=!!v;
    }
}
static void parse_ini(WCHAR *p) {
    BOOL section=FALSE;
    while (*p) {
        WCHAR *line=p;
        while (*p && *p!=L'\n') ++p;
        if (*p) *p++=0;
        line=strip(line);
        if (*line==L'[') { section=eq(line,L"[BrilloMonitor]"); continue; }
        if (!section || !*line || *line==L';' || *line==L'#') continue;
        WCHAR *value=line;
        while (*value && *value!=L'=') ++value;
        if (*value) { *value++=0; option(strip(line),strip(value)); }
    }
}
void read_config(void) {
    cfg.step=10; cfg.osd=1;
    cfg.down=(Key){MOD_CONTROL|MOD_ALT|MOD_WIN|MOD_NOREPEAT,'9',L"Ctrl+Alt+Win+9"};
    cfg.up=(Key){MOD_CONTROL|MOD_ALT|MOD_WIN|MOD_NOREPEAT,'0',L"Ctrl+Alt+Win+0"};
    WCHAR *path=sibling(L"config.ini"); if (!path) return;
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    release(path); if (h==INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size;
    if (GetFileSizeEx(h,&size) && size.QuadPart>0 && size.QuadPart<=65536) {
        DWORD n=(DWORD)size.QuadPart,got=0;
        BYTE *raw=alloc(n+2);
        if (raw && ReadFile(h,raw,n,&got,NULL) && got==n) {
            if (n>=2 && raw[0]==0xff && raw[1]==0xfe && !(n&1)) parse_ini((WCHAR*)(raw+2));
            else {
                UINT skip=n>=3 && raw[0]==0xef && raw[1]==0xbb && raw[2]==0xbf?3:0;
                WCHAR *w=alloc((n+1)*sizeof(WCHAR));
                if (w && MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(char*)raw+skip,n-skip,w,n)) parse_ini(w);
                release(w);
            }
        }
        release(raw);
    }
    CloseHandle(h);
}
HANDLE wake_event(DWORD pid, BOOL create) {
    WCHAR name[72]; wsprintfW(name,L"Local\\BrilloMonitor.Actividad.%lu",pid);
    return create ? CreateEventW(NULL,FALSE,FALSE,name) : OpenEventW(SYNCHRONIZE|EVENT_MODIFY_STATE,FALSE,name);
}
HMONITOR cursor_monitor(void) {
    POINT p={0}; GetCursorPos(&p); return MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST);
}
int64_t counter(void) { LARGE_INTEGER q; QueryPerformanceCounter(&q); return q.QuadPart; }
LONG elapsed_us(int64_t a, int64_t b) {
    return (LONG)((b-a)*1000000/(info && info->freq ? info->freq : 10000000));
}
void output(const WCHAR *s) {
    HANDLE h=GetStdHandle(STD_OUTPUT_HANDLE);
    if (!h || h==INVALID_HANDLE_VALUE) {
        AttachConsole(ATTACH_PARENT_PROCESS);
        h=GetStdHandle(STD_OUTPUT_HANDLE);
    }
    if (!h || h==INVALID_HANDLE_VALUE) return;
    DWORD mode,n; int len=lstrlenW(s);
    if (GetConsoleMode(h,&mode)) { WriteConsoleW(h,s,len,&n,NULL); return; }
    int needed=WideCharToMultiByte(CP_UTF8,0,s,len,NULL,0,NULL,NULL);
    char *utf=alloc((SIZE_T)needed);
    if (utf) { WideCharToMultiByte(CP_UTF8,0,s,len,utf,needed,NULL,NULL); WriteFile(h,utf,needed,&n,NULL); release(utf); }
}
void log_text(const WCHAR *s) {
    if (!cfg.log) return;
    WCHAR *path=sibling(L"hotkeys.log");
    if (!path) return;
    {
        HANDLE h=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
        if (h!=INVALID_HANDLE_VALUE) {
            SYSTEMTIME t; GetLocalTime(&t);
            WCHAR line[384]; wsprintfW(line,L"[%04u-%02u-%02u %02u:%02u:%02u] %.300s\r\n",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,s);
            char utf[1200]; int len=WideCharToMultiByte(CP_UTF8,0,line,-1,utf,sizeof(utf),NULL,NULL);
            DWORD n; if (len>1) WriteFile(h,utf,(DWORD)len-1,&n,NULL);
            CloseHandle(h);
        }
    }
    release(path);
}
void acknowledge(DWORD tid, BOOL ok) { if (tid) PostThreadMessageW(tid,M_ACK,(WPARAM)ok,0); }
void heap_trim(void) { SetProcessWorkingSetSize(GetCurrentProcess(),(SIZE_T)-1,(SIZE_T)-1); }

