/* Pokemon Stadium's models, drawn in fewer pieces.
 *
 * What the stage costs follows its number of draws, not of polygons, and its
 * models come in many tiny pieces. Two things are done about that:
 *
 *  - Pieces of one joint that share a material and the vertex arrays become
 *    one display list, once, when a model is created. The same triangles are
 *    drawn with the same state. Animated and translucent pieces stay apart.
 *  - While two terrains are on the stage at once, small details are left out:
 *    of the old terrain, which is squashed flat by then, and of the new one
 *    until it has risen halfway.
 *
 * Only DObj flags and display lists change, which nothing but drawing reads.
 * Joints, collision, animation and random numbers stay the game's own, so
 * consoles that play the same match stay in step.
 *
 * Call sites: grpstadium.c in tools/engine_overlays.py.
 * Tests: tools/test_stadium_models.py. */
#ifndef MP_STADIUM_MODELS_TEST
#include "native.h"
#include <dolphin/gx.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/pobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <string.h>
#endif

/* Our own mark in DObj.flags: a small detail (the engine uses bits 0-3). */
enum { DOBJ_DETAIL = 1 << 16 };
/* A detail fits in a box of this size, in the stage's units. */
#define DETAIL_SIZE 12.0F
enum { MAX_PIECES = 128 }; /* per joint; the most there are is 104 */

/* Joined lists, per model. The arena is made of models 1 and 2, which stay
 * for the whole match. Of the terrains, 5 (the default) alternates with one
 * of the others, so those can share a buffer. */
static unsigned char arena_lists[2][16 * 1024] __attribute__((aligned(32)));
static unsigned char default_lists[8 * 1024] __attribute__((aligned(32)));
static unsigned char terrain_lists[24 * 1024] __attribute__((aligned(32)));

typedef struct StadiumLists {
    unsigned char* data;
    unsigned size, used;
} StadiumLists;

static StadiumLists lists_for(int model)
{
    switch (model) {
    case 1:
    case 2:
        return (StadiumLists) { arena_lists[model - 1],
                                sizeof(arena_lists[0]), 0 };
    case 5:
        return (StadiumLists) { default_lists, sizeof(default_lists), 0 };
    case 3: /* fire */
    case 4: /* grass */
    case 6: /* rock */
    case 9: /* water */
        return (StadiumLists) { terrain_lists, sizeof(terrain_lists), 0 };
    default: /* water's two small parts, created together with it */
        return (StadiumLists) { NULL, 0, 0 };
    }
}

static int has_dobjs(HSD_JObj* jobj)
{
    return !(jobj->flags & (JOBJ_PTCL | JOBJ_SPLINE));
}

static HSD_JObj* jobj_children(HSD_JObj* jobj)
{
    return jobj->flags & JOBJ_INSTANCE ? NULL : jobj->child;
}

static int same_bytes(const void* a, const void* b, unsigned size)
{
    return a == b || (a != NULL && b != NULL && !memcmp(a, b, size));
}

static int same_textures(HSD_TObj* a, HSD_TObj* b)
{
    for (; a != NULL && b != NULL; a = a->next, b = b->next) {
        if (a->id != b->id || a->src != b->src || a->flags != b->flags ||
            memcmp(&a->rotate, &b->rotate, sizeof(a->rotate)) ||
            memcmp(&a->scale, &b->scale, sizeof(a->scale)) ||
            memcmp(&a->translate, &b->translate, sizeof(a->translate)) ||
            a->wrap_s != b->wrap_s || a->wrap_t != b->wrap_t ||
            a->repeat_s != b->repeat_s || a->repeat_t != b->repeat_t ||
            a->blending != b->blending || a->magFilt != b->magFilt ||
            !same_bytes(a->imagedesc, b->imagedesc, sizeof(*a->imagedesc)) ||
            !same_bytes(a->lod, b->lod, sizeof(*a->lod)) ||
            !same_bytes(a->tev, b->tev, sizeof(*a->tev)))
        {
            return 0;
        }
        if (a->tlut != b->tlut &&
            (a->tlut == NULL || b->tlut == NULL ||
             a->tlut->lut != b->tlut->lut || a->tlut->fmt != b->tlut->fmt ||
             a->tlut->n_entries != b->tlut->n_entries))
        {
            return 0;
        }
    }
    return a == b;
}

