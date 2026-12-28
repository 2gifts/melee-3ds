/* Pokemon Stadium's models: which pieces are joined, that every triangle is
 * still drawn once with its own state, and when details show. Drives the
 * production file over the engine structures it reads. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef unsigned u32; typedef unsigned short u16; typedef unsigned char u8;
enum { GX_NONE, GX_DIRECT, GX_INDEX8, GX_INDEX16 };
enum { GX_VA_PNMTXIDX = 0, GX_VA_POS = 9, GX_VA_NRM = 10, GX_VA_CLR0 = 11, GX_VA_NULL = 0xff };
enum { GX_POS_XY, GX_POS_XYZ }; enum { GX_S16 = 3, GX_F32 = 4 };
enum { POBJ_SKIN = 0, POBJ_SHAPEANIM = 0x1000 };
#define pobj_type(o) (o->flags & 0x3000)
enum { DOBJ_HIDDEN = 1, JOBJ_PTCL = 1 << 5, JOBJ_INSTANCE = 1 << 12, JOBJ_SPLINE = 1 << 14 };
enum { RENDER_ZMODE_ALWAYS = 1 << 27, RENDER_NO_ZUPDATE = 1 << 29, RENDER_XLU = 1 << 30 };
typedef struct { float x, y, z, w; } Quaternion; typedef struct { float x, y, z; } Vec3;
typedef struct { void* image; u16 width, height; } HSD_ImageDesc;
typedef struct { void* lut; int fmt; u32 tlut_name; u16 n_entries; } HSD_Tlut;
typedef struct { int minFilt; float bias; } HSD_TexLODDesc; typedef struct { u8 ops[8]; } HSD_TObjTev;
typedef struct HSD_TObj { struct HSD_TObj* next; int id, src; Quaternion rotate; Vec3 scale, translate; int wrap_s, wrap_t; u8 repeat_s, repeat_t; u32 flags; float blending; int magFilt;
    HSD_ImageDesc* imagedesc; HSD_Tlut* tlut; HSD_TexLODDesc* lod; void* aobj; HSD_TObjTev* tev; } HSD_TObj;
typedef struct { u8 colors[12]; float alpha, shininess; } HSD_Material;
typedef struct { u32 rendermode; HSD_TObj* tobj; HSD_Material* mat; void *pe, *aobj; } HSD_MObj;
typedef struct { int attr, attr_type, comp_cnt, comp_type; u8 frac; u16 stride; const void* vertex; } HSD_VtxDescList;
typedef struct HSD_PObj { struct HSD_PObj* next; HSD_VtxDescList* verts; u16 flags, n_display; u8* display; union { void* jobj; } u; } HSD_PObj;
typedef struct HSD_DObj { struct HSD_DObj* next; HSD_MObj* mobj; HSD_PObj* pobj; void* aobj; u32 flags; } HSD_DObj;
typedef struct HSD_JObj { struct HSD_JObj *next, *child; u32 flags; union { HSD_DObj* dobj; } u; } HSD_JObj;
static unsigned written; static const void* written_at;
void mp_gx_cache_range(void* p, unsigned n, unsigned cpu) { assert(cpu == 1); written = n; written_at = p; }
#include "../port/engine/stadium_models.c"

/* One vertex per small triangle; the wide one spans the stage. */
static float points[8][3] = { { 0, 0, 0 }, { 12, 0, 0 }, { 0, 12, 0 }, { 0, 0, 12.5f }, { -100, 0, 0 }, { 100, 0, 0 }, { 0, 0, 1 }, { 1, 1, 1 } };
static short shorts[4][3] = { { 0, 0, 0 }, { 48, 0, 0 }, { 0, 48, 0 }, { 0, 0, 52 } }; /* quarters */
static HSD_VtxDescList layout[] = { { GX_VA_PNMTXIDX, GX_NONE, 0, 0, 0, 0, 0 }, { GX_VA_POS, GX_INDEX8, GX_POS_XYZ, GX_F32, 0, 12, points }, { GX_VA_NRM, GX_INDEX16, 0, 0, 0, 0, 0 }, { GX_VA_NULL } };
static HSD_VtxDescList layout_short[] = { { GX_VA_POS, GX_INDEX16, GX_POS_XYZ, GX_S16, 2, 6, shorts }, { GX_VA_NULL } };
enum { N = 12 };
static HSD_DObj d[N]; static HSD_MObj m[N]; static HSD_PObj p[N]; static HSD_Material mat[N]; static HSD_TObj t[N]; static HSD_Tlut tlut[N]; static HSD_ImageDesc image[N];
static u8 list[N][64]; static HSD_JObj root, joint, spline;
/* A triangle A B C; the piece's number goes in the normal's index. */
static void piece(int i, int a, int b, int c) {
    u8 v[] = { 0x90, 0, 3, a, 0, i, b, 0, i, c, 0, i }; memset(list[i], 0, 64); memcpy(list[i], v, sizeof(v));
    p[i] = (HSD_PObj) { 0, layout, 0x8000, 1, list[i], { 0 } }; mat[i] = (HSD_Material) { { 1, 2, 3 }, 1, 2 };
    image[i] = (HSD_ImageDesc) { points, 64, 64 }; tlut[i] = (HSD_Tlut) { shorts, 1, i, 16 };
    t[i] = (HSD_TObj) { .src = 4, .scale = { 1, 1, 1 }, .imagedesc = &image[i], .tlut = &tlut[i] };
    m[i] = (HSD_MObj) { 0x15, &t[i], &mat[i], 0, 0 }; d[i] = (HSD_DObj) { i + 1 < N ? &d[i + 1] : 0, &m[i], &p[i], 0, 2 };
}
static void reset(void) { for (int i = 0; i < N; ++i) piece(i, 0, 4, 5); root = (HSD_JObj) { 0, &joint, 0, { 0 } }; joint = (HSD_JObj) { &spline, 0, 0, { d } }; spline = (HSD_JObj) { 0, 0, JOBJ_SPLINE, { (void*) 8 } }; written = 0; }
/* Pieces drawn, by the normals in the visible lists; returns the draws. */
static int drawn(int seen[N]) {
    int draws = 0; memset(seen, 0, N * sizeof(int));
    for (int i = 0; i < N; ++i) if (!(d[i].flags & DOBJ_HIDDEN)) { ++draws;
        for (u8 *q = p[i].display, *e = q + p[i].n_display * 32; q < e;) { if (!*q) { ++q; continue; } assert(*q == 0x90 && q[1] == 0 && q[2] == 3); int k = q[5]; assert(!memcmp(q, list[k], 12)); ++seen[k];
            assert(m[k].rendermode == m[i].rendermode && p[k].flags == p[i].flags && p[k].verts->attr == p[i].verts->attr); q += 12; } }
    return draws;
}
static void once(int draws) { int seen[N]; int n = drawn(seen); if (n != draws) printf("%d draws, not %d\n", n, draws); assert(n == draws); for (int i = 0; i < N; ++i) assert(seen[i] == 1); }

