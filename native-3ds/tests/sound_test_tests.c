#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../port/3ds/lid.c"
#include "../port/3ds/sound_test.c"
/* Mocked console. calls records the order of effects: S/s sleep allowed or
 * refused, P/p lid service opened and closed. */
static char calls[64];
static int plugged, lid_open = 1, lid_fails, init_fails;
static void call(char c){size_t n=strlen(calls);assert(n+1<sizeof(calls));calls[n]=c;calls[n+1]=0;}
void mp_native_log(const char*s){(void)s;}
int mp_native_headphones(void){return plugged;}
Result ptmuInit(void){call('P');return init_fails?-1:0;}
void ptmuExit(void){call('p');}
Result PTMU_GetShellState(u8*out){if(lid_fails)return -1;*out=lid_open;return 0;}
void aptSetSleepAllowed(bool on){call(on?'S':'s');}
void aptSetHomeAllowed(bool on){(void)on;call('H');} /* never here */
bool aptCheckHomePressRejected(void){return false;}
/* w/W Wi-Fi held and released: only for online play. */
Result ndmuInit(void){return 0;}
void ndmuExit(void){}
Result NDMU_EnterExclusiveState(ndmExclusiveState s){(void)s;return 0;}
Result NDMU_LeaveExclusiveState(void){return 0;}
Result NDMU_LockState(void){call('w');return 0;}
Result NDMU_UnlockState(void){call('W');return 0;}
static void expect(const char*want){if(strcmp(calls,want)){fprintf(stderr,"calls %s, expected %s\n",calls,want);assert(0);}calls[0]=0;}
static unsigned step(unsigned song){unsigned shut=mp_native_sound_test(song);mp_native_sound_test_poll();return shut;}

static void rules(void){
    for(unsigned i=0;i<8;++i){
        unsigned menu=i&1,song=i>>1&1,phones=i>>2&1;
        assert(mp_sound_test_sleep_allowed(menu,song,phones)==!(menu&&song&&phones));
    }
    assert(mp_sound_test_step(5,40,1)==6&&mp_sound_test_step(5,40,0)==4); /* from the started song */
    assert(mp_sound_test_step(MP_SOUND_TEST_NONE,40,1)==41&&mp_sound_test_step(MP_SOUND_TEST_NONE,40,0)==39);
    assert(mp_sound_test_step(79,0,1)==0&&mp_sound_test_step(0,9,0)==79);
    unsigned song=0;for(unsigned i=0;i<80;++i)song=mp_sound_test_step(song,0,1);assert(song==0);
}
int main(void){
    rules();
    /* Outside the menu nothing is opened or changed. */
    for(int i=0;i<200;++i)mp_native_sound_test_poll();
    expect("");
    /* No song, or no headphones: normal sleep, lid open or shut. */
    plugged=1;step(0);expect("P");lid_open=0;step(0);assert(step(0)==1);expect("");
    lid_open=1;plugged=0;step(1);expect("");
    /* Refused ahead of the lid, once; the lid is still reported. */
    plugged=1;step(1);step(1);expect("s");
    lid_open=0;step(1);assert(step(1)==1);expect("");
    lid_open=1;step(1);assert(step(1)==0);expect("");
    /* Unplugged with the lid shut. */
    lid_open=0;step(1);expect("");plugged=0;step(1);step(1);expect("S");
    plugged=1;step(1);expect("s");
    /* Stopped with the lid shut. */
    step(0);expect("S");step(1);expect("s");
    /* Frames without a menu step keep the song; a real exit restores once. */
    for(int i=0;i<LEFT_POLLS-1;++i)mp_native_sound_test_poll();
    expect("");step(1);expect("");
    for(int i=0;i<LEFT_POLLS+50;++i)mp_native_sound_test_poll();
    expect("S");
    /* Failed lid reads count as open and allow sleep, until one works. */
    lid_fails=1;step(1);assert(step(1)==0);expect("");lid_fails=0;step(1);expect("s");
    lid_fails=1;step(1);step(1);expect("S");lid_fails=0;step(1);expect("s");
    /* Exit restores and closes; a second exit does nothing. */
    step(1);expect("");mp_native_sound_test_exit();expect("S");mp_native_lid_exit();expect("p");mp_native_sound_test_exit();mp_native_lid_exit();expect("");
    /* Unavailable lid service: tried once, sleep stays allowed. */
    init_fails=1;step(1);step(1);assert(step(1)==0);expect("P");
    mp_native_sound_test_exit();mp_native_lid_exit();expect("");
    /* Two reasons to stay awake: sleep returns when both are gone, or at exit. */
    init_fails=0;
    mp_native_keep_awake(MP_AWAKE_ONLINE,1);expect("ws");mp_native_keep_awake(MP_AWAKE_SOUND_TEST,1);
    mp_native_keep_awake(MP_AWAKE_ONLINE,0);expect("W");mp_native_keep_awake(MP_AWAKE_SOUND_TEST,0);expect("S");
    mp_native_keep_awake(MP_AWAKE_ONLINE,1);mp_native_lid_exit();expect("wsWS");
    puts("Sound Test: sleep and song rules, call order, missed frames, exits and service failures passed");
}
