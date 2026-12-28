/* Melee -> Solo / Group, native side. The VS menu's Melee row asks the player whether to play Solo (vanilla) or
 * Group (a local wireless lobby); the Group page lists the games nearby and offers Host. The bottom screen draws the
 * view (bottom_draw.c) and sends touches here; the engine (mnmain.c's VS menu think) polls once per frame and enters
 * the vanilla flow or the lobby CSS. The session itself is group_session.c. */
#ifndef GROUP_MENU_H
#define GROUP_MENU_H
#include "group_lobby.h"
#include "group_session.h"

#define GROUP_ROWS 3                /* rows on a page of the Available Games list (48 px Mii heads; owner, 2026-11-25) */
#define GROUP_KEEP 16               /* games kept from the scan, in its order; the list pages through them */

enum { GROUP_PAGE_NONE, GROUP_PAGE_ASK, GROUP_PAGE_LIST };

typedef struct {
    int page;                  /* GROUP_PAGE_* */
    int count;                 /* games found (the first GROUP_KEEP are kept) */
    group_game row[GROUP_KEEP];
    int list_page;             /* the page shown, 0-based: its first game is row[list_page * GROUP_ROWS] */
    int pages;                 /* pages in all (at least 1) */
    int my_has_mii;            /* this console's own Mii, for its head on the Host button */
    uint16_t my_mii_crc;
    uint8_t my_mii[LOBBY_MII_BYTES];
    char my_name[32];          /* this console's name; "" until the session is up */
    int busy;                  /* 1 while a Host or Join is under way */
    int touch_list;            /* 1: the top screen could not make its list (group_top_list.c), so the bottom screen's
                                * is used, by touch; else that screen is information only, as in the other menus */
    char error[96];
    unsigned serial;           /* changes whenever anything shown changes */
} GroupView;

/* Is the group menu on (group.ini menu, on by default in release builds)? */
int group_enabled(void);
/* Engine (through the bridge, group_bridge.h). */
int group_open(void);                        /* Melee was chosen: 1 = the Solo/Group page is up (wait), 0 = vanilla */
int group_menu(void);                        /* 1: choose on the top-screen submenu (group.ini top_menu, on by default; the
                                              * engine also needs the menu art, else the bottom-screen page) */
int group_pick(int group);                   /* the top-screen menu's choice: 0 Solo, 1 Group */
int group_waiting(void);                     /* 1 while the page is up */
int group_listing(void);                     /* 1 while the Group list (Host / Join) is up */
int group_poll(int back);                    /* once per frame while waiting; back = B pressed. 0 waiting, 1 Solo, 2 Group lobby, -1 cancelled */
int group_active(void);                      /* 1 while a group session opened from the menu is up (the CSS scene is the lobby) */
void group_leave(void);                      /* backed out of the lobby CSS: close the session */
int group_returning(void);                   /* 1 once after leaving: the menu shows the VS menu (reads and clears) */
/* Back on the lobby CSS: 1 = leave now. A host with other consoles here is asked first ("End the session?", a dialog
 * on the top screen, menu_dialog.c): 0 while it is up, and the answer comes from group_confirm_state. */
int group_confirm_leave(void);
int group_confirm_state(void);               /* 0 waiting, 1 yes (then confirm_leave returns 1), 2 no */
int group_lost(void);                        /* 1 once the session ended under us (the host left, or the link failed) */
int group_lost_note(char *out, int len);     /* VS menu: 1 once, with why it ended (the engine shows it in a dialog) */
int group_fail_note(char *out, int len);     /* "Choose a game.": 1 once, with why the Group list closed on a failure
                                              * (wireless off, the link failed); not after Back */
int group_fresh(void);                       /* 1 once on the VS menu after a lobby: clear its "entering a menu" state */
int group_reopen(void);                      /* 1 once, on the VS menu after that: open the Host/Join page again */
int group_toast_port(void);                  /* the port of the console the toast is about (its colour) */
int group_toast(char *out, int len);         /* the join/leave toast's text; returns the ms it has left, 0 when none */
int group_dialog(void);                      /* 1 while "End the session?" is up */
void group_dialog_answer(int yes);           /* its answer (the engine's dialog) */

/* While grouped (the lobby CSS, the stage select, the match): who is connected, for the bottom-screen strip. The strip
 * and the toasts are only used from the bottom screen's thread. */
typedef struct {
    int active;                /* a group session with a lobby */
    int me;                    /* this console's port */
    int phase;                 /* LOBBY_CSS / STAGE / MATCH */
    int picker;                /* phase STAGE: the port that picks the stage (the host's Stage Selection rule), -1 any */
    int watching;              /* a match runs that this console is not in (it joined during it): the Match in progress page */
    lobby_status status;       /* that match's timer, stocks and damage (status.valid once the host has sent it) */
    lobby_rules rules;
    struct {
        int present;           /* a console is on this port */
        int signal;            /* 0..3 bars */
        char name[32];         /* its 3DS system name (never its name tag) */
        char player[32];       /* the match overview's name for this port (watching): the console that plays it, or
                                * one that played it and left; "" for a CPU or a console that joined since */
        int busy_why;          /* what it is busy with (LOBBY_BUSY_*: a slider, its name tag list, the rules, name entry,
                                * the prize screen) */
        lobby_slot door;       /* the port's door: Human, CPU or empty, and the fighter */
    } port[LOBBY_SLOTS];
    char toast[48];            /* "NAME JOINED" / "NAME LEFT" for a few seconds after a console came or went, else "" */
} GroupStrip;
int group_strip(GroupStrip *out);
unsigned group_serial(void);                 /* changes whenever the Group pages or the strip show something new */

void group_list_touch(int on);               /* engine: the top screen's list failed (1) or is there (0) */

/* Bottom screen (touch). */
const GroupView *group_view(void);
void group_pick_solo(void);
void group_pick_group(void);
void group_host(void);
void group_join_row(int row);                /* the row'th game drawn on the page shown; a full game (4 consoles) is
                                              * refused with an error on the page */
void group_join_game(int i);                 /* the same by its place in view.row (the top screen's list) */
void group_list_turn(int delta);             /* the next (+1) or previous (-1) page of games */
void group_back(void);
void group_note_touch(unsigned x, unsigned y);   /* log where the bottom screen was tapped on a group page */

/* HOME and sleep: off while a wireless session is open (browsing, the lobby, a match, its results), on otherwise.
 * Call once per frame (the engine's frame and its lockstep waits); logs "group: HOME and sleep off/on" on a change. */
void group_system_frame(void);
int group_in_wireless(void);                 /* 1 while a session is open from the menu and not failed or ended */
int group_home_note(void);                   /* 1 for 2 s after a refused HOME press: the bottom screen shows a notice */

#endif
