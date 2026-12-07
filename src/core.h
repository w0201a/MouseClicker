#ifndef CLICKER_CORE_H
#define CLICKER_CORE_H
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#define KEY_COUNT 257
#define KEY_WORDS 9
#define NUM_ENTER 256
#define INPUT_TAG ((ULONG_PTR)0x434C4B52)
#define PROBE_TAG ((ULONG_PTR)0x434C4B50)
#define MAX_SPEED_MILLI 1000000UL
#define MIN_PERIOD 10000ULL
typedef struct { DWORD bits[KEY_WORDS]; } Binding;
typedef struct {
    Binding bind;
    DWORD hold, pass, speed_milli, jitter_us,bind_type;
    LONG dx,dy;
    DWORD rx,ry;
    DWORD press_us;
} Profile;
typedef struct { Profile cfg; LONG active,epoch; BOOL matched; } Slot;
typedef struct {
    Slot slot[3]; Binding stop, physical, consumed,rearm; BOOL stop_matched;DWORD stop_type;
} Core;
static void zero(void *p,SIZE_T n) { BYTE *b=p; while(n--) *b++=0; }
void *memset(void *p,int c,SIZE_T n) { BYTE *b=p; while(n--) *b++=(BYTE)c; return p; }
void *memcpy(void *d,const void *s,SIZE_T n) { BYTE *a=d; const BYTE *b=s; while(n--) *a++=*b++; return d; }
static BOOL has(const Binding *b,UINT k) { return k<KEY_COUNT && ((b->bits[k>>5]>>(k&31))&1); }
static void key_set(Binding *b,UINT k,BOOL down) { if(k<KEY_COUNT) { if(down) b->bits[k>>5]|=1UL<<(k&31); else b->bits[k>>5]&=~(1UL<<(k&31)); } }
static BOOL nonempty(const Binding *b) { for(int i=0;i<KEY_WORDS;i++) if(b->bits[i]) return TRUE; return FALSE; }
static UINT binding_count(const Binding *b) {UINT n=0;for(int i=0;i<KEY_WORDS;i++){DWORD v=b->bits[i];while(v){v&=v-1;n++;}}return n;}
static BOOL record_key(Binding *b,UINT key,BOOL down,BOOL combo) {
    if(!key||key>=KEY_COUNT)return FALSE;
    if(down){if(!combo)zero(b,sizeof(*b));key_set(b,key,TRUE);}
    return nonempty(b)&&(combo?!down:down);
}
static BOOL equal_bind(const Binding *a,const Binding *b) { for(int i=0;i<KEY_WORDS;i++) if(a->bits[i]!=b->bits[i]) return FALSE; return TRUE; }
static BOOL matched(const Binding *b,const Binding *keys) {
    if(!nonempty(b)) return FALSE;
    for(int i=0;i<KEY_WORDS;i++) if((keys->bits[i]&b->bits[i])!=b->bits[i]) return FALSE;
    return TRUE;
}
static BOOL stop_conflicts(const Binding *stop,const Profile *p,int slot) {
    if(!nonempty(&p->bind))return FALSE;
    Binding required=p->bind;static const UINT mouse_keys[3]={VK_LBUTTON,VK_MBUTTON,VK_RBUTTON};
    if(p->hold==2)key_set(&required,mouse_keys[slot],TRUE);
    return matched(stop,&required);
}
static BOOL profile_matched(const Profile *p,const Binding *physical,int slot) {static const UINT mouse_keys[3]={VK_LBUTTON,VK_MBUTTON,VK_RBUTTON};return matched(&p->bind,physical)&&(p->hold!=2||has(physical,mouse_keys[slot]));}
static ULONGLONG period_of(const Profile *p) { return (10000000000ULL+p->speed_milli-1)/p->speed_milli; }
static BOOL valid_profile(const Profile *p) {
    return p->bind_type<=1&&(p->bind_type||binding_count(&p->bind)<=1) && p->speed_milli>=1 && p->speed_milli<=MAX_SPEED_MILLI &&
        p->jitter_us <= (period_of(p)-MIN_PERIOD)/10 && p->dx>=-32768 && p->dx<=32767 &&
        p->dy>=-32768 && p->dy<=32767 && p->rx<=32767 && p->ry<=32767 && p->hold<=2 && p->pass<=1 &&
        p->press_us<=(period_of(p)-p->jitter_us*10ULL)/20;
}
static void core_stop(Core *c) { for(int i=0;i<3;i++) { c->slot[i].active=0; c->slot[i].epoch++; } }
static void core_recover(Core *c) {
    c->rearm=c->physical;core_stop(c);zero(&c->physical,sizeof(c->physical));c->stop_matched=FALSE;for(int i=0;i<3;i++)c->slot[i].matched=FALSE;
}
static void core_defaults(Core *c) {
    zero(c,sizeof(*c)); key_set(&c->stop,VK_F12,TRUE);
    for(int i=0;i<3;i++) { key_set(&c->slot[i].cfg.bind,VK_F6+i,TRUE); c->slot[i].cfg.speed_milli=10000; }
}
/* A chord's rising edge is evaluated for every slot: identical bindings are intentional. */
static BOOL core_input(Core *c,UINT key,BOOL down,BOOL allowed) {
    BOOL block=has(&c->consumed,key), was=has(&c->physical,key);
    if(has(&c->rearm,key)){if(!down){key_set(&c->rearm,key,FALSE);key_set(&c->consumed,key,FALSE);}return block;}
    key_set(&c->physical,key,down);
    if(!down) key_set(&c->consumed,key,FALSE);
    if(was==down) return block;
    BOOL stop_now=matched(&c->stop,&c->physical);
    if(stop_now && !c->stop_matched) { core_stop(c); block=TRUE; if(down) key_set(&c->consumed,key,TRUE); }
    c->stop_matched=stop_now;
    for(int i=0;i<3;i++) {
        static const UINT mouse_keys[3]={VK_LBUTTON,VK_MBUTTON,VK_RBUTTON};
        Slot *s=&c->slot[i]; BOOL now=profile_matched(&s->cfg,&c->physical,i);
        if(!now && s->cfg.hold && s->active) { s->active=0; s->epoch++; }
        if(allowed && down && !stop_now && now && !s->matched&&(has(&s->cfg.bind,key)||(s->cfg.hold==2&&key==mouse_keys[i]))) {
            s->active=s->cfg.hold?1:!s->active; s->epoch++;
            if(!s->cfg.pass && (has(&s->cfg.bind,key)||(s->cfg.hold==2&&key==mouse_keys[i]))) { block=TRUE; key_set(&c->consumed,key,TRUE); }
        }
        s->matched=now;
    }
    return block;
}
static DWORD rng_next(DWORD *s) { DWORD x=*s; x^=x<<13; x^=x>>17; x^=x<<5; return *s=x?x:1; }
static LONG random_range(DWORD *s,DWORD range) { return range?(LONG)(rng_next(s)%(2*range+1))-(LONG)range:0; }
static ULONGLONG interval_of(const Profile *p,DWORD *rng) { return period_of(p)+(LONGLONG)random_range(rng,p->jitter_us)*10; }
static BOOL parse_number(const WCHAR *s,LONGLONG scale,LONGLONG *out) {
    BOOL neg=FALSE,any=FALSE,point=FALSE; LONGLONG whole=0,frac=0,unit=scale;
    if(*s==L'-') { neg=TRUE; s++; }
    for(;*s;s++) {
        if(*s==L'.'&&!point) { point=TRUE; continue; }
        if(*s<L'0'||*s>L'9') return FALSE;
        any=TRUE;
        if(!point) { if(whole>1000000000LL) return FALSE; whole=whole*10+(*s-L'0'); }
        else { unit/=10; if(unit) frac+=(*s-L'0')*unit; else if(*s!=L'0') return FALSE; }
    }
    if(!any) return FALSE;
    *out=(whole*scale+frac)*(neg?-1:1); return TRUE;
}
#endif
