/* Group play's menus around the lobby: the rules (group_rules.h). The scenes' side is tools/group_edits/group_menu.py
 * and group_lobby_screen.py; the Solo / Group pages themselves are port/3ds/group/group_menu.c. */
#include <group_rules.h>

int gr_menu_return_row(int from_lobby, int solo_back)
{
    return from_lobby ? 1 : solo_back ? 0 : -1;
}

int gr_choose_step(int poll, int listing)
{
    if (poll == 2) {
        return GR_CHOOSE_LOBBY;   /* a game picked, even under a notice: straight in */
    }
    return listing ? GR_CHOOSE_STAY : GR_CHOOSE_BACK;
}

int gr_choose_opens_list(int listing, int reopened)
{
    return !listing && !reopened;
}

/* The selected game is on the screen, and no row is empty while games are off it. */
static void list_window(GrList *l, int n)
{
    int last = n + 1 - GR_LIST_ROWS;
    if (l->sel > 0 && l->top > l->sel) {
        l->top = l->sel;
    }
    if (l->top < l->sel - (GR_LIST_ROWS - 1)) {
        l->top = l->sel - (GR_LIST_ROWS - 1);
    }
    if (l->sel == 0) {
        l->top = 1;                    /* Host is reached from the first game only */
    }
    if (l->top > last) {
        l->top = last;
    }
    if (l->top < 1) {
        l->top = 1;
    }
}

void gr_list_sync(GrList *l, const unsigned *keys, int n)
{
    int i;
    if (l->guard > 0) {
        l->guard--;
    }
    if (l->sel > 0) {
        for (i = 0; i < n && keys[i] != l->key; i++) {
        }
        if (i < n) {
            l->sel = i + 1;
        } else {
            l->sel = l->sel < n ? l->sel : n;
            l->key = l->sel > 0 ? keys[l->sel - 1] : 0;
            l->guard = GR_LIST_GUARD;
        }
    }
    list_window(l, n);
}

int gr_list_move(GrList *l, const unsigned *keys, int n, int delta)
{
    int to = l->sel + (delta < 0 ? -1 : 1);
    if (to < 0 || to > n) {
        return 0;
    }
    l->sel = to;
    l->key = to > 0 ? keys[to - 1] : 0;
    list_window(l, n);
    return 1;
}

int gr_list_can_pick(const GrList *l)
{
    return l->guard == 0;
}
