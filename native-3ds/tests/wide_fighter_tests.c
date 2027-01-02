/* Fighters in the widescreen margins: who is drawn, and that drawing them
 * leaves no trace. Built by tools/test_wide_fighter.py, which takes Melee's
 * visibility test, projection and draw callback from the game's source. */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- just enough of the engine ---- */
typedef uint8_t u8;
typedef uint32_t u32;
typedef int32_t s32;
typedef float f32;
typedef struct { float x, y, z; } Vec3;
typedef struct { float x, y, z, w; } Quaternion;
typedef struct { s32 x, y; } S32Vec2;
typedef float Mtx[3][4];
typedef float (*MtxPtr)[4];
typedef struct { s32 left, right, top, bottom; } Scissor;
enum { PROJ_PERSPECTIVE = 1, PROJ_FRUSTUM, PROJ_ORTHO };
typedef struct {
    int projection_type;
    struct { float xmin, xmax, ymin, ymax; } viewport;
    Scissor scissor;
    Vec3 eye, interest;
    float near, far;
    union {
        struct { float fov, aspect; } perspective;
        struct { float top, bottom, left, right; } ortho;
    } projection_param;
} HSD_CObj;
typedef struct HSD_JObj HSD_JObj;
struct HSD_JObj {
    HSD_JObj *next, *parent, *child;
    u32 flags;
    Quaternion rotate;
    Vec3 scale, translate;
    Mtx mtx;
    Vec3* scl;
};
#define JOBJ_MTX_DIRTY (1 << 6)
#define JOBJ_INSTANCE (1 << 12)
typedef struct { void *user_data, *hsd_obj; } HSD_GObj;
typedef struct { Vec3 bone_pos; union { Vec3 v; } ext; } CmSubject;
enum { Ft_Kind_Mario = 0, Ft_Kind_Kirby = 4, Ft_Kind_Purin = 15 };
typedef struct {
    int kind;
    CmSubject* x890_cameraBox;
    S32Vec2 x2188;
    HSD_JObj* x20A0_accessory;
    u8 x221F_b0, x221F_b3, x2220_b7, x2223_b3, x2229_b3;
    struct { void* xC[5]; } x5AC;
    union {
        struct { struct { HSD_JObj* jobj; } hat; } kb;
        struct { HSD_JObj* x223C; } pr;
    } u;
} Fighter;

#define PAD_STACK(n)
#define HSD_ASSERT(line, what) ((void) 0)
#define GET_COBJ(g) ((HSD_CObj*) (g)->hsd_obj)
#define GET_FIGHTER(g) ((Fighter*) (g)->user_data)

static HSD_CObj world, *current = &world, *world_camera = &world;
static HSD_GObj camera_gobj = { NULL, &world };
static struct { HSD_GObj* gobj; } game_camera = { &camera_gobj };
unsigned mp_display_expanded, mp_display_stereo;

static HSD_CObj* HSD_CObjGetCurrent(void) { return current; }
static int HSD_CObjGetProjectionType(HSD_CObj* c) { return c->projection_type; }
static void HSD_CObjGetScissor(HSD_CObj* c, Scissor* s) { *s = c->scissor; }
static void HSD_CObjGetEyePosition(HSD_CObj* c, Vec3* v) { *v = c->eye; }
static void HSD_CObjGetInterest(HSD_CObj* c, Vec3* v) { *v = c->interest; }
static void HSD_CObjGetUpVector(HSD_CObj* c, Vec3* v) { (void) c; *v = (Vec3) { 0, 1, 0 }; }
static MtxPtr HSD_CObjGetViewingMtxPtr(HSD_CObj* c) { (void) c; abort(); }
static HSD_GObj* Camera_80030A50(void) { return &camera_gobj; }
static int Camera_80031060(void) { return 0; }
static int overlay_camera(const HSD_CObj* c) { (void) c; return 0; }
static int background_camera(const HSD_CObj* c) { (void) c; return 0; }

