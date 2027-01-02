/* What tests/bottom_screen.c needs besides port/3ds/bottom_draw.c: the controls, Slippi and group functions the pages
 * call, as stand-ins. The group ones return fixed data a test sets (bottom_stub_* below), so the Available Games list,
 * the strip and the waiting room can be drawn on the host. */
#include "bottom_screen_stubs.h"
#include <string.h>
#include <stddef.h>

/* controls.c, settings.c, bottom.c */
const char* const mp_button_labels[MP_BUTTONS] = {"A", "B", "X", "Y", "L", "R", "ZL", "ZR",
                                                  "D-UP", "D-DOWN", "D-LEFT", "D-RIGHT"};
const char* const mp_action_labels[MP_ACTIONS] = {"NONE", "ATTACK", "SPECIAL", "JUMP", "SHIELD", "GRAB", "TAUNT"};
unsigned mp_native_button_action(unsigned button) { (void)button; return 0; }
unsigned mp_native_default_action(unsigned button) { (void)button; return 0; }
void mp_native_set_button_action(unsigned button, unsigned action) { (void)button; (void)action; }
void mp_native_reset_buttons(void) {}
volatile unsigned mp_native_camera_mode, mp_native_camera_control;
unsigned mp_native_tap_jump(void) { return 1; }
void mp_native_set_tap_jump(unsigned on) { (void)on; }

/* slippi_ui.c: the page a test sets, and the last key typed on it */
const char slippi_ui_keys[SLIPPI_KEYS + 1] = "1234567890QWERTYUIOPASDFGHJKL#ZXCVBNM\b\x1b<>\r";
SlippiUiView bottom_stub_slippi;
int bottom_stub_typed = -1, bottom_stub_suggestions;
int bottom_stub_alts, bottom_stub_others; /* frozen Stadium; any other action */
const SlippiUiView* slippi_ui_view(void) { return &bottom_stub_slippi; }
int slippi_ui_alt(int toggle) { bottom_stub_alts += toggle; return 0; }
void slippi_ui_cancel(void) { ++bottom_stub_others; }
const char* slippi_ui_chat_message(int index) { (void)index; return ""; }
void slippi_ui_clear_history(void) { ++bottom_stub_others; }
void slippi_ui_close_chat(void) { ++bottom_stub_others; }
void slippi_ui_close_settings(void) { ++bottom_stub_others; }
int slippi_ui_local_port(void) { return -1; }
void slippi_ui_open_chat(void) { ++bottom_stub_others; }
void slippi_ui_open_settings(void) { ++bottom_stub_others; }
void slippi_ui_press_start(void) { ++bottom_stub_others; }
void slippi_ui_send_chat(int index) { (void)index; ++bottom_stub_others; }
void slippi_ui_set_delay(int delta) { (void)delta; ++bottom_stub_others; }
void slippi_ui_toggle_chat(void) { ++bottom_stub_others; }
void slippi_ui_toggle_zelda(void) { ++bottom_stub_others; }
void slippi_ui_type(int key) { bottom_stub_typed = key; }
void slippi_ui_use_suggestion(void) { ++bottom_stub_suggestions; }

/* pause_shot.c: no picture button */
unsigned mp_native_shot_button(void) { return 0; }

/* group_menu.c: what the test set */
GroupView bottom_stub_view;
GroupStrip bottom_stub_strip;
int bottom_stub_strip_on, bottom_stub_home_note;
const GroupView *group_view(void) { return &bottom_stub_view; }
int group_strip(GroupStrip *out)
{
    if (!bottom_stub_strip_on) { memset(out, 0, sizeof(*out)); return 0; }
    *out = bottom_stub_strip;
    return 1;
}
int group_home_note(void) { return bottom_stub_home_note; }
int group_dialog(void) { return 0; }
void group_dialog_answer(int yes) { (void)yes; }
void group_back(void) {}
void group_host(void) {}
void group_join_row(int row) { bottom_stub_joined = row; }
void group_list_turn(int delta) { bottom_stub_turned += delta; }
int bottom_stub_joined = -1, bottom_stub_turned, bottom_stub_mii_ready = 1;
/* mii_icon.c: a drawn face stands in for a rendered head (a skin disc, hair, eyes), the same for every Mii */
static uint32_t stub_icon[64 * 64];
unsigned bottom_stub_mii_asks;
const uint32_t *mp_group_mii_icon(uint32_t key, uint16_t crc, const unsigned char *mii)
{
    (void)key; (void)crc; (void)mii;
    ++bottom_stub_mii_asks;
    if (!bottom_stub_mii_ready) return NULL;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            int dx = x - 32, dy = y - 34, d = dx * dx * 100 / 26 / 26 + dy * dy * 100 / 28 / 28;
            uint32_t c = 0;
            if (d <= 100) c = 0xF2C8A0FFu;                                         /* skin */
            if (d <= 100 && dy < -12) c = 0x5A3A22FFu;                             /* hair */
            if ((dx + 10) * (dx + 10) + (dy - 2) * (dy - 2) < 12 || (dx - 10) * (dx - 10) + (dy - 2) * (dy - 2) < 12) c = 0x202020FFu;
            if (dy == 16 && dx > -8 && dx < 8) c = 0xB04040FFu;                   /* mouth */
            if (!c && d <= 112) c = 0x5A3A2280u;                                   /* a soft edge */
            stub_icon[y * 64 + x] = c;
        }
    return stub_icon;
}
unsigned mp_group_mii_serial(void) { return 0; }
void group_note_touch(unsigned x, unsigned y) { (void)x; (void)y; }
void group_pick_group(void) {}
void group_pick_solo(void) {}