static int same_vertices(const HSD_VtxDescList* a, const HSD_VtxDescList* b)
{
    for (; a != b; a++, b++) {
        if (a->attr != b->attr) {
            return 0;
        }
        if (a->attr == GX_VA_NULL) {
            break;
        }
        if (a->attr_type != b->attr_type || a->comp_cnt != b->comp_cnt ||
            a->comp_type != b->comp_type || a->frac != b->frac ||
            a->stride != b->stride || a->vertex != b->vertex)
        {
            return 0;
        }
    }
    return 1;
}

/* May this piece be drawn earlier or later than the model has it? */
static int can_join(HSD_DObj* dobj)
{
    HSD_MObj* mobj = dobj->mobj;
    HSD_PObj* pobj = dobj->pobj;
    HSD_TObj* tobj;
    if (dobj->flags & DOBJ_HIDDEN || dobj->aobj != NULL || mobj == NULL ||
        mobj->aobj != NULL || mobj->pe != NULL || mobj->mat == NULL ||
        mobj->rendermode &
            (RENDER_XLU | RENDER_NO_ZUPDATE | RENDER_ZMODE_ALWAYS) ||
        pobj == NULL || pobj->next != NULL || pobj->u.jobj != NULL ||
        pobj_type(pobj) != POBJ_SKIN)
    {
        return 0;
    }
    for (tobj = mobj->tobj; tobj != NULL; tobj = tobj->next) {
        if (tobj->aobj != NULL) {
            return 0;
        }
    }
    return 1;
}

static int same_state(HSD_DObj* a, HSD_DObj* b)
{
    return (a->flags | DOBJ_DETAIL) == (b->flags | DOBJ_DETAIL) &&
           a->mobj->rendermode == b->mobj->rendermode &&
           same_bytes(a->mobj->mat, b->mobj->mat, sizeof(*a->mobj->mat)) &&
           a->pobj->flags == b->pobj->flags &&
           same_vertices(a->pobj->verts, b->pobj->verts) &&
           same_textures(a->mobj->tobj, b->mobj->tobj);
}

/* Bytes that one attribute takes in a display list; -1: not used here. */
static int list_bytes(const HSD_VtxDescList* v)
{
    switch (v->attr_type) {
    case GX_NONE:
        return 0;
    case GX_INDEX8:
        return 1;
    case GX_INDEX16:
        return 2;
    default: /* direct: a matrix index */
        return v->attr < GX_VA_POS ? 1 : -1;
    }
}

/* Is every vertex of this piece within a box of DETAIL_SIZE? */
static int is_detail(HSD_PObj* pobj)
{
    const HSD_VtxDescList *v, *position = NULL;
    const unsigned char* p = pobj->display;
    const unsigned char* end = p + pobj->n_display * 32;
    int bytes = 0, offset = 0, any = 0, i;
    float low[3], high[3], scale;

    for (v = pobj->verts; v->attr != GX_VA_NULL; v++) {
        int n = list_bytes(v);
        if (n < 0) {
            return 0;
        }
        if (v->attr == GX_VA_POS && v->attr_type != GX_NONE) {
            position = v;
            offset = bytes;
        }
        bytes += n;
    }
    if (position == NULL || position->comp_cnt != GX_POS_XYZ ||
        (position->comp_type != GX_S16 && position->comp_type != GX_F32))
    {
        return 0;
    }
    scale = position->comp_type == GX_F32 ? 1.0F
                                          : 1.0F / (1 << position->frac);
    while (end - p >= 3 && *p != 0) {
        int n = p[1] << 8 | p[2];
        p += 3;
        if (end - p < n * bytes) {
            return 0;
        }
        for (; n > 0; n--, p += bytes) {
            unsigned index = position->attr_type == GX_INDEX8
                                 ? p[offset]
                                 : p[offset] << 8 | p[offset + 1];
            const char* at =
                (const char*) position->vertex + index * position->stride;
            for (i = 0; i < 3; i++) {
                float x = position->comp_type == GX_F32
                              ? ((const float*) at)[i]
                              : ((const short*) at)[i] * scale;
                if (!any || x < low[i]) {
                    low[i] = x;
                }
                if (!any || x > high[i]) {
                    high[i] = x;
                }
                if (high[i] - low[i] > DETAIL_SIZE) {
                    return 0;
                }
            }
            any = 1;
        }
    }
    return any;
}

