/* The lid during online play (slippi_ui.c, lid.c) against a mocked console
 * and connection (tools/test_slippi_lid.py). */
enum { KEY_A = 1 << 0, KEY_B = 1 << 1, KEY_CPAD_DOWN = 1 << 2, KEY_CPAD_LEFT = 1 << 3, KEY_CPAD_RIGHT = 1 << 4, KEY_CPAD_UP = 1 << 5, KEY_DDOWN = 1 << 6, KEY_DLEFT = 1 << 7, KEY_DRIGHT = 1 << 8, KEY_DUP = 1 << 9, KEY_L = 1 << 10, KEY_R = 1 << 11, KEY_START = 1 << 12, KEY_X = 1 << 13, KEY_ZL = 1 << 14, KEY_ZR = 1 << 15 };
#include "../port/3ds/slippi/slippi_ui.c"
#include "../port/3ds/lid.c"
#include <assert.h>

/* calls: s/S sleep refused or allowed, w/W Wi-Fi held and released,
 * h/H HOME refused and allowed, C/D
 * connection opened and closed, in order. */
static char calls[64];
static int lid_open = 1, lid_fails, status, remote_ready;
static void call(char c) { size_t n = strlen(calls); assert(n + 1 < sizeof calls); calls[n] = c; calls[n + 1] = 0; }
static void expect(const char *want)
{
    if (strcmp(calls, want)) { printf("calls %s, expected %s\n", calls, want); abort(); }
    calls[0] = 0;
}
Result ptmuInit(void) { return 0; }
void ptmuExit(void) {}
Result PTMU_GetShellState(u8 *out) { if (lid_fails) return -1; *out = (u8) lid_open; return 0; }
void aptSetSleepAllowed(bool on) { call(on ? 'S' : 's'); }
static int home_off, home_pressed;
void aptSetHomeAllowed(bool on) { home_off = !on; call(on ? 'H' : 'h'); }
bool aptCheckHomePressRejected(void) { int was = home_pressed; home_pressed = 0; return was; }
static int ndm_open, ndm_entered, ndm_locked, ndm_fails; /* 1 init, 2 enter, 3 lock fails */
Result ndmuInit(void) { if (ndm_fails == 1) return -1; ndm_open++; return 0; }
void ndmuExit(void) { ndm_open--; }
Result NDMU_EnterExclusiveState(ndmExclusiveState s)
{
    assert(ndm_open && !ndm_entered && s == NDM_EXCLUSIVE_STATE_INFRASTRUCTURE);
    if (ndm_fails == 2) return -1;
    ndm_entered = 1;
    return 0;
}
Result NDMU_LeaveExclusiveState(void) { assert(ndm_open && ndm_entered && !ndm_locked); ndm_entered = 0; return 0; }
Result NDMU_LockState(void) { assert(ndm_entered && !ndm_locked); if (ndm_fails == 3) return -1; ndm_locked = 1; call('w'); return 0; }
Result NDMU_UnlockState(void) { assert(ndm_locked); ndm_locked = 0; call('W'); return 0; }
static int ac_open, ac_fails; /* 1 init, 2 the question fails */
static u32 wifi_status = 3, wifi_slot = 1;
Result acInit(void) { if (ac_fails == 1) return -1; ac_open++; return 0; }
void acExit(void) { assert(ac_open); ac_open--; }
Result ACU_GetStatus(u32 *out) { assert(ac_open); if (ac_fails == 2) return -1; *out = wifi_status; return 0; }
Result ACU_GetWifiStatus(u32 *out) { assert(ac_open); *out = wifi_slot; return wifi_status == 3 ? 0 : -1; } /* as on hardware */
int slippi_net_start(const char *code) { (void) code; call('C'); status = 1; return 0; }
void slippi_net_stop(void) { call('D'); status = 0; }
int slippi_net_status(void) { return status; }
int slippi_net_remote_ready(void) { return remote_ready; }

slippi_state g_slippi;
osSharedConfig_s shared_config;
const short slippi_ui_key_rects[SLIPPI_KEYS][4];
void mp_native_log(const char *text) { (void) text; }
void mp_native_card_sync(void) {}
static int sd_busy; /* the SD writer still has a save */
int mp_native_card_idle(void) { return !sd_busy; }
int mp_native_file_write_async(const char *p, const void *s, unsigned n) { (void) p; (void) s; (void) n; return 0; }
void *mp_native_slippi_file_load(const char *p) { (void) p; return NULL; }
unsigned mp_native_slippi_file_size(void) { return 0; }
void sp_lock(void) {}
void sp_unlock(void) {}
uint32_t sp_random(void) { return 0; }
const char *slippi_net_error(void) { return ""; }
void slippi_net_poll(void) {}
int slippi_net_ping_ms(void) { return 0; }
int slippi_net_remote_character(void) { return -1; }
void slippi_send_chat(int id) { (void) id; }
int slippi_chat_poll(void) { return 0; }
static int picked = -1; /* the stage last sent to the opponent */
void slippi_set_selections(int c, int k, int s, int a) { (void) c; (void) k; (void) a; picked = s; }
int slippi_remote_selections(unsigned char out[13]) { memset(out, 0, 13); return 0; }
void slippi_config_defaults(slippi_config *cfg) { memset(cfg, 0, sizeof *cfg); }
int slippi_config_load(slippi_config *cfg, const char *p) { (void) cfg; (void) p; return -1; }
int slippi_user_load(slippi_user *u, const char *p, char *e, int n) { (void) u; (void) p; (void) e; (void) n; return -1; }

