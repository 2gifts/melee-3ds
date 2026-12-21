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

/* ---- Exif ----
 * The Nintendo 3DS Camera app lists only pictures with Exif: a JPEG with
 * just JFIF, MPF or not, never shows. Each eye gets an Exif APP1 the way
 * the 3DS's own screenshots have it (big-endian): Make, Model, the
 * software's title, the dates, and a thumbnail. Nintendo's MakerNote is
 * not needed. */

/* The thumbnail: 112x64 for a WIDE picture, as 3DS screenshots; 160x120
 * (the Exif size) for 4:3. */
static void mp_exif_thumb_size(unsigned width, unsigned height, unsigned* thumb_width, unsigned* thumb_height)
{
    unsigned wide = width * 3 > height * 4;
    *thumb_width = wide ? 112 : 160;
    *thumb_height = wide ? 64 : 120;
}
/* Top-down RGB rows scaled down to thumb_width x thumb_height, each pixel
 * the average of the ones it covers. */
static void mp_exif_thumb(const uint8_t* rgb, unsigned width, unsigned height, unsigned thumb_width,
                          unsigned thumb_height, uint8_t* out)
{
    for (unsigned ty = 0; ty < thumb_height; ++ty)
        for (unsigned tx = 0; tx < thumb_width; ++tx) {
            unsigned x0 = tx * width / thumb_width, x1 = (tx + 1) * width / thumb_width;
            unsigned y0 = ty * height / thumb_height, y1 = (ty + 1) * height / thumb_height;
            uint32_t sum[3] = {0, 0, 0};
            for (unsigned y = y0; y < y1; ++y)
                for (unsigned x = x0; x < x1; ++x)
                    for (unsigned c = 0; c < 3; ++c) sum[c] += rgb[(y * width + x) * 3 + c];
            uint32_t n = (x1 - x0) * (y1 - y0);
            for (unsigned c = 0; c < 3; ++c) out[(ty * thumb_width + tx) * 3 + c] = (uint8_t) ((sum[c] + n / 2) / n);
        }
}

/* An IFD being written: its next entry and where its data goes next (TIFF
 * offsets). Entries must come in tag order; data longer than four bytes
 * goes after the IFD, at even offsets. */
typedef struct {
    uint8_t* tiff;
    uint8_t* entry;
    uint32_t data;
} MPExifIfd;
static void mp_exif_ifd(MPExifIfd* f, uint8_t* tiff, uint32_t at, unsigned entries)
{
    f->tiff = tiff;
    mp_mpo_be16(tiff + at, entries);
    f->entry = tiff + at + 2;
    f->data = at + 2 + entries * 12 + 4;
}
static void mp_exif_bytes(MPExifIfd* f, unsigned tag, unsigned type, uint32_t count, const void* bytes, size_t size)
{
    uint8_t value[4] = {0, 0, 0, 0};
    if (size <= 4) memcpy(value, bytes, size);
    else {
        memcpy(f->tiff + f->data, bytes, size);
        if (size & 1) f->tiff[f->data + size] = 0;
        mp_mpo_be32(value, f->data);
        f->data += (uint32_t) (size + (size & 1));
    }
    mp_mpo_be16(f->entry, tag); mp_mpo_be16(f->entry + 2, type); mp_mpo_be32(f->entry + 4, count);
    memcpy(f->entry + 8, value, 4);
    f->entry += 12;
}
static void mp_exif_text(MPExifIfd* f, unsigned tag, const char* text)
{
    mp_exif_bytes(f, tag, 2, (uint32_t) strlen(text) + 1, text, strlen(text) + 1);
}
static void mp_exif_short(MPExifIfd* f, unsigned tag, unsigned v)
{
    uint8_t b[2];
    mp_mpo_be16(b, v);
    mp_exif_bytes(f, tag, 3, 1, b, 2);
}
static void mp_exif_long(MPExifIfd* f, unsigned tag, uint32_t v)
{
    uint8_t b[4];
    mp_mpo_be32(b, v);
    mp_exif_bytes(f, tag, 4, 1, b, 4);
}
static void mp_exif_rational(MPExifIfd* f, unsigned tag, uint32_t numerator, uint32_t denominator)
{
    uint8_t b[8];
    mp_mpo_be32(b, numerator); mp_mpo_be32(b + 4, denominator);
    mp_exif_bytes(f, tag, 5, 1, b, 8);
}
/* The IFD's link to the next IFD (0: none); returns where its data ends. */
static uint32_t mp_exif_end(MPExifIfd* f, uint32_t next)
{
    mp_mpo_be32(f->entry, next);
    return f->data;
}

/* Everything in the TIFF before the thumbnail, for the fields below. */
#define MP_EXIF_FIXED_BYTES 496u
#define MP_EXIF_SEGMENT_BYTES(thumb_size) (4u + 6u + MP_EXIF_FIXED_BYTES + (thumb_size))
#define MP_EXIF_THUMB_MAX (0xffffu + 2u - MP_EXIF_SEGMENT_BYTES(0u))

/* The Exif APP1 segment, marker included, of a width x height picture
 * taken at date ("YYYY:MM:DD HH:MM:SS") by software (the title's five-digit
 * unique ID in hex, as "00edf"), with a JPEG thumbnail. out holds
 * MP_EXIF_SEGMENT_BYTES(thumb_size). Returns its size; 0 if the thumbnail
 * does not fit or a text has the wrong length. */
