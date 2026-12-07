#include "core.h"
#include "driver_backend.h"
#include <shellapi.h>
#define WM_REFRESH (WM_APP+1)
#define WM_CAPTURED (WM_APP+2)
#define WM_ENGINE_ERROR (WM_APP+3)
#define WM_TRAY (WM_APP+7)
#define WM_RECOVERED (WM_APP+8)
#define WM_REHOOK (WM_APP+20)
#define WM_DIAGNOSTIC (WM_APP+21)
#define WM_DRIVER_STATUS (WM_APP+22)
#define WORKING_SET_LIMIT (10UL*1024*1024)
static HINSTANCE instance;
static HWND window;
static SRWLOCK lock=SRWLOCK_INIT;
static Core core;
static HANDLE wake, input_ready, hook_thread,engine_thread;
static volatile LONG quitting=0,paused=0,capture_slot=-1;
static volatile LONG minimized=0,app_ready=0;
static volatile LONG hook_rebuilds=0,hook_failures=0;
static volatile LONG engine_error=0;
static DriverBackend driver;
static DWORD output_mode=0,output_device=0,output_revision=1;
static BOOL inspect_driver=FALSE;
static DWORD driver_status=DRIVER_DISABLED,driver_error=0,driver_devices=0;
static WCHAR driver_hardware[192];
static ULONGLONG submitted_clicks[3];
static DWORD submitted_rate[3],missed_intervals[3];
static DWORD side_hook_time[2][2],side_fallback_time[2][2];
static UINT side_hook_seen[2],side_fallback_seen[2];
static BOOL side_hook_consumed[2];
static BOOL raw_mouse_registered;
static BOOL restarting;
static RECT input_bounds,input_client;
static Binding captured;
static DWORD hook_thread_id;
static BOOL hooks_ok;
static HHOOK keyboard_hook,mouse_hook;
typedef BOOL(WINAPI *NotifyFn)(DWORD,PNOTIFYICONDATAW);
typedef HRESULT(WINAPI *IconRectFn)(const NOTIFYICONIDENTIFIER*,RECT*);
static HMODULE shell_module;
static NotifyFn notify_icon;
static IconRectFn icon_rect;
static BOOL tray_present;
static RECT tray_bounds;
static UINT taskbar_created;
static DWORD WINAPI engine_main(void *arg);
static void hide_to_tray(void);
static RECT widget_rect(int id);
static void capture_commit(int slot);
static void request_recovery(void);
static void request_exit(void);
static LARGE_INTEGER frequency;
static WCHAR config_path[MAX_PATH],notice[200];
static int selected=0,edit_id=-1,focus_id=0;
static WCHAR edit_text[64]; static BOOL edit_selected;
static int edit_caret;
static UINT dpi=96;
static HFONT font,small_font,title_font;
static HBRUSH background,card,accent_brush;
static const WCHAR *names[3]={L"左键",L"中键",L"右键"};
static const COLORREF ink=RGB(28,39,49),muted=RGB(102,116,126),accent=RGB(0,112,101);
#ifdef CLICKER_QA
#define APP_CLASS L"NativeMouseClicker.QA"
#define APP_MUTEX L"Local\\NativeMouseClicker.QA"
#define APP_TITLE L"鼠标连点器 · 测试"
static volatile LONG qa_sent[3],qa_calls[3],qa_max_us,qa_total_us;
static volatile LONG qa_key_down,qa_stop_reason;
static volatile LONG qa_record_ready;
static volatile LONG qa_fail_timer=0;
static volatile LONG qa_stall_keyboard=0,qa_stall_entered=0;
#else
#define APP_CLASS L"NativeMouseClicker"
#define APP_MUTEX L"Local\\NativeMouseClicker.v1"
#define APP_TITLE L"鼠标连点器 1.4.0"
#endif

static int text_len(const WCHAR *s) { int n=0; while(s[n]) n++; return n; }
static void copy_text(WCHAR *d,const WCHAR *s,int cap) { int i=0; while(s[i]&&i<cap-1) { d[i]=s[i]; i++; } d[i]=0; }
static void add_text(WCHAR *d,const WCHAR *s,int cap) { int n=text_len(d); copy_text(d+n,s,cap-n); }
static void number_text(WCHAR *d,LONGLONG value,int decimals) {
    WCHAR rev[32]; int n=0,p=0; ULONGLONG a=value<0?(ULONGLONG)-value:(ULONGLONG)value;
    do { rev[n++]=(WCHAR)(L'0'+a%10); a/=10; } while(a||n<=decimals);
    if(value<0) d[p++]=L'-';
    while(n) { if(decimals&&n==decimals) d[p++]=L'.'; d[p++]=rev[--n]; } d[p]=0;
    if(decimals) { while(p&&d[p-1]==L'0') d[--p]=0; if(p&&d[p-1]==L'.') d[--p]=0; }
}
static int scaled(int n) { return MulDiv(n,(int)dpi,96); }
static RECT box(int x,int y,int w,int h) { RECT r={scaled(x),scaled(y),scaled(x+w),scaled(y+h)}; return r; }
static void refresh(void) { if(window) PostMessageW(window,WM_REFRESH,0,0); }
static void stop_all(void) { AcquireSRWLockExclusive(&lock); core_stop(&core); ReleaseSRWLockExclusive(&lock); SetEvent(wake); refresh(); }
static ULONGLONG clock_ticks(void) { LARGE_INTEGER q; QueryPerformanceCounter(&q); return (q.QuadPart/frequency.QuadPart)*10000000ULL+(q.QuadPart%frequency.QuadPart)*10000000ULL/frequency.QuadPart; }
static BOOL app_foreground(void) { return GetForegroundWindow()==window; }
static void announce(const WCHAR *s) { copy_text(notice,s,200); InvalidateRect(window,0,FALSE); }
static void diagnostic(UINT event,DWORD detail) {
    WCHAR path[MAX_PATH],line[512];SYSTEMTIME time;Core snapshot;
    GetModuleFileNameW(0,path,MAX_PATH);int n=text_len(path);if(n<4||n+16>=MAX_PATH)return;copy_text(path+n-4,L".diagnostic.log",MAX_PATH-n+4);
    AcquireSRWLockShared(&lock);snapshot=core;ReleaseSRWLockShared(&lock);UINT active=0;for(int i=0;i<3;i++)if(snapshot.slot[i].active)active|=1U<<i;
    GetLocalTime(&time);int length=wsprintfW(line,L"%04u-%02u-%02u %02u:%02u:%02u pid=%lu event=%u detail=%lu paused=%ld capture=%ld active=%u rehooks=%ld failures=%ld output_error=%ld\r\n",time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond,GetCurrentProcessId(),event,detail,paused,capture_slot,active,hook_rebuilds,hook_failures,engine_error);
    HANDLE f=CreateFileW(path,GENERIC_READ|FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,0,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,0);if(f==INVALID_HANDLE_VALUE)return;DWORD size=GetFileSize(f,0);if(size>=512*1024){CloseHandle(f);return;}DWORD written=0;if(size==0){WORD bom=0xFEFF;WriteFile(f,&bom,2,&written,0);}WriteFile(f,line,(DWORD)length*sizeof(WCHAR),&written,0);CloseHandle(f);
}

