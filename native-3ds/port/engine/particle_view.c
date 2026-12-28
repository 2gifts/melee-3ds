/* Particles outside the picture are not drawn.
 *
 * The game prepares every particle, wherever it is, and leaves it to the GPU
 * to find that nothing shows. That costs as much as one in view. A particle
 * whose whole reach is outside the view is left out before any of that work.
 *
 * The view is the projection the current camera has loaded, read again for
 * every list of particles. It already has the width of the picture: 4:3, or
 * widened (mp_display_camera_aspect), so switching between them needs nothing
 * here. 3D moves each eye's picture sideways; the view is widened by the most
 * it can, whatever the slider says.
 *
 * Only drawing is skipped. Particles still live, move and use random numbers,
 * so consoles that play the same match stay in step, in either width.
 *
 * Call sites: psdisp.c in tools/engine_overlays.py.
 * Tests: tools/test_particle_view.py. */
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/psstructs.h>
#include <math.h>
#include "stereo_config.h"

/* The most 3D moves a point, as a part of half the narrower picture. */
#define STEREO_REACH (1000 * MP_STEREO_PIXELS_PER_SLIDER / 320)
/* Corners are the square root of 2 from the middle, however it is turned. */
#define CORNER_REACH 1.45F

/* The sides of the view: outside by more than its reach if dot > size*reach. */
typedef struct { float x, y, z, w, reach; } Side;
static Side sides[4];
static Mtx view;
static int view_known;
volatile unsigned mp_particle_view_disable; /* Development comparison. */
unsigned mp_particles_checked, mp_particles_outside;

void mp_particle_view_begin(void)
{
    HSD_CObj* cobj = HSD_CObjGetCurrent();
    float p[7];
    const float edge = 1.0F + STEREO_REACH;
    view_known = cobj != NULL && !mp_particle_view_disable;
    if (!view_known) {
        return;
    }
    HSD_CObjGetViewingMtx(cobj, view);
    GXGetProjectionv(p);
    for (int i = 0; i < 4; ++i) {
        float sign = i & 1 ? -1.0F : 1.0F, scale = sign * p[i < 2 ? 1 : 3], offset = sign * p[i < 2 ? 2 : 4];
        Side* s = &sides[i];
        s->x = i < 2 ? scale : 0.0F;
        s->y = i < 2 ? 0.0F : scale;
        if (p[0] == GX_PERSPECTIVE) { /* offset * z beyond edge * -z */
            s->z = offset + edge;
            s->w = 0.0F;
        } else {
            s->z = 0.0F;
            s->w = offset - edge;
        }
        s->reach = CORNER_REACH * sqrtf(scale * scale + s->z * s->z);
    }
}

/* Whether a particle drawn at this size may show. Only plain ones, turned
 * towards the camera, are judged: not points and trails, nor those with a
 * matrix or an outline of their own. */
int mp_particle_in_view(const HSD_Particle* pp, float size, const void* outline)
{
    if (!view_known || outline != NULL || pp->appsrt != NULL || (pp->kind & (DispPoint | Trail))) {
        return 1;
    }
    ++mp_particles_checked;
    float x = view[0][0] * pp->pos.x + view[0][1] * pp->pos.y + view[0][2] * pp->pos.z + view[0][3];
    float y = view[1][0] * pp->pos.x + view[1][1] * pp->pos.y + view[1][2] * pp->pos.z + view[1][3];
    float z = view[2][0] * pp->pos.x + view[2][1] * pp->pos.y + view[2][2] * pp->pos.z + view[2][3];
    for (int i = 0; i < 4; ++i) {
        const Side* s = &sides[i];
        if (s->x * x + s->y * y + s->z * z + s->w > size * s->reach) {
            ++mp_particles_outside;
            return 0;
        }
    }
    return 1;
}
