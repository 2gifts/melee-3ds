/* "Choose a game." on the top screen: a thin row with this console's Mii and
 * name, and under it a box with the games nearby as the Sound Test's rows, a big hexagon with a bar.
 *
 * Each game's row is the menu archive's own model (MnMaAll, MenMainConTs_Top's music row): its hexagon, its bar and its
 * glow, with the Sound Test's opening animation and its selected and plain colours. The disc in the hexagon is given
 * another picture, the host's Mii head, and the same rectangle, loaded once more on its own, shows the ports' badges.
 * The host's row (the same shape, lower: the model's own hexagon would be squashed), the box, the turning Smash emblem
 * shown while there are no games, and the words at the rows' steps (HOST, JOIN, or FULL, lettered as the Sound Test's
 * MUSIC) are pictures drawn here, on that same rectangle. The names are the scene's own text.
 *
 * Up and Down select, A hosts or joins (the rules are gr_list_*, menu_rules.c): only the games scroll, and Host is above
 * the first of them. The bottom screen is information only, unless this list cannot be made: then its touch list is up.
 *
 * What is listed, and the heads and badges, come from port/3ds/group/group_top_list.c. */
#include <stdio.h>
#include <string.h>
#include <dolphin/os/OSCache.h>
#include <math.h>
#include <melee/gm/gm_unsplit.h>
#include <melee/lb/lbarchive.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/mn/mnmain.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjobject.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/sislib.h>
#include <sysdolphin/baselib/tobj.h>
#include <group_bridge.h>
#include <group_engine.h>
#include <group_rules.h>
#include <slippi_net_bridge.h>

void mp_platform_log(const char* text);

/* The music row's joints, counted from its own root (the archive's joint 2). */
#define J_DISC 2
#define J_GLOW 3
#define J_LABEL 7      /* "MUSIC" */
#define J_ARROWS 8     /* the song number's box and arrows */
/* Where the model has the row's root, taken off again so a row goes where it is put. */
#define ROOT_X (-6.6F)
#define ROOT_Y 4.6F
#define ROOT_Z 18.0F

/* The layout, in pixels of the 640 x 480 picture: X from its middle, Y from its top. Two are one of the 3DS's. */
#define PX 10.2F                   /* a scene unit */
#define UX(px) ((px) / PX)
#define UY(px) ((240.0F - (px)) / PX)
#define HOST_Y 128.0F
#define HOST_W 512.0F
#define HOST_H 72.0F
#define HOST_X (-2.0F)
#define HOST_BODY 234.0F           /* half its body's width: its lower corners are over the games' */
#define HOST_HEX_X (-128.0F)       /* its hexagon's middle, over the games' */
#define HOST_HEAD 62.0F
#define HOST_GLOW_FROM 36.0F       /* its line starts as a hexagon round the head, this far to each side, */
#define HOST_GLOW_FRAMES 10        /* and its ends slide out to the row's in this time, as the model's glow does */
#define HOST_NAME_X (-62.0F)
#define BOX_Y 305.0F
#define BOX_W 528.0F
#define BOX_H 258.0F
#define ORB_Y 280.0F
#define ORB_SIZE 72.0F
#define LOOKING_Y 350.0F
/* The games' rows, in scene units. A row's origin is its hexagon's centre. */
#define SCALE 1.8F
#define SCALE_X 1.885F             /* stretched a little, to fill the box */
#define ROW_X (-12.4F)
#define ROW_Y UY(BOX_Y - 54.0F)
#define ROW_STEP UX(108.0F)
#define HEAD_SCALE 1.75F
#define NAME_UP UX(25.0F)           /* the words' height over the row's middle: halfway from its edge to the badges */
#define BADGES_X 7.7F              /* in the row's own units */
#define BADGES_Y (-0.6F)
#define BADGES_SX 3.9F
#define BADGES_SY 1.0F
#define BACK_X 6.65F               /* the bar's middle and size, over the disc's rectangle's (2.56 x 2.48) */
#define BACK_SX 9.66F
#define BACK_SY 2.15F
#define BACK_W 256                 /* its picture's size: the bar's, so its slanted ends match */
#define BACK_H 56
#define MORE_X 188.0F              /* the breaks in the box's line, near its right end, as Data's Special screen has */
#define MORE_GAP 44.0F
#define MORE_UP_Y (BOX_Y - BOX_H / 2 + 3.0F)     /* an arrow for more games is on the line's path, in the break */
#define MORE_DOWN_Y (BOX_Y + BOX_H / 2 + 1.0F)
#define MORE_W 16.0F
#define MORE_H 10.0F
/* The text's units are 640 x 480 pixels; the scene's 35.7 text units a rule row are 3.5 of the models'. */
#define TEXT_X(x) (320.0F + PX * (x))
#define TEXT_Y(y) (230.3F - PX * (y))
#define TEXT_MID 17.5F             /* from a line of size 1's position down to its middle */
#define OPEN_FRAME 19.0F
#define GLOW_FRAMES 20.0F

/* The rectangle our pictures are on (the disc's). */
#define RECT_W 2.56F
#define RECT_H 2.48F
/* Our pictures' sizes: about a texel for each of the 3DS's pixels. */
#define HOST_PW 256
#define HOST_PH 36
#define GLOW_PW 16                 /* an end of the host's line, and its width on the screen */
#define GLOW_W 32.0F
#define BOX_PW 256
#define BOX_PH 128
#define ORB_P 64
#define TAB_PW 64
#define TAB_SIZE 72.0F             /* a tab's picture as wide on the screen; a quarter of that high */
#define ORB_TURN 240               /* frames once round, then it rests upright */
#define ORB_REST 40
#define PART_FRAMES 12             /* how long the host's row and the box take to open */

