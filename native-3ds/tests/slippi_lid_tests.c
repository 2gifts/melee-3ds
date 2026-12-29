/* The lid during online play (slippi_ui.c, lid.c) against a mocked console
 * and connection (tools/test_slippi_lid.py). */
enum { KEY_A, KEY_B, KEY_CPAD_DOWN, KEY_CPAD_LEFT, KEY_CPAD_RIGHT, KEY_CPAD_UP, KEY_DDOWN, KEY_DLEFT, KEY_DRIGHT, KEY_DUP, KEY_L, KEY_R, KEY_START, KEY_X, KEY_ZL, KEY_ZR };
#include "../port/3ds/slippi/slippi_ui.c"
#include "../port/3ds/lid.c"
#include <assert.h>

/* calls: s/S sleep refused or allowed, w/W Wi-Fi held and released,
 * C/D connection opened and closed, in order. HOME is home_off. */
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
void aptSetHomeAllowed(bool on) { assert(home_off == on); home_off = !on; }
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
static u32 wifi_status, wifi_slot = 1;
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
    expect(ndm_fails ? "Cs" : "Cws");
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
    expect("DWS"); /* the opponent is told before the Wi-Fi goes and the console sleeps */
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

int main(void)
{
    int page;
    /* Offline, and online with no connection: the console sleeps as usual. */
    lid_open = 0; frames(5); expect(""); assert(!home_off);
    slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
    css(); css(); expect("");
    /* HOME is off as soon as online play is entered, before any search. */
    press_home();
    slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); expect(""); assert(!home_off);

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
    go_online(); status = 5; css(); css(); expect("DWS");
    go_online(); slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); expect("DWS");

    /* A lid that cannot be read: sleep as usual in the menus, never in a match. */
    go_online(); lid_fails = 1; frames(5); expect("WS");
    remote_ready = 1; css(); css(); expect("ws");
    slippi_ui_event(SLIPPI_UI_EV_MATCH, 0); frames(5); expect("");
    /* The game closes in a match. */
    mp_native_lid_exit(); expect("WS"); assert(!home_off);

    /* HOME is off while searching, in the lobby, on the stage select, in a
     * match and still once disconnected; it is back in the menus, and the
     * notice goes with it. */
    lid_fails = 0; stop(SLIPPI_PHASE_IDLE); expect("D");
    search(); press_home();
    slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); expect("DWS");
    stage_select(); press_home();
    slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); expect("DWS");
    start_match(); press_home();
    slippi_ui_event(SLIPPI_UI_EV_MATCH, 0); press_home();
    slippi_ui_event(SLIPPI_UI_EV_RESULT, 1); slippi_ui_event(SLIPPI_UI_EV_CSS_ENTER, 0);
    remote_ready = 0; css(); press_home();
    home_pressed = 1; frames(1); assert(ui.home_note);
    lid_open = 0; idle_and_asleep(); lid_open = 1;
    assert(home_off && ui.home_note);
    slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); expect("");
    assert(!home_off && !ui.home_note);

    /* The 1P menu's question: only the switched-off state is "off". */
    for (page = 0; page < 8; page++) {
        shared_config.network_state = (u8) page;
        assert(slippi_ui_wireless_off() == (page == 7));
    }
    /* Its second question: anything but connected (3) counts, whatever the slot
     * says; a console that cannot answer does not. */
    for (wifi_status = 0; wifi_status < 4; wifi_status++) {
        assert(slippi_ui_wifi_missing() == (wifi_status != 3));
        assert(!ac_open);
    }
    wifi_status = 0;
    for (ac_fails = 1; ac_fails <= 2; ac_fails++) assert(!slippi_ui_wifi_missing() && !ac_open);
    assert(!slippi_ui_account());   /* no sdmc: here */

    /* The Wi-Fi cannot be held: play goes on, and nothing is left open. */
    for (ndm_fails = 1; ndm_fails <= 3; ndm_fails++) {
        go_online();
        assert(!ndm_open && !ndm_entered);
        slippi_ui_event(SLIPPI_UI_EV_LEAVE, 0); frames(1); expect("DS");
    }
    puts("slippi lid tests passed");
    return 0;
}
