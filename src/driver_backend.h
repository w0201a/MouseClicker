#ifndef CLICKER_DRIVER_BACKEND_H
#define CLICKER_DRIVER_BACKEND_H

/* Optional dynamically loaded Interception ABI. No upstream implementation or
   binaries are included in this MIT-licensed source tree. See THIRD_PARTY.md. */
typedef struct {
    USHORT state,flags;
    SHORT rolling;
    LONG x,y;
    ULONG information;
} DriverMouseReport;
_Static_assert(sizeof(DriverMouseReport)==20,"Unexpected driver mouse report ABI");
typedef void *(__cdecl *DriverCreate)(void);
typedef void (__cdecl *DriverDestroy)(void *);
typedef int (__cdecl *DriverSend)(void *,int,const void *,unsigned int);
typedef unsigned int (__cdecl *DriverHardwareId)(void *,int,void *,unsigned int);
enum DriverStatus { DRIVER_DISABLED,DRIVER_DLL_MISSING,DRIVER_DLL_INVALID,DRIVER_UNAVAILABLE,DRIVER_NO_MOUSE,DRIVER_CONNECTED,DRIVER_OUTPUT_FAILED };
typedef struct {
    HMODULE module;
    void *context;
    DriverDestroy destroy;
    DriverSend send;
    DriverHardwareId hardware_id;
    DWORD status,error,devices;
    int device;
    WCHAR hardware[192];
} DriverBackend;

static void driver_close(DriverBackend *d) {
    if(d->context&&d->destroy)d->destroy(d->context);
    if(d->module)FreeLibrary(d->module);
    zero(d,sizeof(*d));
}
static void driver_open(DriverBackend *d,DWORD requested) {
    driver_close(d);WCHAR path[MAX_PATH];DWORD n=GetModuleFileNameW(0,path,MAX_PATH);
    if(!n||n>=MAX_PATH){d->status=DRIVER_DLL_INVALID;d->error=ERROR_FILENAME_EXCED_RANGE;return;}
    while(n&&path[n-1]!=L'\\')n--;
    static const WCHAR suffix[]=L"drivers\\interception.dll";
    if(n+sizeof(suffix)/sizeof(WCHAR)>MAX_PATH){d->status=DRIVER_DLL_INVALID;d->error=ERROR_FILENAME_EXCED_RANGE;return;}
    for(UINT i=0;i<sizeof(suffix)/sizeof(WCHAR);i++)path[n+i]=suffix[i];
    if(GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES){d->status=DRIVER_DLL_MISSING;d->error=GetLastError();return;}
    d->module=LoadLibraryExW(path,0,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!d->module){d->status=DRIVER_DLL_INVALID;d->error=GetLastError();return;}
    DriverCreate create=(DriverCreate)(void*)GetProcAddress(d->module,"interception_create_context");
    d->destroy=(DriverDestroy)(void*)GetProcAddress(d->module,"interception_destroy_context");
    d->send=(DriverSend)(void*)GetProcAddress(d->module,"interception_send");
    d->hardware_id=(DriverHardwareId)(void*)GetProcAddress(d->module,"interception_get_hardware_id");
    if(!create||!d->destroy||!d->send||!d->hardware_id){driver_close(d);d->status=DRIVER_DLL_INVALID;d->error=ERROR_PROC_NOT_FOUND;return;}
    d->context=create();
    if(!d->context){d->status=DRIVER_UNAVAILABLE;d->error=GetLastError();return;}
    for(int device=11;device<=20;device++) {
        WCHAR id[192]={0};
        if(d->hardware_id(d->context,device,id,sizeof(id))){
            id[191]=0;d->devices|=1U<<(device-11);
            if((!d->device&&!requested)||(DWORD)device==requested){d->device=device;for(UINT j=0;j<192;j++)d->hardware[j]=id[j];}
        }
    }
    if(!d->device){d->status=DRIVER_NO_MOUSE;d->error=requested?ERROR_DEVICE_NOT_CONNECTED:ERROR_NOT_FOUND;return;}
    d->status=DRIVER_CONNECTED;
}
static UINT driver_send_inputs(DriverBackend *d,UINT count,const INPUT *input) {
    if(d->status!=DRIVER_CONNECTED||!d->context||!d->device||count>12){SetLastError(ERROR_DEVICE_NOT_CONNECTED);return 0;}
    DriverMouseReport reports[12];zero(reports,sizeof(reports));
    const DWORD supported=MOUSEEVENTF_MOVE|MOUSEEVENTF_ABSOLUTE|MOUSEEVENTF_VIRTUALDESK|MOUSEEVENTF_MOVE_NOCOALESCE|MOUSEEVENTF_LEFTDOWN|MOUSEEVENTF_LEFTUP|MOUSEEVENTF_RIGHTDOWN|MOUSEEVENTF_RIGHTUP|MOUSEEVENTF_MIDDLEDOWN|MOUSEEVENTF_MIDDLEUP;
    for(UINT i=0;i<count;i++) {
        if(input[i].type!=INPUT_MOUSE||(input[i].mi.dwFlags&~supported)){SetLastError(ERROR_NOT_SUPPORTED);return 0;}
        DWORD flags=input[i].mi.dwFlags;DriverMouseReport *r=&reports[i];
        r->state=(flags&MOUSEEVENTF_LEFTDOWN?0x001:0)|(flags&MOUSEEVENTF_LEFTUP?0x002:0)|(flags&MOUSEEVENTF_RIGHTDOWN?0x004:0)|(flags&MOUSEEVENTF_RIGHTUP?0x008:0)|(flags&MOUSEEVENTF_MIDDLEDOWN?0x010:0)|(flags&MOUSEEVENTF_MIDDLEUP?0x020:0);
        r->flags=(flags&MOUSEEVENTF_ABSOLUTE?0x001:0)|(flags&MOUSEEVENTF_VIRTUALDESK?0x002:0)|(flags&MOUSEEVENTF_MOVE_NOCOALESCE?0x008:0);
        if(flags&MOUSEEVENTF_MOVE){r->x=input[i].mi.dx;r->y=input[i].mi.dy;}
        r->information=(ULONG)INPUT_TAG;
    }
    SetLastError(ERROR_SUCCESS);int sent=d->send(d->context,d->device,reports,count);
    if(sent<0||sent>(int)count)sent=0;
    if(sent!=(int)count){d->error=GetLastError();if(!d->error)d->error=ERROR_WRITE_FAULT;SetLastError(d->error);}
    return (UINT)sent;
}
#endif