static void frames(int n) { while (n--) slippi_ui_lid_poll(); }
/* A frame of the character select, in the game's order. */
static int css(void) { slippi_ui_lid_poll(); return slippi_ui_css(1, 0, 0); }
static void search(void)
{
    lid_open = 1;
    remote_ready = 0;
    slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
    css();
    strcpy(ui.typed, "ABCD#123");
    slippi_ui_confirm();
    css();
    expect(ndm_fails ? "Chs" : "Chws");
}
static void go_online(void) { search(); status = 3; css(); assert(ui.phase == SLIPPI_PHASE_CONNECTED); expect(""); }
/* After a lost game, START on the CSS opens the stage select. */
static void stage_select(void)
{
    go_online();
    slippi_ui_event(SLIPPI_UI_EV_MATCH, 0);
    slippi_ui_event(SLIPPI_UI_EV_RESULT, 0);
    slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
    slippi_ui_lid_poll();
    assert(slippi_ui_css(1, GC_START, 0) & SLIPPI_UI_SSS);
}
static void start_match(void)
{
    go_online();
    remote_ready = 1;
    assert(css() & SLIPPI_UI_START);
}
static void idle_and_asleep(void)
{
    frames(1);
    expect("DHWS"); /* the opponent is told before the Wi-Fi goes and the console sleeps */
    assert(!ndm_open && !ndm_entered);
    assert(ui.phase == SLIPPI_PHASE_IDLE && !ui.locked);
    frames(5);
    expect("");
}

/* A refused HOME press shows a notice for two seconds, on any page. */
static void press_home(void)
{
    unsigned serial = ui.serial;
    assert(home_off);
    home_pressed = 1; frames(1);
    assert(ui.home_note && ui.serial != serial);
    frames(119); assert(ui.home_note);
    serial = ui.serial;
    frames(1); assert(!ui.home_note && ui.serial != serial);
    expect("");
}

/* Frames of the character select with these buttons held: what reaches it. */
static unsigned pad(unsigned gc)
{
    int sticks;
    unsigned got = slippi_ui_pad(0, gc, &sticks);
    assert(!ui.notice || (sticks && !got));
    return got;
}
/* A dialog is up, the connection closed, HOME and sleep as usual; it stays
 * for a moment, then a press closes it without reaching the character select,
 * and a search works again. */
static void notice(int kind, unsigned button)
{
    char text[64];
    int n;
    assert(slippi_ui_notice(text, sizeof text) == kind && text[0]);
    assert(ui.phase == SLIPPI_PHASE_ERROR && !ui.locked && !started);
    frames(1); calls[0] = 0;
    assert(!home_off);
    pad(button); pad(0); assert(ui.notice == kind); /* too soon */
    for (n = 0; n < 30; n++) { pad(0); assert(!(slippi_ui_css(1, 0, 0) & (SLIPPI_UI_LOCKED | SLIPPI_UI_START))); }
    assert(ui.notice == kind);
    pad(GC_X); assert(ui.notice == kind);
    assert(!pad(button) && !ui.notice && ui.phase == SLIPPI_PHASE_IDLE && !ui.error[0]);
    assert(!pad(button)); /* still held */
    pad(0); assert(pad(button) == button); pad(0);
    assert(!slippi_ui_notice(text, sizeof text) && !text[0]);
    shared_config.network_state = 2; wifi_status = 3;
    go_online();
    slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); calls[0] = 0;
}
static void confirm_offline(void)
{
    slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
    css();
    strcpy(ui.typed, "ABCD#123");
    slippi_ui_confirm();
    assert(ui.page == SLIPPI_PAGE_CSS && !strcmp(history[0], "ABCD#123")); /* offered again */
    assert(css() & SFX_ERROR);
    expect(""); /* no connection was opened */
}

/* A lock-in waits for the last match's save: this console looks locked in, the
 * opponent hears nothing, and no match starts, until it is on the SD card. */