/* A picture of ours on its own joint. */
typedef struct Plate {
    HSD_JObj* jobj;
    HSD_ImageDesc desc;
} Plate;

/* A line of text and what it says now. */
typedef struct Line {
    HSD_Text* text;
    int id;
    float size;
    char now[64];
} Line;

typedef struct Row {
    HSD_JObj* place;               /* our joint over the model: position and size */
    HSD_JObj* model;
    HSD_JObj* disc;
    HSD_JObj* glow;
    HSD_JObj* badges;
    HSD_JObj* back;
    HSD_Text* name;
    HSD_Text* note;
    int name_id, note_id;
    HSD_ImageDesc head_desc, badges_desc;
    unsigned head_have, badges_have;
    int used;                      /* it shows a game */
    unsigned key;
    int full;
    int lit;                       /* its colours: 0 plain, 1 selected, -1 not set yet */
    char name_now[64], note_now[32];
} Row;

static struct {
    HSD_Archive* archive;
    int up;
    int wait;                      /* frames before input counts */
    int canvas;
    GrList list;
    HSD_ImageDesc back_desc;
    int opened;                    /* frames since the list came up, to PART_FRAMES */
    int turn;                      /* frames into the emblem's turn and rest */
    Plate box, more[2], host[2], me_head, orb;   /* host: plain, selected */
    unsigned me_have;
    int host_glow;                 /* frames since the host's row was selected, to HOST_GLOW_FRAMES */
    Plate glow[3];
    Plate host_tab, join_tab[GR_LIST_ROWS];
    Line me, looking;
    Row row[GR_LIST_ROWS];
} gl;
static MpGroupList games;
static unsigned char head_px[GR_LIST_ROWS][MP_GROUP_HEAD_BYTES] __attribute__((aligned(32)));
static unsigned char back_px[BACK_W * BACK_H * 2] __attribute__((aligned(32)));
static unsigned char me_px[MP_GROUP_HEAD_BYTES] __attribute__((aligned(32)));
static unsigned char glow_px[3][GLOW_PW * HOST_PH * 2] __attribute__((aligned(32)));   /* left, right, between */
static unsigned char host_px[2][HOST_PW * HOST_PH * 2] __attribute__((aligned(32)));
static unsigned char box_px[BOX_PW * BOX_PH * 2] __attribute__((aligned(32)));
static unsigned char tab_px[3][TAB_PW * 16 * 2] __attribute__((aligned(32)));
static unsigned char more_px[2][16 * 8 * 2] __attribute__((aligned(32)));    /* up, down */
static unsigned char orb_px[ORB_P * ORB_P * 2] __attribute__((aligned(32)));
static unsigned char badges_px[GR_LIST_ROWS][MP_GROUP_BADGES_BYTES] __attribute__((aligned(32)));

static const GXColor white = { 0xFF, 0xFF, 0xFF, 0xFF }, grey = { 0x9A, 0xA6, 0xC8, 0xFF },
                     gold = { 0xFF, 0xCC, 0x33, 0xFF }, light = { 0xD8, 0xDC, 0xE0, 0xFF }, tab_grey = { 0xA8, 0xB0, 0xB8, 0xFF };

static AnimLoopSettings opening = { 0.0F, OPEN_FRAME, -0.1F };
static AnimLoopSettings glowing = { 0.0F, GLOW_FRAMES, -0.1F };

/* The joint's one textured rectangle, in full colour with our picture. The colour animation of the disc writes the same
 * fields, so this is repeated after it runs. */
static void show_picture(HSD_JObj* jobj, HSD_ImageDesc* picture)
{
    HSD_MObj* mobj = jobj->u.dobj != NULL ? jobj->u.dobj->mobj : NULL;
    if (mobj == NULL || mobj->tobj == NULL || mobj->mat == NULL) {
        return;
    }
    mobj->tobj->imagedesc = picture;
    mobj->mat->diffuse.r = mobj->mat->diffuse.g = mobj->mat->diffuse.b = mobj->mat->diffuse.a = 0xFF;
    mobj->mat->alpha = 1.0F;
}

static void picture_desc(HSD_ImageDesc* d, void* px, int w, int h)
{
    memset(d, 0, sizeof *d);
    d->image_ptr = px;
    d->width = (u16) w;
    d->height = (u16) h;
    d->format = GX_TF_RGB5A3;
}

/* One texel of an RGB5A3 picture w wide (4 x 4 tiles). a: 0 to 1. */
static void texel(unsigned char* px, int w, int x, int y, GXColor c, float a)
{
    unsigned at = (unsigned) ((y / 4) * (w / 4) + x / 4) * 32 + (unsigned) ((y % 4) * 4 + x % 4) * 2;
    unsigned v = a > 0.93F ? 0x8000u | (unsigned) (c.r >> 3) << 10 | (unsigned) (c.g >> 3) << 5 | c.b >> 3
                           : (unsigned) (a * 7.0F + 0.5F) << 12 | (unsigned) (c.r >> 4) << 8 | (unsigned) (c.g >> 4) << 4 | c.b >> 4;
    px[at] = (unsigned char) (v >> 8);
    px[at + 1] = (unsigned char) v;
}

/* The dark plate behind a row: the bar's outline (pointed ends) filled, so the moving backdrop does not cut through the
 * words. */
