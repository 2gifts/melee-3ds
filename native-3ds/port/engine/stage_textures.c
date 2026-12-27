/* Pokemon Stadium's next terrain, announced to the renderer.
 *
 * A transformation loads its archive, then plays its warning on the big
 * screen and sinks the old terrain: eight seconds pass before the new terrain
 * is first drawn. Its textures are listed here at the start of that time, so
 * the renderer can convert them in the background (port/3ds/texture_warm.h)
 * instead of all in the frame that first draws them.
 *
 * This only reads the archive. The game's state and its random numbers are
 * untouched, so consoles that do and do not prepare textures stay in step.
 *
 * Call site: grpstadium.c in tools/engine_overlays.py.
 * Tests: tools/test_texture_warm.py. */
#ifndef MP_STAGE_TEXTURES_TEST
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <melee/gr/grdatfiles.h>
#include <melee/gr/types.h>
#endif

/* Draws by the world camera carry this in their wrap mode (gx.c, resolve_draw):
 * the renderer gives those textures a mip chain. */
#define WORLD_CAMERA (1u << 13)

extern void mp_gx_texture_warm(const u32 request[10]);

static void warm_material(const HSD_MObjDesc* mobj, unsigned* first)
{
    const HSD_TObjDesc* tobj = mobj != NULL ? mobj->texdesc : NULL;
    for (; tobj != NULL; tobj = tobj->next) {
        const HSD_ImageDesc* image = tobj->imagedesc;
        const HSD_TlutDesc* tlut = tobj->tlutdesc;
        u32 request[10] = { 0 };
        int indexed;
        if (image == NULL || image->image_ptr == NULL || image->mipmap) {
            continue;
        }
        indexed = image->format >= GX_TF_C4 && image->format <= GX_TF_C14X2;
        if (indexed && tlut == NULL) {
            continue;
        }
        request[0] = (u32) image->image_ptr;
        request[1] = image->width;
        request[2] = image->height;
        request[3] = image->format;
        if (indexed) {
            request[4] = (u32) tlut->lut;
            request[5] = tlut->fmt;
            request[6] = tlut->n_entries;
        }
        request[7] = tobj->wrap_s;
        request[8] = tobj->wrap_t | WORLD_CAMERA;
        request[9] = *first;
        *first = 0;
        mp_gx_texture_warm(request);
    }
}

static void warm_joints(const HSD_Joint* joint, unsigned* first)
{
    for (; joint != NULL; joint = joint->next) {
        if (!(joint->flags & (JOBJ_PTCL | JOBJ_SPLINE))) {
            const HSD_DObjDesc* dobj = joint->u.dobjdesc;
            for (; dobj != NULL; dobj = dobj->next) {
                warm_material(dobj->mobjdesc, first);
            }
        }
        /* An instance's child is a joint found elsewhere in the tree. */
        if (!(joint->flags & JOBJ_INSTANCE)) {
            warm_joints(joint->child, first);
        }
    }
}

/* The textures of one of the stage's models, once its archive is loaded. */
void mp_stage_textures_warm(int model)
{
    UnkArchiveStruct* archive = grDatFiles_801C6330(model);
    unsigned first = 1;
    if (archive != NULL && archive->unk4 != NULL) {
        warm_joints(archive->unk4->unk8[model].unk0, &first);
    }
}
