#ifndef CLICKER_NATIVE_OUTPUT_H
#define CLICKER_NATIVE_OUTPUT_H

/* Own implementation of documented Win32 calls. No reference-program code or
   proprietary payload is linked or loaded by this application. */
typedef UINT(WINAPI *TimerPeriodFn)(UINT);
typedef struct {HMODULE module;TimerPeriodFn begin,end;BOOL active,attempted;} NativeClock;

static BOOL native_clock_enable(NativeClock *clock) {
    if(clock->active)return TRUE;
    if(clock->attempted)return FALSE;
    clock->attempted=TRUE;
    clock->module=LoadLibraryExW(L"winmm.dll",0,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!clock->module)return FALSE;
    clock->begin=(TimerPeriodFn)(void*)GetProcAddress(clock->module,"timeBeginPeriod");
    clock->end=(TimerPeriodFn)(void*)GetProcAddress(clock->module,"timeEndPeriod");
    if(!clock->begin||!clock->end||clock->begin(1)!=0)return FALSE;
    clock->active=TRUE;return TRUE;
}
static void native_clock_disable(NativeClock *clock) {
    if(clock->active&&clock->end)clock->end(1);
    if(clock->module)FreeLibrary(clock->module);
    zero(clock,sizeof(*clock));
}

/* Return the exact accepted prefix. A click is counted only after its release
   and optional cursor restoration have both succeeded. */
static UINT native_send_inputs(DWORD style,UINT count,INPUT *items) {
    if(style)return SendInput(count,items,sizeof(INPUT));
    for(UINT i=0;i<count;i++)if(SendInput(1,items+i,sizeof(INPUT))!=1)return i;
    return count;
}

/* Preserve the original cadence and carry one late period. A longer stall is
   skipped, so a resumed process cannot produce an unbounded catch-up burst. */
static ULONGLONG native_next_due(ULONGLONG previous,ULONGLONG interval,ULONGLONG now,DWORD *skipped) {
    ULONGLONG next=previous+interval;
    if(now>=next&&now-next>=interval){ULONGLONG n=(now-next)/interval;next+=n*interval;*skipped+=(DWORD)n;}
    return next;
}
#endif