static void make_back(void)
{
    static const GXColor dark = { 0x00, 0x10, 0x20, 0xFF };
    int x, y;
    for (y = 0; y < BACK_H; y++) {
        int off = y < BACK_H / 2 ? BACK_H / 2 - 1 - y : y - BACK_H / 2;
        int in = off * 15 / 26;    /* how far the slant has come in at this line */
        for (x = 0; x < BACK_W; x++) {
            texel(back_px, BACK_W, x, y, dark, x >= in && x < BACK_W - in ? 6.0F / 7.0F : 0.0F);
        }
    }
    DCFlushRange(back_px, sizeof back_px);
}

static float at_least(float a, float b)
{
    return a > b ? a : b;
}

/* How far (x, y) is inside a shape with level edges half_h from its middle and a point at each end, half_w from it: a
 * hexagon, or the rows' long one. */
static float hex_in(float x, float y, float half_w, float half_h)
{
    float flat, slant;
    x = fabsf(x);
    y = fabsf(y);
    flat = half_h - y;
    slant = (half_w - x - y * 0.577F) * 0.866F;
    return flat < slant ? flat : slant;
}

/* The host's row, as the games' rows look: a pointed body, two hexagons one in the other round the head, a dark bar
 * with a step at its lower right. In pixels of the 640 x 480 picture. */
static void make_host(int lit)
{
    static const GXColor dark = { 0x00, 0x10, 0x20, 0xFF }, plain = { 0x40, 0x4A, 0x50, 0xFF },
                         picked = { 0x85, 0x6C, 0x28, 0xFF }, ring = { 0x88, 0x88, 0x88, 0xFF };
    const float h = HOST_H / 2;
    int px, py;
    for (py = 0; py < HOST_PH; py++) {
        float y = ((float) py + 0.5F - HOST_PH / 2) * (HOST_H / HOST_PH);
        for (px = 0; px < HOST_PW; px++) {
            float x = ((float) px + 0.5F - HOST_PW / 2) * (HOST_W / HOST_PW), hx = x - (HOST_HEX_X - HOST_X);
            float body = hex_in(x, y, HOST_BODY, h);
            float outer = hex_in(hx, y, h * 1.155F, h), inner = hex_in(hx, y, (h - 8.0F) * 1.155F, h - 8.0F);
            float floor = x + 0.88F * y > 125.0F ? 28.0F : 14.0F;    /* the step, as the games' */
            GXColor c = lit ? picked : plain;
            float a = body >= 0.0F ? 1.0F : 0.0F;
            if ((outer >= 0.0F && outer < 2.8F) || (inner >= 0.0F && inner < 2.8F)) {
                c = lit ? gold : ring;
            } else if (inner >= 2.8F || (outer < 0.0F && hx > 0.0F && y > -h + 8.0F && y < h - floor && body >= 9.0F)) {
                c = dark;
            }
            texel(host_px[lit], HOST_PW, px, py, c, a);
        }
    }
    DCFlushRange(host_px[lit], sizeof host_px[lit]);
}

/* The line round the host's row while it is selected, in parts as it stretches: its left end, its right end, and between
 * them the two level lines (the same all along, so any width). */
static void make_glow(void)
{
    const float h = HOST_H / 2, scale = HOST_H / HOST_PH;
    int part, x, y;
    for (part = 0; part < 3; part++) {
        for (y = 0; y < HOST_PH; y++) {
            for (x = 0; x < GLOW_PW; x++) {
                float in = part == 2 ? GLOW_W : ((float) (part == 0 ? x : GLOW_PW - 1 - x) + 0.5F) * scale;
                float edge = hex_in(GLOW_W - in, ((float) y + 0.5F - HOST_PH / 2) * scale, GLOW_W, h);
                texel(glow_px[part], GLOW_PW, x, y, gold, edge >= 0.0F && edge < 2.8F ? 1.0F : 0.0F);
            }
        }
    }
    DCFlushRange(glow_px, sizeof glow_px);
}

/* The games' box: rounded corners, a line round it, broken above and below for the arrows, and a thin veil over the
 * backdrop. */
static void make_box(void)
{
    static const GXColor line = { 0x70, 0x7C, 0x98, 0xFF }, veil = { 0x00, 0x08, 0x18, 0xFF };
    const float round = 22.0F;
    int x, y;
    for (y = 0; y < BOX_PH; y++) {
        float ay = fabsf((float) y + 0.5F - BOX_PH / 2) * (BOX_H / BOX_PH) - (BOX_H / 2 - round);
        for (x = 0; x < BOX_PW; x++) {
            float ax = fabsf((float) x + 0.5F - BOX_PW / 2) * (BOX_W / BOX_PW) - (BOX_W / 2 - round);
            float in = ax > 0.0F && ay > 0.0F ? round - sqrtf(ax * ax + ay * ay) : round - at_least(ax, ay);
            float a = in >= 3.6F ? 4.0F / 7.0F : in >= 0.8F ? 1.0F : in >= 0.0F ? 0.5F : 0.0F;
            if (in < 3.6F && fabsf(((float) x + 0.5F - BOX_PW / 2) * (BOX_W / BOX_PW) - MORE_X) < MORE_GAP / 2) {
                a = 0.0F;
            }
            texel(box_px, BOX_PW, x, y, in >= 3.6F ? veil : line, a);
        }
    }
    DCFlushRange(box_px, sizeof box_px);
}

/* The Smash emblem, flat, with the proportions of the stage select's one (MnSlMap's 64 x 64 image): a disc cut by a
 * thick upright band left of its middle and a thin level one below it. */
