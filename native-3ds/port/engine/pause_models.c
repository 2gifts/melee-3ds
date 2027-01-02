#include <string.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ftdata.h>
#include <melee/ft/kinds/ftKirby/types.h>
#include <melee/ft/kinds/ftPurin/types.h>
#include <melee/ft/ftparts.h>
#include <melee/ft/types.h>
#include <melee/gm/gm_1A45.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/pobj.h>
#include <sysdolphin/baselib/tobj.h>
#include "draw_flags.h"
#include "pause_models_state.h"
/* The full fighter models in a pause (the rules are in pause_models_state.h).
 *
 * Showing them all in the first paused frame made that frame convert all
 * their textures and geometry, which held the game for 0.1 s. Here the full
 * model's parts go through the same drawing code, after the low-poly model,
 * with a flag that makes the renderer stop before the GPU would draw them:
 * what is left is that they are in its caches.
 *
 * A full model costs about four times a low-poly one, too much for four at 60
 * frames a second. As nobody moves in a pause, its draws are copied during its
 * check, made into a record in spare time, and all that is ever shown of it
 * comes from there (port/3ds/still_draw.h). If it cannot be recorded it is
 * drawn the long way.
 *
 * The fade keeps one model solid and draws the other over it with a changing
 * opacity: first its depth alone, so that only its front shows, then its
 * colours. At each pixel the nearer model shows, so the full one cannot cover
 * all of low poly by fading in: low poly has to fade out as well. Drawing only: no game state is read by this but the pause. */
extern void mp_gx_ghost(unsigned mode, unsigned cost);
extern void mp_gx_still(unsigned op, unsigned slot, unsigned serial, const float* view);
extern unsigned mp_platform_still_state(unsigned slot); /* port/3ds/still_draw.h */
extern unsigned mp_platform_pause_pace(const unsigned* request); /* port/3ds/pause_pace_log.h */
extern unsigned mp_platform_ticks(void);
extern unsigned mp_platform_prepare_missed(unsigned slot); /* checks the renderer left out */
extern unsigned mp_platform_checks_done(void); /* checks that are through the renderer */
extern volatile unsigned mp_gx_checks_missed[16]; /* gx.c */
extern int mp_stadium_live; /* stadium_screen.c */
extern void mp_stadium_screen_retake(void);
extern int mp_camera_pause_focus(void);
extern int mp_pause_shot_saving(void);
extern int mp_performance_pause_models(void); /* this is a pause that starts on low poly */

volatile unsigned mp_pause_models_enable = 1; /* development: 0 is every full model at once */
volatile unsigned mp_pause_models_fade = 4;   /* frames, for each half; 0 swaps */
/* Development: what one frame may spend, as estimated by part_cost; 0 is what
 * it has time for. */
volatile unsigned mp_pause_models_budget;
static unsigned checks_drawn, last_check[MP_PAUSE_SLOTS], missed_before[MP_PAUSE_SLOTS];
static unsigned budget, prepare_ticks, prepare_cost; /* the totals of this thread */
volatile unsigned mp_pause_models_forget; /* development: prepare everyone again */
static MPPauseModels state;
volatile unsigned mp_pause_still_enable = 1; /* development: 0 keeps drawing the full models the long way */
static MPPauseStill still;
/* Pokemon Stadium's big screen shows the match as the pause began, in low poly
 * (stadium_screen.c). Slots that are in that picture: once all have their full
 * model it is taken again. The pause camera may have left some of them. */
static unsigned picture, picture_due;
enum { PASSES = 3 }; /* opaque, cut-out, see-through (HSD_GObj_804085F0) */
static unsigned spent, counted[PASSES]; /* in this frame: cost, and parts seen in each pass */

/* Models prepared before in this match. They are most likely still cached: a
 * check will do. Only those that failed it are charged in full again. */
typedef struct { const void* joint; int kind, costume, hat, hat_kind; } Model; /* those of one kind and costume share a file */
enum { MODELS = 12, KNOWN_SHARE = 8, MAX_PARTS = 256 };
static Model known[MODELS];
static unsigned known_next;

/* SECOND: of the two fighters of a player, the one that follows. */
int mp_pause_models_full(int slot, int second)
{
    return !mp_pause_models_enable || mp_pause_shot_saving() ||
           mp_pause_models_phase(&state, (unsigned) slot + (second ? MP_PAUSE_PLAYERS : 0)) >= MP_PAUSE_OUT;
}