/* INI contains only ASCII numbers and fixed-size hexadecimal key masks. */
static char config_data[8192];
static BOOL ascii_equal(const char *a,const char *b,int n) { for(int i=0;i<n;i++) if(!a[i]||a[i]!=b[i]) return FALSE; return TRUE; }
static DWORD ini_number(const char *key,DWORD fallback) {
    int n=0; while(key[n]) n++;
    for(char *s=config_data;*s;) {
        if(ascii_equal(s,key,n)&&s[n]=='=') {
            DWORD v=0; s+=n+1; if(*s<'0'||*s>'9') return fallback;
            while(*s>='0'&&*s<='9') { if(v>400000000U) return fallback; v=v*10+(DWORD)(*s++-'0'); }
            return v;
        }
        while(*s&&*s!='\n') s++;
        if(*s) s++;
    }
    return fallback;
}
static char hex_digit(DWORD n) { return "0123456789abcdef"[n&15]; }
static DWORD from_hex(char c) { return c>='0'&&c<='9'?(DWORD)(c-'0'):c>='a'&&c<='f'?(DWORD)(c-'a'+10):99; }
static void ini_binding(const char *key,Binding *b) {
    int n=0; while(key[n]) n++;
    for(char *s=config_data;*s;) {
        if(ascii_equal(s,key,n)&&s[n]=='=') {
            Binding v={0}; s+=n+1;
            for(int i=0;i<KEY_WORDS;i++) for(int j=0;j<8;j++) { DWORD z=from_hex(*s++); if(z>15) return; v.bits[i]=(v.bits[i]<<4)|z; }
            *b=v;
            return;
        }
        while(*s&&*s!='\n') s++;
        if(*s) s++;
    }
}
static void load_config(void) {
    GetModuleFileNameW(0,config_path,MAX_PATH); int n=text_len(config_path);
    if(n>4) copy_text(config_path+n-4,L".ini",MAX_PATH-n+4);
    HANDLE f=CreateFileW(config_path,GENERIC_READ,FILE_SHARE_READ,0,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,0);
    if(f==INVALID_HANDLE_VALUE) return;
    DWORD read=0; BOOL ok=ReadFile(f,config_data,sizeof(config_data)-1,&read,0); CloseHandle(f); if(!ok) return; config_data[read]=0;
    ini_binding("stop",&core.stop);
    if(!nonempty(&core.stop))key_set(&core.stop,VK_F12,TRUE);
    core.stop_type=ini_number("stop_type",binding_count(&core.stop)>1);if(core.stop_type>1)core.stop_type=1;if(!core.stop_type&&binding_count(&core.stop)>1)core.stop_type=1;
    output_mode=ini_number("output_mode",0);if(output_mode>1)output_mode=0;
    output_device=ini_number("output_device",0);if(output_device<11||output_device>20)output_device=0;
    for(int i=0;i<3;i++) {
        Profile *p=&core.slot[i].cfg; Profile original=*p; char key[16]="0.binding"; key[0]=(char)('0'+i); ini_binding(key,&p->bind);
        p->bind_type=binding_count(&p->bind)>1;
#define LOAD_NUM(field,keyname) do { const char *t=keyname; int k=2; while(*t) key[k++]=*t++; key[k]=0; p->field=ini_number(key,(DWORD)p->field); } while(0)
        LOAD_NUM(hold,"hold"); LOAD_NUM(pass,"pass"); LOAD_NUM(speed_milli,"speed"); LOAD_NUM(jitter_us,"jitter");LOAD_NUM(bind_type,"bind_type");
        /* Signed coordinates are stored with a 32768 bias. */
        p->dx+=32768; LOAD_NUM(dx,"dx"); p->dx-=32768;
        p->dy+=32768; LOAD_NUM(dy,"dy"); p->dy-=32768;
        LOAD_NUM(rx,"rx"); LOAD_NUM(ry,"ry");LOAD_NUM(press_us,"press_us");
        if(p->speed_milli>=1&&p->speed_milli<=MAX_SPEED_MILLI&&p->jitter_us<=(period_of(p)-MIN_PERIOD)/10){DWORD max_press=(DWORD)((period_of(p)-p->jitter_us*10ULL)/20);if(p->press_us>max_press)p->press_us=max_press;}
#undef LOAD_NUM
        if(!valid_profile(p)) { *p=original;copy_text(notice,L"部分配置无效，已恢复该组默认设置。",200); }
    }
    BOOL conflict=FALSE;for(int i=0;i<3;i++)if(stop_conflicts(&core.stop,&core.slot[i].cfg,i))conflict=TRUE;
    if(conflict){Core defaults;core_defaults(&defaults);core.stop=defaults.stop;for(int i=0;i<3;i++)if(stop_conflicts(&core.stop,&core.slot[i].cfg,i))core.slot[i].cfg=defaults.slot[i].cfg;copy_text(notice,L"停止键与连点条件冲突，已恢复 F12 停止键。",200);}
    zero(config_data,sizeof(config_data));
}
static int config_length;
static void put_ascii(char c) { if(config_length<(int)sizeof(config_data)-1) config_data[config_length++]=c; }
static void put_string(const char *s) { while(*s) put_ascii(*s++); }
static void put_value(int slot,const char *key,DWORD value) {
    char reverse[16]; int n=0; put_ascii((char)('0'+slot)); put_ascii('.'); put_string(key); put_ascii('=');
    do { reverse[n++]=(char)('0'+value%10); value/=10; } while(value);
    while(n) put_ascii(reverse[--n]);
    put_ascii('\r'); put_ascii('\n');
}
static void put_bind(const char *key,const Binding *b) {
    put_string(key); put_ascii('=');
    for(int i=0;i<KEY_WORDS;i++) for(int j=7;j>=0;j--) put_ascii(hex_digit(b->bits[i]>>(j*4)));
    put_string("\r\n");
}
static BOOL save_config(void) {
    if(hook_thread_id)PostThreadMessageW(hook_thread_id,WM_APP+20,0,0);
    Core snapshot; AcquireSRWLockShared(&lock); snapshot=core; ReleaseSRWLockShared(&lock);
    config_length=0; put_string("; MouseClicker v1 - identical profile bindings are supported\r\n[settings]\r\n"); put_bind("stop",&snapshot.stop);
    put_string(snapshot.stop_type?"stop_type=1\r\n":"stop_type=0\r\n");
    AcquireSRWLockShared(&lock);DWORD mode=output_mode,device=output_device;ReleaseSRWLockShared(&lock);
    put_string(mode?"output_mode=1\r\n":"output_mode=0\r\n");put_string("output_device=");if(device){put_ascii((char)('0'+device/10));put_ascii((char)('0'+device%10));}else put_ascii('0');put_string("\r\n");
    for(int i=0;i<3;i++) {
        Profile *p=&snapshot.slot[i].cfg; char key[]="0.binding"; key[0]=(char)('0'+i); put_bind(key,&p->bind);
        put_value(i,"hold",p->hold); put_value(i,"pass",p->pass); put_value(i,"speed",p->speed_milli); put_value(i,"jitter",p->jitter_us);
        put_value(i,"bind_type",p->bind_type);
        put_value(i,"dx",(DWORD)(p->dx+32768)); put_value(i,"dy",(DWORD)(p->dy+32768)); put_value(i,"rx",p->rx); put_value(i,"ry",p->ry);
        put_value(i,"press_us",p->press_us);
    }
    HANDLE f=CreateFileW(config_path,GENERIC_WRITE,0,0,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,0); DWORD written=0;
    BOOL ok=f!=INVALID_HANDLE_VALUE && WriteFile(f,config_data,(DWORD)config_length,&written,0) && written==(DWORD)config_length;
    if(f!=INVALID_HANDLE_VALUE) CloseHandle(f);
    if(!ok) announce(L"保存失败：请将软件放到可以写入的文件夹。");
    return ok;
}
static BOOL ensure_tray(void) {
    if(!shell_module){shell_module=LoadLibraryW(L"shell32.dll");if(shell_module){notify_icon=(NotifyFn)(void*)GetProcAddress(shell_module,"Shell_NotifyIconW");icon_rect=(IconRectFn)(void*)GetProcAddress(shell_module,"Shell_NotifyIconGetRect");}}
    if(!notify_icon)return FALSE;
    if(tray_present)return TRUE;
    NOTIFYICONDATAW n={0};n.cbSize=sizeof(n);n.hWnd=window;n.uID=1;n.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;n.uCallbackMessage=WM_TRAY;n.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));
    copy_text(n.szTip,L"鼠标连点器 · 双击显示 / 右键菜单",128);tray_present=notify_icon(NIM_ADD,&n);if(tray_present&&icon_rect){NOTIFYICONIDENTIFIER id={0};id.cbSize=sizeof(id);id.hWnd=window;id.uID=1;icon_rect(&id,&tray_bounds);}return tray_present;
}
static BOOL point_in_tray(POINT p) {
    return tray_present&&PtInRect(&tray_bounds,p);
}

static BOOL input_event(UINT key,BOOL down,BOOL own_ui) {
    if(!key||key>=KEY_COUNT) return FALSE;
    BOOL block=FALSE,changed=FALSE; AcquireSRWLockExclusive(&lock);
    LONG capture=InterlockedCompareExchange(&capture_slot,0,0);
    if(capture>=0) {
        key_set(&core.physical,key,down);
        if(!own_ui) {
            BOOL combo=capture==3?core.stop_type:core.slot[capture].cfg.bind_type;
            BOOL complete=record_key(&captured,key,down,combo);
            if(down){key_set(&core.consumed,key,TRUE);block=TRUE;}
            if(complete) { InterlockedExchange(&capture_slot,-1);PostMessageW(window,WM_CAPTURED,(WPARAM)capture,0);block=TRUE; }
        }
        if(!down && has(&core.consumed,key)) { key_set(&core.consumed,key,FALSE); block=TRUE; }
    } else {
        LONG before[3]; for(int i=0;i<3;i++) before[i]=core.slot[i].epoch;
        BOOL ready=!output_mode||driver_status==DRIVER_CONNECTED;
        block=core_input(&core,key,down,!paused&&!own_ui&&ready);
        if(down&&!ready)PostMessageW(window,WM_DRIVER_STATUS,0,0);
#ifdef CLICKER_QA
        if(down)InterlockedIncrement(&qa_key_down);
        if(core.stop_matched)InterlockedExchange(&qa_stop_reason,3);
#endif
        for(int i=0;i<3;i++) if(before[i]!=core.slot[i].epoch) changed=TRUE;
    }
    ReleaseSRWLockExclusive(&lock);
    if(changed) {SetEvent(wake);PostMessageW(window,WM_DIAGNOSTIC,7,0);refresh();}
    return block;
}
/* Raw/window events can arrive after the corresponding hook keyup. Do not
   replay older edges into the shared toggle state. Times use the input clock. */