static int add_list(StadiumLists* lists, HSD_PObj* pobj)
{
    unsigned size = pobj->n_display * 32;
    if (lists->size - lists->used < size) {
        return 0;
    }
    /* Whole lists, with the zeros at their end: those are no-ops. */
    memcpy(lists->data + lists->used, pobj->display, size);
    lists->used += size;
    return 1;
}

/* Join the pieces of one joint. FIRST: how many the model has before it. */
static int join_pieces(int model, HSD_DObj* dobj, int first,
                       StadiumLists* lists)
{
    HSD_DObj* pieces[MAX_PIECES];
    int count = 0, i, j;
    for (; dobj != NULL; dobj = dobj->next, first++) {
        if (!(dobj->flags & DOBJ_HIDDEN) && dobj->pobj != NULL &&
            dobj->pobj->next == NULL &&
            pobj_type(dobj->pobj) == POBJ_SKIN &&
            is_detail(dobj->pobj))
        {
            dobj->flags |= DOBJ_DETAIL;
        }
        /* Water's seventh piece lies in the plane of the one before it, so
         * their order shows. No other joined piece overlaps like that. */
        if (count < MAX_PIECES && can_join(dobj) &&
            !(model == 9 && first == 6))
        {
            pieces[count++] = dobj;
        }
    }
    for (i = 0; i < count; i++) {
        unsigned start = lists->used;
        int joined = 0;
        if (pieces[i] == NULL) {
            continue;
        }
        for (j = i + 1; j < count; j++) {
            if (pieces[j] == NULL || !same_state(pieces[i], pieces[j])) {
                continue;
            }
            if (!joined && !add_list(lists, pieces[i]->pobj)) {
                break;
            }
            joined = 1;
            if (!add_list(lists, pieces[j]->pobj)) {
                break;
            }
            if (!(pieces[j]->flags & DOBJ_DETAIL)) {
                pieces[i]->flags &= ~DOBJ_DETAIL;
            }
            /* No longer a detail of its own: it must never show again. */
            pieces[j]->flags =
                (pieces[j]->flags & ~DOBJ_DETAIL) | DOBJ_HIDDEN;
            pieces[j] = NULL;
        }
        if (joined) {
            pieces[i]->pobj->display = lists->data + start;
            pieces[i]->pobj->n_display = (lists->used - start) / 32;
        }
    }
    return first;
}

static int join_joints(int model, HSD_JObj* jobj, int first,
                       StadiumLists* lists)
{
    for (; jobj != NULL; jobj = jobj->next) {
        if (has_dobjs(jobj)) {
            first = join_pieces(model, jobj->u.dobj, first, lists);
        }
        first = join_joints(model, jobj_children(jobj), first, lists);
    }
    return first;
}

static void show_details(HSD_JObj* jobj, int show)
{
    HSD_DObj* dobj;
    for (; jobj != NULL; jobj = jobj->next) {
        for (dobj = has_dobjs(jobj) ? jobj->u.dobj : NULL; dobj != NULL;
             dobj = dobj->next)
        {
            if (dobj->flags & DOBJ_DETAIL) {
                dobj->flags = show ? dobj->flags & ~DOBJ_HIDDEN
                                   : dobj->flags | DOBJ_HIDDEN;
            }
        }
        show_details(jobj_children(jobj), show);
    }
}

/* A model was created, with its animations. */
void mp_stadium_model_created(int model, HSD_JObj* root)
{
    StadiumLists lists = lists_for(model);
    if (lists.data == NULL || root == NULL) {
        return;
    }
    join_joints(model, root, 0, &lists);
    if (lists.used != 0) {
        mp_gx_cache_range(lists.data, lists.used, 1);
    }
}

/* Each game step with two terrains on the stage. RISEN: the new one has
 * reached half its height. */
void mp_stadium_models_change(HSD_JObj* old_terrain, HSD_JObj* new_terrain,
                              int risen)
{
    show_details(old_terrain, 0);
    show_details(new_terrain, risen);
}
