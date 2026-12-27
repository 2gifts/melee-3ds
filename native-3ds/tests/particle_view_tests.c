/* No particle that shows may be left out, in 4:3 or widened, at any 3D depth,
 * and switching between them takes effect at once. Uses the real display.c
 * for the width of the picture. */
#include "../port/engine/display.c"
#include "../port/engine/particle_view.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef assert
#define assert(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static HSD_CObj camera, other;
static HSD_CObj* current = &camera;
static Mtx eye_matrix; static float loaded[7]; static float eye_distance;
HSD_CObj* HSD_CObjGetCurrent(void) { return current; }
void HSD_CObjGetViewingMtx(HSD_CObj* c, Mtx m) { (void) c; memcpy(m, eye_matrix, sizeof(Mtx)); }
float HSD_CObjGetEyeDistance(HSD_CObj* c) { (void) c; return eye_distance; }
void GXGetProjectionv(float* p) { memcpy(p, loaded, sizeof(loaded)); }
void mp_gx_set_stereo(unsigned d) { (void) d; }
unsigned mp_gx_left_capture(unsigned e) { return e; }
void mp_gx_camera_convergence(float c) { (void) c; }
void mp_gx_invalidate_sources(void) {}
void Camera_800313E0(HSD_GObj* g, u64 p) { (void) g; (void) p; }
void HSD_GObj_JObjCallback(HSD_GObj* g, int p) { (void) g; (void) p; }