static void make_orb(void)
{
    static const GXColor flat = { 0xD8, 0xE2, 0xFF, 0xFF };
    const float radius = ORB_P / 2 - 1;
    int x, y;
    for (y = 0; y < ORB_P; y++) {
        float v = ((float) y + 0.5F - ORB_P / 2) / radius, level = at_least(0.185F - v, v - 0.37F);
        for (x = 0; x < ORB_P; x++) {
            float u = ((float) x + 0.5F - ORB_P / 2) / radius, up = at_least(-0.63F - u, u + 0.15F);
            float a = 1.0F - sqrtf(u * u + v * v);
            a = a < up ? a : up;
            a = (a < level ? a : level) * radius;    /* each edge is a texel soft */
            texel(orb_px, ORB_P, x, y, flat, a < 0.0F ? 0.0F : a > 1.0F ? 1.0F : a);
        }
    }
    DCFlushRange(orb_px, sizeof orb_px);
}

/* The arrows for more games above and below: small and yellow, as VS. Records' scroll arrows. */
static void make_more(void)
{
    static const GXColor yellow = { 0xE7, 0xCF, 0x1A, 0xFF };
    int x, y;
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 16; x++) {
            float a = (float) y + 1.0F - fabsf((float) x - 7.5F);
            a = a < 0.0F ? 0.0F : a > 1.0F ? 1.0F : a;
            texel(more_px[0], 16, x, y, yellow, a);
            texel(more_px[1], 16, x, 7 - y, yellow, a);
        }
    }
    DCFlushRange(more_px, sizeof more_px);
}

/* A word in the Sound Test's block letters ("MUSIC"), white. */
static void make_tab(unsigned char* px, const char* word)
{
    static const struct { char c; unsigned char x0, y0, x1, y1; } stroke[] = {
        { 'H', 0, 0, 4, 15 }, { 'H', 9, 0, 13, 15 }, { 'H', 4, 6, 9, 10 },
        { 'O', 0, 1, 4, 14 }, { 'O', 9, 1, 13, 14 }, { 'O', 1, 0, 12, 4 }, { 'O', 1, 11, 12, 15 },
        { 'S', 1, 0, 13, 4 }, { 'S', 0, 1, 4, 9 }, { 'S', 1, 6, 12, 10 }, { 'S', 9, 7, 13, 14 }, { 'S', 0, 11, 12, 15 },
        { 'T', 0, 0, 13, 4 }, { 'T', 4, 0, 9, 15 },
        { 'J', 9, 0, 13, 14 }, { 'J', 1, 11, 12, 15 }, { 'J', 0, 8, 4, 14 },
        { 'I', 0, 0, 4, 15 },
        { 'F', 0, 0, 13, 4 }, { 'F', 0, 0, 4, 15 }, { 'F', 0, 6, 11, 10 },
        { 'U', 0, 0, 4, 14 }, { 'U', 9, 0, 13, 14 }, { 'U', 1, 11, 12, 15 },
        { 'L', 0, 0, 4, 15 }, { 'L', 0, 11, 13, 15 },
        { 'N', 0, 0, 4, 15 }, { 'N', 9, 0, 13, 15 }, { 'N', 3, 2, 6, 6 }, { 'N', 5, 5, 8, 9 }, { 'N', 7, 8, 10, 12 },
    };
    static const GXColor all = { 0xFF, 0xFF, 0xFF, 0xFF };
    int width = -3, at, x, y;
    unsigned k;
    const char* c;
    for (c = word; *c; c++) {
        width += *c == 'I' ? 7 : 16;
    }
    for (y = 0; y < 16; y++) {
        for (x = 0; x < TAB_PW; x++) {
            texel(px, TAB_PW, x, y, all, 0.0F);
        }
    }
    at = TAB_PW - 1 - width;           /* against the right end, as MUSIC in its step */
    for (c = word; *c; c++) {
        for (k = 0; k < sizeof stroke / sizeof stroke[0]; k++) {
            for (y = stroke[k].y0; stroke[k].c == *c && y < stroke[k].y1; y++) {
                for (x = stroke[k].x0; x < stroke[k].x1; x++) {
                    texel(px, TAB_PW, at + x, y, all, 1.0F);
                }
            }
        }
        at += *c == 'I' ? 7 : 16;
    }
    DCFlushRange(px, TAB_PW * 16 * 2);
}

/* A joint of the model once more, by itself. */
static HSD_JObj* again(HSD_Joint* desc)
{
    HSD_Joint only = *desc;
    only.next = NULL;
    only.child = NULL;
    return HSD_JObjLoadJoint(&only);
}

static HSD_Text* text(float size)
{
    HSD_Text* t = HSD_SisLib_803A6754(0, gl.canvas);
    if (t != NULL) {
        t->font_size.x = size;
        t->font_size.y = size;
        t->default_kerning = 1;
        t->hidden = 1;
    }
    return t;
}

static int line_open(Line* l, float size, int centred)
{
    l->text = text(size);
    if (l->text == NULL) {
        return 0;
    }
    l->size = size;
    l->text->default_alignment = centred;
    l->id = HSD_SisLib_803A6B98(l->text, 0.0F, 0.0F, "%s", " ");
    return 1;
}

static HSD_GObj* drawn(HSD_JObj* jobj)
{
    HSD_GObj* gobj = GObj_Create(0xE, 0x1A, 0);
    if (gobj != NULL) {
        HSD_GObjObject_80390A70(gobj, HSD_GObj_JObjKind, jobj);
        GObj_SetupGXLink(gobj, HSD_GObj_JObjCallback, 2, 0);
    }
    return gobj;
}

