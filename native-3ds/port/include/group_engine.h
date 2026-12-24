/* Group play, engine side (port/engine/group/group.c, and the patches in tools/group_edits/).
 *
 * A group session reuses Slippi online's lockstep driver (port/engine/slippi/online.c) and its scene table
 * (online_mode.c, the GM_HANYU_CSS mode); those call the hooks below, and everything specific to group play is here.
 * In a group the scene table runs the vanilla four-door character select (the lobby), the stage select, the match (and a
 * sudden death after a tie) and the results screen, then comes back to the character select. */
#ifndef GROUP_ENGINE_H
#define GROUP_ENGINE_H

struct GameModeState;
struct StartMeleeData;

/* A group session is open and the HANYU scene is running: the character select is the lobby. */
int mp_group_mode(void);

/* online_mode.c's scene table, in group play (state ids passed in: they are that file's). */
void mp_group_css_enter(struct GameModeState* state);
void mp_group_css_exit(struct GameModeState* state, int sss_state);
void mp_group_sss_enter(struct GameModeState* state);
void mp_group_sss_exit(struct GameModeState* state, int css_state, int vs_state);
void mp_group_vs_enter(struct GameModeState* state);
void mp_group_vs_exit(struct GameModeState* state, int results_state, int sudden_state);
void mp_group_sudden_exit(struct GameModeState* state, int results_state);
void mp_group_results_enter(struct GameModeState* state);
/* After the results: the character select, or the prize screen when this save earned a notice or trophy. */
void mp_group_results_exit(struct GameModeState* state, int css_state, int prize_state);
void mp_group_prize_enter(struct GameModeState* state);

/* online.c's match. mp_group_check_block runs first, while `data` is still what vanilla built (the host logs where
 * its block differs from it). */
void mp_group_check_block(const struct StartMeleeData* vanilla, const unsigned char* block);
void mp_group_match_begin(struct StartMeleeData* data, int local_index, const unsigned char* block);
void mp_group_match_exit(void);
/* Each frame's CPU mask from the host's bundle (bit n: port n's input is not coming). A port that was Human in the
 * match block becomes a level 3 CPU the frame its bit appears, on every console alike. Returns 1 when the bit is this
 * console's own (the host has given up on us): the match is over here. `normal` is 0 when the frame came without a
 * bundle (a disconnect), so the mask means nothing. */
int mp_group_frame_mask(unsigned mask, int frame, int normal, int local_index, const unsigned char* block);
/* After the frame's pads are in (`pads`: the four ports' PADStatus): when the console that paused has dropped (its bit is
 * in the mask), its port presses Start on every other frame until the pause ends. Nobody else can unpause, so the rest
 * would be stuck on the pause screen. Every console does this on the same frames. */
void mp_group_release_pause(unsigned mask, int frame, int normal, void* pads);
/* The pause screen (tools/group_edits/group_match.py, gmpause.c): 1 when its L+R+A+Start and Z legends show for a pause
 * held by `pauser` (in a group, only on the console that plays that port: nobody else's buttons count). */
int mp_group_pause_legend(int pauser);
/* Pause pictures (port/engine/pause_shot.c): 1 when this console may take one during a pause held by `pauser`. */
int mp_group_pause_shot(int pauser);
/* port/engine/pause_shot.c: 1 while a pause-screen picture is being taken or copied to the memory card (the 3D picture may
 * still be saving in the background after that). */
int mp_pause_shot_saving(void);
/* online.c, each frame of a group match before this console's pad is sent: its buttons, without Start while a picture is
 * saved (gr_shot_pad). */
unsigned mp_group_shot_pad(int frame, unsigned buttons);
/* 1 when nothing on its way can end the pause under a picture (gr_shot_held); always outside a group. */
int mp_group_shot_held(void);
/* it_279C.c, a Poke Ball opening: may Mew / Celebi come out? Outside a group match, vanilla's check of this save. */
int mp_group_mew_allowed(void);
int mp_group_celebi_allowed(void);
/* 1 during a group match (on Slippi's online match, online.c). */
int mp_group_in_match(void);
/* online_hud.c: greys the name over port n's damage (its console dropped mid-match). */
void mp_slippi_hud_name_dropped(int port);
/* online_hud.c: the name over port n's damage: 1 and `name` filled for a group's console, 0 for none (a CPU's port
 * shows no name, even when a console sits on that door), -1 when this is not a group match (Slippi's names apply). */
