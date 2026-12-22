/* What tests/bottom_screen.c needs besides port/3ds/bottom_draw.c: the
 * controls and Slippi functions the pages call, as stand-ins. */
#include "../port/3ds/controls.h"
#include "../port/3ds/slippi/slippi_ui.h"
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