/* rect: the disc's rectangle in the model. */
static int plate_open(Plate* p, HSD_Joint* rect, void* px, int w, int h)
{
    p->jobj = again(rect);
    picture_desc(&p->desc, px, w, h);
    HSD_JObjSetFlagsAll(p->jobj, JOBJ_HIDDEN);
    return drawn(p->jobj) != NULL;
}

/* x, y: its middle; both and the size in the 640 x 480 picture's pixels. */
static void plate_show(Plate* p, int shown, float x, float y, float w, float h)
{
    if (!shown || h <= 0.0F) {
        HSD_JObjSetFlagsAll(p->jobj, JOBJ_HIDDEN);
        return;
    }
    HSD_JObjClearFlagsAll(p->jobj, JOBJ_HIDDEN);
    show_picture(p->jobj, &p->desc);
    HSD_JObjSetTranslateX(p->jobj, UX(x));
    HSD_JObjSetTranslateY(p->jobj, UY(y));
    HSD_JObjSetTranslateZ(p->jobj, 0.0F);
    HSD_JObjSetScaleX(p->jobj, UX(w) / RECT_W);
    HSD_JObjSetScaleY(p->jobj, UX(h) / RECT_H);
}

/* A tab at a row's step: x, y its middle. */
static void tab_show(Plate* p, int shown, float x, float y, GXColor color)
{
    plate_show(p, shown, x, y, TAB_SIZE, TAB_SIZE / 4);
    if (p->jobj->u.dobj != NULL) {
        HSD_Material* m = p->jobj->u.dobj->mobj->mat;
        m->diffuse.r = color.r;
        m->diffuse.g = color.g;
        m->diffuse.b = color.b;
    }
}

static int row_open(Row* r, HSD_Joint* joint, HSD_AnimJoint* anim, HSD_MatAnimJoint* mat, HSD_ShapeAnimJoint* shape)
{
    HSD_Joint only;
    HSD_JObj *label = NULL, *arrows = NULL;
    int i = (int) (r - gl.row);

    r->place = HSD_JObjAlloc();
    HSD_JObjSetFlags(r->place, JOBJ_CLASSICAL_SCALE);
    only = *joint;                 /* the row alone, without the sound effect row after it */
    only.next = NULL;
    r->model = HSD_JObjLoadJoint(&only);
    HSD_JObjAddAnimAll(r->model, anim, mat, shape);
    HSD_JObjReqAnimAll(r->model, 0.0F);
    HSD_JObjAnimAll(r->model);
    lb_80011E24(r->model, &r->disc, J_DISC, -1);
    lb_80011E24(r->model, &r->glow, J_GLOW, -1);
    lb_80011E24(r->model, &label, J_LABEL, -1);
    lb_80011E24(r->model, &arrows, J_ARROWS, -1);
    if (r->disc == NULL || r->glow == NULL || label == NULL || arrows == NULL) {
        return 0;
    }
    HSD_JObjSetFlagsAll(label, JOBJ_HIDDEN);
    HSD_JObjSetFlagsAll(arrows, JOBJ_HIDDEN);
    r->badges = again(joint->child->next);   /* the disc's rectangle */
    r->back = again(joint->child->next);
    HSD_JObjAddChild(r->place, r->back);     /* drawn before the model */
    HSD_JObjAddChild(r->place, r->model);
    HSD_JObjAddChild(r->place, r->badges);
    if (drawn(r->place) == NULL) {
        return 0;
    }

    picture_desc(&r->head_desc, head_px[i], MP_GROUP_HEAD_SIZE, MP_GROUP_HEAD_SIZE);
    picture_desc(&r->badges_desc, badges_px[i], MP_GROUP_BADGES_W, MP_GROUP_BADGES_H);
    r->name = text(0.62F);
    r->note = text(0.62F);
    if (r->name == NULL || r->note == NULL) {
        return 0;
    }
    r->name->default_fitting = 1;
    r->name->box_size_y = 32.0F;
    r->name_id = HSD_SisLib_803A6B98(r->name, 0.0F, 0.0F, "%s", " ");
    r->note->default_alignment = 2;     /* right, as the Sound Test's song title */
    r->note_id = HSD_SisLib_803A6B98(r->note, 0.0F, 0.0F, "%s", " ");
    r->lit = -1;
    HSD_JObjSetFlagsAll(r->place, JOBJ_HIDDEN);
    return 1;
}

static void set_text(HSD_Text* t, int id, char* now, int size, const char* words, GXColor color)
{
    char sis[96];
    mp_platform_slippi_ui_sis(words, sis, sizeof sis);
    if (strncmp(now, sis, (size_t) size - 1) != 0) {
        snprintf(now, (size_t) size, "%s", sis);
        HSD_SisLib_803A70A0(t, id, "%s", sis);
    }
    HSD_SisLib_803A74F0(t, id, &color);
}

static void line_show(Line* l, int shown, float x, float y, const char* words, GXColor color)
{
    l->text->hidden = !shown;
    l->text->pos_x = 320.0F + x;
    l->text->pos_y = y - TEXT_MID * l->size;
    if (shown) {
        set_text(l->text, l->id, l->now, sizeof l->now, words, color);
    }
}

/* The Sound Test's selected and plain colours: its colour animations' frames 1 and 0, held still, while the joint's own
 * animation (the row opening) stays where it is. */
