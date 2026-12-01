#ifndef BRILLO_H
#define BRILLO_H
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0a00
#endif
#define PSAPI_VERSION 2
#include <windows.h>
#include <psapi.h>
#include <stdint.h>

#define MUTEX_NAME L"Local\\BrilloMonitorHotkeys"
#define INFO_NAME  L"Local\\BrilloMonitor.Nativo.4"
#define BUS_NAME   L"Local\\BrilloMonitor.Bus.4"
#define CACHE_MS 1500
#define OSD_MS 900
#define RING 128u
#define MAGIC 0x424d4e34
#define M_SPACE   (WM_APP+1)
#define M_STARTED (WM_APP+2)
#define M_ACK     (WM_APP+3)
#define M_FRAME   (WM_APP+4)
#define M_DONE    (WM_APP+5)
#define M_STOP    (WM_APP+6)
#define M_INPUT   (WM_APP+100) /* signed delta + 100 in the message number */
enum Mode { CURSOR, EXTERNAL_FIRST, ALL };
typedef struct { UINT mods, vk; WCHAR label[80]; } Key;
typedef struct { Key down, up; int step, mode, osd, log; } Config;
typedef struct {
    uint64_t monitor, tick;
    int64_t qpc;
    DWORD client;
    int delta;
    POINT cursor;
} Pulse;
/* All fields crossing a PE architecture boundary have a fixed width. The producer
   publishes a complete slot with InterlockedExchange before waking the consumer. */
typedef struct {
    DWORD magic, pid, tid, reserved;
    Config cfg;
    int64_t entryQpc, readyQpc, freq;
    volatile LONG written, read, ending, enginePid;
    volatile LONG inputs, physicalWrites, enumerations, batches, retries, failures;
    volatile LONG lastDispatchUs, firstPaintUs, warmPaintUs, maxWarmPaintUs, paintings;
    volatile LONG windows, engines;
    Pulse ring[RING];
} Shared;
typedef struct Job { struct Job *next; Pulse p; uint64_t seq; BOOL ok; } Job;

extern Config cfg;
extern Shared *info;
extern DWORD uiTid;
extern WCHAR *exePath;
void *alloc(SIZE_T bytes);
void release(void *ptr);
void copy_text(WCHAR *to, UINT cap, const WCHAR *from);
BOOL eq(const WCHAR *a, const WCHAR *b);
BOOL parse_int(const WCHAR *s,int *out);
void read_config(void);
const WCHAR *mode_name(int mode);
HANDLE wake_event(DWORD pid, BOOL create);
HMONITOR cursor_monitor(void);
int64_t counter(void);
LONG elapsed_us(int64_t from, int64_t to);
void output(const WCHAR *s);
void log_text(const WCHAR *s);
void acknowledge(DWORD tid, BOOL ok);
void heap_trim(void);

typedef struct {
    HMONITOR monitor;
    BOOL internal, usable;
    WCHAR name[128], path[160];
    UINT ordinal;
    DWORD min, max, current;
    int64_t goal; /* (raw brightness - minimum) * 100, preserves fractional steps */
} Level;
enum Backend { UNAVAILABLE, DDC, LCD, WMI };
typedef struct Device {
    struct Device *next;
    Level v;
    enum Backend backend;
    HANDLE h;
    BYTE levels[256], policy, ac, dc;
    DWORD nlevels;
    WCHAR wmiPath[384];
    int64_t before;
    BOOL selected, failed;
} Device;
typedef struct { Device *head, **tail; } Topology;
void discover(Topology *t);
void discard(Topology *t);
BOOL apply_jobs(Topology *t, Job *jobs, BOOL allowRetry);
void status_hardware(void);
BOOL direct_adjust(Pulse p);
BOOL select_level(int mode, HMONITOR cursor, const Level *item,
                  const Level *first, const Level *external, const Level *under);
void shift_level(Level *v, int delta);
int percent(const Level *v);
BOOL panel_wmi_open(Device *d);
BOOL panel_wmi_set(Device *d, BYTE target);
void panel_wmi_close(void);

BOOL osd_init(void);
void osd_listen(void);
void osd_begin(void);
void osd_show(HMONITOR monitor, int value, BOOL relative);
void osd_end(void);
void osd_clear(void);
void osd_shutdown(void);
void topology_changed(void);
void power_changed(BOOL sleeping);
int engine_run(DWORD parent);
#endif