static float rf(float lo, float hi) { return lo + (hi - lo) * (rand() / (float) RAND_MAX); }
static void turn(float a[3], float b[3], float angle)
{
    for (int i = 0; i < 3; ++i) { float x = a[i], y = b[i]; a[i] = x * cosf(angle) + y * sinf(angle); b[i] = y * cosf(angle) - x * sinf(angle); }
}
/* What HSD_CObjSetCurrent loads. */
static void load(void)
{
    if (camera.projection_type == PROJ_PERSPECTIVE) {
        float cot = 1 / tanf(camera.projection_param.perspective.fov * 0.5F * 3.14159265F / 180), aspect = mp_display_camera_aspect(&camera);
        float p[7] = { GX_PERSPECTIVE, cot / aspect, 0, cot, 0, 0, 0 };
        memcpy(loaded, p, sizeof(p));
    } else {
        float p[7] = { GX_ORTHOGRAPHIC, 1 / rf(20, 80), rf(-.5F, .5F), 1 / rf(20, 60), rf(-.5F, .5F), 0, 0 };
        memcpy(loaded, p, sizeof(p));
    }
}
/* Whether any of 17x17 points of the square is in either eye's picture. */
static int shows(const HSD_Particle* pp, float size, const float right[3], const float up[3])
{
    float width = mp_display_camera_width(&camera), scale = mp_display_camera_convergence(&camera) > 0 ? mp_display_stereo * MP_STEREO_PIXELS_PER_SLIDER / width : 0;
    for (int i = 0; i <= 16; ++i) for (int j = 0; j <= 16; ++j) {
        float a = size * (i / 8.0F - 1), b = size * (j / 8.0F - 1), at[3] = { pp->pos.x, pp->pos.y, pp->pos.z }, v[3];
        for (int k = 0; k < 3; ++k) at[k] += a * right[k] + b * up[k];
        for (int k = 0; k < 3; ++k) v[k] = eye_matrix[k][0] * at[0] + eye_matrix[k][1] * at[1] + eye_matrix[k][2] * at[2] + eye_matrix[k][3];
        int perspective = loaded[0] == GX_PERSPECTIVE;
        float w = perspective ? -v[2] : 1, x = loaded[1] * v[0] + loaded[2] * (perspective ? v[2] : 1), y = loaded[3] * v[1] + loaded[4] * (perspective ? v[2] : 1);
        if (w <= 0 || fabsf(y) > w) continue;
        float shift = w - eye_distance; if (shift < -MP_STEREO_POPOUT_LIMIT * w) shift = -MP_STEREO_POPOUT_LIMIT * w;
        if (fabsf(x + scale * shift) <= w || fabsf(x - scale * shift) <= w) return 1;
    }
    return 0;
}
int main(void)
{
    unsigned tried = 0, hidden = 0, left_out = 0, edge[2] = { 0, 0 };
    camera.viewport.xmax = 640; camera.viewport.ymax = 480;
    for (unsigned t = 0; t < 400000; ++t) {
        /* The width and the 3D slider change between lists, on the same camera. */
        mp_display_set_mode(rand() & 1); mp_display_set_stereo(rand() % 3 ? rand() % 1001 : 0);
        mp_display_set_world(rand() % 4 ? &camera : &other);
        camera.projection_type = rand() % 8 ? PROJ_PERSPECTIVE : PROJ_ORTHO;
        camera.projection_param.perspective.fov = rf(20, 60); camera.projection_param.perspective.aspect = 1.18F;
        eye_distance = rf(20, 400);
        float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
        turn(axis[0], axis[1], rf(0, 7)); turn(axis[1], axis[2], rf(0, 7)); turn(axis[0], axis[2], rf(0, 7));
        for (int r = 0; r < 3; ++r) { memcpy(eye_matrix[r], axis[r], 12); eye_matrix[r][3] = rf(-50, 50); }
        load(); mp_particle_view_begin();
        HSD_Particle pp; memset(&pp, 0, sizeof(pp));
        /* Around the edges of the picture mostly, sometimes behind the camera. */
        float depth = rand() % 10 ? rf(5, 500) : rf(-100, 5), v[3], size = rf(.1F, 30), half = camera.projection_type == PROJ_PERSPECTIVE ? fabsf(depth) : 1;
        v[0] = (rf(-1.6F, 1.6F) * half + size * loaded[1] * rf(-1, 1)) / loaded[1]; v[1] = (rf(-1.6F, 1.6F) * half + size * loaded[3] * rf(-1, 1)) / loaded[3]; v[2] = -depth;
        for (int k = 0; k < 3; ++k) v[k] -= eye_matrix[k][3];
        pp.pos.x = axis[0][0] * v[0] + axis[1][0] * v[1] + axis[2][0] * v[2];
        pp.pos.y = axis[0][1] * v[0] + axis[1][1] * v[1] + axis[2][1] * v[2];
        pp.pos.z = axis[0][2] * v[0] + axis[1][2] * v[1] + axis[2][2] * v[2];
        float right[3], up[3]; memcpy(right, axis[0], 12); memcpy(up, axis[1], 12); turn(right, up, rf(0, 7));
        int visible = shows(&pp, size, right, up), kept = mp_particle_in_view(&pp, size, NULL);
        if (visible && !kept) { fprintf(stderr, "%u: left out, but it shows (wide %u, 3D %u)\n", t, mp_display_expanded, mp_display_stereo); return 1; }
        ++tried; hidden += !visible; left_out += !kept;
    }
    assert(left_out > hidden / 2);
    /* A small one in the strip that only the wide picture has: decided anew
     * each time the width changes, back and forth. */
    for (int i = 0; i < 3; ++i) eye_matrix[i][0] = eye_matrix[i][1] = eye_matrix[i][2] = eye_matrix[i][3] = 0;
    eye_matrix[0][0] = eye_matrix[1][1] = eye_matrix[2][2] = 1; camera.projection_type = PROJ_PERSPECTIVE; camera.projection_param.perspective.fov = 30;
    mp_display_set_world(&camera); mp_display_set_stereo(0);
    for (int i = 0; i < 6; ++i) {
        mp_display_set_mode(i & 1); load(); mp_particle_view_begin();
        HSD_Particle pp; memset(&pp, 0, sizeof(pp));
        pp.pos.z = -100; pp.pos.x = 1.15F * 100 * tanf(15 * 3.14159265F / 180) * 1.18F;
        assert(mp_particle_in_view(&pp, .5F, NULL) == (i & 1)); ++edge[i & 1];
        /* What is not judged is always drawn. */
        pp.pos.x = 1e4F; assert(!mp_particle_in_view(&pp, 1, NULL)); assert(mp_particle_in_view(&pp, 1, &pp));
        pp.kind = Trail; assert(mp_particle_in_view(&pp, 1, NULL)); pp.kind = DispPoint; assert(mp_particle_in_view(&pp, 1, NULL)); pp.kind = 0;
        pp.pos.x = NAN; assert(mp_particle_in_view(&pp, 1, NULL)); pp.pos.x = 1e4F;
        current = NULL; mp_particle_view_begin(); assert(mp_particle_in_view(&pp, 1, NULL)); current = &camera;
    }
    printf("particle view: %u particles, %u do not show, %u of those left out, none that shows; both widths, switched each time\n", tried, hidden, left_out);
    return 0;
}
