#include <dolphin/os/OSCache.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gm_1A45.h>
#include <melee/gm/gmpause.h>
#include <melee/gm/types.h>
#include <melee/if/iftime.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbcardnew.h>
#include <melee/lb/lbsnap.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <group_engine.h>
#include "pause_shot_state.h"
#include "slippi_engine.h"
#include "shoot_label.h"
/* Pictures from the pause screen (Z, or the bottom screen's button), and a
 * 3D copy of Camera Mode's photos. The 3D picture is read and saved as an
 * MPO by the native side (port/3ds/pause_shot.c); a pause-screen picture is
 * also saved to the memory card like a Camera Mode photo, so it shows in
 * Data > Snapshots. Nothing here changes the match: the overlay is hidden
 * with the pause screen's own calls, and the memory card copy uses buffers
 * of its own. Hooks: presentation_mods.py. */

unsigned mp_platform_shot_poll(unsigned z_allowed, unsigned pauser);
void mp_platform_shot_begin(unsigned kind);
void mp_platform_shot_end(void);
unsigned mp_platform_shot_status(void);
void* mp_platform_shot_card_image(void);
void mp_platform_shot_card_release(void);
void* mp_platform_alloc(unsigned size);
void mp_platform_free(void* ptr);
void mp_platform_log(const char* text);
void mp_gx_shot_mark(void);
HSD_JObj* mp_pause_z_joint(void);      /* gmpause.c */
HSD_JObj* mp_pause_legend_joint(void); /* gmpause.c */
void mp_card_swap_work_area(void** work, void** lib); /* lbcardnew.c */
int mp_snap_setup(void* snap, Unk80433380_48* slot); /* lbsnap.c */

static MPShot shot;
static s32 overlay_pauser;
static u8 overlay_flags, timers_hidden;

/* ---- The pause legend: Z / SHOOT where the mode has no Retry ---- */
static HSD_ImageDesc* own_image(HSD_JObj* jobj, unsigned width, unsigned height)
{
    for (HSD_DObj* dobj = HSD_JObjGetDObj(jobj); dobj != NULL; dobj = dobj->next) {
        if (dobj->mobj == NULL) continue;
        for (HSD_TObj* tobj = dobj->mobj->tobj; tobj != NULL; tobj = tobj->next) {
            HSD_ImageDesc* image = tobj->imagedesc;
            if (image != NULL && image->width == width && image->height == height && image->format == GX_TF_IA4)
                return image;
        }
    }
    return NULL;
}
/* The joint's own texture of that size, else the first in its subtree. */
static HSD_ImageDesc* find_image(HSD_JObj* jobj, unsigned width, unsigned height)
{
    HSD_ImageDesc* found = own_image(jobj, width, height);
    for (HSD_JObj* child = HSD_JObjGetChild(jobj); found == NULL && child != NULL; child = HSD_JObjGetNext(child))
        found = find_image(child, width, height);
    return found;
}
static u8 shoot_image[MP_SHOOT_WIDTH * MP_SHOOT_HEIGHT] __attribute__((aligned(32)));
static void* retry_image; /* the Z texture as loaded, this match */

static void set_z_label(int shoot)
{
    HSD_JObj* z = mp_pause_z_joint();
    HSD_JObj* legend = mp_pause_legend_joint();
    if (z == NULL || legend == NULL) return;
    HSD_ImageDesc* z_image = find_image(z, MP_SHOOT_WIDTH, MP_SHOOT_HEIGHT);
    if (z_image == NULL) return;
    if (z_image->image_ptr != shoot_image) retry_image = z_image->image_ptr;
    if (shoot) {
        static void* built_from;
        HSD_ImageDesc* legend_image = find_image(legend, MP_SHOOT_LEGEND_WIDTH, MP_SHOOT_LEGEND_HEIGHT);
        if (legend_image == NULL || retry_image == NULL) return;
        if (built_from != retry_image) {
            mp_shoot_label(retry_image, legend_image->image_ptr, shoot_image);
            DCFlushRange(shoot_image, sizeof(shoot_image));
            built_from = retry_image;
        }
        z_image->image_ptr = shoot_image;
    } else if (retry_image != NULL) {
        z_image->image_ptr = retry_image;
    }
}

/* The regular pause screen is not Training's menu, Camera Mode's camera
 * controller, or a pause with no overlay. No pictures in Slippi matches;
 * group matches have them. */