static void still_tick(int paused, unsigned failed)
{
    static const float nowhere[12];
    unsigned answer[MP_PAUSE_SLOTS] = {0}, ready = still.ready, refused = still.refused;
    for (unsigned i = 0; i < MP_PAUSE_SLOTS; ++i)
        if (still.waiting >> i & 1) answer[i] = mp_platform_still_state(i);
    if (mp_pause_still_step(&still, paused && mp_pause_still_enable, failed, state.prepared, state.full, state.seen, !mp_pause_shot_saving(), answer))
        mp_gx_still(MP_STILL_CLEAR, 0, 0, nowhere);
    for (unsigned i = 0; i < MP_PAUSE_SLOTS; ++i)
        if (still.finished >> i & 1) mp_gx_still(MP_STILL_RECORDED, i * PASSES, still.serial[i], nowhere);
    state.prepared &= ~(still.again & ~state.full);
    state.recorded = mp_pause_still_enable ? still.ready | still.refused : MP_PAUSE_ALL;
    state.room = !mp_pause_still_enable || mp_pause_still_room(&still, state.checked | state.checking, MP_STILL_JOBS);
    if (still.ready != ready || still.refused != refused)
        OSReport("Pause models: recorded %x, refused %x\n", still.ready, still.refused);
}

/* Once per engine frame, between frames (pause_shot.c). */
void mp_pause_models_tick(void)
{
    MPPauseModels old = state;
    if (mp_pause_models_forget) {
        mp_pause_models_forget = 0;
        memset(known, 0, sizeof(known));
    }
    int paused = mp_performance_pause_models();
    if (!paused) {
        picture = 0;
        picture_due = mp_stadium_live != 0;
    } else if (state.seen) {
        /* The first paused frame is drawn from the picture's place. Who is not
         * drawn any more is done, or could not be (wide_fighter.c). */
        if (picture_due && !picture) picture = state.seen;
        else picture &= state.seen | state.full;
    }
    spent = 0;
    memset(counted, 0, sizeof(counted));
    unsigned fading = 0, was_fading = 0;
    unsigned passed = 0, failed = 0, done = mp_platform_checks_done();
    for (unsigned i = 0; i < MP_PAUSE_SLOTS; ++i) {
        if (!((state.checked | state.checking) >> i & 1) || (int) (done - last_check[i]) < 0) continue;
        unsigned missed = mp_gx_checks_missed[i] + mp_platform_prepare_missed(i);
        if (missed != missed_before[i]) failed |= 1u << i;
        else passed |= 1u << i;
        missed_before[i] = missed;
    }
    /* A picture ends the checks without an answer, so their recordings may be
     * incomplete. */
    unsigned force = mp_pause_shot_saving() || !mp_pause_models_enable;
    still_tick(paused, force ? failed | ((state.checked | state.checking) & ~passed) : failed);
    mp_pause_models_step(&state, paused, (unsigned) mp_camera_pause_focus(),
                         force, mp_pause_models_fade, passed, failed);
    for (unsigned i = 0; i < MP_PAUSE_SLOTS; ++i) {
        fading |= (unsigned) (state.frame[i] != 0) << i;
        was_fading |= (unsigned) (old.frame[i] != 0) << i;
    }
    if (state.checking != old.checking || state.evicted != old.evicted || state.preparing != old.preparing || state.full != old.full || fading != was_fading)
        OSReport("Pause models: checking %x, evicted %x, preparing %d, fading %x, full %x\n", state.checking, state.evicted, (int) state.preparing - 1, fading, state.full);
    if (paused && picture_due && picture && !(picture & ~state.full)) {
        picture_due = 0;
        mp_stadium_screen_retake();
    }
    unsigned request[4] = {paused, (unsigned) ((state.preparing | state.checking | state.checked | still.waiting) != 0) | (unsigned) (fading != 0) << 1, prepare_ticks, prepare_cost};
    budget = mp_platform_pause_pace(request);
    if (mp_pause_models_budget) budget = mp_pause_models_budget;
}

/* For a fighter out of view: are they to be drawn all the same, to prepare
 * the full model the big screen will show? (wide_fighter.c) */
int mp_pause_models_wanted(const Fighter* fp)
{
    unsigned slot = fp->player_id + (fp->x221F_b4 ? MP_PAUSE_PLAYERS : 0);
    if (!mp_performance_pause_models() || slot >= MP_PAUSE_SLOTS || !picture_due || !(picture & ~state.full & 1u << slot)) return 0;
    state.away |= 1u << slot;
    return 1;
}

void mp_pause_models_match_start(void)
{
    picture = picture_due = 0;
    state = (MPPauseModels) {0};
    memset(known, 0, sizeof(known));
}
static int is_known(const Model* m)
{
    for (unsigned i = 0; i < MODELS; ++i)
        if (!memcmp(&known[i], m, sizeof(*m))) return 1;
    return 0;
}