int mp_group_hud_name(int port, char* name, int size);

/* The results screen patch (tools/group_edits/group_results.py, gmresultplayer.c): its state this frame, and the pads it
 * reads instead of the real ones in a group (see group.c). */
typedef struct MpGroupResults {
    int stage;                 /* ResultsData.x1: 0 wait, 1 intro, 2 waiting for a press, 3 the players' panels, 4 end */
    int panels_live;           /* the panels take Start (x0_23 == 2) */
    unsigned char ready;       /* bit n: port n's player is ready (player_data[n].x0_0) */
} MpGroupResults;
/* The name the results screen shows under port's window instead of its fighter's: the game text of the name of the
 * console that played that port, as the match began (a player who dropped to a CPU keeps it; a CPU door has none).
 * 1 with `out` filled, 0 to keep vanilla's label. */
int mp_group_result_name(int port, char* out, int len);
struct HSD_PadStatus;
struct MatchEnd;
void mp_group_results_pads(const MpGroupResults* r, const struct MatchEnd* end, struct HSD_PadStatus* copy,
                           struct HSD_PadStatus* master);

/* The stage select patch (tools/group_edits/group_css.py, mnstagesel.c). */
int mp_group_sss_remote_exit(void);  /* the stage select ended because of another console (read and clear) */
int mp_group_sss_sent(void);         /* this console already sent its pick (read and clear) */
/* Each frame, the stage select's cursor position before it is applied (cursor: gr_sss_cursor's answer, picker: the
 * picker's port, -1 any): the picker's goes to every console, the others' follow it. */
void mp_group_sss_cursor(int cursor, int picker, float* x, float* y);

/* The character and stage selects' camera (mn_8022BA1C, which turns it by the first C-stick that is tilted, in port
 * order): their camera proc is mp_group_camera_proc. In a group it runs mn_8022BA1C over every console's C-stick, by
 * port (this console's own live, the others' as they last came), so every console turns its camera alike; anywhere else
 * it is mn_8022BA1C. mp_group_camera_stick replaces port's stick inside it (it does nothing outside a group). */
struct HSD_GObj;
void mp_group_camera_proc(struct HSD_GObj* gobj);
void mp_group_camera_stick(int port, float* x, float* y);

/* Menus outside the CSS that read one port's buttons (name entry from the lobby): in a group, this console's own port
 * reads pad 0, its only pad; any other port is returned as it is. */
int mp_group_menu_pad(int port);

/* The name tag patch (ifnametag.c): a remote player's tag is its text from the lobby, never a local save id. */
int mp_group_tag_off(int slot);
char* mp_group_tag_text(int slot);

/* The top-screen Solo / Group submenu's art (menu_art_hook.c): filled into the menu's tables each time mnmain.c loads
 * MnMaAll (its MenMainCursor_Top and MenMainPanel_Top material animations), and only when they are vanilla's.
 * mp_group_menu_art_ok: 1 when this load has it (the Melee row then opens the top-screen submenu). */
struct HSD_MatAnimJoint;
void mp_group_menu_art(struct HSD_MatAnimJoint* labels, struct HSD_MatAnimJoint* tabs);
int mp_group_menu_art_ok(void);

/* Top-screen dialogs (group_dialog.c): Melee's message box (the memory card notices') with free text, on the lobby's
 * character select and the VS menu. `message` may hold up to two lines ('\n'); `right` NULL for one button.
 * selected: the button highlighted first (0 left, 1 right). poll: -1 none open, 0 waiting, else the button chosen
 * (1 left, 2 right; B chooses the last one), and the box is gone. While one is up the scene must ignore pad 0.
 * mp_group_dialog_scene: a scene that shows dialogs began (its archive and camera are new). */
void mp_group_dialog_scene(void);
int mp_group_dialog_open(const char* message, const char* left, const char* right, int selected);
int mp_group_dialog_poll(void);
int mp_group_dialog_up(void);
void mp_group_dialog_close(void);

void mp_group_dialog_test_frame(void);   /* tests: mp_test_dialog opens one of the game's dialogs */

#endif