static int shot_allowed(VsSceneController* c, int flag)
{
    return mp_shot_pause_allowed(flag == 1 && !c->start.x3_6 && gm_GetCurrentGameMode() != GM_CAMERA_MODE,
                                 mp_slippi_online_active(), mp_group_in_match());
}

/* At pause: whether the Z legend shows, and which label it carries. */
int mp_pause_shot_legend(VsSceneController* c, int flag)
{
    if (!shot_allowed(c, flag)) return 0;
    set_z_label(!c->start.x3_2);
    return 1;
}

static u8 overlay(VsSceneController* c)
{
    return (c->start.x3_5 ? 1 : 0) | (c->start.x3_3 || shot_allowed(c, 1) ? 2 : 0) | (c->start.x3_1 ? 4 : 0);
}

/* 1 while a pause-screen picture is being taken or copied to the memory card.
 * The 3D picture may still be saving after that, on its own thread: the game
 * may go on meanwhile, in a group too. */
int mp_pause_shot_saving(void) { return mp_shot_holds_pause(&shot); }
/* Before the unpause check: 1 while a picture keeps the game paused. Never
 * in a group: the other consoles would unpause without this one. There the
 * pads this console sends keep every console paused (mp_group_shot_pad). */
int mp_pause_shot_holds_pause(void) { return mp_pause_shot_saving() && !mp_group_in_match(); }

/* Each frame of the pause screen, after the unpause check. */
void mp_pause_shot_paused(VsSceneController* c, int flag)
{
    if (!gm_GetDbPauseFlag(flag) || c->unk_3 != 0 || !shot_allowed(c, flag)) return;
    /* Only the pauser takes pictures, as only they move the camera and
     * unpause: in a group, only their console. Polling is what shows the
     * bottom screen's button, so the others never show it. */
    unsigned trigger = 0;
    if (mp_group_pause_shot(c->pauser)) {
        trigger = mp_platform_shot_poll(!c->start.x3_2, (u8) c->pauser);
        trigger |= (unsigned) mp_slippi_online_test_shot();
    }
    unsigned actions = mp_shot_paused_frame(&shot, trigger, (unsigned) mp_group_shot_held());
    if (actions & MP_SHOT_HIDE) {
        extern void mp_stadium_screen_retake(void);
        mp_stadium_screen_retake(); /* with the full models */
        overlay_pauser = c->pauser;
        overlay_flags = overlay(c);
        gm_801A10FC(c->pauser);
        timers_hidden = c->start.x3_7;
        if (timers_hidden) ifTime_HideTimers();
    }
    if (actions & MP_SHOT_BEGIN) mp_platform_shot_begin(MP_SHOT_KIND_PAUSE);
    if (actions & MP_SHOT_MARK) mp_gx_shot_mark();
}

/* Camera Mode's photo, from its copy's draw callback (cmsnap.c): 1 holds
 * the copy for another frame while 3D comes on. */
int mp_pause_shot_camera_wait(void)
{
    unsigned actions, wait = mp_shot_camera_frame(&shot, &actions);
    if (actions & MP_SHOT_BEGIN) mp_platform_shot_begin(MP_SHOT_KIND_CAMERA);
    if (actions & MP_SHOT_MARK) mp_gx_shot_mark();
    return wait;
}

/* ---- The memory card copy (as Camera Mode saves its photos) ---- */
enum { CARD_IDLE, CARD_WAIT_IMAGE, CARD_WRITING };
static unsigned card_state, card_ticks;
static void *snap_buffer, *card_work, *card_lib;
static Unk80433380_48* snap_slots;
static unsigned card_swapped; /* the card code is using our work areas */
static unsigned snap_setup; /* mp_snap_setup done for this match */

