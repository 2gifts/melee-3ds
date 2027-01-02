/* Fighters in the widescreen margins.
 *
 * Melee draws a fighter only while its 4:3 view finds them on screen, or
 * within a margin of world units past the edge (ftLib_80086A8C). With the
 * camera far out that margin is narrower than what the 5:3 view adds, so a
 * fighter would vanish before reaching the edge of the picture.
 *
 * That test also decides the magnifier and off-screen damage, which stay 4:3
 * as on the GameCube. So it is left alone, and a fighter it rejects gets a
 * second test against the widened view that only decides the drawing.
 *
 * Drawing sets up joint matrices, and gameplay reads some of them directly.
 * Wide or 4:3 is each console's own choice, so a fighter drawn only because
 * of it gets every joint put back: the simulation goes on as if they had not
 * been drawn, which keeps matches between consoles in step.
 *
 * Call sites: ftdrawcommon.c in tools/engine_overlays.py.
 * Tests: tools/test_wide_fighter.py. */
#ifndef MP_WIDE_FIGHTER_TEST
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <melee/cm/camera.h>
#include <melee/ft/fighter.h>
#include <melee/ft/types.h>
#include <string.h>
#endif

extern int mp_pause_models_wanted(const Fighter* fp);
extern unsigned mp_display_expanded;
float mp_display_camera_aspect(HSD_CObj* cobj);

#define MARGIN 15   /* ftLib_80086A8C's */
#define MAX_JOINTS 256

typedef struct {
    HSD_JObj* jobj;
    u32 flags;
    Quaternion rotate;
    Vec3 scale, translate;
    Mtx mtx;
    Vec3* scl;
    Vec3 scl_value;
} SavedJoint;

static SavedJoint saved[MAX_JOINTS];
static int saved_count;

/* The game's own margin test, with the aspect the picture really has. Only
 * called after ftLib_80086A8C said no, so the current camera is the world's. */
static int in_wide_view(CmSubject* subject)
{
    HSD_CObj* cobj = HSD_CObjGetCurrent();
    float aspect;
    int visible;
    if (!mp_display_expanded || cobj == NULL || HSD_CObjGetProjectionType(cobj) != PROJ_PERSPECTIVE) {
        return 0;
    }
    aspect = cobj->projection_param.perspective.aspect;
    cobj->projection_param.perspective.aspect = mp_display_camera_aspect(cobj);
    visible = Camera_80030CFC(subject, MARGIN);
    cobj->projection_param.perspective.aspect = aspect;
    return visible;
}

/* 0 if there is no room for all of them. */
static int save_tree(HSD_JObj* jobj)
{
    for (; jobj != NULL; jobj = jobj->next) {
        SavedJoint* s;
        if (saved_count == MAX_JOINTS) {
            return 0;
        }
        s = &saved[saved_count++];
        s->jobj = jobj;
        s->flags = jobj->flags;
        s->rotate = jobj->rotate;
        s->scale = jobj->scale;
        s->translate = jobj->translate;
        memcpy(s->mtx, jobj->mtx, sizeof(Mtx));
        s->scl = jobj->scl;
        if (jobj->scl != NULL) {
            s->scl_value = *jobj->scl;
        }
        /* An instance's child belongs to another part of the tree. */
        if (!(jobj->flags & JOBJ_INSTANCE) && !save_tree(jobj->child)) {
            return 0;
        }
    }
    return 1;
}

/* The copied hat, or Jigglypuff's: joints of their own, drawn with the fighter. */
static HSD_JObj* hat(Fighter* fp)
{
    switch (fp->kind) {
    case Ft_Kind_Kirby:
        return fp->u.kb.hat.jobj;
    case Ft_Kind_Purin:
        return fp->u.pr.x223C;
    default:
        return NULL;
    }
}

/* For a fighter ftLib_80086A8C rejected: should they be drawn anyway? If so,
 * mp_wide_fighter_end must follow the drawing. */
bool mp_wide_fighter_begin(HSD_GObj* gobj)
{
    Fighter* fp = gobj->user_data;
    /* Nobody sees them there, but it prepares their full model (pause_models.c). */
    if (!in_wide_view(fp->x890_cameraBox) && !mp_pause_models_wanted(fp)) {
        return false;
    }
    saved_count = 0;
    return save_tree(gobj->hsd_obj) && save_tree(fp->x20A0_accessory) && save_tree(hat(fp));
}

void mp_wide_fighter_end(void)
{
    int i;
    for (i = 0; i < saved_count; i++) {
        const SavedJoint* s = &saved[i];
        HSD_JObj* jobj = s->jobj;
        jobj->flags = s->flags;
        jobj->rotate = s->rotate;
        jobj->scale = s->scale;
        jobj->translate = s->translate;
        memcpy(jobj->mtx, s->mtx, sizeof(Mtx));
        /* The matrix setup owns scl and may have allocated or freed it. Then
         * the joint was dirty, and is again: scl is made again with it. */
        if (s->scl != NULL && jobj->scl == s->scl) {
            *jobj->scl = s->scl_value;
        }
    }
    saved_count = 0;
}
