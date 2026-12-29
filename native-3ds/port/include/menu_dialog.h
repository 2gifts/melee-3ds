/* Top-screen dialogs (port/engine/menu_dialog.c): Melee's message box (the memory card notices') with free text.
 *
 * `message` may hold up to two lines ('\n'); a long single line is split in two. `right` is NULL for one button.
 * selected: the button highlighted first (0 left, 1 right).
 * open: 1 once it is up, 0 if it could not be shown.
 * poll: -1 none open, 0 waiting, else the button chosen (1 left, 2 right; B chooses the last one), and the box is gone.
 * While one is up the scene must ignore pad 0.
 * scene: a scene that shows dialogs began (its archive and camera are new). */
#ifndef MP_MENU_DIALOG_H
#define MP_MENU_DIALOG_H

void mp_dialog_scene(void);
int mp_dialog_open(const char* message, const char* left, const char* right, int selected);
int mp_dialog_poll(void);
int mp_dialog_up(void);
void mp_dialog_close(void);

#endif
