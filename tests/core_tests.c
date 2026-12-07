#include "../src/core.h"
static DWORD assertions=0,failures=0;
static void check(BOOL value,const char *label) {
    assertions++;if(value)return;failures++;DWORD n=0;while(label[n])n++;DWORD out;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),"FAIL ",5,&out,0);WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),label,n,&out,0);WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),"\r\n",2,&out,0);
}
static void shared(Core *c,UINT key) {core_defaults(c);for(int i=0;i<3;i++){zero(&c->slot[i].cfg.bind,sizeof(Binding));key_set(&c->slot[i].cfg.bind,key,TRUE);}}
void entry(void) {
    Core c;shared(&c,VK_F6);
    check(core_input(&c,VK_F6,TRUE,TRUE),"shared key is consumed");
    for(int i=0;i<3;i++)check(c.slot[i].active,"same binding starts all three");
    core_input(&c,VK_F6,TRUE,TRUE);for(int i=0;i<3;i++)check(c.slot[i].active,"repeat does not toggle");
    check(core_input(&c,VK_F6,FALSE,TRUE),"paired keyup consumed");
    core_input(&c,VK_F6,TRUE,TRUE);for(int i=0;i<3;i++)check(!c.slot[i].active,"same binding stops all three");
    shared(&c,VK_XBUTTON1);c.slot[1].cfg.hold=1;c.slot[2].cfg.hold=1;
    core_input(&c,VK_XBUTTON1,TRUE,TRUE);for(int i=0;i<3;i++)check(c.slot[i].active,"side key starts mixed modes");
    core_input(&c,VK_XBUTTON1,FALSE,TRUE);check(c.slot[0].active,"toggle stays on after release");check(!c.slot[1].active&&!c.slot[2].active,"hold profiles stop on release");
    shared(&c,VK_XBUTTON2);for(int i=0;i<3;i++){key_set(&c.slot[i].cfg.bind,VK_LCONTROL,TRUE);c.slot[i].cfg.hold=1;c.slot[i].cfg.bind_type=1;}
    check(!core_input(&c,VK_LCONTROL,TRUE,TRUE),"chord prefix passes through");check(!c.slot[0].active,"prefix alone does not start");
    check(core_input(&c,VK_XBUTTON2,TRUE,TRUE),"mixed mouse chord consumes final key");for(int i=0;i<3;i++)check(c.slot[i].active,"same mixed chord starts all");
    core_input(&c,VK_LCONTROL,FALSE,TRUE);for(int i=0;i<3;i++)check(!c.slot[i].active,"release any chord member stops hold");
    shared(&c,VK_F6);for(int i=0;i<3;i++)c.slot[i].cfg.pass=1;
    check(!core_input(&c,VK_F6,TRUE,TRUE),"shared passthrough down");check(!core_input(&c,VK_F6,FALSE,TRUE),"shared passthrough up");
    c.slot[2].cfg.pass=0;check(core_input(&c,VK_F6,TRUE,TRUE),"any suppressing shared profile wins");
    shared(&c,VK_F6);core_input(&c,VK_F6,TRUE,TRUE);check(core_input(&c,VK_F12,TRUE,TRUE),"emergency key consumed");for(int i=0;i<3;i++)check(!c.slot[i].active,"emergency stops all");
    core_input(&c,VK_F12,FALSE,TRUE);core_input(&c,VK_F6,TRUE,TRUE);check(!c.slot[0].active,"held key does not restart after emergency");
    shared(&c,VK_F6);core_input(&c,VK_F6,TRUE,FALSE);check(!c.slot[0].active,"editing blocks activation");core_input(&c,VK_F6,FALSE,TRUE);core_input(&c,VK_F6,TRUE,TRUE);check(c.slot[0].active,"fresh key works after editing");
    LONGLONG value;check(parse_number(L"1000",1000,&value)&&value==1000000,"parse max speed");check(parse_number(L"-123",1,&value)&&value==-123,"parse negative offset");
    check(parse_number(L"0.125",1000,&value)&&value==125,"parse fractional milliseconds");check(!parse_number(L"1.2.3",1000,&value),"reject malformed decimal");check(!parse_number(L"999999999999999999999",1000,&value),"reject overflow");check(!parse_number(L"",1000,&value),"reject empty");
    Profile p=c.slot[0].cfg;p.speed_milli=1000000;p.jitter_us=0;check(valid_profile(&p)&&period_of(&p)==10000,"1000 cps is exactly 1ms");p.jitter_us=1;check(!valid_profile(&p),"reject jitter above speed cap");p.jitter_us=0;p.speed_milli=1000001;check(!valid_profile(&p),"reject speed above 1000 cps");
    p.speed_milli=10000;p.jitter_us=1000;check(valid_profile(&p),"accept jitter at normal speed");DWORD rng=123;BOOL range_ok=TRUE;
    for(int i=0;i<10000;i++){ULONGLONG delay=interval_of(&p,&rng);LONG pos=random_range(&rng,25);if(delay<990000||delay>1010000||pos< -25||pos>25)range_ok=FALSE;}
    check(range_ok,"10000 random time and position bounds");p.speed_milli=0;check(!valid_profile(&p),"reject zero frequency without divide by zero");
    shared(&c,VK_LCONTROL);for(int i=0;i<3;i++)c.slot[i].cfg.hold=2;
    core_input(&c,VK_LCONTROL,TRUE,TRUE);for(int i=0;i<3;i++)check(!c.slot[i].active,"gate binding alone never clicks");
    check(core_input(&c,VK_LBUTTON,TRUE,TRUE),"gated physical mouse consumed");check(c.slot[0].active&&!c.slot[1].active&&!c.slot[2].active,"only held output mouse starts");
    core_input(&c,VK_MBUTTON,TRUE,TRUE);check(c.slot[0].active&&c.slot[1].active&&!c.slot[2].active,"independent gated outputs share binding");
    core_input(&c,VK_LBUTTON,FALSE,TRUE);check(!c.slot[0].active&&c.slot[1].active,"mouse release stops only matching output");
    core_input(&c,VK_LCONTROL,FALSE,TRUE);for(int i=0;i<3;i++)check(!c.slot[i].active,"binding release stops all gated outputs");
    shared(&c,VK_F6);for(int i=0;i<3;i++){zero(&c.slot[i].cfg.bind,sizeof(Binding));c.slot[i].cfg.hold=2;check(valid_profile(&c.slot[i].cfg),"empty binding is a valid disabled profile");}
    core_input(&c,VK_RBUTTON,TRUE,TRUE);check(!c.slot[0].active&&!c.slot[1].active&&!c.slot[2].active,"unbound profiles never start from mouse hold");
    core_input(&c,VK_RBUTTON,FALSE,TRUE);check(!c.slot[2].active,"unbound right release stops");
    c.slot[0].cfg.hold=0;check(valid_profile(&c.slot[0].cfg),"empty binding remains disabled in toggle mode");
    shared(&c,VK_F6);key_set(&c.slot[0].cfg.bind,VK_LCONTROL,TRUE);Binding stop={0};key_set(&stop,VK_LCONTROL,TRUE);
    check(stop_conflicts(&stop,&c.slot[0].cfg,0),"reject stop key that is a chord prefix");zero(&stop,sizeof(stop));key_set(&stop,VK_LBUTTON,TRUE);
    check(!stop_conflicts(&stop,&c.slot[0].cfg,0),"mouse stop does not conflict with keyboard-only toggle");c.slot[0].cfg.hold=2;
    check(stop_conflicts(&stop,&c.slot[0].cfg,0),"reject mouse stop required by gated left click");check(!stop_conflicts(&stop,&c.slot[0].cfg,1),"left stop does not conflict with gated middle");
    zero(&c.slot[0].cfg.bind,sizeof(Binding));check(!stop_conflicts(&stop,&c.slot[0].cfg,0),"disabled unbound profile has no stop conflict");
    zero(&stop,sizeof(stop));key_set(&stop,VK_F12,TRUE);check(!stop_conflicts(&stop,&c.slot[0].cfg,0),"F12 stop is safe for direct mouse hold");
    Profile single=c.slot[0].cfg;single.hold=0;single.bind_type=0;key_set(&single.bind,'A',TRUE);key_set(&single.bind,VK_LCONTROL,TRUE);
    check(!valid_profile(&single),"single mode rejects multiple keys");single.bind_type=1;check(valid_profile(&single),"combo mode accepts multiple keys");
    for(int mode=0;mode<3;mode++){shared(&c,VK_F6);for(int i=0;i<3;i++){zero(&c.slot[i].cfg.bind,sizeof(Binding));c.slot[i].cfg.hold=(DWORD)mode;}core_input(&c,VK_F6,TRUE,TRUE);core_input(&c,VK_LBUTTON,TRUE,TRUE);core_input(&c,VK_MBUTTON,TRUE,TRUE);core_input(&c,VK_RBUTTON,TRUE,TRUE);for(int i=0;i<3;i++)check(!c.slot[i].active,"unbound is disabled in every trigger mode");}
    BOOL keys_ok=TRUE;
    for(UINT k=1;k<KEY_COUNT;k++){Binding b={0};if(!record_key(&b,k,TRUE,FALSE)||binding_count(&b)!=1||!has(&b,k)||record_key(&b,k,FALSE,FALSE))keys_ok=FALSE;}
    check(keys_ok,"single-key recorder accepts all 256 supported key identities on keydown");
    Binding recording={0};check(!record_key(&recording,VK_LCONTROL,TRUE,TRUE),"combo waits on modifier down");check(!record_key(&recording,'A',TRUE,TRUE),"combo accumulates second key");check(record_key(&recording,'A',FALSE,TRUE)&&binding_count(&recording)==2,"combo saves on key release");
    check(record_key(&recording,VK_XBUTTON2,TRUE,FALSE)&&binding_count(&recording)==1&&has(&recording,VK_XBUTTON2),"switching recorder to single never retains a chord");
    shared(&c,VK_F6);core_input(&c,VK_F6,TRUE,TRUE);core_recover(&c);for(int i=0;i<3;i++)check(!c.slot[i].active,"recovery stops all outputs");
    core_input(&c,VK_F6,TRUE,TRUE);check(!c.slot[0].active,"recovery does not retrigger held key repeat");core_input(&c,VK_F6,FALSE,TRUE);core_input(&c,VK_F6,TRUE,TRUE);check(c.slot[0].active,"fresh press works after recovery and release");
    core_input(&c,VK_F6,FALSE,TRUE);core_recover(&c);core_input(&c,VK_F6,TRUE,TRUE);check(c.slot[0].active,"idle recovery does not swallow next fresh press");
    char result[80]="";int k=0;const char *head=failures?"FAILED ":"PASS ";while(*head)result[k++]=*head++;char rev[16];int n=0;DWORD a=assertions;do{rev[n++]=(char)('0'+a%10);a/=10;}while(a);while(n)result[k++]=rev[--n];const char *tail=" assertions\r\n";while(*tail)result[k++]=*tail++;DWORD out;WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),result,k,&out,0);ExitProcess(failures?1:0);
}