int main(void) {
    static HSD_TexLODDesc lod[2] = { { 1, 0 }, { 1, 0 } }; static HSD_TObjTev tev = { { 1 } };
    static HSD_VtxDescList other[4]; memcpy(other, layout, sizeof(layout)); other[1].vertex = shorts;
    static HSD_PObj second;
    reset(); mp_stadium_model_created(3, &root); once(1); assert(written == N * 32 && written_at == terrain_lists);
    reset(); mp_stadium_model_created(7, &root); once(N); assert(!written); /* one of water's small parts */
    mp_stadium_model_created(1, NULL);
    reset(); mp_stadium_model_created(9, &root); once(2); assert(p[6].display == list[6]); /* its order shows */
    /* Every difference in state keeps a piece apart. */
#define APART(change) do { reset(); change; mp_stadium_model_created(3, &root); once(2); assert(p[5].display == list[5] && !(d[5].flags & DOBJ_HIDDEN)); } while (0)
    APART(mat[5].alpha = 0.5f); APART(m[5].rendermode = 0x16); APART(p[5].flags = 0x4000); APART(p[5].flags |= POBJ_SHAPEANIM); APART(d[5].flags = 4);
    APART(m[5].rendermode |= RENDER_XLU); APART(m[5].rendermode |= RENDER_NO_ZUPDATE); APART(m[5].rendermode |= RENDER_ZMODE_ALWAYS);
    APART(m[5].pe = &root); APART(m[5].aobj = &root); APART(d[5].aobj = &root); APART(t[5].aobj = &root); APART(m[5].tobj = NULL); APART(p[5].u.jobj = &root);
    APART(image[5].width = 32); APART(tlut[5].lut = points); APART(t[5].tlut = NULL); APART(t[5].wrap_s = 1); APART(t[5].scale.y = 2); APART(t[5].translate.x = 2); APART(t[5].rotate.z = 2);
    APART(t[5].flags = 1); APART(t[5].lod = lod); APART(t[5].tev = &tev); APART(t[5].next = &t[0]; t[0].next = NULL); APART(p[5].verts = other); APART(t[5].blending = 1);
    /* Equal contents at different addresses are the same state. */
    reset(); t[4].lod = &lod[0]; t[8].lod = &lod[1]; mp_stadium_model_created(3, &root); once(2); assert(p[4].n_display == 2);
    /* Two lists, or one the game hides: left alone. */
    reset(); second = p[3]; p[2].next = &second; mp_stadium_model_created(3, &root); assert(p[2].display == list[2] && !(d[2].flags & DOBJ_HIDDEN));
    reset(); d[5].flags |= DOBJ_HIDDEN; mp_stadium_model_created(3, &root); mp_stadium_models_change(&root, &root, 1); assert(d[5].flags == 3 && p[0].n_display == N - 1);
    /* A full buffer: what does not fit stays as it was, and is still drawn. */
    { static u8 small[96]; StadiumLists lists = { small, sizeof(small), 0 }; reset(); join_joints(3, &root, 0, &lists); once(N - 2); }
    { static u8 small[32]; StadiumLists lists = { small, sizeof(small), 0 }; reset(); join_joints(3, &root, 0, &lists); once(N); }
    /* Children of an instance belong to another joint. */
    reset(); root.flags = JOBJ_INSTANCE; mp_stadium_model_created(3, &root); once(N);

    /* Details: exactly the size, not beyond it, in either format. */
    reset(); piece(0, 0, 1, 2); assert(is_detail(&p[0])); piece(0, 0, 1, 3); assert(!is_detail(&p[0])); piece(0, 0, 4, 5); assert(!is_detail(&p[0]));
    { u8 v[32] = { 0x98, 0, 3, 0, 0, 0, 1, 0, 2 }; HSD_PObj q = { 0, layout_short, 0, 1, v, { 0 } }; assert(is_detail(&q)); v[8] = 3; assert(!is_detail(&q));
      v[2] = 200; assert(!is_detail(&q)); /* does not fit in its list */ v[0] = 0; assert(!is_detail(&q)); }
    /* 0-2 small, 3-5 small but joined with wide ones, the rest wide. */
    reset(); for (int i = 0; i < 6; ++i) { piece(i, 0, 1, 2); } for (int i = 0; i < 3; ++i) mat[i].alpha = 0.5f; d[1].flags = 4;
    mp_stadium_model_created(3, &root); once(3);
    mp_stadium_models_change(&joint, &joint, 0); { int seen[N]; assert(drawn(seen) == 1); for (int i = 0; i < N; ++i) assert(seen[i] == (i > 2)); }
    mp_stadium_models_change(NULL, &root, 1); once(3);
    { static HSD_JObj before; before = root; root.child = NULL; mp_stadium_models_change(&before, &root, 1); int seen[N]; assert(drawn(seen) == 1); } /* the old one's stay away */
    printf("Stadium models: joined pieces and details checked\n");
    return 0;
}
