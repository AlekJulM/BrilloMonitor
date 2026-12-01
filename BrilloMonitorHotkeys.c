/* Native Windows GUI subsystem entry point. The resident owns the hotkeys and a
   single-producer mailbox. A separate instance of this same image owns all
   display-driver and GDI resources for the lifetime of an input burst. */
#include "src/brillo.h"

static HANDLE wake,engine;
static BOOL launching,closing,stopping,trimIdle=TRUE;
static Job *pending, **nextPending=&pending;
static uint64_t lastInput;
static int64_t entryTime;
static void finish_session(void);
static void reject_pending(void) {
    while (pending) { Job *j=pending; pending=j->next; acknowledge(j->p.client,FALSE); release(j); }
    nextPending=&pending;
}
static DWORD WINAPI launch_engine(void *unused) {
    (void)unused;
    WCHAR args[96]; wsprintfW(args,L"BrilloMonitor -Motor %lu",GetCurrentProcessId());
    STARTUPINFOW si={.cb=sizeof(si)}; PROCESS_INFORMATION pi={0};
    if (CreateProcessW(exePath,args,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi)) CloseHandle(pi.hThread);
    PostThreadMessageW(uiTid,M_STARTED,(WPARAM)pi.hProcess,0);
    return 0;
}
static BOOL start_session(void) {
    if (engine || launching) return TRUE;
    wake=wake_event(GetCurrentProcessId(),TRUE);
    if (!wake) return FALSE;
    info->ending=0; info->enginePid=0; info->windows=0;
    HANDLE h=CreateThread(NULL,0,launch_engine,NULL,0,NULL);
    if (!h) { CloseHandle(wake); wake=NULL; return FALSE; }
    CloseHandle(h); launching=TRUE; InterlockedIncrement(&info->engines);
    return TRUE;
}
static BOOL put(Pulse p) {
    UINT32 w=(UINT32)info->written, r=(UINT32)InterlockedCompareExchange(&info->read,0,0);
    if (w-r>=RING) return FALSE;
    info->ring[w%RING]=p; InterlockedExchange(&info->written,(LONG)(w+1));
    SetEvent(wake); return TRUE;
}
static void flush_pending(void) {
    if (closing || !pending) return;
    if (!start_session()) { reject_pending(); return; }
    while (pending && put(pending->p)) {
        Job *j=pending; pending=j->next; release(j);
    }
    if (!pending) nextPending=&pending;
}
static void dispatch(int delta,DWORD client) {
    int64_t stamp=counter();
    if (stopping) { acknowledge(client,FALSE); return; }
    Pulse p={.tick=GetTickCount64(),.qpc=stamp,.client=client,.delta=delta};
    GetCursorPos(&p.cursor);
    if (lastInput && p.tick-lastInput>=CACHE_MS && !pending) finish_session();
    lastInput=p.tick; InterlockedIncrement(&info->inputs);
    if (!closing && !pending && start_session() && put(p)) {
        info->lastDispatchUs=elapsed_us(stamp,counter()); return;
    }
    Job *j=alloc(sizeof(*j));
    if (!j) { acknowledge(client,FALSE); return; }
    j->p=p; *nextPending=j; nextPending=&j->next; flush_pending();
    info->lastDispatchUs=elapsed_us(stamp,counter());
}
static void finish_session(void) {
    if (closing || (!engine && !launching)) return;
    closing=TRUE; InterlockedExchange(&info->ending,1); SetEvent(wake);
}
static void engine_exited(void) {
    if (engine) CloseHandle(engine);
    if (wake) { CloseHandle(wake); wake=NULL; }
    engine=NULL; launching=FALSE; closing=FALSE;
    /* Failed or externally terminated engine: fail unread CLI requests.
       Already consumed requests have their own bounded client wait. */
    UINT32 r=(UINT32)info->read,w=(UINT32)info->written;
    while (r!=w) { acknowledge(info->ring[r%RING].client,FALSE); ++r; }
    InterlockedExchange(&info->read,(LONG)w);
    info->enginePid=0; info->windows=0;
    flush_pending();
    if (!engine && !launching) trimIdle=TRUE;
}
static int daemon(void) {
    HANDLE instance=CreateMutexW(NULL,TRUE,MUTEX_NAME);
    if (!instance) return 1;
    if (GetLastError()==ERROR_ALREADY_EXISTS) { CloseHandle(instance); return 0; }
    HANDLE map=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,sizeof(Shared),INFO_NAME);
    if (!map) return 1;
    info=MapViewOfFile(map,FILE_MAP_WRITE,0,0,sizeof(*info));
    if (!info) return 1;
    ZeroMemory(info,sizeof(*info)); uiTid=GetCurrentThreadId();
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL);
    MSG msg;
    if (!cfg.down.vk || !cfg.up.vk || !RegisterHotKey(NULL,1,cfg.down.mods,cfg.down.vk) ||
        !RegisterHotKey(NULL,2,cfg.up.mods,cfg.up.vk)) {
        WCHAR error[160]; wsprintfW(error,L"No se pudo registrar el atajo. Error Win32 %lu. Revise config.ini.\r\n",GetLastError());
        output(error); log_text(error); return 3;
    }
    info->pid=GetCurrentProcessId(); info->tid=uiTid; info->cfg=cfg;
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); info->freq=f.QuadPart;
    info->entryQpc=entryTime; info->readyQpc=counter(); InterlockedExchange((LONG*)&info->magic,MAGIC);
    log_text(L"Atajos registrados.");
    do {
        DWORD wait=INFINITE;
        if ((engine || launching) && !closing) {
            uint64_t age=GetTickCount64()-lastInput;
            if ((age>=CACHE_MS || stopping) && !pending) finish_session();
            else if (age<CACHE_MS) wait=(DWORD)(CACHE_MS-age);
        }
        if (trimIdle && !engine && !launching && !pending) { trimIdle=FALSE; heap_trim(); }
        DWORD result=MsgWaitForMultipleObjectsEx(engine?1:0,engine?&engine:NULL,wait,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if (result==WAIT_FAILED) { stopping=TRUE; finish_session(); break; }
        if (engine && result==WAIT_OBJECT_0) engine_exited();
        while (PeekMessageW(&msg,NULL,0,0,PM_REMOVE)) {
            UINT m=msg.message;
            if (m==WM_HOTKEY && (msg.wParam==1 || msg.wParam==2)) dispatch(msg.wParam==1?-cfg.step:cfg.step,0);
            else if (m>=M_INPUT && m<=M_INPUT+200) dispatch((int)(m-M_INPUT)-100,(DWORD)msg.wParam);
            else if (m==M_STARTED) {
                launching=FALSE; engine=(HANDLE)msg.wParam;
                if (!engine) engine_exited();
            }
            else if (m==M_SPACE) flush_pending();
            else if (m==M_STOP || m==WM_QUIT) stopping=TRUE;
        }
    } while (!stopping || engine || launching || pending);
    UnregisterHotKey(NULL,1); UnregisterHotKey(NULL,2);
    InterlockedExchange((LONG*)&info->magic,0);
    UnmapViewOfFile(info); CloseHandle(map);
    ReleaseMutex(instance); CloseHandle(instance); return 0;
}
static HANDLE find_daemon(void) {
    HANDLE m=OpenFileMappingW(FILE_MAP_READ,FALSE,INFO_NAME);
    if (!m) return NULL;
    info=MapViewOfFile(m,FILE_MAP_READ,0,0,sizeof(*info)); CloseHandle(m);
    if (!info || info->magic!=MAGIC) return NULL;
    HANDLE p=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,info->pid);
    if (p && WaitForSingleObject(p,0)==WAIT_TIMEOUT) return p;
    if (p) CloseHandle(p);
    return NULL;
}
static int status(HANDLE process) {
    WCHAR s[560];
    if (process) {
        wsprintfW(s,L"RunningProcess   : 1 (PID %lu, TID %lu)\r\n",info->pid,info->tid); output(s);
        PROCESS_MEMORY_COUNTERS_EX pm={.cb=sizeof(pm)};
        if (GetProcessMemoryInfo(process,(PROCESS_MEMORY_COUNTERS*)&pm,sizeof(pm))) {
            wsprintfW(s,L"MemoryUsage      : WS %Iu bytes | Commit %Iu bytes\r\n",pm.WorkingSetSize,pm.PrivateUsage); output(s);
        }
        cfg=info->cfg;
    } else output(L"RunningProcess   : 0\r\n");
    wsprintfW(s,L"Hotkeys          : %s / %s | Step=%d | TargetMode=%s | ShowOSD=%d | EnableLog=%d\r\n",
              cfg.down.label,cfg.up.label,cfg.step,mode_name(cfg.mode),cfg.osd,cfg.log); output(s);
    if (process) {
        wsprintfW(s,L"Actividad        : entradas=%ld lotes=%ld escrituras=%ld enumeraciones=%ld reintentos=%ld fallos=%ld sesiones=%ld OSD=%ld motorPID=%ld\r\n",
                  info->inputs,info->batches,info->physicalWrites,info->enumerations,info->retries,info->failures,info->engines,info->windows,info->enginePid); output(s);
        wsprintfW(s,L"Tiempos (us)     : entrada-a-listo=%ld despacho=%ld primer-OSD=%ld OSD-caliente=%ld max-caliente=%ld\r\n",
                  elapsed_us(info->entryQpc,info->readyQpc),info->lastDispatchUs,info->firstPaintUs,info->warmPaintUs,info->maxWarmPaintUs); output(s);
    }
    HANDLE bus=CreateMutexW(NULL,FALSE,BUS_NAME);
    if (bus) WaitForSingleObject(bus,INFINITE);
    status_hardware();
    if (bus) { ReleaseMutex(bus); CloseHandle(bus); }
    return 0;
}
static int request_adjust(HANDLE proc,int delta) {
    if (!delta) return 0;
    if (delta>100) delta=100;
    if (delta< -100) delta=-100;
    if (!proc) {
        /* A status mapping can outlive its owner while another client exits. */
        info=NULL;
        return direct_adjust((Pulse){.monitor=(UINT_PTR)cursor_monitor(),.delta=delta}) ? 0 : 4;
    }
    MSG m; PeekMessageW(&m,NULL,0,0,PM_NOREMOVE);
    if (!PostThreadMessageW(info->tid,M_INPUT+100+delta,GetCurrentThreadId(),0)) return 4;
    uint64_t start=GetTickCount64();
    for (;;) {
        while (PeekMessageW(&m,NULL,0,0,PM_REMOVE)) if (m.message==M_ACK) return m.wParam?0:4;
        uint64_t age=GetTickCount64()-start;
        if (age>=30000 || MsgWaitForMultipleObjectsEx(1,&proc,30000-(DWORD)age,QS_ALLINPUT,MWMO_INPUTAVAILABLE)!=WAIT_OBJECT_0+1) return 4;
    }
}
static const WCHAR *token(const WCHAR *p,WCHAR *dest,UINT size) {
    while (*p==L' '||*p==L'\t') ++p;
    BOOL quoted=FALSE; UINT n=0;
    while (*p && (quoted || (*p!=L' ' && *p!=L'\t'))) {
        if (*p==L'"') quoted=!quoted;
        else if (n+1<size) dest[n++]=*p;
        ++p;
    }
    dest[n]=0; return p;
}
static int run(void) {
    WCHAR arg[96]; const WCHAR *p=token(GetCommandLineW(),arg,96);
    int op=0,delta=0; BOOL log=FALSE;
    for (;;) {
        p=token(p,arg,96); if (!*arg) break;
        WCHAR *s=arg; if (*s!=L'-' && *s!=L'/') return 2;
        ++s; if (*s==L'-') ++s;
        if (eq(s,L"Log")) { log=TRUE; continue; }
        if (op) return 2;
        if (eq(s,L"Status")) op=1;
        else if (eq(s,L"Stop")) op=2;
        else if (eq(s,L"AdjustDelta") || eq(s,L"Motor")) {
            op=eq(s,L"Motor")?4:3;
            p=token(p,arg,96); if (!parse_int(arg,&delta)) return 2;
        } else return 2;
    }
    if (op==4) return engine_run((DWORD)delta);
    read_config(); if (log) cfg.log=1;
    if (!op) return daemon();
    HANDLE proc=find_daemon();
    int code=0;
    if (op==1) code=status(proc);
    else if (op==2 && proc) {
        code=PostThreadMessageW(info->tid,M_STOP,0,0) && WaitForSingleObject(proc,30000)==WAIT_OBJECT_0 ? 0:5;
    } else if (op==3) {
        code=request_adjust(proc,delta);
        if (log || (!proc && cfg.log)) log_text(code?L"Ajuste CLI fallido.":L"Ajuste CLI completado.");
    }
    if (proc) CloseHandle(proc);
    if (code==4) output(L"Ajuste no confirmado por el controlador.\r\n");
    return code;
}
void entry(void) { entryTime=counter(); ExitProcess((UINT)run()); }