/* Roughly what a part costs the first time it is drawn; pause_pace.h measures
 * what that is in time. */
static unsigned part_cost(const HSD_DObj* dobj)
{
    unsigned cost = 0;
    if (dobj->mobj != NULL) {
        for (const HSD_TObj* tobj = dobj->mobj->tobj; tobj != NULL; tobj = tobj->next)
            if (tobj->imagedesc != NULL) cost += tobj->imagedesc->width * tobj->imagedesc->height / 5;
    }
    for (const HSD_PObj* pobj = dobj->pobj; pobj != NULL; pobj = pobj->next) cost += 500;
    return cost;
}

/* The model with Kirby's hat or Jigglypuff's, which are drawn on their own. */
static void display(Fighter* fp, HSD_JObj* jobj, MtxPtr vmtx, int pass)
{
    HSD_JObjDispAll(jobj, vmtx, HSD_GObj_80390EB8(pass), 0);
    if (ftData_UnkMtxFunc0[fp->kind] != NULL) ftData_UnkMtxFunc0[fp->kind](fp->gobj, pass, vmtx);
}
static const float* view_of(MtxPtr vmtx)
{
    return (const float*) (vmtx != NULL ? vmtx : HSD_CObjGetCurrent()->view_mtx);
}
/* The same, taken down to be recorded. */
static void display_taken(unsigned slot, Fighter* fp, HSD_JObj* jobj, MtxPtr vmtx, int pass)
{
    if (!mp_pause_still_enable) {
        display(fp, jobj, vmtx, pass);
        return;
    }
    mp_pause_still_take(&still, slot, pass);
    mp_gx_still(MP_STILL_RECORD, slot * PASSES + pass, still.serial[slot], view_of(vmtx));
    display(fp, jobj, vmtx, pass);
    mp_gx_still(MP_STILL_RECORD_END, slot * PASSES + pass, still.serial[slot], view_of(vmtx));
}
/* The full model from its record. 0: there is none. */
static int replay(unsigned slot, MtxPtr vmtx, int pass)
{
    if (!(still.ready >> slot & still.passes[slot] >> pass & 1)) return 0;
    mp_gx_still(MP_STILL_REPLAY, slot * PASSES + pass, still.serial[slot], view_of(vmtx));
    return 1;
}
/* Is there no low-poly model to fade from? */
static int one_model(const Fighter* fp)
{
    return fp->is_metal || fp->x2226_b5 || fp->x2227_b3 || fp->x5AC.xC[1] == NULL;
}

/* In place of drawing a fighter's solid model in render pass PASS: from its
 * record, or taking it down. 0 if it is to be drawn as always. */
int mp_pause_models_still(Fighter* fp, HSD_JObj* jobj, MtxPtr vmtx, int pass)
{
    unsigned slot = fp->player_id, phase;
    if (!mp_performance_pause_models() || slot >= MP_PAUSE_PLAYERS || pass < 0 || pass >= PASSES) return 0;
    if (fp->x221F_b4) slot += MP_PAUSE_PLAYERS;
    phase = mp_pause_models_phase(&state, slot);
    if (phase >= MP_PAUSE_OUT && replay(slot, vmtx, pass)) return 1;
    if (!(phase == MP_PAUSE_FULL && still.solid == slot + 1) && !(phase == MP_PAUSE_CHECK && one_model(fp))) return 0;
    display_taken(slot, fp, jobj, vmtx, pass);
    return 1;
}

/* After a fighter's solid model was drawn in render pass PASS, with the same
 * arguments: whatever its other model is due in this frame. */
