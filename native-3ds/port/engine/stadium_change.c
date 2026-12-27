/* Pokemon Stadium's changes of terrain, with two terrains on the stage.
 *
 * The old terrain is squashed flat, and lies there while the new one rises
 * through it. All that can be seen of it by then is what it looks like from
 * above. So that is what is drawn: a picture of it, on one flat shape.
 *
 *  - The normal floor's picture is taken once, before the fight begins. The
 *    floor returns after each terrain, so it is used again and again. Its two
 *    platforms are no part of it: they stay models, as they can be stood on.
 *  - A terrain's picture is taken soon after it has risen.
 *  - When the normal floor rises, it is its picture that rises.
 *
 * A picture is drawn by the GPU, in the way of the big screen's text: into
 * the frame, before anything else, and copied from there. It comes in two
 * halves, taken in different frames, because one would be too coarse and to
 * spread the cost. A model without its picture is drawn as always.
 *
 * Nothing but drawing changes. A model is squashed for its picture and put
 * back before the next game step, so consoles that play the same match stay
 * in step.
 *
 * Call sites: grpstadium.c and grdisplay.c in tools/engine_overlays.py.
 * Tests: tools/test_stadium_change.py. */
#ifndef MP_STADIUM_CHANGE_TEST
#include "native.h"
#include <string.h>
#include <dolphin/gx.h>
#include <melee/gr/grdisplay.h>
#include <melee/gr/ground.h>
#include <melee/gr/types.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/fog.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/lobj.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/wobj.h>
#endif

/* The stage's models. Water has two more, which stand and go with it. */
enum { FIRE = 3, FLOOR = 5, WATER = 9, WATER_MORE = 7, WATER_LAST = 8 };
/* The stage's states (grStadium_801D4548). LOADING and the next two still
 * have the old terrain standing. */
enum { STANDING = 0, LOADING = 1, SINKING = 4, RISING = 5 };

/* What the last game step left. LYING counts the steps the old terrain has
 * been flat, while SINKING. */
static int state, from, to, lying;

enum { FLOOR_PICTURE, TERRAIN_PICTURE, PICTURES };
/* Drawn frames before a picture's first half, and between the halves. */
enum { FLOOR_WAIT = 20, TERRAIN_WAIT = 10 };
static struct {
    int halves; /* taken; both make it ready */
    int frames; /* drawn since it could be taken */
} pictures[PICTURES];

typedef enum StadiumPart { DRAW_MODEL, DRAW_PICTURE, DRAW_NOTHING } StadiumPart;

static int flat(void)
{
    return state == RISING || (state == SINKING && lying > 0);
}

int mp_stadium_changing(void)
{
    return state == SINKING || state == RISING;
}

/* Fire's flames cannot burn on the picture. */
int mp_stadium_fire_flat(void)
{
    return from == FIRE && flat();
}

static int with_water(int model)
{
    return model == WATER_MORE || model == WATER_LAST;
}

/* How to draw a terrain's model in this frame. */
static StadiumPart part_for(int model)
{
    int leaves = model == from || (from == WATER && with_water(model));
    int floor_rises = state == RISING && to == FLOOR && model == FLOOR;
    int picture = model == FLOOR ? FLOOR_PICTURE : TERRAIN_PICTURE;
    if (!flat() || !(leaves || floor_rises) || pictures[picture].halves < 2) {
        return DRAW_MODEL;
    }
    return with_water(model) ? DRAW_NOTHING : DRAW_PICTURE;
}

/* The one terrain on the stage; 0 while there are two. */
static int standing(void)
{
    return state == STANDING ? to : state >= LOADING && state <= SINKING ? from : 0;
}

/* Each drawn frame: the picture to take a half of, or -1. */
static int picture_due(void)
{
    int model = standing();
    int picture = model == FLOOR ? FLOOR_PICTURE : TERRAIN_PICTURE;
    int wait = picture == FLOOR_PICTURE ? FLOOR_WAIT : TERRAIN_WAIT;
    if (model == FLOOR) {
        /* The next terrain needs its own. */
        pictures[TERRAIN_PICTURE].halves = pictures[TERRAIN_PICTURE].frames = 0;
    }
    if (model == 0 || flat() || pictures[picture].halves == 2) {
        return -1;
    }
    if (++pictures[picture].frames < wait) {
        return -1;
    }
    pictures[picture].frames = 0;
    return picture;
}

/* A match begins: the stage's own model has been created. */
void mp_stadium_change_begin(void)
{
    int i;
    for (i = 0; i < PICTURES; i++) {
        pictures[i].halves = pictures[i].frames = 0;
    }
    state = STANDING;
    from = to = FLOOR;
    lying = 0;
}

