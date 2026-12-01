#include "brillo.h"

typedef struct { Level v; int64_t baseline; } View;
typedef struct { uint64_t through; UINT n; View items[]; } Frame;
static SRWLOCK lock=SRWLOCK_INIT;
static Job *work, **tail=&work;
static volatile LONG dirty=1, finishing, suspended;
static HANDLE workEvent;
static Frame *frame;
static Job *history, **historyTail=&history;
static uint64_t serial,lastTick;
static Pulse latest;
static BOOL displayed;

void topology_changed(void) {
    InterlockedExchange(&dirty,1);
    if (workEvent) SetEvent(workEvent);
}
void power_changed(BOOL sleeping) {
    InterlockedExchange(&suspended,sleeping);
    topology_changed();
}
static void publish(Topology *top,uint64_t through) {
    UINT n=0; for (Device *d=top->head;d;d=d->next) ++n;
    Frame *f=alloc(sizeof(*f)+n*sizeof(View)); if (!f) return;
    f->through=through; f->n=n;
    UINT i=0;
    for (Device *d=top->head;d;d=d->next,i++) { f->items[i].v=d->v; f->items[i].baseline=d->v.goal; }
    if (!PostThreadMessageW(uiTid,M_FRAME,(WPARAM)f,0)) release(f);
}
static Job *take_jobs(void) {
    AcquireSRWLockExclusive(&lock);
    Job *list=work; work=NULL; tail=&work;
    ReleaseSRWLockExclusive(&lock);
    return list;
}
static DWORD WINAPI hardware_thread(void *unused) {
    (void)unused;
    Topology top={0}; uint64_t done=0;
    HANDLE bus=CreateMutexW(NULL,FALSE,BUS_NAME);
    for (;;) {
        WaitForSingleObject(workEvent,INFINITE);
        if (InterlockedCompareExchange(&suspended,0,0)) {
            discard(&top);
            if (!InterlockedCompareExchange(&finishing,0,0)) continue;
            Job *list=take_jobs();
            while (list) { Job *j=list; list=j->next; acknowledge(j->p.client,FALSE); release(j); }
            break;
        }
        if (bus) WaitForSingleObject(bus,INFINITE);
        if (InterlockedExchange(&dirty,0)) { discard(&top); discover(&top); publish(&top,done); }
        /* Snapshot the ordered batch after probing. While the cable is busy,
           new pulses accumulate for the next write without a debounce delay. */
        Job *jobs=take_jobs();
        if (jobs) {
            BOOL ok=apply_jobs(&top,jobs,TRUE);
            InterlockedIncrement(&info->batches);
            if (!ok) { InterlockedIncrement(&info->failures); InterlockedExchange(&dirty,1); }
            if (cfg.log) log_text(ok?L"Ajuste fisico completado.":L"Fallo de ajuste fisico.");
            while (jobs) {
                Job *j=jobs; jobs=j->next; done=j->seq;
                acknowledge(j->p.client,j->ok); release(j);
            }
            publish(&top,done);
        }
        if (bus) ReleaseMutex(bus);
        if (InterlockedCompareExchange(&finishing,0,0)) {
            AcquireSRWLockShared(&lock); BOOL empty=!work; ReleaseSRWLockShared(&lock);
            if (empty) break;
        }
    }
    discard(&top); panel_wmi_close(); if (bus) CloseHandle(bus);
    PostThreadMessageW(uiTid,M_DONE,0,0); return 0;
}
static const Level *under_cursor(uint64_t monitor) {
    for (UINT i=0;frame && i<frame->n;i++) {
        Level *v=&frame->items[i].v;
        if (v->usable && (UINT_PTR)v->monitor==(UINT_PTR)monitor) return v;
    }
    return NULL;
}
static void draw(BOOL input) {
    if (!cfg.osd || !lastTick || GetTickCount64()-lastTick>=OSD_MS) return;
    const Level *first=NULL,*external=NULL;
    for (UINT i=0;frame && i<frame->n;i++) {
        View *r=&frame->items[i]; r->v.goal=r->baseline;
        if (!r->v.usable) continue;
        if (!first) first=&r->v;
        if (!external && !r->v.internal) external=&r->v;
    }
    int relative=0;
    for (Job *j=history;j;j=j->next) {
        const Level *under=under_cursor(j->p.monitor);
        for (UINT i=0;frame && i<frame->n;i++) {
            Level *v=&frame->items[i].v;
            if (select_level(cfg.mode,(HMONITOR)(UINT_PTR)j->p.monitor,v,first,external,under)) shift_level(v,j->p.delta);
        }
        if (j->p.monitor==latest.monitor) {
            relative+=j->p.delta; if (relative>100) relative=100; if (relative< -100) relative=-100;
        }
    }
    osd_begin();
    const Level *under=under_cursor(latest.monitor);
    if (first) {
        for (UINT i=0;i<frame->n;i++) {
            Level *v=&frame->items[i].v;
            if (select_level(cfg.mode,(HMONITOR)(UINT_PTR)latest.monitor,v,first,external,under)) {
                if (!history) v->goal=100LL*(v->current-v->min);
                osd_show(v->monitor,percent(v),FALSE);
            }
        }
    } else if (history) {
        osd_show((HMONITOR)(UINT_PTR)latest.monitor,relative,TRUE);
    }
    osd_end();
    if (input && info->windows) {
        GdiFlush();
        LONG us=elapsed_us(latest.qpc,counter());
        if (displayed) {
            info->warmPaintUs=us;
            if (us>info->maxWarmPaintUs) info->maxWarmPaintUs=us;
        } else info->firstPaintUs=us;
        displayed=TRUE; InterlockedIncrement(&info->paintings);
    }
}
static void accept(Pulse p) {
    p.monitor=(UINT_PTR)MonitorFromPoint(p.cursor,MONITOR_DEFAULTTONEAREST);
    Job *j=alloc(sizeof(*j)), *preview=alloc(sizeof(*preview));
    if (!j || !preview) { release(j); release(preview); acknowledge(p.client,FALSE); return; }
    j->p=p; j->seq=++serial; *preview=*j;
    *historyTail=preview; historyTail=&preview->next;
    latest=p; lastTick=p.tick;
    AcquireSRWLockExclusive(&lock); *tail=j; tail=&j->next; ReleaseSRWLockExclusive(&lock);
}
static void reconcile(Frame *f) {
    release(frame); frame=f;
    while (history && history->seq<=f->through) { Job *j=history; history=j->next; release(j); }
    if (!history) historyTail=&history;
    draw(FALSE);
}
int engine_run(DWORD parent) {
    HANDLE mapping=OpenFileMappingW(FILE_MAP_WRITE,FALSE,INFO_NAME);
    if (!mapping) return 2;
    info=MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,sizeof(*info));
    if (!info || info->pid!=parent || info->magic!=MAGIC ||
        InterlockedCompareExchange(&info->enginePid,(LONG)GetCurrentProcessId(),0)!=0) return 2;
    HANDLE owner=OpenProcess(SYNCHRONIZE,FALSE,parent), wake=wake_event(parent,FALSE);
    if (!owner || !wake) return 2;
    cfg=info->cfg; uiTid=GetCurrentThreadId();
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL);
    MSG msg; PeekMessageW(&msg,NULL,0,0,PM_NOREMOVE);
    workEvent=CreateEventW(NULL,FALSE,FALSE,NULL);
    if (!workEvent || !osd_init()) return 2;
    HANDLE worker=CreateThread(NULL,0,hardware_thread,NULL,0,NULL);
    if (!worker) return 2;
    SetEvent(workEvent);
    HANDLE waits[2]={owner,wake}; BOOL running=TRUE,listening=FALSE;
    while (running) {
        DWORD timeout=INFINITE;
        if (lastTick) {
            uint64_t age=GetTickCount64()-lastTick;
            if (age>=OSD_MS) { osd_clear(); lastTick=0; } else timeout=(DWORD)(OSD_MS-age);
        }
        DWORD result=MsgWaitForMultipleObjectsEx(2,waits,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if (result==WAIT_OBJECT_0 || result==WAIT_FAILED) break;
        UINT32 r=(UINT32)info->read;
        UINT32 end=(UINT32)InterlockedCompareExchange(&info->written,0,0);
        if (r!=end) {
            do {
                Pulse p=info->ring[r%RING]; ++r;
                accept(p);
            } while (r!=end);
            draw(TRUE); SetEvent(workEvent);
            InterlockedExchange(&info->read,(LONG)r);
            PostThreadMessageW(info->tid,M_SPACE,0,0);
            if (!listening) { osd_listen(); listening=TRUE; }
        }
        while (PeekMessageW(&msg,NULL,0,0,PM_REMOVE)) {
            if (!msg.hwnd && msg.message==M_FRAME) reconcile((Frame*)msg.wParam);
            else if (!msg.hwnd && msg.message==M_DONE) running=FALSE;
            else DispatchMessageW(&msg);
        }
        if (info->ending && info->written==info->read && !InterlockedExchange(&finishing,1)) SetEvent(workEvent);
    }
    InterlockedExchange(&finishing,1); SetEvent(workEvent);
    WaitForSingleObject(worker,INFINITE); CloseHandle(worker);
    osd_shutdown(); release(frame);
    while (history) { Job *j=history; history=j->next; release(j); }
    CloseHandle(workEvent); CloseHandle(owner); CloseHandle(wake);
    UnmapViewOfFile(info); CloseHandle(mapping); return 0;
}