static void card_log(const char* text) { mp_platform_log(text); }
static void card_done(void)
{
    /* Give the card code back whatever work areas it had. */
    if (card_swapped) mp_card_swap_work_area(&card_work, &card_lib);
    card_swapped = 0;
    card_state = CARD_IDLE;
    mp_shot_saved(&shot);
}
/* The copy's buffers, kept from the first picture on: all of them or none. */
static int card_buffers(void)
{
    if (snap_buffer != NULL) return 1;
    snap_buffer = mp_platform_alloc(lbSnap_8001E204());
    snap_slots = mp_platform_alloc(lbSnap_8001E210());
    card_work = mp_platform_alloc(0xA000);
    card_lib = mp_platform_alloc(0x2000);
    if (snap_buffer != NULL && snap_slots != NULL && card_work != NULL && card_lib != NULL) return 1;
    mp_platform_free(snap_buffer);
    mp_platform_free(snap_slots);
    mp_platform_free(card_work);
    mp_platform_free(card_lib);
    snap_buffer = card_work = card_lib = NULL;
    snap_slots = NULL;
    return 0;
}
static void card_start(void)
{
    void* image = mp_platform_shot_card_image();
    if (image == NULL) return; /* still converting */
    if (image == (void*) 1) {
        card_log("Pause picture: no memory card copy (conversion failed)\n");
        card_done();
        return;
    }
    if (!card_buffers()) {
        card_log("Pause picture: no memory for the memory card copy\n");
        mp_platform_shot_card_release();
        card_done();
        return;
    }
    /* Lend the card code our own work areas (Melee allocates them from the
     * scene's heap in the menus and Camera Mode). */
    mp_card_swap_work_area(&card_work, &card_lib);
    card_swapped = 1;
    if (!snap_setup && !(snap_setup = mp_snap_setup(snap_buffer, snap_slots))) {
        card_log("Pause picture: no memory for the memory card icons\n");
        mp_platform_shot_card_release();
        card_done();
        return;
    }
    int built = lbSnap_8001DC0C(image);
    mp_platform_shot_card_release();
    if (!built) {
        card_log("Pause picture: the memory card copy could not be compressed\n");
        card_done();
        return;
    }
    int blocks = lbSnap_8001DF20();
    /* Slot A only: the port has no card in slot B. */
    if (lbSnap_8001D40C(0) != 0 || lbSnap_8001D3CC(0) == 0 || lbSnap_8001D3B0(0) < blocks) {
        card_log("Pause picture: memory card full or unavailable; saved to the SD card only\n");
        card_done();
        return;
    }
    lbSnap_8001DF6C(0);
    card_state = CARD_WRITING;
    card_ticks = 0;
}

/* Once per engine frame, between frames (game.c through the bridge). */
void mp_pause_shot_tick(void)
{
    extern void mp_pause_models_tick(void);
    mp_pause_models_tick();
    unsigned actions = mp_shot_tick(&shot, gm_GetDbPauseFlag(1), mp_platform_shot_status(), timers_hidden);
    if (actions & MP_SHOT_END) mp_platform_shot_end();
    if (actions & MP_SHOT_TIMERS) ifTime_ShowTimers();
    if (actions & (MP_SHOT_END | MP_SHOT_TIMERS)) timers_hidden = 0;
    if (actions & MP_SHOT_RESTORE) gm_801A0FEC(overlay_pauser, overlay_flags);
    if (actions & MP_SHOT_SHUTTER) lbAudioAx_80024030(6);
    if (actions & MP_SHOT_SAVE_CARD) card_state = CARD_WAIT_IMAGE;
    switch (card_state) {
    case CARD_IDLE:
        /* An image whose picture was dropped while it was converted. */
        if (!mp_shot_busy(&shot)) mp_platform_shot_card_release();
        break;
    case CARD_WAIT_IMAGE:
        card_start();
        break;
    case CARD_WRITING: {
        int result = lb_8001B6F8();
        if (result != 0xB) {
            if (result != 0) card_log("Pause picture: memory card write failed\n");
            card_done();
        } else if (++card_ticks > 600) {
            card_log("Pause picture: memory card write timed out\n");
            card_done();
        }
        break;
    }
    }
}

/* Forget the picture in progress, and give the card code its work areas
 * back. */
static void reset(void)
{
    if (mp_shot_busy(&shot)) mp_platform_shot_end();
    shot = (MPShot) {0};
    if (card_swapped) mp_card_swap_work_area(&card_work, &card_lib);
    card_swapped = 0;
    if (card_state == CARD_WAIT_IMAGE) card_log("Pause picture: no memory card copy (the scene ended first)\n");
    card_state = CARD_IDLE;
    timers_hidden = 0;
    snap_setup = 0;
}
/* Between scenes, before Melee forgets its card work areas and the next
 * scene allocates its own (lbcardnew.c): ours must not be swapped back over
 * those later. The card write itself is over, as Melee waits for it when a
 * scene ends. */
void mp_pause_shot_scene_change(void) { reset(); }
/* The pause screen is set up anew for each match (gmpause.c). */
void mp_pause_shot_match_start(void)
{
    extern void mp_pause_models_match_start(void);
    mp_pause_models_match_start();
    reset();
    retry_image = NULL;
}