static void row_light(Row* r, int lit)
{
    float opened = mn_8022F298(r->model);
    if (r->lit == lit) {
        return;
    }
    r->lit = lit;
    HSD_JObjReqAnimAll(r->model, (float) lit);
    mn_8022F3D8(r->model, 0xFF, 0x420);
    HSD_JObjAnimAll(r->model);
    HSD_JObjReqAnim(r->model, opened);
    HSD_JObjAnim(r->model);
    HSD_JObjReqAnimAll(r->glow, 0.0F);
    mn_8022F3D8(r->glow, 0xFF, MOBJ_MASK);
    HSD_JObjAnimAll(r->glow);
}

/* A full game's highlight: every part of the model that the selected colour made gold is a light grey. Repeated after
 * the glow's animation, which writes the same fields. */
static void row_grey(HSD_JObj* jobj)
{
    for (; jobj != NULL; jobj = jobj->next) {
        HSD_DObj* dobj;
        for (dobj = jobj->u.dobj; dobj != NULL; dobj = dobj->next) {
            if (dobj->mobj != NULL && dobj->mobj->mat != NULL) {
                dobj->mobj->mat->diffuse.r = light.r;
                dobj->mobj->mat->diffuse.g = light.g;
                dobj->mobj->mat->diffuse.b = light.b;
            }
        }
        row_grey(jobj->child);
    }
}

/* One of our own rectangles, on the row's plane (the model's root is off its joint's origin; ours are beside it). */
static void place_picture(HSD_JObj* jobj, float x, float y, float sx, float sy)
{
    HSD_JObjSetTranslateX(jobj, ROOT_X + x);
    HSD_JObjSetTranslateY(jobj, ROOT_Y + y);
    HSD_JObjSetTranslateZ(jobj, ROOT_Z);
    HSD_JObjSetScaleX(jobj, sx);
    HSD_JObjSetScaleY(jobj, sy);
}

static unsigned game_key(const MpGroupListRow* g)
{
    return (unsigned) g->key[0] << 24 | (unsigned) g->key[1] << 16 | (unsigned) g->key[2] << 8 | g->key[3];
}

static int game_full(const MpGroupListRow* g)
{
    return g->max > 0 && g->players >= g->max;
}

/* g: the game this row shows (games.row[game]), NULL for none. */
static void row_frame(Row* r, int i, const MpGroupListRow* g, int game, int selected)
{
    unsigned key = g != NULL ? game_key(g) : 0;
    float y = ROW_Y - ROW_STEP * (float) i;
    int opened, full;
    float open_by;

    if ((g != NULL) != r->used || key != r->key) {
        if (g != NULL && !r->used) {
            HSD_JObjReqAnim(r->model, 0.0F);   /* a row that was not there opens */
            HSD_JObjAnim(r->model);
        }
        r->used = g != NULL;
        r->key = key;
        r->lit = -1;               /* another game: its highlight sweeps in again */
        r->head_have = r->badges_have = 0;
        memset(head_px[i], 0, sizeof head_px[i]);
        DCFlushRange(head_px[i], sizeof head_px[i]);
    }
    if (g == NULL) {
        HSD_JObjSetFlagsAll(r->place, JOBJ_HIDDEN);
        r->name->hidden = r->note->hidden = 1;
        tab_show(&gl.join_tab[i], 0, 0.0F, 0.0F, tab_grey);
        return;
    }
    HSD_JObjClearFlagsAll(r->place, JOBJ_HIDDEN);
    {
        HSD_JObj* off = NULL;
        lb_80011E24(r->model, &off, J_LABEL, -1);
        HSD_JObjSetFlagsAll(off, JOBJ_HIDDEN);
        lb_80011E24(r->model, &off, J_ARROWS, -1);
        HSD_JObjSetFlagsAll(off, JOBJ_HIDDEN);
    }
    full = game_full(g);
    if (full != r->full) {
        r->full = full;
        r->lit = -1;               /* its colours again, from the model's */
    }
    row_light(r, selected);
    open_by = mn_8022EE84(r->model, &opening, MOBJ_MASK) / OPEN_FRAME;
    opened = open_by >= 1.0F;
    open_by = open_by < 0.0F ? 0.0F : open_by > 1.0F ? 1.0F : open_by;
    if (selected) {
        (void) mn_8022EC18(r->glow, &glowing, MOBJ_MASK);   /* sweeps over the row once, then stays */
    } else {
        HSD_JObjSetFlagsAll(r->glow, JOBJ_HIDDEN);
    }

    if (selected && full) {
        row_grey(r->model->child);
    }

    /* the pictures */
    {
        unsigned have = mp_platform_group_list_head(game, r->head_have, head_px[i]);
        if (have != r->head_have) {
            r->head_have = have;
            DCFlushRange(head_px[i], sizeof head_px[i]);
        }
        have = mp_platform_group_list_badges(game, r->badges_have, badges_px[i]);
        if (have != r->badges_have) {
            r->badges_have = have;
            DCFlushRange(badges_px[i], sizeof badges_px[i]);
        }
    }
    if (!opened) {
        HSD_JObjSetFlagsAll(r->badges, JOBJ_HIDDEN);
    }
    show_picture(r->disc, &r->head_desc);
    show_picture(r->badges, &r->badges_desc);
    show_picture(r->back, &gl.back_desc);
    HSD_JObjSetScaleX(r->disc, HEAD_SCALE * SCALE / SCALE_X);     /* a head and the badges keep their shape */
    HSD_JObjSetScaleY(r->disc, HEAD_SCALE);
    place_picture(r->badges, BADGES_X, BADGES_Y, BADGES_SX * SCALE / SCALE_X, BADGES_SY);
    place_picture(r->back, BACK_X, 0.0F, BACK_SX * open_by, BACK_SY * open_by);

    /* where it is */
    HSD_JObjSetScaleX(r->place, SCALE_X);
    HSD_JObjSetScaleY(r->place, SCALE);
    HSD_JObjSetScaleZ(r->place, SCALE);
    HSD_JObjSetTranslateX(r->place, ROW_X - SCALE_X * ROOT_X);
    HSD_JObjSetTranslateY(r->place, y - SCALE * ROOT_Y);
    HSD_JObjSetTranslateZ(r->place, -SCALE * ROOT_Z);

    /* the words */
    r->name->hidden = r->note->hidden = !opened;
    r->name->pos_x = TEXT_X(ROW_X + SCALE_X * 3.1F);
    r->name->pos_y = TEXT_Y(y + NAME_UP);
    r->note->pos_x = TEXT_X(ROW_X + SCALE_X * 17.1F);
    r->note->pos_y = TEXT_Y(y + NAME_UP);
    gl.join_tab[i].desc.image_ptr = tab_px[full ? 2 : 1];
    tab_show(&gl.join_tab[i], opened, PX * (ROW_X + SCALE_X * 15.0F), 240.0F - PX * (y - SCALE * 1.95F),
             !selected ? tab_grey : full ? light : gold);
    /* a longer name is squeezed, clear of the corner (the box is in the font's own units) */
    r->name->box_size_x = (g->playing && !full ? 140.0F : 250.0F) / 0.62F;
    set_text(r->name, r->name_id, r->name_now, sizeof r->name_now, g->host[0] ? g->host : "3DS",
             !selected ? white : full ? light : gold);
    set_text(r->note, r->note_id, r->note_now, sizeof r->note_now, g->playing && !full ? "In match" : " ", grey);
}