enum { READY = 1, SAVING = 2 };
static void after_match(int won)
{
    go_online();
    slippi_ui_event(SLIPPI_UI_EV_MATCH, 0);
    slippi_ui_event(SLIPPI_UI_EV_RESULT, won);
    slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
    remote_ready = 1;
    picked = -2;
}
static void held(int packed, int trigger)
{
    int flags = slippi_ui_css(packed, trigger, 0);
    assert((flags & SLIPPI_UI_LOCKED) && !(flags & SLIPPI_UI_START) && picked == -2);
}
static void gone(void) { stop(SLIPPI_PHASE_IDLE); frames(1); remote_ready = calls[0] = 0; }
static void lock_in_waits_for_the_save(void)
{
    /* nothing being saved: sent at once */
    after_match(1);
    assert(slippi_ui_css(READY, GC_START, 0) & SLIPPI_UI_START);
    assert(picked == -1);
    gone();
    /* the winner, with the save first in the engine, then with the SD writer */
    after_match(1);
    held(READY | SAVING, GC_START);
    held(READY | SAVING, GC_START);   /* pressing again changes nothing */
    sd_busy = 1;
    held(READY, 0);
    sd_busy = 0;
    assert((slippi_ui_css(READY, 0, 0) & SLIPPI_UI_START) && picked == -1);
    gone();
    /* the loser, back from the stage select */
    after_match(0);
    assert(slippi_ui_css(READY, GC_START, 0) & SLIPPI_UI_SSS);
    slippi_ui_event(SLIPPI_UI_EV_STAGE, 0x1F);
    slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
    sd_busy = 1;
    held(READY, 0);
    sd_busy = 0;
    assert((slippi_ui_css(READY, 0, 0) & SLIPPI_UI_START) && picked == 0x1F);
    gone();
    /* disconnected while held: the lock-in is gone, never sent later */
    after_match(1);
    held(READY | SAVING, GC_START);
    status = 5;
    assert(!(slippi_ui_css(READY | SAVING, 0, 0) & SLIPPI_UI_LOCKED));
    assert(!(slippi_ui_css(READY, 0, 0) & (SLIPPI_UI_LOCKED | SLIPPI_UI_START)) && picked == -2);
    assert(held_frames == 0);
    gone();
}