static void lbVector_Diff(const Vec3* a, const Vec3* b, Vec3* out)
{
    *out = (Vec3) { a->x - b->x, a->y - b->y, a->z - b->z };
}
static void lbVector_Add(Vec3* a, const Vec3* b) { a->x += b->x; a->y += b->y; a->z += b->z; }
static float lbVector_Len(const Vec3* v) { return sqrtf(v->x * v->x + v->y * v->y + v->z * v->z); }
static void lbVector_Normalize(Vec3* v)
{
    float n = lbVector_Len(v);
    v->x /= n; v->y /= n; v->z /= n;
}
static void MTXPerspective(Mtx m, float fov, float aspect, float n, float f)
{
    float cot = 1.0f / tanf(fov * 0.5f * (float) M_PI / 180.0f);
    memset(m, 0, sizeof(Mtx));
    m[0][0] = cot / aspect;
    m[1][1] = cot;
    m[2][2] = -n / (f - n);
    m[2][3] = -(f * n) / (f - n);
}
static void MTXOrtho(Mtx m, float t, float b, float l, float r, float n, float f)
{
    (void) m; (void) t; (void) b; (void) l; (void) r; (void) n; (void) f;
    abort();
}
/* The test's camera looks straight down -z, as Melee's nearly does. */
static void C_MTXLookAt(Mtx m, const Vec3* eye, const Vec3* up, const Vec3* at)
{
    (void) up;
    if (eye->x != at->x || eye->y != at->y || eye->z <= at->z) abort();
    memset(m, 0, sizeof(Mtx));
    m[0][0] = m[1][1] = m[2][2] = 1;
    m[0][3] = -eye->x; m[1][3] = -eye->y; m[2][3] = -eye->z;
}
static void GXProject(float x, float y, float z, MtxPtr mv, const float* p, const float* vp,
                      float* sx, float* sy, float* sz)
{
    float ex = x + mv[0][3], ey = y + mv[1][3], ez = z + mv[2][3], w = 1.0f / -ez;
    *sx = vp[0] + vp[2] * 0.5f * (1 + w * (ex * p[1] + ez * p[2]));
    *sy = vp[1] + vp[3] * 0.5f * (1 - w * (ey * p[3] + ez * p[4]));
    *sz = 0;
}

/* ---- drawing, as far as the game's state sees it: matrices are set up ---- */
static int drawn;
static Vec3 scl_pool[512];
static int scl_used;

static void set_up(HSD_JObj* j)
{
    for (; j != NULL; j = j->next) {
        if (j->flags & JOBJ_MTX_DIRTY) {
            for (int i = 0; i < 12; i++) j->mtx[i / 4][i % 4] += 100 + i;
            if (j->scl == NULL) j->scl = &scl_pool[scl_used++];
            *j->scl = (Vec3) { 7, 8, 9 };
            j->rotate.x += 1; j->scale.y += 1; j->translate.z += 1;
            j->flags &= ~JOBJ_MTX_DIRTY;
        }
        if (!(j->flags & JOBJ_INSTANCE)) set_up(j->child);
    }
}
static HSD_JObj* hat(Fighter* fp);
static void ftDrawCommon_800805C8(HSD_GObj* gobj, int pass, bool model)
{
    Fighter* fp = gobj->user_data;
    (void) pass; (void) model;
    drawn++;
    set_up(gobj->hsd_obj);
    set_up(fp->x20A0_accessory);
    if (hat(fp) != NULL) hat(fp)->flags |= JOBJ_MTX_DIRTY;   /* it follows the head */
    set_up(hat(fp));
}
static void ftDrawCommon_80080E18_inline0(HSD_GObj* g, int p) { (void) g; (void) p; }
static void ftDrawCommon_80080E18_inline1(HSD_GObj* g, int p) { (void) g; (void) p; }
static void ftDrawCommon_80080E18_inline2(HSD_GObj* g, Fighter* f) { (void) g; (void) f; }

float mp_display_camera_aspect(HSD_CObj*);
static int wanted; int mp_pause_models_wanted(const Fighter* fp){(void)fp;return wanted;}
bool Camera_80030CFC(CmSubject*, f32);
bool mp_wide_fighter_begin(HSD_GObj*);
void mp_wide_fighter_end(void);
#include "melee_functions.inc"
#define MP_WIDE_FIGHTER_TEST
#include "../port/engine/wide_fighter.c"

/* ---- the tests ---- */
static int fails;
#define CHECK(c, ...) \
    do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __func__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static CmSubject box;
static Fighter fighter;
static HSD_JObj joints[400];
static HSD_GObj gobj;

