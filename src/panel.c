/* WDDM internal-panel fallback. COM is initialized only by a hardware thread
   in a burst or by a one-shot command. The resident never loads the WMI client. */
#define COBJMACROS
#include "brillo.h"
#include <wbemidl.h>

static const GUID locatorClass={0x4590f811,0x1d3a,0x11d0,{0x89,0x1f,0,0xaa,0,0x4b,0x2e,0x24}};
static const GUID locatorIID={0xdc12a687,0x737f,0x11cf,{0x88,0x4d,0,0xaa,0,0x4b,0x2e,0x24}};
static HMODULE ole, aut;
static IWbemServices *service;
static BOOL tried, initialized;
static __typeof__(&CoInitializeEx) coInit;
static __typeof__(&CoUninitialize) coEnd;
static __typeof__(&CoCreateInstance) coCreate;
static __typeof__(&CoSetProxyBlanket) coBlanket;
static __typeof__(&SysAllocString) bstr;
static __typeof__(&SysFreeString) freeBstr;
static __typeof__(&VariantClear) clearVar;
static __typeof__(&SafeArrayAccessData) accessArray;
static __typeof__(&SafeArrayUnaccessData) unaccessArray;

#define RESOLVE(mod,var,fn) if (!((var)=(__typeof__(var))GetProcAddress(mod,#fn))) return FALSE
static BOOL connect_wmi(void) {
    if (tried) return service!=NULL;
    tried=TRUE;
    ole=LoadLibraryExW(L"ole32.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    aut=LoadLibraryExW(L"oleaut32.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ole || !aut) return FALSE;
    RESOLVE(ole,coInit,CoInitializeEx); RESOLVE(ole,coEnd,CoUninitialize);
    RESOLVE(ole,coCreate,CoCreateInstance); RESOLVE(ole,coBlanket,CoSetProxyBlanket);
    RESOLVE(aut,bstr,SysAllocString); RESOLVE(aut,freeBstr,SysFreeString);
    RESOLVE(aut,clearVar,VariantClear); RESOLVE(aut,accessArray,SafeArrayAccessData);
    RESOLVE(aut,unaccessArray,SafeArrayUnaccessData);
    if (FAILED(coInit(NULL,COINIT_MULTITHREADED))) return FALSE;
    initialized=TRUE;
    IWbemLocator *loc=NULL;
    if (FAILED(coCreate(&locatorClass,NULL,CLSCTX_INPROC_SERVER,&locatorIID,(void**)&loc))) return FALSE;
    BSTR ns=bstr(L"ROOT\\WMI");
    HRESULT hr=IWbemLocator_ConnectServer(loc,ns,NULL,NULL,NULL,WBEM_FLAG_CONNECT_USE_MAX_WAIT,NULL,NULL,&service);
    freeBstr(ns); IWbemLocator_Release(loc);
    if (FAILED(hr)) return FALSE;
    hr=coBlanket((IUnknown*)service,RPC_C_AUTHN_WINNT,RPC_C_AUTHZ_NONE,NULL,RPC_C_AUTHN_LEVEL_CALL,
                 RPC_C_IMP_LEVEL_IMPERSONATE,NULL,EOAC_NONE);
    if (FAILED(hr)) { IWbemServices_Release(service); service=NULL; }
    return service!=NULL;
}
static BOOL instance_matches(const WCHAR *devicePath, const WCHAR *instance) {
    /* DisplayConfig uses \\?\DISPLAY#...#...#{GUID}; WMI uses DISPLAY\...\..._0. */
    if (devicePath[0]!=L'\\'||devicePath[1]!=L'\\') return FALSE;
    WCHAR id[160]; UINT n=0; const WCHAR *p=devicePath+4;
    while (*p && n+1<160) {
        if (*p==L'#' && p[1]==L'{') break;
        id[n++]=*p==L'#'?L'\\':*p; ++p;
    }
    id[n]=0;
    return n && lstrlenW(instance) >= (int)n && CompareStringOrdinal(id,n,instance,n,TRUE)==CSTR_EQUAL &&
           (instance[n]==0 || instance[n]==L'_');
}
BOOL panel_wmi_open(Device *d) {
    if (!connect_wmi()) return FALSE;
    IEnumWbemClassObject *enumerator=NULL;
    BSTR cls=bstr(L"WmiMonitorBrightness");
    HRESULT hr=IWbemServices_CreateInstanceEnum(service,cls,WBEM_FLAG_FORWARD_ONLY|WBEM_FLAG_RETURN_IMMEDIATELY,NULL,&enumerator);
    freeBstr(cls);
    if (FAILED(hr)) return FALSE;
    BOOL found=FALSE;
    IWbemClassObject *obj; ULONG count=0;
    while (IEnumWbemClassObject_Next(enumerator,2000,1,&obj,&count)==WBEM_S_NO_ERROR && count==1) {
        VARIANT id={0},cur={0},levels={0},active={0};
        IWbemClassObject_Get(obj,L"InstanceName",0,&id,NULL,NULL);
        IWbemClassObject_Get(obj,L"CurrentBrightness",0,&cur,NULL,NULL);
        IWbemClassObject_Get(obj,L"Active",0,&active,NULL,NULL);
        if (V_VT(&id)==VT_BSTR && V_VT(&cur)==VT_UI1 && V_UI1(&cur)<=100 &&
            (V_VT(&active)!=VT_BOOL || V_BOOL(&active)) && instance_matches(d->v.path,V_BSTR(&id))) {
            WCHAR *out=d->wmiPath;
            copy_text(out,384,L"WmiMonitorBrightnessMethods.InstanceName=\"");
            UINT j=lstrlenW(out);
            const WCHAR *s=V_BSTR(&id);
            while (*s && j+3<384) {
                if (*s==L'\\'||*s==L'\"') out[j++]=L'\\';
                out[j++]=*s++;
            }
            if (!*s) {
                out[j++]=L'\"'; out[j]=0;
                d->v.current=V_UI1(&cur); d->v.min=0; d->v.max=100;
                IWbemClassObject_Get(obj,L"Level",0,&levels,NULL,NULL);
                if (V_VT(&levels)==(VT_ARRAY|VT_UI1) && V_ARRAY(&levels) && V_ARRAY(&levels)->cDims==1) {
                    BYTE *data=NULL; SAFEARRAY *sa=V_ARRAY(&levels);
                    if (SUCCEEDED(accessArray(sa,(void**)&data))) {
                        for (ULONG i=0;i<sa->rgsabound[0].cElements && d->nlevels<256;i++)
                            if (data[i]<=100) d->levels[d->nlevels++]=data[i];
                        unaccessArray(sa);
                    }
                }
                found=TRUE;
            }
        }
        clearVar(&active); clearVar(&id); clearVar(&cur); clearVar(&levels);
        IWbemClassObject_Release(obj);
        if (found) break;
    }
    IEnumWbemClassObject_Release(enumerator);
    return found;
}
BOOL panel_wmi_set(Device *d, BYTE value) {
    BSTR cls=bstr(L"WmiMonitorBrightnessMethods"), meth=bstr(L"WmiSetBrightness"), path=bstr(d->wmiPath);
    IWbemClassObject *type=NULL,*def=NULL,*args=NULL,*result=NULL;
    HRESULT hr=IWbemServices_GetObject(service,cls,0,NULL,&type,NULL);
    if (SUCCEEDED(hr)) hr=IWbemClassObject_GetMethod(type,meth,0,&def,NULL);
    if (SUCCEEDED(hr)) hr=IWbemClassObject_SpawnInstance(def,0,&args);
    VARIANT v={0}, ret={0}; V_VT(&v)=VT_I4; V_I4(&v)=0;
    if (SUCCEEDED(hr)) hr=IWbemClassObject_Put(args,L"Timeout",0,&v,0);
    V_VT(&v)=VT_UI1; V_UI1(&v)=value;
    if (SUCCEEDED(hr)) hr=IWbemClassObject_Put(args,L"Brightness",0,&v,0);
    if (SUCCEEDED(hr)) hr=IWbemServices_ExecMethod(service,path,meth,0,NULL,args,&result,NULL);
    if (SUCCEEDED(hr) && result) hr=IWbemClassObject_Get(result,L"ReturnValue",0,&ret,NULL,NULL);
    BOOL ok=SUCCEEDED(hr) && (V_VT(&ret)==VT_I4 || V_VT(&ret)==VT_UI4) && V_UI4(&ret)==0;
    clearVar(&ret);
    if (result) IWbemClassObject_Release(result);
    if (args) IWbemClassObject_Release(args);
    if (def) IWbemClassObject_Release(def);
    if (type) IWbemClassObject_Release(type);
    freeBstr(cls); freeBstr(meth); freeBstr(path);
    return ok;
}
void panel_wmi_close(void) {
    if (service) { IWbemServices_Release(service); service=NULL; }
    if (initialized) { coEnd(); initialized=FALSE; }
    if (aut) { FreeLibrary(aut); aut=NULL; }
    if (ole) { FreeLibrary(ole); ole=NULL; }
    tried=FALSE;
}