#ifndef MP_STADIUM_CHANGE_TEST
/* The arena's opening is 140 x 100 units. In each half's picture, right is
 * towards the player and up is to the right of the stage. */
enum { WIDTH = 320, HEIGHT = 240 };
#define HALF_X 70.0F
#define HALF_Z 50.0F
#define FLAT 0.05F  /* the height of a flat terrain, and just above it */
static u8 images[PICTURES][2][WIDTH * HEIGHT * 2] __attribute__((aligned(32)));

static HSD_GObj* terrain; /* the old one, or the only one */

/* Our own mark in DObj.flags (bit 16 is stadium_models.c's). */
enum { DOBJ_LEFT_OUT = 1 << 17 };

/* Each game step. COUNT is the state's own counter. */
void mp_stadium_change_step(int new_state, int old_model, int new_model,
                            int count, HSD_GObj* old_terrain)
{
    state = new_state;
    from = old_model;
    to = new_model;
    lying = count;
    terrain = old_terrain;
}

/* Leave out a model's pieces, or put them back. A floor keeps its platforms,
 * the pieces of every joint but the first. */
static int leave_out(HSD_JObj* jobj, int joint, int floor, int hide)
{
    HSD_DObj* dobj;
    for (; jobj != NULL; jobj = jobj->next) {
        if (!(jobj->flags & (JOBJ_PTCL | JOBJ_SPLINE)) &&
            jobj->u.dobj != NULL && (joint++ == 0 || !floor))
        {
            for (dobj = jobj->u.dobj; dobj != NULL; dobj = dobj->next) {
                if (!hide) {
                    if (dobj->flags & DOBJ_LEFT_OUT) {
                        dobj->flags &= ~(DOBJ_HIDDEN | DOBJ_LEFT_OUT);
                    }
                } else if (!(dobj->flags & DOBJ_HIDDEN)) {
                    dobj->flags |= DOBJ_HIDDEN | DOBJ_LEFT_OUT;
                }
            }
        }
        if (!(jobj->flags & JOBJ_INSTANCE)) {
            joint = leave_out(jobj->child, joint, floor, hide);
        }
    }
    return joint;
}

static void take_picture(int picture, int half)
{
    static HSD_WObjDesc eye, interest;
    static HSD_CObjDesc view;
    static Vec3 up = { 1.0F, 0.0F, 0.0F };
    HSD_JObj* roots[3];
    float heights[3];
    HSD_CObj* camera;
    int count = 0, i, pass;

    roots[count++] = GET_JOBJ(terrain);
    for (i = WATER_MORE; standing() == WATER && i <= WATER_LAST; i++) {
        HSD_GObj* more = (HSD_GObj*) Ground_GetMapGObj(i);
        if (more != NULL && more->hsd_obj != NULL) {
            roots[count++] = GET_JOBJ(more);
        }
    }

    /* Both halves have the same view, only cut differently, so that the light
     * is the same in both. It begins below the normal floor's platforms, and
     * above all there is of a terrain. */
    interest.pos.y = roots[0]->translate.y;
    eye.pos.y = interest.pos.y + (picture == FLOOR_PICTURE ? 100.8F : 150.0F);
    view.ortho.flags = 1; /* has an up vector */
    view.ortho.projection_type = PROJ_ORTHO;
    view.ortho.viewport.xmax = view.ortho.scissor.right = 640;
    view.ortho.viewport.ymax = view.ortho.scissor.bottom = 480;
    view.ortho.eyepos = &eye;
    view.ortho.interest = &interest;
    view.ortho.up_vector = &up;
    view.ortho.nnear = 100.0F;
    view.ortho.ffar = 200.0F;
    view.ortho.top = half ? HALF_X : 0.0F;
    view.ortho.bottom = half ? 0.0F : -HALF_X;
    view.ortho.left = -HALF_Z;
    view.ortho.right = HALF_Z;

    /* As flat as it will be, for the light to fall on it as it will then. */
    for (i = 0; i < count; i++) {
        heights[i] = HSD_JObjGetScaleY(roots[i]);
        HSD_JObjSetScaleY(roots[i], heights[i] * FLAT);
    }
    camera = HSD_CObjLoadDesc(&view);
    if (HSD_CObjSetCurrent(camera)) {
        HSD_SetEraseColor(0, 0, 0, 255);
        HSD_CObjEraseScreen(camera, 1, 0, 1);
        HSD_FogSet(NULL);
        HSD_LObjSetupInit(camera);
        for (pass = 0; pass < 3; pass++) {
            HSD_StateInvalidate(-1);
            for (i = 0; i < count; i++) {
                HSD_JObjDispAll(roots[i], NULL, HSD_GObj_80390EB8(pass), 0);
            }
        }
        HSD_CObjEndCurrent();
    }
    GXSetTexCopySrc(0, 0, 640, 480);
    GXSetTexCopyDst(WIDTH, HEIGHT, GX_TF_RGB565, GX_FALSE);
    /* The copy clears the frame behind it, but only the depth and colours
     * that can be written; the last piece may have turned that off. */
    HSD_StateSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GXSetColorUpdate(GX_TRUE);
    GXCopyTex(images[picture][half], GX_TRUE);
    GXPixModeSync();
    GXInvalidateTexAll();
    HSD_StateInvalidate(-1);
    hsdDelete(camera);
    for (i = 0; i < count; i++) {
        HSD_JObjSetScaleY(roots[i], heights[i]);
    }
}