static BOOL side_event(UINT key,BOOL down,DWORD tick,BOOL from_hook) {
    if(key!=VK_XBUTTON1&&key!=VK_XBUTTON2)return FALSE;
    UINT side=key==VK_XBUTTON1?0:1,edge=down?1:0,bit=1U<<edge;BOOL duplicate=FALSE,block=FALSE;
    AcquireSRWLockExclusive(&lock);
    if(from_hook){if((side_fallback_seen[side]&bit)&&(LONG)(tick-side_fallback_time[side][edge])<=32)duplicate=TRUE;side_hook_time[side][edge]=tick;side_hook_seen[side]|=bit;}
    else{
        if((side_hook_seen[side]&bit)&&(LONG)(tick-side_hook_time[side][edge])<=32)duplicate=TRUE;
        if((side_fallback_seen[side]&bit)&&(LONG)(tick-side_fallback_time[side][edge])<=32)duplicate=TRUE;
        if(!duplicate){side_fallback_time[side][edge]=tick;side_fallback_seen[side]|=bit;}
    }
    if(duplicate)block=has(&core.consumed,key);
    ReleaseSRWLockExclusive(&lock);
    if(!duplicate)block=input_event(key,down,FALSE);
    if(from_hook){AcquireSRWLockExclusive(&lock);if(down)side_hook_consumed[side]=block;else if(side_hook_consumed[side]){block=TRUE;side_hook_consumed[side]=FALSE;}ReleaseSRWLockExclusive(&lock);}
    if(duplicate)return block;
    PostMessageW(window,WM_DIAGNOSTIC,11,(LPARAM)(key|(down?0x100:0)|(from_hook?0x200:0)));
    return block;
}
static void raw_mouse_input(LPARAM handle,DWORD tick) {
    RAWINPUT raw;UINT size=sizeof(raw);UINT received=GetRawInputData((HRAWINPUT)handle,RID_INPUT,&raw,&size,sizeof(RAWINPUTHEADER));
    if(received==(UINT)-1||received<sizeof(RAWINPUTHEADER)+sizeof(RAWMOUSE)||raw.header.dwType!=RIM_TYPEMOUSE||raw.data.mouse.ulExtraInformation==(ULONG)INPUT_TAG)return;
    USHORT flags=raw.data.mouse.usButtonFlags;
    if(flags&RI_MOUSE_BUTTON_4_DOWN)side_event(VK_XBUTTON1,TRUE,tick,FALSE);
    if(flags&RI_MOUSE_BUTTON_4_UP)side_event(VK_XBUTTON1,FALSE,tick,FALSE);
    if(flags&RI_MOUSE_BUTTON_5_DOWN)side_event(VK_XBUTTON2,TRUE,tick,FALSE);
    if(flags&RI_MOUSE_BUTTON_5_UP)side_event(VK_XBUTTON2,FALSE,tick,FALSE);
}
static UINT keyboard_key(const KBDLLHOOKSTRUCT *k) {
    if(k->vkCode==VK_PACKET){SHORT v=VkKeyScanW((WCHAR)k->scanCode);return v==-1?0:(UINT)(v&255);}
    if(k->vkCode==VK_RETURN && (k->flags&LLKHF_EXTENDED)) return NUM_ENTER;
    if(k->vkCode==VK_SHIFT) return k->scanCode==0x36?VK_RSHIFT:VK_LSHIFT;
    if(k->vkCode==VK_CONTROL) return k->flags&LLKHF_EXTENDED?VK_RCONTROL:VK_LCONTROL;
    if(k->vkCode==VK_MENU) return k->flags&LLKHF_EXTENDED?VK_RMENU:VK_LMENU;
    if(!(k->flags&LLKHF_EXTENDED)&&k->scanCode>=0x47&&k->scanCode<=0x53){static const UINT pad[]={VK_NUMPAD7,VK_NUMPAD8,VK_NUMPAD9,VK_SUBTRACT,VK_NUMPAD4,VK_NUMPAD5,VK_NUMPAD6,VK_ADD,VK_NUMPAD1,VK_NUMPAD2,VK_NUMPAD3,VK_NUMPAD0,VK_DECIMAL};return pad[k->scanCode-0x47];}
    return k->vkCode;
}
static LRESULT CALLBACK keyboard_proc(int n,WPARAM w,LPARAM l) {
    if(n==HC_ACTION) { KBDLLHOOKSTRUCT *k=(void*)l;
#ifdef CLICKER_QA
        if(k->dwExtraInfo!=PROBE_TAG&&InterlockedExchange(&qa_stall_keyboard,0)){InterlockedIncrement(&qa_stall_entered);Sleep(1600);}
#endif
        if(k->dwExtraInfo!=INPUT_TAG && (w==WM_KEYDOWN||w==WM_SYSKEYDOWN||w==WM_KEYUP||w==WM_SYSKEYUP))
            if(input_event(keyboard_key(k),w==WM_KEYDOWN||w==WM_SYSKEYDOWN,FALSE)) return 1;
    }
    return CallNextHookEx(0,n,w,l);
}
static LRESULT CALLBACK mouse_proc(int n,WPARAM w,LPARAM l) {
    if(n==HC_ACTION) { MSLLHOOKSTRUCT *m=(void*)l; UINT key=0; BOOL down=FALSE;
        if(m->dwExtraInfo==INPUT_TAG) return CallNextHookEx(0,n,w,l);
        switch(w) {
        case WM_LBUTTONDOWN: key=VK_LBUTTON; down=TRUE; break; case WM_LBUTTONUP: key=VK_LBUTTON; break;
        case WM_RBUTTONDOWN: key=VK_RBUTTON; down=TRUE; break; case WM_RBUTTONUP: key=VK_RBUTTON; break;
        case WM_MBUTTONDOWN: key=VK_MBUTTON; down=TRUE; break; case WM_MBUTTONUP: key=VK_MBUTTON; break;
        case WM_XBUTTONDOWN: down=TRUE; /* fall through */
        case WM_XBUTTONUP: if(HIWORD(m->mouseData)==XBUTTON1)key=VK_XBUTTON1;else if(HIWORD(m->mouseData)==XBUTTON2)key=VK_XBUTTON2;break;
        }
        if(key==VK_XBUTTON1||key==VK_XBUTTON2){if(side_event(key,down,m->time,TRUE))return 1;return CallNextHookEx(0,n,w,l);}
        if(key) {RECT bounds,client;AcquireSRWLockShared(&lock);bounds=input_bounds;client=input_client;ReleaseSRWLockShared(&lock);BOOL own=(!minimized&&app_foreground()&&PtInRect(&bounds,m->pt))||point_in_tray(m->pt);
            if(capture_slot>=0&&own&&PtInRect(&client,m->pt)){POINT p={m->pt.x-client.left,m->pt.y-client.top};RECT cancel=widget_rect(43),save=widget_rect(45),hide=widget_rect(44),repair=widget_rect(46),exit=widget_rect(47);own=PtInRect(&cancel,p)||PtInRect(&save,p)||PtInRect(&hide,p)||PtInRect(&repair,p)||PtInRect(&exit,p);}
            if(input_event(key,down,own)) return 1;
        }
    }
    return CallNextHookEx(0,n,w,l);
}
static BOOL need_mouse_hook(void) {
    if(capture_slot>=0)return TRUE;
    BOOL need=FALSE;AcquireSRWLockShared(&lock);if(core.stop.bits[0]&0x76)need=TRUE;
    for(int i=0;i<3;i++)if(core.slot[i].cfg.hold==2||(core.slot[i].cfg.bind.bits[0]&0x76))need=TRUE;
    ReleaseSRWLockShared(&lock);return need;
}
static BOOL sync_mouse_hook(void) {
    BOOL need=need_mouse_hook();
    if(need&&!mouse_hook)mouse_hook=SetWindowsHookExW(WH_MOUSE_LL,mouse_proc,instance,0);
    if(!need&&mouse_hook){UnhookWindowsHookEx(mouse_hook);mouse_hook=0;}
    return !need||mouse_hook;
}
static BOOL rebuild_hooks(void) {
    /* Install first, so a failed replacement does not discard a working hook. */
    HHOOK next=SetWindowsHookExW(WH_KEYBOARD_LL,keyboard_proc,instance,0);
    if(!next){InterlockedIncrement(&hook_failures);return FALSE;}
    HHOOK previous=keyboard_hook;keyboard_hook=next;if(previous)UnhookWindowsHookEx(previous);
    BOOL need=need_mouse_hook();
    if(need){next=SetWindowsHookExW(WH_MOUSE_LL,mouse_proc,instance,0);if(!next){InterlockedIncrement(&hook_failures);return FALSE;}previous=mouse_hook;mouse_hook=next;if(previous)UnhookWindowsHookEx(previous);}
    else if(mouse_hook){UnhookWindowsHookEx(mouse_hook);mouse_hook=0;}
    /* Routine hook replacement must never change pressed keys or running slots. */
    InterlockedIncrement(&hook_rebuilds);return TRUE;
}
static DWORD WINAPI input_main(void *arg) {
    MSG msg; PeekMessageW(&msg,0,WM_USER,WM_USER,PM_NOREMOVE);
    keyboard_hook=SetWindowsHookExW(WH_KEYBOARD_LL,keyboard_proc,instance,0);
    hooks_ok=keyboard_hook&&sync_mouse_hook(); SetEvent(input_ready);
    UINT_PTR maintenance=SetTimer(0,0,5000,0);
    if(hooks_ok) while(GetMessageW(&msg,0,0,0)>0){if(msg.message==WM_REHOOK){BOOL ok=msg.wParam?rebuild_hooks():sync_mouse_hook();if(!ok)PostMessageW(window,WM_ENGINE_ERROR,3,0);
#ifdef CLICKER_QA
        if(msg.wParam==1)InterlockedIncrement(&qa_record_ready);
#endif
        }
        else if(msg.message==WM_TIMER&&msg.wParam==maintenance){if(!rebuild_hooks())PostMessageW(window,WM_DIAGNOSTIC,6,GetLastError());}
#ifdef CLICKER_QA
        else if(msg.message==WM_APP+30){if(keyboard_hook)UnhookWindowsHookEx(keyboard_hook);if(mouse_hook)UnhookWindowsHookEx(mouse_hook);/* Keep stale handles to reproduce silent removal. */}
#endif
        else{TranslateMessage(&msg);DispatchMessageW(&msg);}}
    if(maintenance)KillTimer(0,maintenance);
    if(keyboard_hook) UnhookWindowsHookEx(keyboard_hook);
    if(mouse_hook) UnhookWindowsHookEx(mouse_hook);
    return 0;
}
static LONG clamp_coordinate(LONG v,LONG low,LONG length) { return v<low?low:v>=low+length?low+length-1:v; }
static void make_move(INPUT *v,LONG x,LONG y,LONG vx,LONG vy,LONG vw,LONG vh) {
    zero(v,sizeof(*v)); v->type=INPUT_MOUSE;
    v->mi.dx=(LONG)(((LONGLONG)(x-vx)*65535+(vw-1)/2)/(vw-1));
    v->mi.dy=(LONG)(((LONGLONG)(y-vy)*65535+(vh-1)/2)/(vh-1));
    v->mi.dwFlags=MOUSEEVENTF_MOVE|MOUSEEVENTF_ABSOLUTE|MOUSEEVENTF_VIRTUALDESK; v->mi.dwExtraInfo=INPUT_TAG;
}
typedef struct {BOOL down,offset;POINT original,target;ULONGLONG release_at;LONG epoch;} PendingClick;
static UINT prepare_click(int slot,const Profile *p,DWORD *rng,INPUT *items,PendingClick *pending) {
    UINT count=0; POINT pt; RECT own;
    LONG dx=p->dx+random_range(rng,p->rx),dy=p->dy+random_range(rng,p->ry);
    BOOL visible=!minimized;
    if((visible||dx||dy)&&!GetCursorPos(&pt))return 0;
    if(visible){GetWindowRect(window,&own);if(PtInRect(&own,pt))return 0;}
    LONG vx=0,vy=0,vw=0,vh=0;
    if(dx||dy) {
        vx=GetSystemMetrics(SM_XVIRTUALSCREEN); vy=GetSystemMetrics(SM_YVIRTUALSCREEN); vw=GetSystemMetrics(SM_CXVIRTUALSCREEN); vh=GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if(vw<2||vh<2) return 0;
        POINT target={clamp_coordinate(pt.x+dx,vx,vw),clamp_coordinate(pt.y+dy,vy,vh)};
        if(visible&&PtInRect(&own,target)) return 0;
        make_move(&items[count++],target.x,target.y,vx,vy,vw,vh);
        if(pending){pending->offset=TRUE;pending->original=pt;pending->target=target;}
    }
    static const DWORD downs[3]={MOUSEEVENTF_LEFTDOWN,MOUSEEVENTF_MIDDLEDOWN,MOUSEEVENTF_RIGHTDOWN};
    static const DWORD ups[3]={MOUSEEVENTF_LEFTUP,MOUSEEVENTF_MIDDLEUP,MOUSEEVENTF_RIGHTUP};
    zero(&items[count],sizeof(INPUT)); items[count].type=INPUT_MOUSE; items[count].mi.dwFlags=downs[slot]; items[count++].mi.dwExtraInfo=INPUT_TAG;
    if(!pending){zero(&items[count],sizeof(INPUT));items[count].type=INPUT_MOUSE;items[count].mi.dwFlags=ups[slot];items[count++].mi.dwExtraInfo=INPUT_TAG;if(dx||dy)make_move(&items[count++],pt.x,pt.y,vx,vy,vw,vh);}
    return count;
}
static UINT prepare_release(int slot,PendingClick *pending,INPUT *items) {
    static const DWORD ups[3]={MOUSEEVENTF_LEFTUP,MOUSEEVENTF_MIDDLEUP,MOUSEEVENTF_RIGHTUP};
    zero(items,sizeof(INPUT));items[0].type=INPUT_MOUSE;items[0].mi.dwFlags=ups[slot];items[0].mi.dwExtraInfo=INPUT_TAG;UINT count=1;
    if(pending->offset){POINT current;if(GetCursorPos(&current)&&current.x==pending->target.x&&current.y==pending->target.y){LONG vx=GetSystemMetrics(SM_XVIRTUALSCREEN),vy=GetSystemMetrics(SM_YVIRTUALSCREEN),vw=GetSystemMetrics(SM_CXVIRTUALSCREEN),vh=GetSystemMetrics(SM_CYVIRTUALSCREEN);if(vw>1&&vh>1)make_move(&items[count++],clamp_coordinate(pending->original.x,vx,vw),clamp_coordinate(pending->original.y,vy,vh),vx,vy,vw,vh);}}
    return count;
}
static void publish_driver_status(void) {
    AcquireSRWLockExclusive(&lock);driver_status=driver.status;driver_error=driver.error;driver_devices=driver.devices;copy_text(driver_hardware,driver.hardware,192);ReleaseSRWLockExclusive(&lock);PostMessageW(window,WM_DRIVER_STATUS,0,0);
}
static DWORD WINAPI engine_main(void *arg) {
    HANDLE timer=0;BOOL timer_error_reported=FALSE;
    HANDLE handles[2]={wake,0};ULONGLONG due[3]={0},rate_start[3]={0},rate_count[3]={0};LONG epoch[3]={-1,-1,-1};DWORD rng=GetTickCount()|1,seen_revision=0,previous_mode=0;PendingClick pending[3]={0};
    while(!quitting) {
        AcquireSRWLockShared(&lock);DWORD mode=output_mode,device=output_device,revision=output_revision;BOOL inspect=inspect_driver;ReleaseSRWLockShared(&lock);
        if(revision!=seen_revision){for(int i=0;i<3;i++)if(pending[i].down){INPUT release[2];UINT n=prepare_release(i,&pending[i],release);if(previous_mode)driver_send_inputs(&driver,n,release);else SendInput(n,release,sizeof(INPUT));zero(&pending[i],sizeof(pending[i]));}if(mode||inspect)driver_open(&driver,device);else driver_close(&driver);seen_revision=revision;previous_mode=mode;publish_driver_status();}
        if(!timer){timer=CreateWaitableTimerExW(0,0,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);handles[1]=timer;if(!timer){if(!timer_error_reported){stop_all();PostMessageW(window,WM_ENGINE_ERROR,1,0);timer_error_reported=TRUE;}WaitForSingleObject(wake,500);continue;}timer_error_reported=FALSE;}
        MSG msg;while(PeekMessageW(&msg,0,0,0,PM_REMOVE)){if(msg.message==WM_QUIT){InterlockedExchange(&quitting,1);break;}TranslateMessage(&msg);DispatchMessageW(&msg);}if(quitting)break;
        Slot slots[3]; AcquireSRWLockShared(&lock); for(int i=0;i<3;i++) slots[i]=core.slot[i]; ReleaseSRWLockShared(&lock);
        ULONGLONG now=clock_ticks(),nearest=~0ULL;BOOL failed=FALSE;INPUT batch[12];UINT count=0,mask=0,completed=0,pressed=0;
        for(int i=0;i<3;i++) {
            if(pending[i].down){if(!slots[i].active||pending[i].epoch!=slots[i].epoch||pending[i].release_at<=now){count+=prepare_release(i,&pending[i],batch+count);mask|=1U<<i;completed|=1U<<i;pending[i].down=FALSE;if(slots[i].active&&due[i]<nearest)nearest=due[i];}else if(pending[i].release_at<nearest)nearest=pending[i].release_at;continue;}
            if(!slots[i].active){epoch[i]=-1;continue;}
            if(epoch[i]!=slots[i].epoch){due[i]=now;epoch[i]=slots[i].epoch;rate_start[i]=now;rate_count[i]=0;AcquireSRWLockExclusive(&lock);submitted_clicks[i]=0;submitted_rate[i]=0;missed_intervals[i]=0;ReleaseSRWLockExclusive(&lock);}
            if(due[i]<=now) {
                AcquireSRWLockShared(&lock); BOOL run=core.slot[i].active&&core.slot[i].epoch==epoch[i]; ReleaseSRWLockShared(&lock);
                if(run){zero(&pending[i],sizeof(pending[i]));UINT n=prepare_click(i,&slots[i].cfg,&rng,batch+count,slots[i].cfg.press_us?&pending[i]:0);if(n){count+=n;mask|=1U<<i;if(slots[i].cfg.press_us){pending[i].down=TRUE;pending[i].epoch=slots[i].epoch;pressed|=1U<<i;}else completed|=1U<<i;}}
                ULONGLONG interval=interval_of(&slots[i].cfg,&rng);due[i]+=interval;
                ULONGLONG after=clock_ticks();if(due[i]<=after){ULONGLONG skipped=(after-due[i])/interval+1;due[i]+=skipped*interval;AcquireSRWLockExclusive(&lock);missed_intervals[i]+=(DWORD)skipped;ReleaseSRWLockExclusive(&lock);}
            }
            if(due[i]<nearest) nearest=due[i];
        }
        if(count) {
#ifdef CLICKER_QA
            ULONGLONG begin=clock_ticks();for(int i=0;i<3;i++)if(mask&(1U<<i))InterlockedIncrement(&qa_calls[i]);
#endif
            UINT sent=mode?driver_send_inputs(&driver,count,batch):SendInput(count,batch,sizeof(INPUT));DWORD send_error=sent==count?0:GetLastError();
            ULONGLONG after_send=clock_ticks();
            for(int i=0;i<3;i++)if(pressed&(1U<<i)){pending[i].release_at=after_send+slots[i].cfg.press_us*10ULL;if(pending[i].release_at<nearest)nearest=pending[i].release_at;}
            if(sent==count){AcquireSRWLockExclusive(&lock);for(int i=0;i<3;i++)if(completed&(1U<<i)){submitted_clicks[i]++;rate_count[i]++;if(after_send-rate_start[i]>=10000000ULL){submitted_rate[i]=(DWORD)(rate_count[i]*10000000000ULL/(after_send-rate_start[i]));rate_start[i]=after_send;rate_count[i]=0;}}ReleaseSRWLockExclusive(&lock);}
#ifdef CLICKER_QA
            LONG elapsed=(LONG)((clock_ticks()-begin)/10);InterlockedAdd(&qa_total_us,elapsed);if(elapsed>qa_max_us)InterlockedExchange(&qa_max_us,elapsed);if(sent==count)for(int i=0;i<3;i++)if(mask&(1U<<i))InterlockedIncrement(&qa_sent[i]);
#endif
            if(sent!=count){InterlockedExchange(&engine_error,(LONG)send_error);UINT release_mask=mask;for(int i=0;i<3;i++)if(pending[i].down)release_mask|=1U<<i;INPUT release={0};release.type=INPUT_MOUSE;release.mi.dwFlags=(release_mask&1?MOUSEEVENTF_LEFTUP:0)|(release_mask&2?MOUSEEVENTF_MIDDLEUP:0)|(release_mask&4?MOUSEEVENTF_RIGHTUP:0);release.mi.dwExtraInfo=INPUT_TAG;if(mode){driver_send_inputs(&driver,1,&release);driver.status=DRIVER_OUTPUT_FAILED;publish_driver_status();}else SendInput(1,&release,sizeof(INPUT));zero(pending,sizeof(pending));failed=TRUE;}
        }
        if(failed) { stop_all(); PostMessageW(window,WM_ENGINE_ERROR,2,0); }
        if(nearest==~0ULL||failed) { CancelWaitableTimer(timer); MsgWaitForMultipleObjectsEx(1,&wake,500,QS_ALLINPUT,MWMO_INPUTAVAILABLE); }
        else {
            now=clock_ticks(); LARGE_INTEGER delay; delay.QuadPart=-(LONGLONG)(nearest>now?nearest-now:1);
            BOOL schedule_ok=TRUE;
#ifdef CLICKER_QA
            schedule_ok=!InterlockedExchange(&qa_fail_timer,0);
#endif
            if(!schedule_ok||!SetWaitableTimerEx(timer,&delay,0,0,0,0,0)) {stop_all();PostMessageW(window,WM_ENGINE_ERROR,1,0);CloseHandle(timer);timer=0;WaitForSingleObject(wake,100);continue;}
            MsgWaitForMultipleObjectsEx(2,handles,500,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        }
    }
    for(int i=0;i<3;i++)if(pending[i].down){INPUT release[2];UINT n=prepare_release(i,&pending[i],release);if(previous_mode)driver_send_inputs(&driver,n,release);else SendInput(n,release,sizeof(INPUT));}
    if(timer){CancelWaitableTimer(timer);CloseHandle(timer);}driver_close(&driver);return 0;
}

static void key_name(UINT k,WCHAR *out,int cap) {
    const WCHAR *special=0;
    switch(k) {
    case VK_LBUTTON:special=L"鼠标左键";break; case VK_MBUTTON:special=L"鼠标中键";break; case VK_RBUTTON:special=L"鼠标右键";break;
    case VK_XBUTTON1:special=L"侧键 X1";break;case VK_XBUTTON2:special=L"侧键 X2";break;case NUM_ENTER:special=L"小键盘 Enter";break;
    case VK_LCONTROL:special=L"左 Ctrl";break;case VK_RCONTROL:special=L"右 Ctrl";break;case VK_LSHIFT:special=L"左 Shift";break;case VK_RSHIFT:special=L"右 Shift";break;
    case VK_LMENU:special=L"左 Alt";break;case VK_RMENU:special=L"右 Alt";break;case VK_LWIN:special=L"左 Win";break;case VK_RWIN:special=L"右 Win";break;
    }
    if(special) { copy_text(out,special,cap); return; }
    if(k>=VK_NUMPAD0&&k<=VK_NUMPAD9){copy_text(out,L"小键盘 ",cap);number_text(out+4,k-VK_NUMPAD0,0);return;}
    if(k>=L'A'&&k<=L'Z') { out[0]=(WCHAR)k; out[1]=0; return; }
    if(k>=VK_F1&&k<=VK_F24) { out[0]=L'F'; number_text(out+1,k-VK_F1+1,0); return; }
    UINT scan=MapVirtualKeyW(k,MAPVK_VK_TO_VSC);
    if(k==VK_INSERT||k==VK_DELETE||k==VK_HOME||k==VK_END||k==VK_PRIOR||k==VK_NEXT||k==VK_LEFT||k==VK_RIGHT||k==VK_UP||k==VK_DOWN||k==VK_DIVIDE||k==VK_NUMLOCK) scan|=0x100;
    if(!GetKeyNameTextW((LONG)(scan<<16),out,cap)) { copy_text(out,L"VK ",cap); number_text(out+3,k,0); }
}
static void binding_text(const Binding *b,WCHAR *out,int cap) {
    out[0]=0; WCHAR part[40];
    for(int pass=0;pass<2;pass++)for(UINT k=0;k<KEY_COUNT;k++) {
        BOOL modifier=(k>=VK_LSHIFT&&k<=VK_RMENU)||k==VK_LWIN||k==VK_RWIN;
        if(has(b,k)&&modifier==(pass==0)){if(out[0])add_text(out,L" + ",cap);key_name(k,part,40);add_text(out,part,cap);}
    }
    if(!out[0]) copy_text(out,L"未绑定",cap);
}
static void make_fonts(void) {
    if(font) DeleteObject(font);
    if(small_font) DeleteObject(small_font);
    if(title_font) DeleteObject(title_font);
    font=CreateFontW(-scaled(14),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    small_font=CreateFontW(-scaled(12),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    title_font=CreateFontW(-scaled(24),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
}
static void text(HDC dc,const WCHAR *s,RECT r,COLORREF color,HFONT f,UINT alignment) {
    SelectObject(dc,f); SetTextColor(dc,color); SetBkMode(dc,TRANSPARENT); DrawTextW(dc,s,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|alignment);
}
static void fill(HDC dc,RECT r,COLORREF color) { SetDCBrushColor(dc,color); FillRect(dc,&r,GetStockObject(DC_BRUSH)); }
static void border(HDC dc,RECT r,COLORREF color) { SetDCBrushColor(dc,color); FrameRect(dc,&r,GetStockObject(DC_BRUSH)); }
static RECT widget_rect(int id) {
    if(id>=10&&id<=12) return box(20,86+(id-10)*48,640,42);
    if(id>=20&&id<=22) return box(168,94+(id-20)*48,198,27);
    if(id>=50&&id<=52) return box(372,94+(id-50)*48,40,27);
    if(id>=30&&id<=32) return box(424,94+(id-30)*48,128,27);
    if(id>=60&&id<=62) return box(96,94+(id-60)*48,64,27);
    switch(id) {
    case 100:return box(156,278,150,32);case 101:return box(492,278,150,32);
    case 102:return box(156,322,150,32);case 107:return box(492,322,150,32);case 103:return box(156,366,150,32);
    case 104:return box(492,366,150,32);case 105:return box(156,410,150,32);case 106:return box(492,410,150,32);
    case 40:return box(350,238,292,32);case 41:return box(204,472,140,32);case 42:return box(492,472,150,32);
    case 43:return box(416,472,62,32);case 45:return box(350,472,62,32);case 63:return box(134,472,64,32);
    case 44:return box(510,20,148,30);
    case 46:return box(354,20,144,30);
    case 47:return box(554,52,104,24);
    case 70:return box(134,552,210,32);case 71:return box(350,552,128,32);case 72:return box(492,552,150,32);case 73:return box(134,596,508,32);
    }
    RECT empty={0};return empty;
}
static void value_text(int id,WCHAR *out) {
    Profile p; AcquireSRWLockShared(&lock); p=core.slot[selected].cfg; ReleaseSRWLockShared(&lock);
    LONGLONG v=0; int d=0;
    switch(id) {case 100:v=p.speed_milli;d=3;break;case 101:v=(period_of(&p)+9)/10;d=3;break;case 102:v=p.jitter_us;d=3;break;case 107:v=p.press_us;d=3;break;
    case 103:v=p.dx;break;case 104:v=p.dy;break;case 105:v=p.rx;break;case 106:v=p.ry;break;}
    number_text(out,v,d);
}
static void paint(HWND h) {
    PAINTSTRUCT ps; HDC dc=BeginPaint(h,&ps); RECT client;GetClientRect(h,&client); FillRect(dc,&client,background);
    text(dc,L"鼠标连点器",box(24,14,360,34),ink,title_font,DT_LEFT);
    RECT hide_button=widget_rect(44);fill(dc,hide_button,RGB(225,236,232));text(dc,L"隐藏到托盘",hide_button,accent,small_font,DT_CENTER);
    RECT repair_button=widget_rect(46);fill(dc,repair_button,RGB(232,237,241));text(dc,L"重启恢复",repair_button,ink,small_font,DT_CENTER);
    RECT exit_button=widget_rect(47);text(dc,L"退出软件",exit_button,RGB(158,53,48),small_font,DT_CENTER);
    Core c; AcquireSRWLockShared(&lock);c=core;ReleaseSRWLockShared(&lock); WCHAR buf[256];
    AcquireSRWLockShared(&lock);DWORD rate=submitted_rate[selected],skipped=missed_intervals[selected];ULONGLONG total=submitted_clicks[selected];ReleaseSRWLockShared(&lock);WCHAR metric[40];copy_text(buf,L"本机提交 ",256);number_text(metric,rate,3);add_text(buf,metric,256);add_text(buf,L"/秒 · 累计 ",256);number_text(metric,(LONGLONG)total,0);add_text(buf,metric,256);add_text(buf,L" · 延迟跳过 ",256);number_text(metric,skipped,0);add_text(buf,metric,256);text(dc,buf,box(26,52,500,20),muted,small_font,DT_LEFT);
    for(int i=0;i<3;i++) {
        RECT row=widget_rect(10+i);FillRect(dc,&row,card); if(selected==i) fill(dc,box(20,86+i*48,4,42),accent);
        text(dc,names[i],box(34,87+i*48,60,40),ink,font,DT_LEFT);
        RECT kind=widget_rect(60+i);fill(dc,kind,RGB(232,237,241));text(dc,c.slot[i].cfg.bind_type?L"组合 ▾":L"单键 ▾",kind,ink,small_font,DT_CENTER);
        RECT r=widget_rect(20+i);border(dc,r,capture_slot==i?accent:RGB(213,220,222));r.left+=scaled(8);r.right-=scaled(8);
        if(capture_slot==i) copy_text(buf,c.slot[i].cfg.bind_type?L"按组合键，松开保存…":L"按下一个键即保存…",256);else if(!nonempty(&c.slot[i].cfg.bind))copy_text(buf,L"未绑定 · 已停用",256);else binding_text(&c.slot[i].cfg.bind,buf,256);
        text(dc,buf,r,ink,font,DT_LEFT);
        r=widget_rect(50+i);text(dc,L"清除",r,muted,small_font,DT_CENTER);
        r=widget_rect(30+i);fill(dc,r,RGB(235,242,240));text(dc,c.slot[i].cfg.hold==2?L"绑定键 + 鼠标 ▾":c.slot[i].cfg.hold==1?L"按住运行 ▾":L"按一下切换 ▾",r,accent,small_font,DT_CENTER);
        text(dc,c.slot[i].active?L"● 运行中":nonempty(&c.slot[i].cfg.bind)?L"○ 已停止":L"○ 未绑定",box(570,88+i*48,90,38),c.slot[i].active?accent:muted,small_font,DT_LEFT);
    }
    copy_text(buf,names[selected],256);add_text(buf,L"设置",256);text(dc,buf,box(26,238,250,28),ink,font,DT_LEFT);
    RECT passbox=box(350,246,16,16);border(dc,passbox,accent);if(c.slot[selected].cfg.pass)fill(dc,box(354,250,8,8),accent);text(dc,L"保留触发键原功能",box(376,238,266,32),ink,small_font,DT_LEFT);
    const WCHAR *labels[8]={L"速度（次/秒）",L"间隔（毫秒）",L"时间浮动 ±ms",L"X 偏移（像素）",L"Y 偏移（像素）",L"X 随机 ±像素",L"Y 随机 ±像素",L"按下时长 ms"};
    for(int id=100;id<=107;id++) {
        RECT r=widget_rect(id),label=r;label.right=label.left-scaled(10);label.left-=scaled(132);text(dc,labels[id-100],label,muted,font,DT_LEFT);
        fill(dc,r,RGB(255,255,255));border(dc,r,edit_id==id?accent:RGB(211,219,221));r.left+=scaled(9);r.right-=scaled(9);
        if(edit_id==id) { copy_text(buf,edit_text,256); if(edit_selected) { fill(dc,r,RGB(221,239,234)); } } else value_text(id,buf);
        text(dc,buf,r,ink,font,DT_LEFT);
        if(edit_id==id) { SIZE extent={0};SelectObject(dc,font);GetTextExtentPoint32W(dc,edit_text,edit_caret,&extent);SetCaretPos(r.left+extent.cx,r.top+scaled(7)); }
        if(focus_id==id&&edit_id!=id) { InflateRect(&r,-scaled(2),-scaled(2));DrawFocusRect(dc,&r); }
    }
    text(dc,L"全局停止键",box(26,472,104,32),muted,font,DT_LEFT);
    RECT kind=widget_rect(63);fill(dc,kind,RGB(232,237,241));text(dc,c.stop_type?L"组合 ▾":L"单键 ▾",kind,ink,small_font,DT_CENTER);
    RECT r=widget_rect(41);fill(dc,r,RGB(255,255,255));border(dc,r,RGB(211,219,221));binding_text(&c.stop,buf,256);
    text(dc,capture_slot==3?(c.stop_type?L"按停止组合键…":L"按一个停止键…"):buf,r,ink,font,DT_CENTER);
    if(capture_slot>=0) { r=widget_rect(43);fill(dc,r,RGB(230,235,235));text(dc,L"取消",r,ink,font,DT_CENTER);r=widget_rect(45);fill(dc,r,RGB(230,235,235));text(dc,L"保存",r,ink,font,DT_CENTER); }
    r=widget_rect(42);fill(dc,r,RGB(158,53,48));text(dc,L"全部停止",r,RGB(255,255,255),font,DT_CENTER);
    if(notice[0]) text(dc,notice,box(26,515,630,22),RGB(156,67,30),small_font,DT_LEFT);
    else {
        if(capture_slot>=0)copy_text(buf,L"单键按下即保存；组合松键保存；鼠标键可在窗口内录入。",256);
        else if(!nonempty(&c.slot[selected].cfg.bind))copy_text(buf,L"本组未绑定，已停用；先绑定按键才能开始连点。",256);
        else if(c.slot[selected].cfg.hold==2){copy_text(buf,L"本组需同时按住：绑定键 + 鼠标",256);add_text(buf,names[selected],256);add_text(buf,L"；松开任意一个即停止。",256);}
        else copy_text(buf,L"按下时长 0 为快速；游戏可先用 5ms；本机提交不等于目标接收。",256);
        text(dc,buf,box(26,515,630,22),muted,small_font,DT_LEFT);
    }
    AcquireSRWLockShared(&lock);DWORD mode=output_mode,status=driver_status,error=driver_error,device=output_device;WCHAR hardware[192];copy_text(hardware,driver_hardware,192);ReleaseSRWLockShared(&lock);
    text(dc,L"输出接口",box(26,552,104,32),muted,font,DT_LEFT);
    RECT output=widget_rect(70);fill(dc,output,mode?RGB(221,239,234):RGB(232,237,241));text(dc,mode?L"驱动 Interception ▾":L"普通 SendInput ▾",output,mode?accent:ink,font,DT_CENTER);
    output=widget_rect(71);fill(dc,output,RGB(232,237,241));text(dc,L"重新检测驱动",output,ink,small_font,DT_CENTER);
    output=widget_rect(72);fill(dc,output,RGB(232,237,241));text(dc,L"驱动安装说明",output,ink,small_font,DT_CENTER);
    text(dc,L"鼠标设备",box(26,596,104,32),muted,font,DT_LEFT);output=widget_rect(73);fill(dc,output,RGB(255,255,255));border(dc,output,RGB(211,219,221));
    copy_text(buf,device?L"设备 #":L"自动选择",256);if(device){WCHAR number[16];number_text(number,device,0);add_text(buf,number,256);}if(hardware[0]){add_text(buf,L" · ",256);add_text(buf,hardware,256);}else add_text(buf,L" · 检测成功后可切换",256);output.left+=scaled(8);output.right-=scaled(8);text(dc,buf,output,ink,small_font,DT_LEFT);
    const WCHAR *status_text=L"普通便携输出；驱动为可选功能。";
    if(status==DRIVER_DLL_MISSING)status_text=L"驱动未准备：缺少 drivers\\interception.dll，请按安装说明操作。";
    if(status==DRIVER_DLL_INVALID)status_text=L"驱动库无法加载：需要上游 x64 DLL；请按安装说明重新准备。";
    if(status==DRIVER_UNAVAILABLE)status_text=L"驱动未连接：尚未安装、需要重启，或驱动被系统拒绝加载。";
    if(status==DRIVER_NO_MOUSE)status_text=L"驱动未找到选定鼠标：重新检测或切回自动选择设备。";
    if(status==DRIVER_CONNECTED)status_text=L"驱动接口已连接；目标程序是否识别仍需实际确认。";
    if(status==DRIVER_OUTPUT_FAILED)status_text=L"驱动发送失败，已停止；请检查设备后重新检测。";
    copy_text(buf,status_text,256);if(error&&status!=DRIVER_CONNECTED){WCHAR number[16];number_text(number,error,0);add_text(buf,L" 码 ",256);add_text(buf,number,256);}text(dc,buf,box(26,636,630,24),status==DRIVER_CONNECTED?accent:muted,small_font,DT_LEFT);
    if(focus_id>0&&edit_id<0){RECT focus=widget_rect(focus_id);InflateRect(&focus,-scaled(3),-scaled(3));DrawFocusRect(dc,&focus);}
    EndPaint(h,&ps);
}
static void end_edit(BOOL commit) {
    if(edit_id<0) return;
    BOOL valid=TRUE; LONGLONG value=0; Profile p;
    AcquireSRWLockShared(&lock);p=core.slot[selected].cfg;ReleaseSRWLockShared(&lock);
    if(commit) {
        int scale=(edit_id==100||edit_id==101||edit_id==102||edit_id==107)?1000:1; valid=parse_number(edit_text,scale,&value);
        if(valid) switch(edit_id) {
        case 100:valid=value>=1&&value<=MAX_SPEED_MILLI;if(valid)p.speed_milli=(DWORD)value;break;
        case 101:valid=value>=1000&&value<=1000000000;if(valid)p.speed_milli=(DWORD)(1000000000ULL/(ULONGLONG)value);break;
        case 102:valid=value>=0&&value<=1000000000;if(valid)p.jitter_us=(DWORD)value;break;
        case 103:valid=value>=-32768&&value<=32767;if(valid)p.dx=(LONG)value;break;
        case 104:valid=value>=-32768&&value<=32767;if(valid)p.dy=(LONG)value;break;
        case 105:valid=value>=0&&value<=32767;if(valid)p.rx=(DWORD)value;break;
        case 106:valid=value>=0&&value<=32767;if(valid)p.ry=(DWORD)value;break;
        case 107:valid=value>=0&&value<=500000000;if(valid)p.press_us=(DWORD)value;break;
        }
        if(valid&&(edit_id==100||edit_id==101)) { ULONGLONG max=(period_of(&p)-MIN_PERIOD)/10; if(p.jitter_us>max)p.jitter_us=(DWORD)max; }
        if(valid&&(edit_id==100||edit_id==101||edit_id==102)){DWORD max_press=(DWORD)((period_of(&p)-p.jitter_us*10ULL)/20);if(p.press_us>max_press)p.press_us=max_press;}
        if(valid)valid=valid_profile(&p);
        if(valid) { AcquireSRWLockExclusive(&lock);core.slot[selected].cfg=p;core.slot[selected].epoch++;ReleaseSRWLockExclusive(&lock);if(save_config())notice[0]=0; }
        else announce(L"数值无效：速度至 1000；按下时长至最短间隔一半；坐标 ±32767。");
    }
    edit_id=-1;DestroyCaret();InterlockedExchange(&paused,0);InvalidateRect(window,0,FALSE);
}
static void begin_edit(int id) {
    end_edit(TRUE);diagnostic(2,(DWORD)id);stop_all();focus_id=id;edit_id=id;InterlockedExchange(&paused,1);value_text(id,edit_text);edit_caret=text_len(edit_text);edit_selected=TRUE;
    CreateCaret(window,0,scaled(1),scaled(17));RECT r=widget_rect(id);SetCaretPos(r.left+scaled(9),r.top+scaled(7));ShowCaret(window);InvalidateRect(window,0,FALSE);
}
static void open_driver_notes(void) {
    WCHAR path[MAX_PATH];GetModuleFileNameW(0,path,MAX_PATH);int n=text_len(path);while(n&&path[n-1]!=L'\\')n--;copy_text(path+n,L"docs\\DRIVER.md",MAX_PATH-n);
    if(!shell_module)shell_module=LoadLibraryW(L"shell32.dll");
    typedef HINSTANCE(WINAPI *OpenFn)(HWND,LPCWSTR,LPCWSTR,LPCWSTR,LPCWSTR,INT);
    OpenFn open=shell_module?(OpenFn)(void*)GetProcAddress(shell_module,"ShellExecuteW"):0;
    if(!open||GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES||(INT_PTR)open(window,L"open",path,0,0,SW_SHOWNORMAL)<=32)
        MessageBoxW(window,L"可选驱动需要单独准备和管理员安装，安装后重启系统。\n请阅读安装包 docs\\DRIVER.md，运行 prepare-driver.ps1 准备，再运行 install-driver.cmd。\n驱动未连接时不会以驱动模式发送点击，也不会自动降为普通输出。",L"驱动增强版",MB_OK|MB_ICONINFORMATION);
}
static void activate_widget(int id) {
    if(id>=100&&id<=107) { begin_edit(id);return; }
    end_edit(TRUE);notice[0]=0;
    if(id==45){LONG slot=capture_slot;if(slot>=0){AcquireSRWLockShared(&lock);BOOL ready=nonempty(&captured);ReleaseSRWLockShared(&lock);if(ready){InterlockedExchange(&capture_slot,-1);capture_commit(slot);}else announce(L"尚未录入按键，请先按下要绑定的键。");}return;}
    if(id==43) { InterlockedExchange(&capture_slot,-1);InterlockedExchange(&paused,0);PostThreadMessageW(hook_thread_id,WM_APP+20,0,0);announce(L"已取消按键录入。");return; }
    if(capture_slot>=0) { InterlockedExchange(&capture_slot,-1);InterlockedExchange(&paused,0);PostThreadMessageW(hook_thread_id,WM_APP+20,0,0); }
    if(id>=10&&id<=12)selected=id-10;
    if((id>=20&&id<=22)||id==41) {
        stop_all();AcquireSRWLockExclusive(&lock);zero(&captured,sizeof(captured));zero(&core.physical,sizeof(core.physical));for(int i=0;i<3;i++)core.slot[i].matched=FALSE;core.stop_matched=FALSE;ReleaseSRWLockExclusive(&lock);
    InterlockedExchange(&paused,1);InterlockedExchange(&capture_slot,id==41?3:id-20);PostThreadMessageW(hook_thread_id,WM_APP+20,1,0);
    }
    if(id>=30&&id<=32) { stop_all();AcquireSRWLockExclusive(&lock);Profile p=core.slot[id-30].cfg;p.hold=(p.hold+1)%3;BOOL ok=!stop_conflicts(&core.stop,&p,id-30);if(ok)core.slot[id-30].cfg=p;ReleaseSRWLockExclusive(&lock);if(ok)save_config();else announce(L"该模式与全局停止键冲突，请先更换停止键。"); }
    if(id>=50&&id<=52) { stop_all();AcquireSRWLockExclusive(&lock);zero(&core.slot[id-50].cfg.bind,sizeof(Binding));ReleaseSRWLockExclusive(&lock);if(save_config())announce(L"绑定已清除，该组已停用；重新绑定按键后才会启动。"); }
    if(id>=60&&id<=62){stop_all();AcquireSRWLockExclusive(&lock);Profile *p=&core.slot[id-60].cfg;p->bind_type^=1;BOOL cleared=!p->bind_type&&binding_count(&p->bind)>1;if(cleared)zero(&p->bind,sizeof(Binding));DWORD type=p->bind_type;ReleaseSRWLockExclusive(&lock);if(save_config())announce(cleared?L"已切换为单键，原组合已清除；请重新绑定一个键。":type?L"已切换为组合键录入模式。":L"已切换为单键录入模式。");}
    if(id>=70&&id<=73){stop_all();if(id==72){open_driver_notes();return;}AcquireSRWLockExclusive(&lock);
        if(id==70){output_mode^=1;inspect_driver=FALSE;driver_status=output_mode?DRIVER_UNAVAILABLE:DRIVER_DISABLED;driver_error=0;}
        if(id==71)inspect_driver=TRUE;
        if(id==73){DWORD next=0;for(DWORD device=output_device?output_device+1:11;device<=20;device++)if(driver_devices&(1U<<(device-11))){next=device;break;}output_device=next;if(output_mode)driver_status=DRIVER_UNAVAILABLE;inspect_driver=TRUE;}
        output_revision++;ReleaseSRWLockExclusive(&lock);SetEvent(wake);save_config();}
    if(id==63){stop_all();AcquireSRWLockExclusive(&lock);DWORD type=core.stop_type^1;Binding b=core.stop;BOOL ok=TRUE;if(!type&&binding_count(&b)>1){zero(&b,sizeof(b));key_set(&b,VK_F12,TRUE);for(int i=0;i<3;i++)if(stop_conflicts(&b,&core.slot[i].cfg,i))ok=FALSE;}if(ok){core.stop_type=type;core.stop=b;}ReleaseSRWLockExclusive(&lock);if(ok)save_config();else announce(L"F12 与某组冲突，请先更换该组绑定再切换停止键类型。");}
    if(id==40) { stop_all();AcquireSRWLockExclusive(&lock);core.slot[selected].cfg.pass^=1;ReleaseSRWLockExclusive(&lock);save_config(); }
    if(id==42){diagnostic(3,0);stop_all();}
    if(id==44)hide_to_tray();
    if(id==46)request_recovery();
    if(id==47){request_exit();return;}
    InvalidateRect(window,0,FALSE);
}
static void edit_character(WCHAR ch) {
    if(edit_id<0)return;
    int n=text_len(edit_text);
    if(ch==8) { if(edit_selected) { edit_text[0]=0;edit_caret=0; }else if(edit_caret>0) { for(int i=edit_caret-1;i<n;i++)edit_text[i]=edit_text[i+1];edit_caret--; } }
    else if((ch>=L'0'&&ch<=L'9')||ch==L'.'||ch==L'-') {
        if(edit_selected){edit_text[0]=0;edit_caret=0;n=0;}
        if(n<30) {for(int i=n+1;i>edit_caret;i--)edit_text[i]=edit_text[i-1];edit_text[edit_caret++]=ch;}
    } else return;
    edit_selected=FALSE;InvalidateRect(window,0,FALSE);
}
static void capture_commit(int slot) {
    AcquireSRWLockExclusive(&lock);Binding b=captured;BOOL ok=nonempty(&b);
    if(!(slot==3?core.stop_type:core.slot[slot].cfg.bind_type)&&binding_count(&b)>1)ok=FALSE;
    if(slot==3) {for(int i=0;i<3;i++)if(stop_conflicts(&b,&core.slot[i].cfg,i))ok=FALSE;if(ok)core.stop=b;}
    else {Profile p=core.slot[slot].cfg;p.bind=b;if(stop_conflicts(&core.stop,&p,slot))ok=FALSE;if(ok)core.slot[slot].cfg=p;}
    core_stop(&core);
    for(int i=0;i<3;i++)core.slot[i].matched=profile_matched(&core.slot[i].cfg,&core.physical,i);
    core.stop_matched=matched(&core.stop,&core.physical);
    ReleaseSRWLockExclusive(&lock);InterlockedExchange(&paused,0);SetEvent(wake);
    if(ok){if(save_config())announce(L"绑定已保存；左中右三组允许设置相同按键。");}
    else announce(L"停止键与连点条件冲突，请重新设置；包括组合前置键和目标鼠标键。");
}
static void limit_memory(void) {
    KillTimer(window,1);
    if(!SetProcessWorkingSetSizeEx(GetCurrentProcess(),2*1024*1024,WORKING_SET_LIMIT,QUOTA_LIMITS_HARDWS_MAX_ENABLE|QUOTA_LIMITS_HARDWS_MIN_DISABLE)){
        diagnostic(8,GetLastError());announce(L"系统拒绝设置 10MiB 工作集上限，当前内存需以实测为准。");}
}
static void allow_edit_memory(void) {
    SetProcessWorkingSetSizeEx(GetCurrentProcess(),2*1024*1024,32*1024*1024,QUOTA_LIMITS_HARDWS_MAX_DISABLE|QUOTA_LIMITS_HARDWS_MIN_DISABLE);
    SetTimer(window,1,5000,0);
}
static void hide_to_tray(void) {
    end_edit(TRUE);InterlockedExchange(&capture_slot,-1);InterlockedExchange(&paused,0);PostThreadMessageW(hook_thread_id,WM_APP+20,0,0);
    if(!ensure_tray()){announce(L"无法创建托盘图标，窗口仍保持显示。");return;}
    ShowWindow(window,SW_HIDE);InterlockedExchange(&minimized,1);limit_memory();
}
static void show_main(void) {ShowWindow(window,SW_RESTORE);InterlockedExchange(&minimized,0);SetForegroundWindow(window);allow_edit_memory();}
static void request_recovery(void) {
    if(restarting)return;
    end_edit(TRUE);stop_all();InterlockedExchange(&capture_slot,-1);InterlockedExchange(&paused,0);
    if(!save_config())return;
    WCHAR executable[MAX_PATH],command[MAX_PATH+96],pid[32];GetModuleFileNameW(0,executable,MAX_PATH);copy_text(command,L"\"",MAX_PATH+96);add_text(command,executable,MAX_PATH+96);add_text(command,L"\" --recover-parent=",MAX_PATH+96);number_text(pid,GetCurrentProcessId(),0);add_text(command,pid,MAX_PATH+96);
    STARTUPINFOW startup={0};PROCESS_INFORMATION process={0};startup.cb=sizeof(startup);
    if(!CreateProcessW(executable,command,0,0,FALSE,0,0,0,&startup,&process)){DWORD error=GetLastError();diagnostic(10,error);announce(L"无法重启软件，请保存配置后手动退出再打开。");return;}
    CloseHandle(process.hThread);CloseHandle(process.hProcess);restarting=TRUE;diagnostic(10,0);DestroyWindow(window);
}
static void request_exit(void) {
    end_edit(TRUE);InterlockedExchange(&capture_slot,-1);InterlockedExchange(&paused,0);stop_all();save_config();diagnostic(14,0);DestroyWindow(window);
}
static void tray_menu(void) {
    diagnostic(3,1);stop_all();InterlockedExchange(&paused,1);HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,1,L"显示窗口");AppendMenuW(menu,MF_STRING,2,L"全部停止");AppendMenuW(menu,MF_STRING,4,L"重启恢复");AppendMenuW(menu,MF_SEPARATOR,0,0);AppendMenuW(menu,MF_STRING,3,L"退出");
    POINT p;GetCursorPos(&p);SetForegroundWindow(window);int command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,window,0);DestroyMenu(menu);InterlockedExchange(&paused,0);
    if(command==1)show_main();
    if(command==2)stop_all();
    if(command==3)request_exit();
    if(command==4)request_recovery();
}
static void reset_physical(void) {
    AcquireSRWLockExclusive(&lock);core_stop(&core);zero(&core.physical,sizeof(Binding));zero(&core.consumed,sizeof(Binding));zero(&core.rearm,sizeof(Binding));core.stop_matched=FALSE;for(int i=0;i<3;i++)core.slot[i].matched=FALSE;ReleaseSRWLockExclusive(&lock);SetEvent(wake);refresh();
}
static LRESULT CALLBACK window_proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(taskbar_created&&msg==taskbar_created){tray_present=FALSE;if(!IsWindowVisible(h))ensure_tray();return 0;}
    if(capture_slot>=0&&(msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN||msg==WM_KEYUP||msg==WM_SYSKEYUP)) {
        if(w!=VK_PACKET){KBDLLHOOKSTRUCT k={0};k.vkCode=(DWORD)w;k.scanCode=(DWORD)((l>>16)&255);k.flags=(l&0x01000000)?LLKHF_EXTENDED:0;input_event(keyboard_key(&k),msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN,FALSE);}return 0;
    }
    if(capture_slot<0&&(msg==WM_KEYUP||msg==WM_SYSKEYUP)&&w!=VK_PACKET){KBDLLHOOKSTRUCT k={0};k.vkCode=(DWORD)w;k.scanCode=(DWORD)((l>>16)&255);k.flags=(l&0x01000000)?LLKHF_EXTENDED:0;input_event(keyboard_key(&k),FALSE,TRUE);return 0;}
    if(capture_slot>=0&&(msg==WM_RBUTTONDOWN||msg==WM_MBUTTONDOWN)){input_event(msg==WM_RBUTTONDOWN?VK_RBUTTON:VK_MBUTTON,TRUE,FALSE);return 0;}
    switch(msg) {
    case WM_PAINT:paint(h);return 0;
    case WM_ERASEBKGND:return 1;
    case WM_LBUTTONDOWN: {
        allow_edit_memory();SetFocus(h);POINT p={(short)LOWORD(l),(short)HIWORD(l)};
        if(capture_slot>=0){RECT cancel=widget_rect(43),save=widget_rect(45),hide=widget_rect(44),repair=widget_rect(46),exit=widget_rect(47);if(!PtInRect(&cancel,p)&&!PtInRect(&save,p)&&!PtInRect(&hide,p)&&!PtInRect(&repair,p)&&!PtInRect(&exit,p)){input_event(VK_LBUTTON,TRUE,FALSE);return 0;}}
        int ids[]={44,46,47,60,61,62,63,20,21,22,50,51,52,30,31,32,100,101,102,103,104,105,106,107,40,41,42,43,45,70,71,72,73,10,11,12};
        for(UINT i=0;i<sizeof(ids)/sizeof(ids[0]);i++){RECT r=widget_rect(ids[i]);if(PtInRect(&r,p)){focus_id=ids[i];activate_widget(ids[i]);return 0;}}
        end_edit(TRUE);return 0;
    }
    case WM_CHAR:if(capture_slot>=0){SHORT mapped=VkKeyScanW((WCHAR)w);if(mapped!=-1){input_event((UINT)(mapped&255),TRUE,FALSE);input_event((UINT)(mapped&255),FALSE,FALSE);}else announce(L"该字符不能映射为按键，请直接按下键盘或鼠标键。");}else edit_character((WCHAR)w);return 0;
    case WM_KEYDOWN:
        allow_edit_memory();
        if(w==VK_TAB) {
            end_edit(TRUE);int ids[]={60,20,50,30,61,21,51,31,62,22,52,32,100,101,102,107,40,103,104,105,106,63,41,42,46,44,47,70,71,72,73};int pos=-1;
            for(int i=0;i<31;i++)if(ids[i]==focus_id)pos=i;
            pos=(pos+(GetKeyState(VK_SHIFT)<0?30:1)+31)%31;focus_id=ids[pos];InvalidateRect(h,0,FALSE);return 0;
        }
        if(edit_id>=0) {
            if(w==VK_RETURN){end_edit(TRUE);return 0;}if(w==VK_ESCAPE){end_edit(FALSE);return 0;}
            if(w=='A'&&GetKeyState(VK_CONTROL)<0){edit_selected=TRUE;InvalidateRect(h,0,FALSE);return 0;}
            if(w=='V'&&GetKeyState(VK_CONTROL)<0) {
                if(OpenClipboard(h)) {HANDLE data=GetClipboardData(CF_UNICODETEXT);if(data){const WCHAR *s=GlobalLock(data);if(s){for(int i=0;s[i]&&i<30;i++)edit_character(s[i]);GlobalUnlock(data);}}CloseClipboard();}return 0;
            }
            if(w==VK_LEFT){if(edit_caret>0)edit_caret--;edit_selected=FALSE;}if(w==VK_RIGHT){if(edit_caret<text_len(edit_text))edit_caret++;edit_selected=FALSE;}
            if(w==VK_HOME){edit_caret=0;edit_selected=FALSE;}if(w==VK_END){edit_caret=text_len(edit_text);edit_selected=FALSE;}
            if(w==VK_DELETE){int n=text_len(edit_text);if(edit_selected){edit_text[0]=0;edit_caret=0;}else for(int i=edit_caret;i<n;i++)edit_text[i]=edit_text[i+1];edit_selected=FALSE;InvalidateRect(h,0,FALSE);}
            InvalidateRect(h,0,FALSE);
        }else if((w==VK_RETURN||w==VK_SPACE)&&focus_id)activate_widget(focus_id);
        return 0;
    case WM_ACTIVATE:if(LOWORD(w)!=WA_INACTIVE){
#ifdef CLICKER_QA
        InterlockedExchange(&qa_stop_reason,1);
#endif
        if(window)allow_edit_memory();}else end_edit(TRUE);return 0;
    case WM_WINDOWPOSCHANGED:{RECT bounds,client;GetWindowRect(h,&bounds);GetClientRect(h,&client);POINT origin={0};ClientToScreen(h,&origin);OffsetRect(&client,origin.x,origin.y);AcquireSRWLockExclusive(&lock);input_bounds=bounds;input_client=client;ReleaseSRWLockExclusive(&lock);break;}
    case WM_SIZE:InterlockedExchange(&minimized,w==SIZE_MINIMIZED);if(w==SIZE_MINIMIZED&&window)hide_to_tray();return 0;
    case WM_SHOWWINDOW:if(window)InterlockedExchange(&minimized,!w||IsIconic(h));return 0;
    case WM_TIMER:if(w==1){if(edit_id<0&&capture_slot<0)limit_memory();}if(w==2){InvalidateRect(h,0,FALSE);AcquireSRWLockShared(&lock);BOOL active=core.slot[0].active||core.slot[1].active||core.slot[2].active;ReleaseSRWLockShared(&lock);if(!active)KillTimer(h,2);}return 0;
    case WM_POWERBROADCAST:if(w==PBT_APMSUSPEND||w==PBT_APMRESUMEAUTOMATIC){diagnostic(4,(DWORD)w);reset_physical();}return TRUE;
    case WM_WTSSESSION_CHANGE:diagnostic(4,(DWORD)w);reset_physical();return 0;
    case WM_INPUT:raw_mouse_input(l,(DWORD)GetMessageTime());return DefWindowProcW(h,msg,w,l);
    case WM_XBUTTONDOWN:case WM_XBUTTONUP:if(HIWORD(w)==XBUTTON1||HIWORD(w)==XBUTTON2)side_event(HIWORD(w)==XBUTTON1?VK_XBUTTON1:VK_XBUTTON2,msg==WM_XBUTTONDOWN,(DWORD)GetMessageTime(),FALSE);return TRUE;
    case WM_REFRESH:if(!IsIconic(h))InvalidateRect(h,0,FALSE);AcquireSRWLockShared(&lock);BOOL active=core.slot[0].active||core.slot[1].active||core.slot[2].active;ReleaseSRWLockShared(&lock);if(active)SetTimer(h,2,1000,0);return 0;
    case WM_RECOVERED:refresh();return 0;
    case WM_DIAGNOSTIC:diagnostic((UINT)w,(DWORD)l);return 0;
    case WM_DRIVER_STATUS:InvalidateRect(h,0,FALSE);return 0;
    case WM_TRAY:if(icon_rect){NOTIFYICONIDENTIFIER id={0};id.cbSize=sizeof(id);id.hWnd=window;id.uID=1;icon_rect(&id,&tray_bounds);}if(l==WM_LBUTTONDBLCLK)show_main();if(l==WM_RBUTTONUP)tray_menu();return 0;
#ifdef CLICKER_QA
    case WM_APP+100:return w<3?qa_sent[w]:0;
    case WM_APP+101:return w<3?qa_calls[w]:0;
    case WM_APP+102:return qa_max_us;
    case WM_APP+103:return qa_total_us;
    case WM_APP+104:{int state=0;AcquireSRWLockShared(&lock);for(int i=0;i<3;i++)if(core.slot[i].active)state|=1<<i;ReleaseSRWLockShared(&lock);return state;}
    case WM_APP+105:return app_ready;
    case WM_APP+106:DestroyWindow(h);return 0;
    case WM_APP+107:InterlockedExchange(&qa_stop_reason,0);return 0;
    case WM_APP+108:return qa_key_down;
    case WM_APP+109:return qa_stop_reason;
    case WM_APP+110:return tray_present;
    case WM_APP+111:activate_widget((int)w);return 0;
    case WM_APP+112:{UINT n=0;AcquireSRWLockShared(&lock);if(w<3)n=binding_count(&core.slot[w].cfg.bind);ReleaseSRWLockShared(&lock);return n;}
    case WM_APP+113:{UINT key=0;AcquireSRWLockShared(&lock);if(w<3)for(UINT k=1;k<KEY_COUNT;k++)if(has(&core.slot[w].cfg.bind,k)){key=k;break;}ReleaseSRWLockShared(&lock);return key;}
    case WM_APP+114:return capture_slot+1;
    case WM_APP+115:{BOOL found=FALSE;AcquireSRWLockShared(&lock);if((w>>16)<3)found=has(&core.slot[w>>16].cfg.bind,(UINT)(w&65535));ReleaseSRWLockShared(&lock);return found;}
    case WM_APP+116:{DWORD type=0;AcquireSRWLockShared(&lock);if(w<3)type=core.slot[w].cfg.bind_type;ReleaseSRWLockShared(&lock);return type;}
    case WM_APP+117:return qa_record_ready;
    case WM_APP+118:return hook_rebuilds;
    case WM_APP+119:return 0;
    case WM_APP+120:PostThreadMessageW(hook_thread_id,WM_APP+30,0,0);return 0;
    case WM_APP+121:return hook_failures;
    case WM_APP+122:return engine_error;
    case WM_APP+123:{DWORD speed=0;AcquireSRWLockShared(&lock);if(w<3)speed=core.slot[w].cfg.speed_milli;ReleaseSRWLockShared(&lock);return speed;}
    case WM_APP+124:if(wake)SetEvent(wake);return 0;
    case WM_APP+125:return MIN_PERIOD;
    case WM_APP+126:InterlockedExchange(&qa_fail_timer,1);SetEvent(wake);return 0;
    case WM_APP+127:InterlockedExchange(&qa_stall_keyboard,1);return 0;
    case WM_APP+128:return qa_stall_entered;
#endif
    case WM_CAPTURED:capture_commit((int)w);return 0;
    case WM_ENGINE_ERROR:
#ifdef CLICKER_QA
        InterlockedExchange(&qa_stop_reason,2);
#endif
        diagnostic(5,(DWORD)w);stop_all();if(w==2){WCHAR message[200],code[32];copy_text(message,L"输入未完全发送，已停止。系统码 ",200);number_text(code,engine_error,0);add_text(message,code,200);add_text(message,L"；可使用重启恢复重新初始化后台。",200);announce(message);}else announce(w==1?L"高精度定时器不可用，连点已停止。":L"无法安装全局监听，请使用重启恢复。");return 0;
    case WM_DPICHANGED: {
        end_edit(TRUE);dpi=HIWORD(w);make_fonts();RECT *r=(RECT*)l;SetWindowPos(h,0,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);InvalidateRect(h,0,TRUE);return 0;
    }
    case WM_CLOSE:request_exit();return 0;
    case WM_DESTROY:stop_all();if(raw_mouse_registered){RAWINPUTDEVICE raw={1,2,RIDEV_REMOVE,0};RegisterRawInputDevices(&raw,1,sizeof(raw));raw_mouse_registered=FALSE;}if(tray_present&&notify_icon){NOTIFYICONDATAW n={0};n.cbSize=sizeof(n);n.hWnd=h;n.uID=1;notify_icon(NIM_DELETE,&n);tray_present=FALSE;}PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
static BOOL wait_recovery_parent(void) {
    const WCHAR *command=GetCommandLineW(),*flag=L"--recover-parent=";DWORD pid=0;
    for(const WCHAR *p=command;*p;p++){int i=0;while(flag[i]&&p[i]==flag[i])i++;if(!flag[i]&&(p==command||p[-1]==L' ')){p+=i;if(*p<L'0'||*p>L'9')return FALSE;while(*p>=L'0'&&*p<=L'9'){if(pid>400000000U)return FALSE;pid=pid*10+(DWORD)(*p++-L'0');}break;}}
    if(!pid||pid==GetCurrentProcessId())return TRUE;
    HANDLE parent=OpenProcess(SYNCHRONIZE,FALSE,pid);if(!parent)return GetLastError()==ERROR_INVALID_PARAMETER;
    DWORD result=WaitForSingleObject(parent,15000);CloseHandle(parent);return result==WAIT_OBJECT_0;
}
void entry(void) {
    if(!wait_recovery_parent()){MessageBoxW(0,L"旧进程尚未完成退出，请从托盘退出后重新打开。",L"重启恢复",MB_ICONINFORMATION);ExitProcess(2);}
    instance=GetModuleHandleW(0);QueryPerformanceFrequency(&frequency);core_defaults(&core);load_config();taskbar_created=RegisterWindowMessageW(L"TaskbarCreated");
    HANDLE single=CreateMutexW(0,TRUE,APP_MUTEX);
    if(GetLastError()==ERROR_ALREADY_EXISTS){HWND old=FindWindowW(APP_CLASS,0);if(old){ShowWindow(old,SW_RESTORE);SetForegroundWindow(old);}ExitProcess(0);}
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);dpi=GetDpiForSystem();
    background=CreateSolidBrush(RGB(244,247,246));card=CreateSolidBrush(RGB(255,255,255));accent_brush=CreateSolidBrush(accent);
    make_fonts();WNDCLASSW wc={0};wc.lpfnWndProc=window_proc;wc.hInstance=instance;wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));wc.hCursor=LoadCursorW(0,IDC_ARROW);wc.hbrBackground=background;wc.lpszClassName=APP_CLASS;
    RegisterClassW(&wc);RECT r=box(0,0,680,676);AdjustWindowRectEx(&r,WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,FALSE,0);
    window=CreateWindowExW(0,wc.lpszClassName,APP_TITLE,WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,r.right-r.left,r.bottom-r.top,0,0,instance,0);
    if(!window)ExitProcess(1);
    RAWINPUTDEVICE raw={1,2,RIDEV_INPUTSINK,window};raw_mouse_registered=RegisterRawInputDevices(&raw,1,sizeof(raw));if(!raw_mouse_registered){diagnostic(12,GetLastError());announce(L"后台鼠标输入注册失败，侧键当前使用钩子监听。");}
    wake=CreateEventW(0,FALSE,FALSE,0);input_ready=CreateEventW(0,TRUE,FALSE,0);
    hook_thread=CreateThread(0,0,input_main,0,0,&hook_thread_id);
    if(!hook_thread||WaitForSingleObject(input_ready,3000)!=WAIT_OBJECT_0||!hooks_ok){MessageBoxW(window,L"无法安装全局输入监听。",L"启动失败",MB_ICONERROR);ExitProcess(1);}
    engine_thread=CreateThread(0,0,engine_main,0,0,0);if(!engine_thread)ExitProcess(1);
    /* Session notifications are dynamically loaded to keep the input engine minimal. */
    HMODULE wts=LoadLibraryW(L"wtsapi32.dll");typedef BOOL(WINAPI *WtsReg)(HWND,DWORD);typedef BOOL(WINAPI *WtsUnreg)(HWND);
    if(wts){WtsReg reg=(WtsReg)(void*)GetProcAddress(wts,"WTSRegisterSessionNotification");if(reg)reg(window,0);}
    ShowWindow(window,SW_SHOW);UpdateWindow(window);SetTimer(window,1,5000,0);InterlockedExchange(&app_ready,1);diagnostic(0,WORKING_SET_LIMIT);MSG msg;
    while(GetMessageW(&msg,0,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    if(wts){WtsUnreg unreg=(WtsUnreg)(void*)GetProcAddress(wts,"WTSUnRegisterSessionNotification");if(unreg)unreg(window);FreeLibrary(wts);}
    InterlockedExchange(&quitting,1);stop_all();SetEvent(wake);PostThreadMessageW(hook_thread_id,WM_QUIT,0,0);
    WaitForSingleObject(hook_thread,3000);WaitForSingleObject(engine_thread,3000);
    CloseHandle(hook_thread);CloseHandle(engine_thread);CloseHandle(input_ready);CloseHandle(wake);CloseHandle(single);
    if(shell_module)FreeLibrary(shell_module);
    DeleteObject(font);DeleteObject(small_font);DeleteObject(title_font);DeleteObject(background);DeleteObject(card);DeleteObject(accent_brush);ExitProcess(0);
}
