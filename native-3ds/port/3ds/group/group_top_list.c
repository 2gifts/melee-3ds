/* The top screen's list of games on "Choose a game.", native side: what it shows (from group_view) and its pictures as
 * GameCube textures, the hosts' Mii heads (mii_icon.c) and a badge per port (the bottom screen's stock icons on small
 * hexagons in the port's colour). The engine side is port/engine/group/game_list.c. Engine thread only. */
#include <string.h>
#include <group_bridge.h>
#include "group_menu.h"

const uint32_t *mp_group_mii_icon(uint32_t key, uint16_t crc, const unsigned char *mii);                       /* mii_icon.c */
int mp_stock_pixels(int fighter, unsigned costume, const uint16_t **rgb, const unsigned char **alpha);   /* bottom_draw.c */

#define MY_MII_KEY 0xFFFFFFFFu     /* as bottom_draw.c's: this console's own head */
enum { HEAD_NONE, HEAD_EMBLEM, HEAD_MII };
/* tests: the heads last given out: 0 none yet, 1 the emblem, 2 the Mii; [0] this console's own, [1 + i] game i's */
unsigned char mp_group_top_head[1 + GROUP_KEEP];

void group_list_get(MpGroupList *out)
{
    const GroupView *v = group_view();
    memset(out, 0, sizeof(*out));
    out->up = v->page == GROUP_PAGE_LIST;
    out->busy = v->busy != 0;
    memcpy(out->me, v->my_name, sizeof(out->me));
    out->me[sizeof(out->me) - 1] = 0;
    int n = v->count < GROUP_KEEP ? v->count : GROUP_KEEP;
    if (n > MP_GROUP_LIST_MAX) n = MP_GROUP_LIST_MAX;
    if (!out->up) n = 0;
    out->count = (unsigned char)n;
    for (int i = 0; i < n; ++i) {
        const group_game *g = &v->row[i];
        MpGroupListRow *r = &out->row[i];
        for (int k = 0; k < 4; ++k) r->key[k] = (unsigned char)(g->key >> (24 - 8 * k));
        r->players = (unsigned char)g->players;
        r->max = (unsigned char)g->max;
        r->playing = g->beacon.phase == LOBBY_MATCH || g->beacon.phase == LOBBY_RESULTS;
        memcpy(r->host, g->host, sizeof(r->host));
        r->host[sizeof(r->host) - 1] = 0;
    }
}

/* One texel of an RGB5A3 texture w wide (4 x 4 tiles, big-endian). r, g, b, a: 0..255. */
static void texel(unsigned char *out, int w, int x, int y, unsigned r, unsigned g, unsigned b, unsigned a)
{
    unsigned v = a >= 0xF0 ? 0x8000u | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3
                           : (a >> 5) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4;
    unsigned at = (unsigned)((y / 4) * (w / 4) + x / 4) * 32 + (unsigned)((y % 4) * 4 + x % 4) * 2;
    out[at] = (unsigned char)(v >> 8);
    out[at + 1] = (unsigned char)v;
}

static void emblem(unsigned char *out)
{
    const uint16_t *rgb;
    const unsigned char *alpha;
    int size = 32, from = (MP_GROUP_HEAD_SIZE - size) / 2;
    if (!mp_stock_pixels(-1, 0, &rgb, &alpha)) return;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            texel(out, MP_GROUP_HEAD_SIZE, from + x, from + y, 150, 165, 205, alpha[(y * 24 / size) * 24 + x * 24 / size] * 255u / 32);
}

unsigned group_list_head(int i, unsigned have, unsigned char *out)
{
    const GroupView *v = group_view();
    const uint32_t *px = NULL;
    const int d = MP_GROUP_HEAD_SIZE;
    if (i < 0) {
        if (v->my_has_mii) px = mp_group_mii_icon(MY_MII_KEY, v->my_mii_crc, v->my_mii);
    } else if (i < v->count && i < GROUP_KEEP && v->row[i].has_mii) {
        px = mp_group_mii_icon(v->row[i].key, v->row[i].mii_crc, v->row[i].mii);
    }
    unsigned state = px ? HEAD_MII : HEAD_EMBLEM;
    if (i < GROUP_KEEP) mp_group_top_head[i < 0 ? 0 : 1 + i] = (unsigned char)state;
    if (state == have) return have;
    memset(out, 0, MP_GROUP_HEAD_BYTES);
    if (!px) {
        emblem(out);
        return state;
    }
    for (int y = 0; y < d; ++y)
        for (int x = 0; x < d; ++x) {     /* 64 to 48, box filtered with the alpha as the weight */
            int x0 = x * 64 / d, x1 = ((x + 1) * 64 + d - 1) / d, y0 = y * 64 / d, y1 = ((y + 1) * 64 + d - 1) / d;
            unsigned r = 0, g = 0, b = 0, a = 0, n = 0;
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx, ++n) {
                    uint32_t p = px[sy * 64 + sx];
                    unsigned pa = p & 255;
                    r += (p >> 24) * pa;
                    g += (p >> 16 & 255) * pa;
                    b += (p >> 8 & 255) * pa;
                    a += pa;
                }
            if (a) texel(out, d, x, y, r / a, g / a, b / a, a / n);
        }
    return state;
}