void mp_pause_models_draw(Fighter* fp, HSD_JObj* jobj, MtxPtr vmtx, int pass)
{
    static HSD_DObj* parts[MAX_PARTS];
    static u8 was_hidden[MAX_PARTS], wanted[MAX_PARTS];
    unsigned slot = fp->player_id, count = 0, phase;
    int fades;
    if (!mp_performance_pause_models() || slot >= MP_PAUSE_PLAYERS || pass < 0 || pass >= PASSES) return;
    if (fp->x221F_b4) slot += MP_PAUSE_PLAYERS;
    state.seen |= 1u << slot;
    phase = mp_pause_models_phase(&state, slot);
    if (phase == MP_PAUSE_FULL || mp_pause_shot_saving()) return; /* a picture has full models at once */
    if (one_model(fp)) {
        state.drawn |= 1u << slot; /* there is nothing to check */
        return;
    }

    Model model;
    memset(&model, 0, sizeof(model));
    model.joint = fp->x108_costume_joint;
    model.kind = fp->kind;
    model.costume = fp->x619_costume_id;
    const DObjList* lists[2] = {&fp->dobj_list, NULL};
    if (fp->kind == Ft_Kind_Kirby && fp->u.kb.hat.x14.data != NULL) {
        lists[1] = &fp->u.kb.hat.x14;
        model.hat_kind = fp->u.kb.hat.kind;
    } else if (fp->kind == Ft_Kind_Purin && fp->u.pr.x223C != NULL) {
        lists[1] = &fp->u.pr.x2240;
    }
    model.hat = lists[1] != NULL;
    int familiar = is_known(&model);
    if (!familiar) state.unknown |= 1u << slot;
    /* A fading model comes after the cut-out parts of the solid one, as its
     * depth would hide those. Its see-through parts go with the solid model. */
    fades = phase == MP_PAUSE_IN || phase == MP_PAUSE_OUT;
    if (phase == MP_PAUSE_LOW || (fades && pass != 1)) return;
    for (unsigned l = 0; l < 2; ++l) {
        if (lists[l] == NULL) continue;
        if (count + lists[l]->count > MAX_PARTS) return;
        for (unsigned i = 0; i < lists[l]->count; ++i)
            if (lists[l]->data[i] != NULL) parts[count++] = lists[l]->data[i];
    }

    for (unsigned i = 0; i < count; ++i) was_hidden[i] = parts[i]->flags & DOBJ_HIDDEN;
    int solid = phase != MP_PAUSE_OUT, other = !solid; /* model sets: 0 full, 1 low poly */
    ftParts_800750C8(fp, solid, 0);
    ftParts_800750C8(fp, other, 1);
    /* Parts of the other model alone; both models can share some. The first
     * pass decides which are prepared in this frame, for all passes. */
    unsigned charged = 0, start = mp_platform_ticks(), share = familiar && !(state.evicted >> slot & 1) ? KNOWN_SHARE : 1;
    for (unsigned i = 0; i < count; ++i) {
        wanted[i] = was_hidden[i] && !(parts[i]->flags & DOBJ_HIDDEN);
        if (!wanted[i] || phase != MP_PAUSE_PREPARE) continue;
        unsigned part = counted[pass]++;
        if (pass == 0 && part >= state.part && part < state.next) {
            unsigned cost = part_cost(parts[i]) / share;
            if (spent != 0 && spent + cost > budget) {
                mp_pause_models_parts(&state, part);
            } else {
                spent += cost;
                charged += cost;
            }
        }
        wanted[i] = part >= state.part && part < state.next;
    }
    /* A check is of the whole model, as that is what is recorded. */
    for (unsigned i = 0; i < count; ++i)
        if (!wanted[i] && phase != MP_PAUSE_CHECK) parts[i]->flags |= DOBJ_HIDDEN;
    if (phase == MP_PAUSE_CHECK) {
        mp_gx_ghost(MP_DRAW_GHOST_PREPARE | MP_DRAW_GHOST_CHECK | slot << MP_DRAW_GHOST_CHECK_SLOT, 0);
        display_taken(slot, fp, jobj, vmtx, pass);
        mp_gx_ghost(0, 0);
        last_check[slot] = ++checks_drawn;
        state.drawn |= 1u << slot;
    } else if (phase == MP_PAUSE_PREPARE) {
        mp_gx_ghost(MP_DRAW_GHOST_PREPARE, 0);
        /* Twice: the first draw records a part's vertices, and only the next
         * one makes the copy the GPU reads (geometry_id in gx.c). */
        display(fp, jobj, vmtx, pass);
        display(fp, jobj, vmtx, pass);
        mp_gx_ghost(0, charged);
        prepare_ticks += mp_platform_ticks() - start;
        prepare_cost += charged;
        if (pass == PASSES - 1 && state.next == MP_PAUSE_PARTS_DONE && share == 1)
            known[known_next++ % MODELS] = model;
    } else {
        for (int color = 0; color < 2; ++color) {
            mp_gx_ghost(color ? MP_DRAW_GHOST_FADE | mp_pause_models_opacity(&state, slot) << 24 : MP_DRAW_GHOST_DEPTH, 0);
            for (int i = 0; i < 2; ++i)
                if (other || !replay(slot, vmtx, i)) display(fp, jobj, vmtx, i);
        }
        mp_gx_ghost(0, 0);
    }
    ftParts_800750C8(fp, other, 0);
    ftParts_800750C8(fp, solid, 1);
    for (unsigned i = 0; i < count; ++i) {
        if (was_hidden[i]) parts[i]->flags |= DOBJ_HIDDEN;
        else parts[i]->flags &= ~DOBJ_HIDDEN;
    }
}