void mp_group_list_scene(int canvas)
{
    HSD_Joint *joint = NULL, *rect;
    HSD_AnimJoint *anim = NULL;
    HSD_MatAnimJoint *mat = NULL;
    HSD_ShapeAnimJoint *shape = NULL;
    int i;

    memset(&gl, 0, sizeof gl);
    mp_platform_group_list_touch(1);       /* until everything here is made */
    gl.canvas = canvas;
    gl.wait = 10;
    gl.archive = lbArchive_80016DBC("MnMaAll", &joint, "MenMainConTs_Top_joint", &anim, "MenMainConTs_Top_animjoint",
                                    &mat, "MenMainConTs_Top_matanim_joint", &shape, "MenMainConTs_Top_shapeanim_joint", 0);
    if (gl.archive == NULL || joint == NULL || anim == NULL || mat == NULL || shape == NULL || joint->child == NULL ||
        joint->child->next == NULL)
    {
        mp_platform_log("group: top list: the Sound Test's model is missing; the bottom screen's list alone\n");
        return;
    }
    make_back();
    make_host(0);
    make_host(1);
    make_glow();
    make_box();
    make_orb();
    make_more();
    make_tab(tab_px[0], "HOST");
    make_tab(tab_px[1], "JOIN");
    make_tab(tab_px[2], "FULL");
    picture_desc(&gl.back_desc, back_px, BACK_W, BACK_H);
    /* drawn in this order: the box is behind the rows */
    rect = joint->child->next->child->next;
    if (!plate_open(&gl.box, rect, box_px, BOX_PW, BOX_PH) || !plate_open(&gl.host[0], rect, host_px[0], HOST_PW, HOST_PH) ||
        !plate_open(&gl.host[1], rect, host_px[1], HOST_PW, HOST_PH) ||
        !plate_open(&gl.glow[0], rect, glow_px[0], GLOW_PW, HOST_PH) ||
        !plate_open(&gl.glow[1], rect, glow_px[1], GLOW_PW, HOST_PH) ||
        !plate_open(&gl.glow[2], rect, glow_px[2], GLOW_PW, HOST_PH) ||
        !plate_open(&gl.orb, rect, orb_px, ORB_P, ORB_P) ||
        !plate_open(&gl.me_head, rect, me_px, MP_GROUP_HEAD_SIZE, MP_GROUP_HEAD_SIZE) || !line_open(&gl.me, 0.7F, 0) ||
        !line_open(&gl.looking, 0.7F, 1))
    {
        mp_platform_log("group: top list: a part could not be made; the bottom screen's list alone\n");
        return;
    }
    for (i = 0; i < GR_LIST_ROWS; i++) {
        if (!row_open(&gl.row[i], joint->child->next, anim->child->next, mat->child->next, shape->child->next)) {
            mp_platform_log("group: top list: a row could not be made; the bottom screen's list alone\n");
            return;
        }
    }
    for (i = 0; i < GR_LIST_ROWS; i++) {
        plate_open(&gl.join_tab[i], rect, tab_px[1], TAB_PW, 16);
    }
    for (i = 0; i < 2; i++) {
        plate_open(&gl.more[i], rect, more_px[i], 16, 8);
    }
    plate_open(&gl.host_tab, rect, tab_px[0], TAB_PW, 16);
    gl.up = 1;
    mp_platform_group_list_touch(0);
    mp_platform_log("group: top list up\n");
}

void mp_group_list_exit(void)
{
    if (gl.archive != NULL) {
        lbArchive_80016EFC(gl.archive);
    }
    memset(&gl, 0, sizeof gl);
}