int main(void)
{
    int page;
    lock_in_waits_for_the_save();
    /* Offline, and online with no connection: the console sleeps as usual. */
    lid_open = 0; frames(5); expect("");
    slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
    css(); css(); expect("");

    /* Searching, and connected on each of the menu's pages. */
    search(); lid_open = 0; idle_and_asleep();
    for (page = SLIPPI_PAGE_CSS; page <= SLIPPI_PAGE_SETTINGS; page++) {
        go_online();
        if (page != SLIPPI_PAGE_MATCH) ui.page = page;
        lid_open = 0;
        idle_and_asleep();
    }

    /* The stage select (the loser's pick; the CSS's frames stop meanwhile).
     * With the lid open the pick locks in, as ever. */
    stage_select(); frames(5); expect("");
    slippi_ui_event(SLIPPI_UI_EV_STAGE, 0x1F);
    slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
    assert((css() & SLIPPI_UI_LOCKED) && ui.phase == SLIPPI_PHASE_CONNECTED && picked == 0x1F);
    expect("");
    lid_open = 0; idle_and_asleep();
    /* Shut there, it disconnects at once. Awake again, the stage select is
     * still up for a frame: whether it leaves with a pick or without, the CSS
     * after it is ready to search. */
    for (page = 0; page < 2; page++) {
        stage_select();
        assert(slippi_ui_connected());
        lid_open = 0; idle_and_asleep(); lid_open = 1; frames(5);
        assert(!slippi_ui_connected()); /* the stage select leaves by itself */
        picked = -1;
        slippi_ui_event(SLIPPI_UI_EV_STAGE, page ? -1 : 0x1F);
        slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
        assert(!(css() & (SLIPPI_UI_LOCKED | SLIPPI_UI_START | SLIPPI_UI_SSS)));
        assert(ui.phase == SLIPPI_PHASE_IDLE && picked == -1);
        expect("");
        slippi_ui_css(1, GC_START, 0);
        assert(ui.page == SLIPPI_PAGE_CODE);
    }

    /* While the match loads and during it, the lid does nothing. */
    start_match();
    lid_open = 0; frames(5); expect("");
    slippi_ui_event(SLIPPI_UI_EV_MATCH, 0);
    frames(5); lid_open = 1; frames(5); lid_open = 0; frames(5);
    expect("");
    assert(ui.phase == SLIPPI_PHASE_CONNECTED);
    /* Still shut when it ends: back in the menus. */
    slippi_ui_event(SLIPPI_UI_EV_RESULT, 1);
    idle_and_asleep();

    /* Open when it ends: still connected, and the next lid counts. */
    start_match();
    slippi_ui_event(SLIPPI_UI_EV_MATCH, 0); frames(5);
    slippi_ui_event(SLIPPI_UI_EV_RESULT, 1); frames(5);
    slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0); remote_ready = 0; css();
    expect("");
    assert(ui.phase == SLIPPI_PHASE_CONNECTED);
    lid_open = 0; idle_and_asleep();

    /* The opponent leaves, or the player does: sleep as usual again. */
    go_online(); status = 5; css(); css(); expect("DHWS");
    go_online(); slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); expect("DHWS");

    /* A lid that cannot be read: sleep as usual in the menus, never in a match. */
    go_online(); lid_fails = 1; frames(5); expect("WS");
    remote_ready = 1; css(); css(); expect("ws");
    slippi_ui_event(SLIPPI_UI_EV_MATCH, 0); frames(5); expect("");
    /* The game closes in a match. */
    mp_native_lid_exit(); expect("HWS");

    /* HOME is off while searching, in the lobby, on the stage select and in a
     * match, and back once disconnected; the notice goes with it. */
    lid_fails = 0; stop(SLIPPI_PHASE_IDLE); expect("D");
    search(); press_home();
    slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); expect("DHWS");
    stage_select(); press_home();
    slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); expect("DHWS");
    start_match(); press_home();
    slippi_ui_event(SLIPPI_UI_EV_MATCH, 0); press_home();
    slippi_ui_event(SLIPPI_UI_EV_RESULT, 1); slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
    remote_ready = 0; css(); press_home();
    home_pressed = 1; frames(1); assert(ui.home_note);
    lid_open = 0; idle_and_asleep(); lid_open = 1;
    assert(!home_off && !ui.home_note);

    /* Only the switched-off state is "off". */
    for (page = 0; page < 8; page++) {
        shared_config.network_state = (u8) page;
        assert(wireless_off() == (page == 7));
    }
    shared_config.network_state = 2;
    /* Anything but connected (3) counts, whatever the slot says; a console
     * that cannot answer does not. */
    for (wifi_status = 0; wifi_status < 4; wifi_status++) {
        assert(wifi_missing() == (wifi_status != 3));
        assert(!ac_open);
    }
    wifi_status = 0;
    for (ac_fails = 1; ac_fails <= 2; ac_fails++) assert(!wifi_missing() && !ac_open);
    ac_fails = 0; wifi_status = 3;
    assert(!slippi_ui_account());   /* no sdmc: here */

    /* Searching while offline: a dialog instead. */
    shared_config.network_state = 7; wifi_status = 1;
    confirm_offline(); notice(SLIPPI_NOTICE_WIRELESS, GC_A);
    wifi_status = 1;
    confirm_offline(); notice(SLIPPI_NOTICE_WIFI, GC_B);
    /* The bottom screen's CLEAR ERROR closes it too. */
    wifi_status = 1; confirm_offline();
    slippi_ui_cancel(); css(); assert(!ui.notice && ui.phase == SLIPPI_PHASE_IDLE);
    wifi_status = 3;
    /* The Wi-Fi goes during a search, in the lobby, or in a match (the dialog
     * waits for the character select). */
    search(); status = 4; wifi_status = 1; css(); notice(SLIPPI_NOTICE_LOST, GC_START);
    search(); status = 4; shared_config.network_state = 7; css(); notice(SLIPPI_NOTICE_WIRELESS, GC_A);
    go_online(); status = 5; wifi_status = 1; css(); notice(SLIPPI_NOTICE_LOST, GC_Z);
    start_match();
    slippi_ui_event(SLIPPI_UI_EV_MATCH, 0); status = 5; wifi_status = 1; frames(5); assert(!ui.notice);
    slippi_ui_event(SLIPPI_UI_EV_RESULT, 0); slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0); css();
    notice(SLIPPI_NOTICE_LOST, GC_A);
    /* Still online: the opponent left, or the search's own error. */
    remote_ready = 0;
    go_online(); status = 5; css(); assert(!ui.notice && ui.phase == SLIPPI_PHASE_IDLE); frames(1); expect("DHWS");
    search(); status = 4; css(); assert(!ui.notice && ui.phase == SLIPPI_PHASE_ERROR); frames(1); expect("DHWS");
    slippi_ui_cancel(); css(); assert(ui.phase == SLIPPI_PHASE_IDLE);

    /* The Wi-Fi cannot be held: play goes on, and nothing is left open. */
    for (ndm_fails = 1; ndm_fails <= 3; ndm_fails++) {
        go_online();
        assert(!ndm_open && !ndm_entered);
        slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); expect("DHS");
    }
    puts("slippi lid tests passed");
    return 0;
}