/* Each drawn frame, before anything is drawn. */
void mp_stadium_change_frame(void)
{
    int picture;
    if (terrain == NULL || terrain->hsd_obj == NULL) {
        return;
    }
    picture = picture_due();
    if (picture >= 0) {
        take_picture(picture, pictures[picture].halves);
        pictures[picture].halves++;
    }
}

static void draw_picture(int picture, float y, float size)
{
    static const signed char outline[6][2] = { { 0, -50 }, { 50, -50 },
                                               { 70, -30 }, { 70, 30 },
                                               { 50, 50 },  { 0, 50 } };
    int half, i;
    for (half = 0; half < 2; half++) {
        GXTexObj image;
        GXInitTexObj(&image, images[picture][half], WIDTH, HEIGHT,
                     GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
        GXLoadTexObj(&image, GX_TEXMAP0);
        GXBegin(GX_TRIANGLEFAN, GX_VTXFMT0, 6);
        for (i = 0; i < 6; i++) {
            float x = half ? outline[i][0] : -outline[i][0];
            float z = outline[i][1];
            GXPosition3f32(x * size, y, z * size);
            GXColor4u8(255, 255, 255, 255);
            GXTexCoord2f32((z + HALF_Z) / (2 * HALF_Z),
                           ((half ? HALF_X : 0.0F) - x) / HALF_X);
        }
        GXEnd();
    }
}

enum { NO_PICTURE, WHOLE_PICTURE, KEEP_PICTURES };
static int drawing; /* what mp_stadium_change_draw does for this model */

/* While grdisplay.c draws a model, just before the model itself. */
void mp_stadium_change_draw(HSD_GObj* gobj, int pass)
{
    Mtx view;
    float y;
    int i, what = drawing;
    if (what == NO_PICTURE || pass != 0) {
        return;
    }
    drawing = NO_PICTURE;
    y = GET_JOBJ(gobj)->translate.y + FLAT;
    HSD_StateInitDirect(GX_VTXFMT0, 2);
    HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), view);
    GXLoadPosMtxImm(view, GX_PNMTX0);
    GXSetCullMode(GX_CULL_NONE);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetNumTevStages(1);
    GXSetTevDirect(GX_TEVSTAGE0);
    GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    if (what == WHOLE_PICTURE) {
        int floor = ((Ground*) gobj->user_data)->map_id == FLOOR;
        draw_picture(floor ? FLOOR_PICTURE : TERRAIN_PICTURE, y, 1.0F);
    } else {
        for (i = 0; i < PICTURES; i++) {
            if (pictures[i].halves == 2) {
                draw_picture(i, y, 0.0F);
            }
        }
    }
    HSD_ClearVtxDesc();
    HSD_StateInvalidate(-1);
}

/* Draws each of the stage's models, in place of grDisplay_801C5DB0. */
void mp_stadium_change_display(HSD_GObj* gobj, int pass)
{
    static unsigned drawn;
    int model = ((Ground*) gobj->user_data)->map_id;
    StadiumPart part = part_for(model);
    if (part == DRAW_NOTHING) {
        return;
    }
    if (part == DRAW_PICTURE) {
        drawing = WHOLE_PICTURE;
        leave_out(GET_JOBJ(gobj), 0, model == FLOOR, 1);
    } else if (gobj == terrain && pass == 0 && (++drawn & 15) == 0) {
        /* The renderer keeps a copy of the frame for as long as it is used.
         * Now and then the pictures are drawn without any area. */
        drawing = KEEP_PICTURES;
    }
    grDisplay_801C5DB0(gobj, pass);
    drawing = NO_PICTURE;
    if (part == DRAW_PICTURE) {
        leave_out(GET_JOBJ(gobj), 0, model == FLOOR, 0);
    }
}
#endif
