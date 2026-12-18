#ifndef MP_SHOOT_LABEL_H
#define MP_SHOOT_LABEL_H
#include <stdint.h>
#include <string.h>
/* The pause legend's Z texture is one 80x36 IA4 image: the Z button on top
 * and "RETRY" on a bar below it. Modes without Retry show the same button
 * with "SHOOT" (the pause screenshot). The label is built from the player's
 * own pause textures: S from the L/R/A/START legend's "RESET", T from
 * "RETRY", and H and O drawn here in the same 10-pixel block style.
 *
 * GX IA4: one byte per texel (alpha high nibble, intensity low), stored in
 * 8x4-texel tiles of 32 bytes; rows of tiles cover the padded width. */
#define MP_SHOOT_WIDTH 80u
#define MP_SHOOT_HEIGHT 36u
#define MP_SHOOT_LEGEND_WIDTH 124u /* the L/R/A/START texture */
#define MP_SHOOT_LEGEND_HEIGHT 36u
#define MP_SHOOT_TOP 25u /* label rows 25..34 */
#define MP_SHOOT_ROWS 10u

static inline unsigned mp_ia4_size(unsigned width, unsigned height)
{
    return ((width + 7) / 8) * ((height + 3) / 4) * 32;
}
static inline unsigned mp_ia4_at(unsigned width, unsigned x, unsigned y)
{
    return ((y / 4) * ((width + 7) / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8;
}

/* '#': the label ink, '+': its anti-aliased edge, other: the bar. */
static const char mp_shoot_h[MP_SHOOT_ROWS][13] = {
    "#####  #####", "#####  #####", "#####  #####", "#####  #####", "############",
    "############", "#####  #####", "#####  #####", "#####  #####", "#####  #####",
};
static const char mp_shoot_o[MP_SHOOT_ROWS][13] = {
    "+##########+", "############", "#####  #####", "#####  #####", "#####  #####",
    "#####  #####", "#####  #####", "#####  #####", "############", "+##########+",
};

/* z and legend: the original textures (MP_SHOOT_WIDTH x MP_SHOOT_HEIGHT
 * and MP_SHOOT_LEGEND_WIDTH x MP_SHOOT_LEGEND_HEIGHT); out: a new
 * MP_SHOOT_WIDTH x MP_SHOOT_HEIGHT texture. */
static void mp_shoot_label(const uint8_t* z, const uint8_t* legend, uint8_t* out)
{
    memcpy(out, z, mp_ia4_size(MP_SHOOT_WIDTH, MP_SHOOT_HEIGHT));
    /* Sample colors from RETRY itself: bar, ink and an edge pixel. */
    uint8_t bar = z[mp_ia4_at(MP_SHOOT_WIDTH, 12, 27)];
    uint8_t ink = z[mp_ia4_at(MP_SHOOT_WIDTH, 7, 27)];
    uint8_t edge = z[mp_ia4_at(MP_SHOOT_WIDTH, 16, 25)];
    for (unsigned y = MP_SHOOT_TOP; y < MP_SHOOT_TOP + MP_SHOOT_ROWS; ++y)
        for (unsigned x = 5; x < 79; ++x) out[mp_ia4_at(MP_SHOOT_WIDTH, x, y)] = bar;
    unsigned x = 6;
    /* S: RESET's first letter (legend columns 80..91). */
    for (unsigned y = MP_SHOOT_TOP; y < MP_SHOOT_TOP + MP_SHOOT_ROWS; ++y)
        for (unsigned i = 0; i < 12; ++i)
            out[mp_ia4_at(MP_SHOOT_WIDTH, x + i, y)] = legend[mp_ia4_at(MP_SHOOT_LEGEND_WIDTH, 80 + i, y)];
    x += 14;
    const char (*glyphs[3])[13] = {mp_shoot_h, mp_shoot_o, mp_shoot_o};
    for (unsigned g = 0; g < 3; ++g, x += 14)
        for (unsigned r = 0; r < MP_SHOOT_ROWS; ++r)
            for (unsigned i = 0; i < 12; ++i) {
                char c = glyphs[g][r][i];
                out[mp_ia4_at(MP_SHOOT_WIDTH, x + i, MP_SHOOT_TOP + r)] = c == '#' ? ink : c == '+' ? edge : bar;
            }
    /* T: RETRY's third letter (columns 33..45). */
    for (unsigned y = MP_SHOOT_TOP; y < MP_SHOOT_TOP + MP_SHOOT_ROWS; ++y)
        for (unsigned i = 0; i < 13; ++i)
            out[mp_ia4_at(MP_SHOOT_WIDTH, x + i, y)] = z[mp_ia4_at(MP_SHOOT_WIDTH, 33 + i, y)];
}
#endif