/* The match camera's lens (cm_803BCB64) at a distance from the fighters. */
static void reset(int wide, float distance, float size)
{
    memset(&world, 0, sizeof world);
    world.projection_type = PROJ_PERSPECTIVE;
    world.viewport.xmax = 640; world.viewport.ymax = 480;
    world.scissor = (Scissor) { 0, 640, 0, 480 };
    world.eye.z = distance;
    world.near = 0.1f; world.far = 16384;
    world.projection_param.perspective.fov = 38;
    world.projection_param.perspective.aspect = 1.21733f;
    current = world_camera = &world;
    mp_display_expanded = wide;
    mp_display_stereo = 0;
    memset(&fighter, 0, sizeof fighter);
    memset(&box, 0, sizeof box);
    box.ext.v.z = size;
    fighter.x890_cameraBox = &box;
    memset(joints, 0, sizeof joints);
    scl_used = 0;
    gobj = (HSD_GObj) { &fighter, &joints[0] };
}

static int draw_at(float x)
{
    box.bone_pos = (Vec3) { x, 0, 0 };
    drawn = 0;
    ftDrawCommon_80080E18(&gobj, 0);
    return drawn;
}

/* Half the width of the picture, in world units at the fighters' depth. */
static float half_view(float distance, float widen)
{
    return distance * tanf(19 * (float) M_PI / 180) * 1.21733f * widen;
}

static const float sizes[] = { 10.0f, 10.8f, 11.2f, 13.7f, 16.0f };   /* Jigglypuff ... Bowser */
#define COUNT(a) ((int) (sizeof(a) / sizeof *(a)))

static void visible_fighters_are_drawn(void)
{
    int vanished = 0;
    for (int s = 0; s < COUNT(sizes); s++) {
        for (float d = 60; d <= 420; d += 20) {
            float edge = half_view(d, 1.25f);
            for (float x = -edge + 0.5f; x < edge; x += 1) {
                reset(1, d, sizes[s]);
                CHECK(draw_at(x) == 1, "size %g, distance %g, x %g: on screen but not drawn", sizes[s], d, x);
                vanished += !ftLib_80086A8C(&gobj);
            }
        }
    }
    CHECK(vanished > 0, "Melee's own test never rejects a visible fighter: this no longer tests the bug");
}

static void stereo_margins_are_covered(void)
{
    reset(1, 325, 10);
    mp_display_stereo = 1000;
    CHECK(draw_at(half_view(325, 1.25f * 1.03f) - 0.5f) == 1, "not drawn at the edge one eye sees");
}

static void far_away_is_not_drawn(void)
{
    for (int side = -1; side <= 1; side += 2) {
        reset(1, 325, 10);
        CHECK(draw_at(side * (half_view(325, 1.25f) + 26)) == 0, "drawn beyond the margin");
    }
    reset(1, 325, 10);
    box.bone_pos = (Vec3) { 0, 300, 0 };
    drawn = 0;
    ftDrawCommon_80080E18(&gobj, 0);
    CHECK(drawn == 0, "drawn far above: only the width changes");
}

/* The magnifier and off-screen damage read x221F_b0, the camera x2188. */
static void only_the_drawing_changes(void)
{
    for (float d = 60; d <= 420; d += 40) {
        for (float x = -260; x <= 260; x += 1) {
            Fighter vanilla;
            int before;
            reset(0, d, 10);
            mp_display_stereo = 1000;   /* widens the view a little even in 4:3 */
            before = draw_at(x);
            vanilla = fighter;
            CHECK(before == ftLib_80086A8C(&gobj), "4:3 no longer draws as Melee does at x %g", x);
            reset(1, d, 10);
            CHECK(draw_at(x) >= before, "wide hides what 4:3 draws at x %g", x);
            CHECK(fighter.x221F_b0 == vanilla.x221F_b0, "off-screen differs at distance %g, x %g", d, x);
            CHECK(!memcmp(&fighter.x2188, &vanilla.x2188, sizeof vanilla.x2188), "screen position differs at x %g", x);
            CHECK(world.projection_param.perspective.aspect == 1.21733f, "the camera was left widened");
        }
    }
}

/* A body with some matrices up to date and some not, an instance pointing
 * back into it, an accessory and a hat. */