static void log_entry(const char* what)
{
    char line[96];
    int i = gl.list.sel;
    snprintf(line, sizeof line, "group: top list: %s %d (%s)\n", what, i, i > 0 ? games.row[i - 1].host : "Host");
    mp_platform_log(line);
}

/* The host's row is selected: its line stretches from the head to the row's ends once, then stays. */
static void host_glow(int on)
{
    float by, left, right;
    if (!on) {
        gl.host_glow = 0;
    } else if (gl.host_glow < HOST_GLOW_FRAMES) {
        gl.host_glow++;
    }
    by = (float) gl.host_glow / HOST_GLOW_FRAMES;
    left = HOST_HEX_X - HOST_GLOW_FROM;
    right = HOST_HEX_X + HOST_GLOW_FROM;
    left += (HOST_X - HOST_BODY - 14.0F - left) * by;
    right += (HOST_X + HOST_BODY + 14.0F - right) * by;
    plate_show(&gl.glow[0], on, left + GLOW_W / 2, HOST_Y, GLOW_W, HOST_H);
    plate_show(&gl.glow[1], on, right - GLOW_W / 2, HOST_Y, GLOW_W, HOST_H);
    plate_show(&gl.glow[2], on, (left + right) / 2, HOST_Y, right - left - 2.0F * GLOW_W, HOST_H);
}

/* Everything but the games' rows. */
static void parts_frame(int n)
{
    int host = gl.list.sel == 0, open, looking;
    float by;
    if (!games.up) {
        gl.opened = 0;
    } else if (gl.opened < PART_FRAMES) {
        gl.opened++;
    }
    by = (float) gl.opened / PART_FRAMES;
    open = gl.opened == PART_FRAMES;
    looking = open && n == 0;
    plate_show(&gl.host[0], !host, HOST_X, HOST_Y, HOST_W, HOST_H * by);
    plate_show(&gl.host[1], host, HOST_X, HOST_Y, HOST_W, HOST_H * by);
    host_glow(host && open);
    if (games.up) {
        unsigned have = mp_platform_group_list_head(-1, gl.me_have, me_px);
        if (have != gl.me_have) {
            gl.me_have = have;
            DCFlushRange(me_px, sizeof me_px);
        }
    }
    plate_show(&gl.me_head, open, HOST_HEX_X, HOST_Y, HOST_HEAD, HOST_HEAD);
    line_show(&gl.me, open, HOST_NAME_X, HOST_Y, games.me[0] ? games.me : " ", host ? gold : white);
    plate_show(&gl.box, 1, 0.0F, BOX_Y, BOX_W, BOX_H * by);
    plate_show(&gl.more[0], open && gl.list.top > 1, MORE_X, MORE_UP_Y, MORE_W, MORE_H);
    plate_show(&gl.more[1], open && gl.list.top - 1 + GR_LIST_ROWS < n, MORE_X, MORE_DOWN_Y, MORE_W, MORE_H);
    tab_show(&gl.host_tab, open, 162.0F, HOST_Y + 23.0F, host ? gold : tab_grey);
    plate_show(&gl.orb, looking, 0.0F, ORB_Y, ORB_SIZE, ORB_SIZE);
    line_show(&gl.looking, looking, 0.0F, LOOKING_Y, "Looking for nearby games", white);
    gl.turn = looking ? (gl.turn + 1) % (ORB_TURN + ORB_REST) : 0;
    by = gl.turn < ORB_TURN ? (float) gl.turn / ORB_TURN : 0.0F;
    HSD_JObjSetRotationZ(gl.orb.jobj, -6.2831853F * by * by * (3.0F - 2.0F * by));   /* starts and stops softly */
}

void mp_group_list_frame(unsigned held, unsigned pressed, int input)
{
    unsigned keys[MP_GROUP_LIST_MAX];
    int i, n;

    if (!gl.up) {
        return;
    }
    mp_platform_group_list_get(&games);
    n = games.count;
    for (i = 0; i < n; i++) {
        keys[i] = game_key(&games.row[i]);
    }
    gr_list_sync(&gl.list, keys, n);
    if (gl.wait > 0) {
        gl.wait--;
    } else if (input && games.up && !games.busy) {
        int delta = held & (PAD_BUTTON_UP | PAD_STICK_UP) ? -1 : held & (PAD_BUTTON_DOWN | PAD_STICK_DOWN) ? 1 : 0;
        if (delta != 0 && gr_list_move(&gl.list, keys, n, delta)) {
            lbAudioAx_80024030(2);
            log_entry("selected");
        }
        if ((pressed & PAD_BUTTON_A) && gr_list_can_pick(&gl.list)) {
            const MpGroupListRow* g = gl.list.sel > 0 ? &games.row[gl.list.sel - 1] : NULL;
            if (g != NULL && game_full(g)) {
                log_entry("full");
                lbAudioAx_80024030(3);         /* the menus' error sound */
            } else if (g != NULL) {
                log_entry("picked");
                lbAudioAx_80024030(1);
                mp_platform_group_list_join(gl.list.sel - 1);
            } else {
                log_entry("picked");
                lbAudioAx_80024030(1);
                mp_platform_group_list_host();
            }
        }
    }
    parts_frame(n);
    for (i = 0; i < GR_LIST_ROWS; i++) {
        int game = gl.list.top - 1 + i;
        row_frame(&gl.row[i], i, games.up && game < n ? &games.row[game] : NULL, game, game + 1 == gl.list.sel);
    }
}
