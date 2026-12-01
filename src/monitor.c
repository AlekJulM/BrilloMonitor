#include "brillo.h"
#include <winioctl.h>
#include <ntddvdeo.h>
#include <physicalmonitorenumerationapi.h>
#include <highlevelmonitorconfigurationapi.h>

static __typeof__(&GetNumberOfPhysicalMonitorsFromHMONITOR) countPhysical;
static __typeof__(&GetPhysicalMonitorsFromHMONITOR) getPhysical;
static __typeof__(&DestroyPhysicalMonitor) dropPhysical;
static __typeof__(&GetMonitorBrightness) getBrightness;
static __typeof__(&SetMonitorBrightness) setBrightness;
static HMODULE dxva;
static void load_ddc(void) {
    if (dxva) return;
    dxva=LoadLibraryExW(L"dxva2.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dxva) return;
#define LOAD(v,f) v=(__typeof__(v))GetProcAddress(dxva,#f)
    LOAD(countPhysical,GetNumberOfPhysicalMonitorsFromHMONITOR);
    LOAD(getPhysical,GetPhysicalMonitorsFromHMONITOR); LOAD(dropPhysical,DestroyPhysicalMonitor);
    LOAD(getBrightness,GetMonitorBrightness); LOAD(setBrightness,SetMonitorBrightness);
#undef LOAD
}
typedef struct {
    Topology *top;
    DISPLAYCONFIG_PATH_INFO *paths;
    UINT32 npaths;
    UINT32 internalPaths;
    BOOL lcdAssigned;
} Enumeration;
static void active_paths(Enumeration *e) {
    for (int tries=0;tries<3;tries++) {
        UINT32 np,nm;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&np,&nm)!=ERROR_SUCCESS || !np) break;
        DISPLAYCONFIG_PATH_INFO *paths=alloc((SIZE_T)np*sizeof(*paths));
        DISPLAYCONFIG_MODE_INFO *modes=alloc((SIZE_T)nm*sizeof(*modes));
        if (!paths || !modes) { release(paths); release(modes); break; }
        LONG rc=QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&np,paths,&nm,modes,NULL);
        release(modes);
        if (!rc) { e->paths=paths; e->npaths=np; return; }
        release(paths);
        if (rc!=ERROR_INSUFFICIENT_BUFFER) break;
    }
}
static BOOL is_internal(DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY t) {
    return t==DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL || t==DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS ||
           t==DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED || t==DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED;
}
static BOOL lcd_open(Device *d) {
    HANDLE h=CreateFileW(L"\\\\.\\LCD",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
    if (h==INVALID_HANDLE_VALUE) return FALSE;
    DISPLAY_BRIGHTNESS x; DWORD bytes=0;
    if (!DeviceIoControl(h,IOCTL_VIDEO_QUERY_DISPLAY_BRIGHTNESS,NULL,0,&x,sizeof(x),&bytes,NULL) || bytes<sizeof(x) ||
        !DeviceIoControl(h,IOCTL_VIDEO_QUERY_SUPPORTED_BRIGHTNESS,NULL,0,d->levels,sizeof(d->levels),&bytes,NULL) || !bytes) {
        CloseHandle(h); return FALSE;
    }
    d->h=h; d->policy=x.ucDisplayPolicy; d->ac=x.ucACBrightness; d->dc=x.ucDCBrightness;
    if (d->policy!=DISPLAYPOLICY_AC && d->policy!=DISPLAYPOLICY_DC) {
        SYSTEM_POWER_STATUS power; d->policy=(GetSystemPowerStatus(&power) && power.ACLineStatus==0) ? DISPLAYPOLICY_DC : DISPLAYPOLICY_AC;
    }
    d->v.min=0; d->v.max=100; d->v.current=d->policy==DISPLAYPOLICY_AC?d->ac:d->dc;
    d->nlevels=bytes; d->backend=LCD;
    return TRUE;
}
static Device *add_device(Enumeration *e,HMONITOR mon) {
    Device *d=alloc(sizeof(*d)); if (!d) return NULL;
    *e->top->tail=d; e->top->tail=&d->next; d->v.monitor=mon;
    return d;
}
static BOOL CALLBACK enumerate_monitor(HMONITOR mon,HDC dc,LPRECT rect,LPARAM arg) {
    (void)dc; (void)rect;
    Enumeration *e=(Enumeration*)arg;
    MONITORINFOEXW mi={.cbSize=sizeof(mi)};
    GetMonitorInfoW(mon,(MONITORINFO*)&mi);
    DWORD count=0;
    PHYSICAL_MONITOR *phys=NULL;
    if (countPhysical && getPhysical && dropPhysical && getBrightness && setBrightness &&
        countPhysical(mon,&count) && count && SIZE_MAX/count>=sizeof(*phys)) {
        phys=alloc(sizeof(*phys)*count);
        if (phys && !getPhysical(mon,count,phys)) { release(phys); phys=NULL; }
    }
    if (!phys) count=0;
    /* A source can drive cloned targets. Keep one entry per physical handle and
       per active path, including paths whose driver exposes no DDC handle. */
    UINT matched=0;
    for (UINT i=0;i<e->npaths || matched<count || !matched;i++) {
        DISPLAYCONFIG_TARGET_DEVICE_NAME target={.header={.type=DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,.size=sizeof(target)}};
        BOOL internal=FALSE, hasPath=i<e->npaths;
        if (hasPath) {
            DISPLAYCONFIG_PATH_INFO *p=&e->paths[i];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME src={.header={.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,.size=sizeof(src),
                .adapterId=p->sourceInfo.adapterId,.id=p->sourceInfo.id}};
            if (DisplayConfigGetDeviceInfo(&src.header) || !eq(src.viewGdiDeviceName,mi.szDevice)) continue;
            target.header.adapterId=p->targetInfo.adapterId; target.header.id=p->targetInfo.id;
            DisplayConfigGetDeviceInfo(&target.header);
            internal=is_internal(p->targetInfo.outputTechnology);
        }
        Device *d=add_device(e,mon);
        if (!d) break;
        d->v.internal=internal; d->v.ordinal=matched;
        copy_text(d->v.name,128,*target.monitorFriendlyDeviceName?target.monitorFriendlyDeviceName:
                  matched<count?phys[matched].szPhysicalMonitorDescription:mi.szDevice);
        copy_text(d->v.path,160,*target.monitorDevicePath?target.monitorDevicePath:mi.szDevice);
        if (internal && e->internalPaths==1 && !e->lcdAssigned && lcd_open(d)) e->lcdAssigned=TRUE;
        else if (internal && panel_wmi_open(d)) d->backend=WMI;
        else if (matched<count && getBrightness(phys[matched].hPhysicalMonitor,&d->v.min,&d->v.current,&d->v.max) &&
                 d->v.max>d->v.min && d->v.current>=d->v.min && d->v.current<=d->v.max) {
            d->backend=DDC; d->h=phys[matched].hPhysicalMonitor; phys[matched].hPhysicalMonitor=NULL;
        }
        d->v.usable=d->backend!=UNAVAILABLE;
        if (d->v.usable) d->v.goal=100LL*(d->v.current-d->v.min);
        ++matched;
    }
    for (DWORD j=0;j<count;j++) if (phys[j].hPhysicalMonitor) dropPhysical(phys[j].hPhysicalMonitor);
    release(phys);
    return TRUE;
}
void discover(Topology *t) {
    t->head=NULL; t->tail=&t->head;
    load_ddc(); Enumeration e={.top=t}; active_paths(&e);
    for (UINT32 i=0;i<e.npaths;i++) if (is_internal(e.paths[i].targetInfo.outputTechnology)) ++e.internalPaths;
    EnumDisplayMonitors(NULL,NULL,enumerate_monitor,(LPARAM)&e);
    release(e.paths);
    if (info && GetCurrentProcessId()==(DWORD)info->enginePid) InterlockedIncrement(&info->enumerations);
}
void discard(Topology *t) {
    Device *n;
    for (Device *d=t->head;d;d=n) {
        n=d->next;
        if (d->backend==DDC && d->h) dropPhysical(d->h);
        if (d->backend==LCD && d->h) CloseHandle(d->h);
        release(d);
    }
    t->head=NULL; t->tail=&t->head;
}
void shift_level(Level *v,int delta) {
    int64_t range=(int64_t)v->max-v->min;
    int64_t next=v->goal+delta*range, limit=100*range;
    v->goal=next<0?0:next>limit?limit:next;
}
int percent(const Level *v) {
    int64_t range=(int64_t)v->max-v->min;
    return range?(int)((v->goal+range/2)/range):0;
}
BOOL select_level(int mode,HMONITOR cursor,const Level *item,const Level *first,const Level *external,const Level *under) {
    (void)cursor;
    if (!item->usable) return FALSE;
    if (mode==ALL) return TRUE;
    const Level *target=mode==CURSOR && under?under:external?external:first;
    return item==target;
}
static BOOL write_goal(Device *d) {
    DWORD raw=d->v.min+(DWORD)((d->v.goal+50)/100);
    if (d->nlevels) {
        DWORD best=raw, distance=~0u;
        for (DWORD i=0;i<d->nlevels;i++) {
            DWORD level=d->levels[i];
            DWORD diff=level>raw?level-raw:raw-level;
            if (diff<distance) { best=level; distance=diff; }
        }
        raw=best;
    }
    if (raw==d->v.current) return TRUE;
    BOOL ok=FALSE;
    if (d->backend==DDC) ok=setBrightness(d->h,raw);
    if (d->backend==LCD) {
        DISPLAY_BRIGHTNESS x={d->policy,d->ac,d->dc};
        if (d->policy==DISPLAYPOLICY_AC) x.ucACBrightness=(BYTE)raw; else x.ucDCBrightness=(BYTE)raw;
        DWORD bytes; ok=DeviceIoControl(d->h,IOCTL_VIDEO_SET_DISPLAY_BRIGHTNESS,&x,sizeof(x),NULL,0,&bytes,NULL);
        if (ok) { d->ac=x.ucACBrightness; d->dc=x.ucDCBrightness; }
    }
    if (d->backend==WMI) ok=panel_wmi_set(d,(BYTE)raw);
    if (ok) {
        d->v.current=raw;
        if (info) InterlockedIncrement(&info->physicalWrites);
    }
    return ok;
}
static BOOL same_device(const Device *a,const Device *b) {
    return a->v.ordinal==b->v.ordinal && eq(a->v.path,b->v.path);
}
static void plan(Topology *t,Job *jobs,BOOL verify) {
    const Level *first=NULL,*external=NULL;
    for (Device *d=t->head;d;d=d->next) if (d->v.usable) {
        if (!first) first=&d->v;
        if (!external && !d->v.internal) external=&d->v;
    }
    for (Job *j=jobs;j;j=j->next) {
        HMONITOR cursor=(HMONITOR)(UINT_PTR)j->p.monitor;
        const Level *under=NULL;
        for (Device *d=t->head;d;d=d->next) if (d->v.usable && d->v.monitor==cursor) { under=&d->v; break; }
        j->ok=first!=NULL;
        for (Device *d=t->head;d;d=d->next) if (select_level(cfg.mode,cursor,&d->v,first,external,under)) {
            if (verify) { if (d->failed) j->ok=FALSE; }
            else { d->selected=TRUE; shift_level(&d->v,j->p.delta); }
        }
    }
}
static BOOL execute_plan(Topology *t,Job *jobs) {
    for (Device *d=t->head;d;d=d->next) { d->before=d->v.goal; d->selected=FALSE; d->failed=FALSE; }
    plan(t,jobs,FALSE);
    BOOL failed=FALSE;
    for (Device *d=t->head;d;d=d->next) {
        if (d->selected && !write_goal(d)) { d->failed=TRUE; failed=TRUE; }
    }
    plan(t,jobs,TRUE);
    if (!jobs->ok) failed=TRUE;
    return !failed;
}
static BOOL try_alternatives(Topology *t,Job *jobs) {
    while (cfg.mode!=ALL) {
        /* Reroute the original ordered batch from its saved baselines.
           Preserve clamping when commands for two screens converge on one. */
        BOOL removed=FALSE;
        for (Device *d=t->head;d;d=d->next) {
            if (d->failed && d->v.usable) { d->v.usable=FALSE; removed=TRUE; }
            d->v.goal=d->before;
        }
        if (!removed) break;
        if (execute_plan(t,jobs)) return TRUE;
    }
    return FALSE;
}
BOOL apply_jobs(Topology *t,Job *jobs,BOOL retry) {
    if (execute_plan(t,jobs)) return TRUE;
    if (retry) {
        if (info) InterlockedIncrement(&info->retries);
        Topology old=*t;
        /* Keep absolute pre-batch goals for known identities. A write can reach
           the monitor even when the driver reports failure. Never add it twice. */
        discover(t);
        for (Device *n=t->head;n;n=n->next) for (Device *d=old.head;d;d=d->next) {
            if (same_device(n,d) && d->v.usable && n->v.min==d->v.min && n->v.max==d->v.max) n->v.goal=d->before;
        }
        discard(&old);
        if (execute_plan(t,jobs)) return TRUE;
        if (try_alternatives(t,jobs)) return TRUE;
    }
    BOOL ok=TRUE;
    for (Job *j=jobs;j;j=j->next) if (!j->ok) ok=FALSE;
    return ok;
}
static const WCHAR *backend_name(enum Backend b) {
    return b==DDC?L"DDC/CI":b==LCD?L"LCD/IOCTL":b==WMI?L"WMI":L"sin control de brillo";
}
void status_hardware(void) {
    Topology t; discover(&t);
    DWORD external=0,internal=0;
    for (Device *d=t.head;d;d=d->next) if (d->v.internal) internal++; else external++;
    WCHAR line[540]; wsprintfW(line,L"ExternalCount    : %lu\r\n",external); output(line);
    for (Device *d=t.head;d;d=d->next) {
        if (d->v.usable)
            wsprintfW(line,L"%-16s : %s | %s | %u%% (Min=%lu, Current=%lu, Max=%lu)\r\n",
                d->v.internal?L"InternalPanel":L"ExternalMonitor",d->v.name,backend_name(d->backend),
                percent(&d->v),d->v.min,d->v.current,d->v.max);
        else wsprintfW(line,L"%-16s : %s | %s\r\n",d->v.internal?L"InternalPanel":L"ExternalMonitor",d->v.name,backend_name(d->backend));
        output(line);
    }
    if (!internal) output(L"InternalPanel    : N/A (sin panel integrado activo)\r\n");
    discard(&t); panel_wmi_close();
}
BOOL direct_adjust(Pulse p) {
    HANDLE bus=CreateMutexW(NULL,FALSE,BUS_NAME); if (!bus) return FALSE;
    WaitForSingleObject(bus,INFINITE);
    Topology t; discover(&t); Job j={.p=p}; BOOL ok=apply_jobs(&t,&j,TRUE);
    discard(&t); panel_wmi_close(); ReleaseMutex(bus); CloseHandle(bus);
    return ok;
}
