#ifndef MP_MPO_H
#define MP_MPO_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
/* Stereo pictures as MPO files (CIPA DC-007 Multi-Picture Format): the left
 * and right JPEGs back to back. The first carries an APP2 "MPF" index of
 * both images; each carries an APP2 with its own attributes. The 3DS saves
 * its 3D photos this way, in DCIM/nnnNIN03/HNI_nnnn.MPO.
 *
 * Also the eye images around it (mp_shot_rgb_rows). */

#define MP_MPO_FOLDER "sdmc:/DCIM"
#define MP_MPO_FOLDER_SUFFIX "NIN03" /* nnnNIN03 */
#define MP_MPO_PREFIX "HNI_"
#define MP_MPO_LAST_FILE 9999u
#define MP_MPO_LAST_FOLDER 999u
#define MP_SCREEN_WIDTH 400u
#define MP_SCREEN_HEIGHT 240u

static inline void mp_mpo_be16(uint8_t* p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static inline void mp_mpo_be32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
/* An IFD entry: tag, type, count, then the value or its offset. */
static inline uint8_t* mp_mpo_entry(uint8_t* p, unsigned tag, unsigned type, uint32_t count, uint32_t value)
{
    mp_mpo_be16(p, tag); mp_mpo_be16(p + 2, type); mp_mpo_be32(p + 4, count);
    mp_mpo_be32(p + 8, value);
    return p + 12;
}
/* MPFVersion: the four characters "0100". */
static inline uint8_t* mp_mpo_version(uint8_t* p)
{
    mp_mpo_entry(p, 0xb000, 7, 4, 0);
    memcpy(p + 8, "0100", 4);
    return p + 12;
}

/* Where the MPF segment goes: after SOI and any APP0/APP1 that follow it
 * (Exif and JFIF come first). 0 if the data is not a JPEG. */
static size_t mp_mpo_insert_at(const uint8_t* jpeg, size_t size)
{
    if (size < 4 || jpeg[0] != 0xff || jpeg[1] != 0xd8) return 0;
    size_t at = 2;
    while (at + 4 <= size && jpeg[at] == 0xff && (jpeg[at + 1] == 0xe0 || jpeg[at + 1] == 0xe1)) {
        size_t length = ((size_t) jpeg[at + 2] << 8) | jpeg[at + 3];
        if (length < 2 || at + 2 + length > size) return 0;
        at += 2 + length;
    }
    return at;
}

#define MP_MPO_ATTRIBUTE_ENTRIES 5u
#define MP_MPO_ATTRIBUTE_BYTES (2u + MP_MPO_ATTRIBUTE_ENTRIES * 12u + 4u + 16u) /* IFD + two rationals */
#define MP_MPO_INDEX_BYTES (2u + 3u * 12u + 4u + 32u)                          /* IFD + two MP entries */
#define MP_MPO_FIRST_APP2 (4u + 4u + 8u + MP_MPO_INDEX_BYTES + MP_MPO_ATTRIBUTE_BYTES)
#define MP_MPO_SECOND_APP2 (4u + 4u + 8u + MP_MPO_ATTRIBUTE_BYTES)

/* An attribute IFD at TIFF offset `at`: picture `number` of the pair. */
static uint8_t* mp_mpo_attributes(uint8_t* tiff, uint32_t at, unsigned number)
{
    uint8_t* p = tiff + at;
    uint32_t data = at + 2 + MP_MPO_ATTRIBUTE_ENTRIES * 12 + 4;
    mp_mpo_be16(p, MP_MPO_ATTRIBUTE_ENTRIES); p += 2;
    p = mp_mpo_version(p);
    p = mp_mpo_entry(p, 0xb101, 4, 1, number);                      /* MPIndividualNum */
    p = mp_mpo_entry(p, 0xb204, 4, 1, 1);                           /* BaseViewpointNum */
    p = mp_mpo_entry(p, 0xb205, 10, 1, data);                       /* ConvergenceAngle */
    p = mp_mpo_entry(p, 0xb206, 5, 1, data + 8);                    /* BaselineLength */
    mp_mpo_be32(p, 0); p += 4;
    mp_mpo_be32(p, 0); mp_mpo_be32(p + 4, 1);       /* 0 degrees */
    mp_mpo_be32(p + 8, 35); mp_mpo_be32(p + 12, 1000); /* 35 mm, as the 3DS cameras */
    return p + 16;
}

/* The MPO of two JPEGs, written to out (NULL: only the size). 0 if either
 * is not a JPEG. */
static size_t mp_mpo_build(const uint8_t* left, size_t left_size, const uint8_t* right, size_t right_size, uint8_t* out)
{
    size_t left_at = mp_mpo_insert_at(left, left_size), right_at = mp_mpo_insert_at(right, right_size);
    if (!left_at || !right_at) return 0;
    size_t first = left_size + MP_MPO_FIRST_APP2, second = right_size + MP_MPO_SECOND_APP2;
    if (!out) return first + second;
    /* First picture: its own segments, then the index and attributes. */
    memcpy(out, left, left_at);
    uint8_t* app = out + left_at;
    mp_mpo_be16(app, 0xffe2); mp_mpo_be16(app + 2, MP_MPO_FIRST_APP2 - 2);
    memcpy(app + 4, "MPF", 4);
    uint8_t* tiff = app + 8;
    size_t tiff_at = (size_t) (tiff - out);
    memcpy(tiff, "MM\0*", 4); mp_mpo_be32(tiff + 4, 8);
    uint8_t* p = tiff + 8;
    uint32_t entries = 8 + 2 + 3 * 12 + 4;
    mp_mpo_be16(p, 3); p += 2;
    p = mp_mpo_version(p);
    p = mp_mpo_entry(p, 0xb001, 4, 1, 2);                          /* NumberOfImages */
    p = mp_mpo_entry(p, 0xb002, 7, 32, entries);                   /* MPEntry */
    mp_mpo_be32(p, entries + 32); p += 4;                          /* then the attributes */
    /* MP entries: representative + disparity image, then disparity image.
     * Offsets count from the TIFF header; the first picture's is 0. */
    mp_mpo_be32(p, 0x20020002u); mp_mpo_be32(p + 4, (uint32_t) first); mp_mpo_be32(p + 8, 0);
    mp_mpo_be32(p + 12, 0);
    mp_mpo_be32(p + 16, 0x00020002u); mp_mpo_be32(p + 20, (uint32_t) second);
    mp_mpo_be32(p + 24, (uint32_t) (first - tiff_at)); mp_mpo_be32(p + 28, 0);
    mp_mpo_attributes(tiff, entries + 32, 1);
    memcpy(app + MP_MPO_FIRST_APP2, left + left_at, left_size - left_at);
    /* Second picture. */
    uint8_t* next = out + first;
    memcpy(next, right, right_at);
    app = next + right_at;
    mp_mpo_be16(app, 0xffe2); mp_mpo_be16(app + 2, MP_MPO_SECOND_APP2 - 2);
    memcpy(app + 4, "MPF", 4);
    tiff = app + 8;
    memcpy(tiff, "MM\0*", 4); mp_mpo_be32(tiff + 4, 8);
    mp_mpo_attributes(tiff, 8, 2);
    memcpy(app + MP_MPO_SECOND_APP2, right + right_at, right_size - right_at);
    return first + second;
}

/* DCF names: "HNI_0042.MPO" -> 42, "123NIN03" -> 123; 0 if not ours. */
static unsigned mp_mpo_digits(const char* s, unsigned n)
{
    unsigned v = 0;
    for (unsigned i = 0; i < n; ++i) {
        if (s[i] < '0' || s[i] > '9') return 0;
        v = v * 10 + (unsigned) (s[i] - '0');
    }
    return v;
}
static unsigned mp_mpo_file_number(const char* name)
{
    if (strlen(name) != 12 || memcmp(name, MP_MPO_PREFIX, 4) || name[8] != '.') return 0;
    return mp_mpo_digits(name + 4, 4);
}
static unsigned mp_mpo_folder_number(const char* name)
{
    if (strlen(name) != 8 || memcmp(name + 3, MP_MPO_FOLDER_SUFFIX, 5)) return 0;
    unsigned v = mp_mpo_digits(name, 3);
    return v >= 100 ? v : 0;
}
/* The next picture after the highest folder and the highest file in it
 * (0 when none); 0 when every DCF number is taken. */
static unsigned mp_mpo_next(unsigned folder, unsigned file, unsigned* next_folder, unsigned* next_file)
{
    if (!folder) folder = 100;
    if (file >= MP_MPO_LAST_FILE) {
        if (folder >= MP_MPO_LAST_FOLDER) return 0;
        ++folder;
        file = 0;
    }
    *next_folder = folder;
    *next_file = file + 1;
    return 1;
}

/* One eye as top-down RGB rows of the picture's columns [left, left +
 * width): words are the GPU readback of a 400x240 render target (R in the
 * top byte), stored column by column (screen x), each from the bottom row
 * up; the layout the framebuffer copy converters read (efb_rgb565.h). */
static void mp_shot_rgb_rows(const uint32_t* words, unsigned left, unsigned width, uint8_t* out)
{
    for (unsigned y = 0; y < MP_SCREEN_HEIGHT; ++y)
        for (unsigned x = 0; x < width; ++x) {
            uint32_t w = words[(left + x) * MP_SCREEN_HEIGHT + MP_SCREEN_HEIGHT - 1 - y];
            uint8_t* q = out + (y * width + x) * 3;
            q[0] = (uint8_t) (w >> 24); q[1] = (uint8_t) (w >> 16); q[2] = (uint8_t) (w >> 8);
        }
}
#endif
