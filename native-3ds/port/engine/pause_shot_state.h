#ifndef MP_PAUSE_SHOT_STATE_H
#define MP_PAUSE_SHOT_STATE_H
/* When a picture is taken (pause screen, and Camera Mode's own photos).
 * Decisions only: pause_shot.c applies the actions.
 *
 * Pause screen: a press hides the overlay and asks for 3D. After
 * MP_SHOT_SETTLE drawn frames (both display buffers then hold the clean
 * stereo picture) the next paused frame is marked for capture. Drawn frames
 * count, not game updates: 3D comes on between drawn frames, and a slow one
 * can follow several updates.
 *
 * The game cannot be unpaused from the press until the memory card copy is
 * written: compressing it stalls the game, which must not happen in live
 * play (Camera Mode keeps the match frozen for the same reason). A press
 * together with the unpause takes no picture, as the unpause comes first.
 * The pause can still end by quitting the match. Before the mark that drops
 * the picture: no sound, nothing saved, and the overlay stays hidden. A
 * marked frame was paused, so its picture is kept: the shutter plays, and
 * the overlay returns only if the game is still paused.
 *
 * In a group every console must unpause on the same frame, so the shooter's
 * must not ignore an unpause the others see. It leaves Start out of the pad
 * it sends instead (group_rules.h, gr_shot_pad), and the mark waits until
 * the pads sent before that have been played.
 *
 * Camera Mode: its photo is held for the same settle frames while 3D comes
 * on, then that frame is marked too. Camera Mode plays its own shutter,
 * hides its own overlays and saves its own 2D photo. */
#define MP_SHOT_SETTLE 3u
#define MP_SHOT_TIMEOUT 120u /* ticks to wait for the capture before giving up */

enum { MP_SHOT_IDLE, MP_SHOT_PREPARE, MP_SHOT_CAPTURE, MP_SHOT_SAVE };
enum { MP_SHOT_KIND_PAUSE = 1, MP_SHOT_KIND_CAMERA = 2 };
enum { MP_SHOT_PENDING, MP_SHOT_CAPTURED, MP_SHOT_FAILED }; /* capture status */
enum {
    MP_SHOT_HIDE = 1,         /* hide the pause overlay (and timers) */
    MP_SHOT_BEGIN = 2,        /* ask for 3D */
    MP_SHOT_MARK = 4,         /* capture the frame being drawn */
    MP_SHOT_END = 8,          /* stop asking for 3D */
    MP_SHOT_RESTORE = 16,     /* show the pause overlay again */
    MP_SHOT_TIMERS = 32,      /* show the timers again (they were shown before) */
    MP_SHOT_SHUTTER = 64,     /* play the shutter sound */
    MP_SHOT_SAVE_CARD = 128,  /* save the 2D copy to the memory card */
};
typedef struct {
    unsigned state, kind;
    unsigned frames; /* drawn since the press */
    unsigned ticks;  /* waited for the capture */
} MPShot;

static inline unsigned mp_shot_busy(const MPShot* s) { return s->state != MP_SHOT_IDLE; }

/* Pictures need the regular pause screen, and a game that may stay paused
 * until they are saved. In a Slippi match it may not: the opponent's game
 * unpauses on the same frame, and the two would no longer match. A group's
 * match (online too: it runs on the same driver) waits for the shooter. */
static inline unsigned mp_shot_pause_allowed(unsigned regular_pause, unsigned online, unsigned group)
{
    return regular_pause && (!online || group);
}

/* The game must stay paused: a pause-screen picture is being taken or saved. */
static inline unsigned mp_shot_holds_pause(const MPShot* s)
{
    return mp_shot_busy(s) && s->kind == MP_SHOT_KIND_PAUSE;
}

/* Each pause-screen frame that is still paused after the unpause check.
 * held: no unpause pressed before the picture can still arrive (always, but
 * for a group's pads on their way). */
static inline unsigned mp_shot_paused_frame(MPShot* s, unsigned trigger, unsigned held)
{
    if (s->kind == MP_SHOT_KIND_CAMERA) return 0;
    if (s->state == MP_SHOT_IDLE) {
        if (!trigger) return 0;
        s->state = MP_SHOT_PREPARE;
        s->kind = MP_SHOT_KIND_PAUSE;
        s->frames = 0;
        return MP_SHOT_HIDE | MP_SHOT_BEGIN;
    }
    if (s->state == MP_SHOT_PREPARE && s->frames >= MP_SHOT_SETTLE && held) {
        s->state = MP_SHOT_CAPTURE;
        s->ticks = 0;
        return MP_SHOT_MARK;
    }
    return 0;
}

/* Camera Mode's photo frame; 1: hold its copy for another frame. */
static inline unsigned mp_shot_camera_frame(MPShot* s, unsigned* actions)
{
    *actions = 0;
    if (s->state == MP_SHOT_IDLE) {
        s->state = MP_SHOT_PREPARE;
        s->kind = MP_SHOT_KIND_CAMERA;
        s->frames = 0;
        *actions = MP_SHOT_BEGIN;
        return 1;
    }
    if (s->kind != MP_SHOT_KIND_CAMERA || s->state != MP_SHOT_PREPARE) return 0; /* busy: plain 2D photo */
    if (s->frames < MP_SHOT_SETTLE) return 1;
    s->state = MP_SHOT_CAPTURE;
    s->ticks = 0;
    *actions = MP_SHOT_MARK;
    return 0;
}

/* Once per engine frame, after it was drawn. paused: the pause screen is
 * still up; status: the capture's (MP_SHOT_PENDING ...); timers: the
 * picture hid the timers. */
static inline unsigned mp_shot_tick(MPShot* s, unsigned paused, unsigned status, unsigned timers)
{
    unsigned restore = (paused ? MP_SHOT_RESTORE : 0) | (timers ? MP_SHOT_TIMERS : 0);
    switch (s->state) {
    case MP_SHOT_PREPARE:
        /* Camera Mode holds its own frozen frame; the pause screen must stay up. */
        if (s->kind == MP_SHOT_KIND_PAUSE && !paused) {
            s->state = MP_SHOT_IDLE;
            s->kind = 0;
            return MP_SHOT_END | (timers ? MP_SHOT_TIMERS : 0);
        }
        ++s->frames;
        return 0;
    case MP_SHOT_CAPTURE:
        if (status == MP_SHOT_PENDING && ++s->ticks < MP_SHOT_TIMEOUT) return 0;
        if (s->kind == MP_SHOT_KIND_CAMERA) {
            s->state = MP_SHOT_IDLE;
            s->kind = 0;
            return MP_SHOT_END;
        }
        if (status == MP_SHOT_CAPTURED) {
            s->state = MP_SHOT_SAVE;
            return MP_SHOT_END | MP_SHOT_SHUTTER | MP_SHOT_SAVE_CARD | restore;
        }
        s->state = MP_SHOT_IDLE;
        s->kind = 0;
        return MP_SHOT_END | restore;
    default:
        return 0;
    }
}

/* The 2D memory card copy finished (saved or not). */
static inline void mp_shot_saved(MPShot* s)
{
    if (s->state == MP_SHOT_SAVE) {
        s->state = MP_SHOT_IDLE;
        s->kind = 0;
    }
}
#endif