static void build(int kind)
{
    static Vec3 own_scl[8];
    for (int i = 0; i < 12; i++) {
        HSD_JObj* j = &joints[i];
        for (int k = 0; k < 12; k++) j->mtx[k / 4][k % 4] = (float) (i * 12 + k);
        j->rotate = (Quaternion) { i, 1, 2, 3 };
        j->scale = (Vec3) { 1, i, 1 };
        j->translate = (Vec3) { 4, 5, i };
        j->flags = 0x100000 | (i % 3 ? JOBJ_MTX_DIRTY : 0);
        if (i < 8) { own_scl[i] = (Vec3) { i, i, i }; j->scl = &own_scl[i]; }
    }
    joints[0].child = &joints[1];
    joints[1].next = &joints[2]; joints[1].child = &joints[3];
    joints[3].child = &joints[4];
    joints[2].next = &joints[5];
    joints[5].flags |= JOBJ_INSTANCE; joints[5].child = &joints[1];
    joints[6].child = &joints[7]; joints[7].next = &joints[8];
    joints[9].child = &joints[10]; joints[10].child = &joints[11];
    fighter.x20A0_accessory = &joints[6];
    fighter.kind = kind;
    if (kind == Ft_Kind_Kirby) fighter.u.kb.hat.jobj = &joints[9];
    if (kind == Ft_Kind_Purin) fighter.u.pr.x223C = &joints[9];
}

static void drawing_leaves_no_trace(void)
{
    static const int kinds[] = { Ft_Kind_Mario, Ft_Kind_Kirby, Ft_Kind_Purin };
    float x = half_view(325, 1.25f) - 1;
    for (int k = 0; k < COUNT(kinds); k++) {
        HSD_JObj before[12];
        Vec3 scl[12];
        reset(1, 325, 10);
        build(kinds[k]);
        memcpy(before, joints, sizeof before);
        for (int i = 0; i < 12; i++) if (joints[i].scl) scl[i] = *joints[i].scl;
        CHECK(draw_at(x) == 1, "kind %d not drawn", kinds[k]);
        CHECK(fighter.x221F_b0, "this fighter should count as off-screen");
        for (int i = 0; i < 12; i++) {
            HSD_JObj after = joints[i];
            if (before[i].scl == NULL) after.scl = NULL;   /* allocated by the drawing; the joint is dirty */
            else CHECK(!memcmp(joints[i].scl, &scl[i], sizeof(Vec3)), "kind %d: joint %d's scl changed", kinds[k], i);
            CHECK(!memcmp(&after, &before[i], sizeof after), "kind %d: joint %d changed", kinds[k], i);
        }
    }
}

static void normal_drawing_still_sets_up_matrices(void)
{
    reset(1, 325, 10);
    build(Ft_Kind_Kirby);
    CHECK(draw_at(0) == 1, "not drawn in the middle");
    for (int i = 0; i < 12; i++) {
        CHECK(!(joints[i].flags & JOBJ_MTX_DIRTY), "joint %d was put back though the console draws it", i);
    }
}

static void too_many_joints_is_not_drawn(void)
{
    float x = half_view(325, 1.25f) - 1;
    for (int n = MAX_JOINTS; n <= MAX_JOINTS + 1; n++) {
        static HSD_JObj before[COUNT(joints)];
        reset(1, 325, 10);
        for (int i = 0; i < n; i++) {
            joints[i].flags = JOBJ_MTX_DIRTY;
            if (i + 1 < n) joints[i].next = &joints[i + 1];
        }
        memcpy(before, joints, sizeof before);
        CHECK(draw_at(x) == (n <= MAX_JOINTS), "%d joints", n);
        for (int i = 0; i < n; i++) CHECK(joints[i].flags == before[i].flags, "%d joints: %d changed", n, i);
    }
}

int main(void)
{
    visible_fighters_are_drawn();
    stereo_margins_are_covered();
    far_away_is_not_drawn();
    only_the_drawing_changes();
    drawing_leaves_no_trace();
    normal_drawing_still_sets_up_matrices();
    too_many_joints_is_not_drawn();
    if (fails) {
        printf("wide fighter: %d checks failed\n", fails);
        return 1;
    }
    puts("Fighters in the widescreen margins: PASS");
    return 0;
}