/* How far (x, y) is inside a hexagon with its points left and right, filling a 24 x 24 cell less a pixel: < 0 outside,
 * else in quarter pixels. Coordinates in half pixels from the centre. */
static int hex_depth(int x, int y)
{
    if (x < 0) x = -x;
    if (y < 0) y = -y;
    int flat = 2 * (20 - y);                       /* the top and bottom edges: 10 px from the centre */
    int slant = (23 * 7 - 7 * x - 4 * y) / 4;      /* the slanted ones (7:4 is close to the square root of 3) */
    return flat < slant ? flat : slant;
}

unsigned group_list_badges(int i, unsigned have, unsigned char *out)
{
    static const unsigned char port_color[4][3] = {{246, 73, 75}, {70, 149, 255}, {247, 194, 51}, {68, 211, 127}};
    static const unsigned char team_color[3][3] = {{246, 73, 75}, {70, 149, 255}, {68, 211, 127}};
    const GroupView *v = group_view();
    const lobby_beacon *b;
    unsigned hash = 2166136261u;
    const uint16_t *rgb;
    const unsigned char *alpha;
    if (i < 0 || i >= v->count || i >= GROUP_KEEP) return have;
    b = &v->row[i].beacon;
    int art = mp_stock_pixels(-1, 0, &rgb, &alpha);
    hash = (hash ^ b->teams ^ (unsigned)art << 1) * 16777619u;
    for (unsigned k = 0; k < sizeof(b->slot); ++k) hash = (hash ^ ((const unsigned char *)b->slot)[k]) * 16777619u;
    hash |= 1;                                     /* never 0, "nothing yet" */
    if (hash == have) return have;
    memset(out, 0, MP_GROUP_BADGES_BYTES);
    for (int p = 0; p < LOBBY_SLOTS; ++p) {
        int kind = b->slot[p].kind, empty = kind == LOBBY_EMPTY, cpu = kind == LOBBY_CPU;
        const unsigned char *c = b->teams && b->slot[p].team < 3 ? team_color[b->slot[p].team] : port_color[p];
        static const unsigned char grey[3] = {120, 130, 150};
        int icon = !empty && b->slot[p].chosen == 1 && mp_stock_pixels(b->slot[p].fighter, b->slot[p].costume, &rgb, &alpha);
        if (cpu || empty) c = grey;
        for (int y = 0; y < 24; ++y)
            for (int x = 0; x < 24; ++x) {
                int in = hex_depth(2 * x - 23, 2 * y - 23);
                if (in < 0) continue;
                unsigned r, g, bl, a;
                if (in < 6) { r = c[0]; g = c[1]; bl = c[2]; a = empty ? 110 : 255; }          /* the rim */
                else if (empty) continue;
                else { r = c[0] * 2u / 5; g = c[1] * 2u / 5; bl = c[2] * 2u / 5; a = 255; }
                if (icon && x >= 3 && x < 21 && y >= 3 && y < 21) {                          /* 18 px in the middle */
                    unsigned at = (unsigned)((y - 3) * 24 / 18 * 24 + (x - 3) * 24 / 18), w = alpha[at];
                    unsigned q = rgb[at];
                    r = (r * (32 - w) + (q >> 11) * 255 / 31 * w) / 32;
                    g = (g * (32 - w) + (q >> 5 & 63) * 255 / 63 * w) / 32;
                    bl = (bl * (32 - w) + (q & 31) * 255 / 31 * w) / 32;
                }
                texel(out, MP_GROUP_BADGES_W, p * 24 + x, y, r, g, bl, a);
            }
    }
    return hash;
}
