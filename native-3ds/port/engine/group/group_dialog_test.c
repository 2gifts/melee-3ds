/* Tests only: opens group play's dialogs (port/engine/menu_dialog.c) without the session that would show them. */
#include <stddef.h>
#include <group_engine.h>

/* Tests: poke a message's number here (the debugger stub) and the next call opens that dialog, as the game would show
 * it (group_lobby_screen.py calls this on "Choose a game."): every notice a session's end can give, the longest ones
 * included, and "End the session?". */
int mp_test_dialog;

void mp_group_dialog_test_frame(void)
{
    static const char* const message[] = {
        NULL, "The host left", "The host stopped responding", "Local wireless failed", "Local wireless is unavailable",
        "The session ended", "The connection was lost", "Please enable wireless and try again",
        "Could not join the game (0xC8A0CFF0)", "End the session?",
    };
    int i = mp_test_dialog;
    if (i <= 0 || i >= (int) (sizeof message / sizeof message[0])) {
        return;
    }
    mp_test_dialog = 0;
    if (i == 9) {
        (void) mp_dialog_open(message[i], "Yes", "No", 1);
    } else {
        (void) mp_dialog_open(message[i], "OK", NULL, 0);
    }
}
