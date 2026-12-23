/* What tests/bottom_screen.c needs besides port/3ds/bottom_draw.c: the
 * controls functions the pages call, as stand-ins. */
#include "../port/3ds/controls.h"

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

/* pause_shot.c: no picture button */
unsigned mp_native_shot_button(void) { return 0; }