static size_t mp_exif_segment(unsigned width, unsigned height, const char* date, const char* software,
                              const uint8_t* thumb, size_t thumb_size, uint8_t* out)
{
    if (thumb_size > MP_EXIF_THUMB_MAX || strlen(date) != 19 || strlen(software) != 5) return 0;
    size_t total = MP_EXIF_SEGMENT_BYTES(thumb_size);
    mp_mpo_be16(out, 0xffe1); mp_mpo_be16(out + 2, (unsigned) (total - 2));
    memcpy(out + 4, "Exif\0\0", 6);
    uint8_t* tiff = out + 10;
    memcpy(tiff, "MM\0*", 4); mp_mpo_be32(tiff + 4, 8);
    MPExifIfd ifd0, sub, interop, ifd1;
    mp_exif_ifd(&ifd0, tiff, 8, 9);
    mp_exif_text(&ifd0, 0x010f, "Nintendo");     /* Make */
    mp_exif_text(&ifd0, 0x0110, "Nintendo 3DS"); /* Model */
    mp_exif_rational(&ifd0, 0x011a, 72, 1);      /* XResolution */
    mp_exif_rational(&ifd0, 0x011b, 72, 1);      /* YResolution */
    mp_exif_short(&ifd0, 0x0128, 2);             /* ResolutionUnit: inches */
    mp_exif_text(&ifd0, 0x0131, software);       /* Software */
    mp_exif_text(&ifd0, 0x0132, date);           /* DateTime */
    mp_exif_short(&ifd0, 0x0213, 2);             /* YCbCrPositioning: co-sited */
    uint32_t at = ifd0.data;
    mp_exif_long(&ifd0, 0x8769, at); /* the Exif IFD, after this one's data */
    uint8_t* ifd0_next = ifd0.entry;
    mp_exif_end(&ifd0, 0);
    mp_exif_ifd(&sub, tiff, at, 9);
    mp_exif_bytes(&sub, 0x9000, 7, 4, "0220", 4);             /* ExifVersion */
    mp_exif_text(&sub, 0x9003, date);                         /* DateTimeOriginal */
    mp_exif_text(&sub, 0x9004, date);                         /* DateTimeDigitized */
    mp_exif_bytes(&sub, 0x9101, 7, 4, "\x01\x02\x03\x00", 4); /* ComponentsConfiguration: YCbCr */
    mp_exif_bytes(&sub, 0xa000, 7, 4, "0100", 4);             /* FlashpixVersion */
    mp_exif_short(&sub, 0xa001, 1);                           /* ColorSpace: sRGB */
    mp_exif_long(&sub, 0xa002, width);                        /* PixelXDimension */
    mp_exif_long(&sub, 0xa003, height);                       /* PixelYDimension */
    at = sub.data;
    mp_exif_long(&sub, 0xa005, at); /* the interoperability IFD */
    mp_exif_end(&sub, 0);
    mp_exif_ifd(&interop, tiff, at, 3);
    mp_exif_text(&interop, 0x0001, "R98");                    /* InteroperabilityIndex */
    mp_exif_bytes(&interop, 0x0002, 7, 4, "0100", 4);         /* InteroperabilityVersion */
    mp_exif_text(&interop, 0x1000, "JPEG Exif Ver 2.2");      /* RelatedImageFileFormat */
    at = mp_exif_end(&interop, 0);
    mp_mpo_be32(ifd0_next, at); /* IFD1, the thumbnail's */
    mp_exif_ifd(&ifd1, tiff, at, 6);
    mp_exif_short(&ifd1, 0x0103, 6); /* Compression: JPEG */
    mp_exif_rational(&ifd1, 0x011a, 72, 1);
    mp_exif_rational(&ifd1, 0x011b, 72, 1);
    mp_exif_short(&ifd1, 0x0128, 2);
    at = ifd1.data;
    mp_exif_long(&ifd1, 0x0201, at);                    /* JPEGInterchangeFormat */
    mp_exif_long(&ifd1, 0x0202, (uint32_t) thumb_size); /* JPEGInterchangeFormatLength */
    mp_exif_end(&ifd1, 0);
    if (at != MP_EXIF_FIXED_BYTES) return 0;
    memcpy(tiff + at, thumb, thumb_size);
    return total;
}

/* A JPEG with an APP1 segment (Exif) in place of its JFIF APP0, right
 * after SOI as Exif has it, written to out (NULL: only the size). 0 if the
 * data is not a JPEG. */
static size_t mp_exif_jpeg(const uint8_t* jpeg, size_t size, const uint8_t* app1, size_t app1_size, uint8_t* out)
{
    if (size < 4 || jpeg[0] != 0xff || jpeg[1] != 0xd8) return 0;
    size_t rest = 2;
    if (jpeg[2] == 0xff && jpeg[3] == 0xe0) {
        if (size < 6) return 0;
        size_t length = ((size_t) jpeg[4] << 8) | jpeg[5];
        if (length < 2 || 4 + length > size) return 0;
        rest = 4 + length;
    }
    size_t total = 2 + app1_size + size - rest;
    if (!out) return total;
    out[0] = 0xff; out[1] = 0xd8;
    memcpy(out + 2, app1, app1_size);
    memcpy(out + 2 + app1_size, jpeg + rest, size - rest);
    return total;
}
#endif
