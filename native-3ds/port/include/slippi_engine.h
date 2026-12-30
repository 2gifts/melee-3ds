/* Slippi experiment: engine-side (big-endian) declarations.
 *
 * Native calls cross the endianness bridge in port/3ds/game_bridge.S: only
 * scalars (in registers) and byte buffers may pass. Never hand the native side
 * a pointer to a multi-byte integer it should write. */
#ifndef MP_SLIPPI_ENGINE_H
#define MP_SLIPPI_ENGINE_H

/* ---- native file helpers (port/3ds/slippi/slippi_files.c) ---- */
/* Whole file into a native allocation, or NULL. Size via the next call. */
void* mp_platform_slippi_file_load(const char* path);
unsigned mp_platform_slippi_file_size(void);
/* append=0 truncates first. Returns bytes written. */
int mp_platform_slippi_file_write(const char* path, const void* data, unsigned size, int append);
/* Development builds: disable the automatic end-of-run frame limit. */
void mp_platform_slippi_unlimited(void);
/* Boot menu result: 0 not shown, 1 play online, 2 play offline. */
int mp_platform_slippi_session(void);
/* While waiting without drawing: HOME, power, SELECT (quit). */
void mp_platform_slippi_wait_poll(void);
/* Match-load diagnostics: log SD opens; a millisecond clock; SD totals
 * (0 opens, 1 ms spent opening, 2 bytes read). */
void mp_platform_slippi_load_log(int on);
unsigned mp_platform_slippi_ms(void);
unsigned mp_platform_slippi_sd_stat(int which);
/* Reads served from the RAM file cache (slippi_prefetch.c). */
unsigned mp_platform_slippi_prefetch_hits(void);
/* 0: files cached so far, 1: KB cached. */
unsigned mp_platform_slippi_prefetch_stat(int which);
/* Reading ahead on the online CSS and VS splash, in the background (file_io.c):
 * the files every match needs; a fighter's sounds; the stage; once a frame (idle: no disc request
 * of the engine's own); finish the file in progress; the match load starts, drop
 * what is unfinished; online play is left. */
void mp_platform_slippi_ahead_shared(void);
void mp_platform_slippi_ahead_sounds(int character);
void mp_platform_slippi_ahead_stage(int stage);
void mp_platform_slippi_ahead_tick(int idle);
void mp_platform_slippi_ahead_drain(void);
void mp_platform_slippi_ahead_stop(void);
void mp_platform_slippi_ahead_end(void);
/* The files the stage opens during the match, now unless they are in RAM. */
void mp_platform_slippi_stage_extras(int stage);

/* ---- replay playback (port/engine/slippi/replay.c) ---- */
struct Fighter;
struct StartMeleeData;
int mp_slippi_replay_on(void);
void mp_slippi_replay_boot_mode(unsigned char* mode);
void mp_slippi_replay_prepare_scene(void);
void mp_slippi_replay_start_melee(struct StartMeleeData* data);
void mp_slippi_replay_scene_think(int match_result);
int mp_slippi_replay_terminated(void);
void mp_slippi_replay_input(struct Fighter* fp);
void mp_slippi_replay_post_frame(struct Fighter* fp);
void mp_slippi_replay_match_exit(void);
int mp_slippi_replay_frame_index(void);
void mp_slippi_replay_body_begin(void);

/* ---- online play (port/engine/slippi/online.c) ---- */
struct PADStatus;
int mp_slippi_online_configured(void);
int mp_slippi_online_active(void);
/* Automated tests (test_shot_frame=N): 1 once, from frame N, to take a pause picture. */
int mp_slippi_online_test_shot(void);
void mp_slippi_online_boot_mode(unsigned char* mode);
int mp_slippi_online_wait_match(void);
const unsigned char* mp_slippi_online_pending_block(void);
void mp_slippi_online_start_melee(struct StartMeleeData* data);
int mp_slippi_online_pad_renew(struct PADStatus* stat);
void mp_slippi_online_frame_begin(void);
void mp_slippi_tick_without_draw(void);
void mp_slippi_online_frame_end(void);
void mp_slippi_online_match_exit(void);
void mp_slippi_record_online_begin(void);
void mp_slippi_record_online_frame(int engine_frame);
void mp_slippi_record_online_inputs(const unsigned char* port0, const unsigned char* port1, unsigned checksum);
void mp_slippi_record_online_inputs_ports23(const unsigned char* port2, const unsigned char* port3);   /* group play: a J record */
void mp_slippi_record_online_end(void);
/* The menu flow (online_mode.c): take the negotiated match block (1 = ready),
 * this console's port index in it, the files a match needs. */
int mp_slippi_online_take_match(void);
int mp_slippi_online_local_index(void);
void mp_slippi_prepare_match_files(const unsigned char* info);
/* Set from the online CSS's exit until the VS splash is up: battle animations
 * and sound banks are not read, so the splash does not wait for them. */
extern int mp_slippi_load_held;
void mp_slippi_load_release(void);
void mp_slippi_sounds_resume(void);   /* lbaudio_ax.c */
struct PlayerInitData;
int mp_slippi_css_online(void);
int mp_slippi_css_frame(int ready, struct PlayerInitData* local, struct PlayerInitData* remote,
                        unsigned trigger, unsigned held);
int mp_slippi_sss_alt_mode(void);
/* Slippi's patched menu files are installed (Online submenu, descriptions). */
int mp_platform_slippi_menu_files(void);
int mp_platform_slippi_has_file(const char* name);
/* A Slippi account (user.json) is on the SD card: Online Play is hidden without one,
 * and without the menu files above. */
int mp_platform_slippi_account(void);
/* The dialog the online CSS shows (0 none) and its words: this console is offline. */
int mp_platform_slippi_ui_notice(char* out, int len);
int mp_slippi_css_quiet(void);
void mp_slippi_css_title(void* matanim);
void mp_slippi_menu_prepare(void);
/* In-game text (online_hud.c): names, delay, status messages. */
int mp_slippi_online_delay(void);
void mp_slippi_hud_init(void);
void mp_slippi_hud_message(int kind);
void mp_slippi_splash_text(void);
void mp_slippi_splash_frame(void);
void mp_slippi_load_mark(const char* what);   /* a "Slippi load:" timing line in the log */
void mp_slippi_css_sheik(int sheik);
void mp_slippi_sss_toggle_alt(void);
int mp_slippi_sss_abandoned(void);   /* the connection was closed: leave for the CSS */

#endif
