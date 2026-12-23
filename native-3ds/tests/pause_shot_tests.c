#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../port/engine/pause_shot_state.h"
#include "../port/engine/shoot_label.h"
#include "../port/3ds/mpo.h"
#include "../port/3ds/efb_rgb565.h"

/* ---- When a picture is taken ---- */
static unsigned run_prepare(MPShot* s)
{
    unsigned a = mp_shot_paused_frame(s, 1, 1);
    assert(a == (MP_SHOT_HIDE | MP_SHOT_BEGIN) && s->state == MP_SHOT_PREPARE);
    assert(mp_shot_tick(s, 1, MP_SHOT_PENDING, 0) == 0);
    for (unsigned i = 1; i < MP_SHOT_SETTLE; ++i) {
        assert(mp_shot_paused_frame(s, 1, 1) == 0); /* presses meanwhile are ignored */
        assert(mp_shot_tick(s, 1, MP_SHOT_PENDING, 0) == 0);
    }
    return mp_shot_paused_frame(s, 0, 1);
}
/* The game stays paused from the press until the memory card copy is done. */
static void hold_tests(void)
{
    MPShot s = {0};
    unsigned actions;
    assert(!mp_shot_holds_pause(&s));
    mp_shot_paused_frame(&s, 0, 1);
    assert(!mp_shot_holds_pause(&s)); /* paused, no picture: Start works */
    assert(run_prepare(&s) == MP_SHOT_MARK && mp_shot_holds_pause(&s));
    mp_shot_tick(&s, 1, MP_SHOT_PENDING, 0);
    assert(mp_shot_holds_pause(&s));
    mp_shot_tick(&s, 1, MP_SHOT_CAPTURED, 0);
    assert(s.state == MP_SHOT_SAVE && mp_shot_holds_pause(&s));
    for (unsigned i = 0; i < 1000; ++i) mp_shot_tick(&s, 1, MP_SHOT_CAPTURED, 0);
    assert(mp_shot_holds_pause(&s)); /* however long the copy takes */
    mp_shot_saved(&s);
    assert(!mp_shot_holds_pause(&s));
    /* While settling; quitting the match then lets go. */
    mp_shot_paused_frame(&s, 1, 1);
    assert(s.state == MP_SHOT_PREPARE && mp_shot_holds_pause(&s));
    mp_shot_tick(&s, 0, MP_SHOT_PENDING, 0);
    assert(!mp_shot_holds_pause(&s));
    /* A failed capture, or one that never reports, lets go too. */
    assert(run_prepare(&s) == MP_SHOT_MARK);
    mp_shot_tick(&s, 1, MP_SHOT_FAILED, 0);
    assert(!mp_shot_holds_pause(&s));
    assert(run_prepare(&s) == MP_SHOT_MARK);
    for (unsigned i = 0; i < MP_SHOT_TIMEOUT; ++i) mp_shot_tick(&s, 1, MP_SHOT_PENDING, 0);
    assert(!mp_shot_holds_pause(&s));
    /* In a group: no mark, however long it takes, until no unpause can be on its way. */
    mp_shot_paused_frame(&s, 1, 0);
    for (unsigned i = 0; i < 3 * MP_SHOT_SETTLE; ++i) {
        assert(mp_shot_tick(&s, 1, MP_SHOT_PENDING, 0) == 0);
        assert(mp_shot_paused_frame(&s, 0, 0) == 0 && s.state == MP_SHOT_PREPARE);
    }
    assert(mp_shot_paused_frame(&s, 0, 1) == MP_SHOT_MARK);
    mp_shot_tick(&s, 1, MP_SHOT_FAILED, 0);
    /* Camera Mode freezes the match itself. */
    mp_shot_camera_frame(&s, &actions);
    assert(mp_shot_busy(&s) && !mp_shot_holds_pause(&s));
    puts("Pause shot: the game stays paused until the picture is saved, dropped or failed");
}
static void state_tests(void)
{
    MPShot s = {0};
    /* No press, nothing happens. */
    assert(mp_shot_paused_frame(&s, 0, 1) == 0 && !mp_shot_busy(&s));
    assert(mp_shot_tick(&s, 1, MP_SHOT_PENDING, 0) == 0);

    /* Paused throughout: mark after the settle frames, then shutter, restore, save. */
    assert(run_prepare(&s) == MP_SHOT_MARK && s.state == MP_SHOT_CAPTURE);
    assert(mp_shot_tick(&s, 1, MP_SHOT_PENDING, 1) == 0);
    unsigned a = mp_shot_tick(&s, 1, MP_SHOT_CAPTURED, 1);
    assert(a == (MP_SHOT_END | MP_SHOT_SHUTTER | MP_SHOT_SAVE_CARD | MP_SHOT_RESTORE | MP_SHOT_TIMERS));
    assert(s.state == MP_SHOT_SAVE && mp_shot_busy(&s));
    assert(mp_shot_paused_frame(&s, 1, 1) == 0); /* still busy saving */
    mp_shot_saved(&s);
    assert(!mp_shot_busy(&s));

    /* At a low frame rate several updates run before each drawn frame: only
     * the drawn ones settle, as 3D comes on between them. */
    assert(mp_shot_paused_frame(&s, 1, 1) == (MP_SHOT_HIDE | MP_SHOT_BEGIN));
    for (unsigned drawn = 0; drawn < MP_SHOT_SETTLE; ++drawn) {
        for (unsigned i = 0; i < 8; ++i) assert(mp_shot_paused_frame(&s, 0, 1) == 0);
        assert(mp_shot_tick(&s, 1, MP_SHOT_PENDING, 0) == 0);
    }
    assert(mp_shot_paused_frame(&s, 0, 1) == MP_SHOT_MARK);
    for (unsigned i = 0; i < 8; ++i) assert(mp_shot_paused_frame(&s, 0, 1) == 0); /* marked once */
    assert(mp_shot_tick(&s, 1, MP_SHOT_FAILED, 0) == (MP_SHOT_END | MP_SHOT_RESTORE));

    /* The pause ended (match quit) before the mark: dropped, no sound, overlay not restored. */
    a = mp_shot_paused_frame(&s, 1, 1);
    assert(a == (MP_SHOT_HIDE | MP_SHOT_BEGIN));
    a = mp_shot_tick(&s, 0, MP_SHOT_PENDING, 0);
    assert(a == MP_SHOT_END && !mp_shot_busy(&s));
    /* ... the timers it hid come back (the pause had shown them). */
    mp_shot_paused_frame(&s, 1, 1);
    assert(mp_shot_tick(&s, 0, MP_SHOT_PENDING, 1) == (MP_SHOT_END | MP_SHOT_TIMERS));

    /* The pause ended after the mark: the picture is kept and the shutter plays,
     * but the overlay stays hidden. */
    assert(run_prepare(&s) == MP_SHOT_MARK);
    assert(mp_shot_tick(&s, 0, MP_SHOT_PENDING, 0) == 0);
    a = mp_shot_tick(&s, 0, MP_SHOT_CAPTURED, 0);
    assert(a == (MP_SHOT_END | MP_SHOT_SHUTTER | MP_SHOT_SAVE_CARD));
    mp_shot_saved(&s);

    /* A failed capture: no sound, no save, overlay back if still paused. */
    assert(run_prepare(&s) == MP_SHOT_MARK);
    assert(mp_shot_tick(&s, 1, MP_SHOT_FAILED, 0) == (MP_SHOT_END | MP_SHOT_RESTORE) && !mp_shot_busy(&s));
    /* A capture that never reports gives up after the timeout. */
    assert(run_prepare(&s) == MP_SHOT_MARK);
    for (unsigned i = 1; i < MP_SHOT_TIMEOUT; ++i) assert(mp_shot_tick(&s, 1, MP_SHOT_PENDING, 0) == 0);
    assert(mp_shot_tick(&s, 1, MP_SHOT_PENDING, 0) == (MP_SHOT_END | MP_SHOT_RESTORE) && !mp_shot_busy(&s));

    /* Camera Mode: hold the photo for the settle frames, then mark it; its
     * own shutter, overlays and 2D save are left to Camera Mode. */
    unsigned actions;
    assert(mp_shot_camera_frame(&s, &actions) == 1 && actions == MP_SHOT_BEGIN);
    assert(mp_shot_tick(&s, 0, MP_SHOT_PENDING, 0) == 0); /* not "unpaused": frozen by Camera Mode */
    assert(mp_shot_paused_frame(&s, 1, 1) == 0);
    for (unsigned i = 1; i < MP_SHOT_SETTLE; ++i) {
        assert(mp_shot_camera_frame(&s, &actions) == 1 && !actions);
        assert(mp_shot_tick(&s, 0, MP_SHOT_PENDING, 0) == 0);
    }
    assert(mp_shot_camera_frame(&s, &actions) == 0 && actions == MP_SHOT_MARK);
    assert(mp_shot_tick(&s, 0, MP_SHOT_CAPTURED, 0) == MP_SHOT_END && !mp_shot_busy(&s));
    /* A Camera Mode photo while a picture is still being saved: plain 2D. */
    assert(run_prepare(&s) == MP_SHOT_MARK);
    mp_shot_tick(&s, 1, MP_SHOT_CAPTURED, 0);
    assert(mp_shot_camera_frame(&s, &actions) == 0 && !actions);
    mp_shot_saved(&s);
    puts("Pause shot: settle, pause ending before/after the mark, failure, timeout and Camera Mode paths");
}

/* ---- The SHOOT legend ---- */
static void label_tests(void)
{
    /* IA4 tiling: 8x4 texel tiles of 32 bytes, rows of tiles over the padded width. */
    assert(mp_ia4_at(124, 0, 0) == 0 && mp_ia4_at(124, 7, 3) == 31 && mp_ia4_at(124, 8, 0) == 32);
    assert(mp_ia4_at(124, 0, 4) == 16 * 32 && mp_ia4_size(124, 36) == 16 * 9 * 32);
    assert(mp_ia4_at(80, 79, 35) == mp_ia4_size(80, 36) - 1);
    uint8_t z[80 * 36], legend[128 * 36], out[80 * 36];
    for (unsigned y = 0; y < 36; ++y)
        for (unsigned x = 0; x < 80; ++x) z[mp_ia4_at(80, x, y)] = (uint8_t) (x * 7 + y * 13);
    for (unsigned y = 0; y < 36; ++y)
        for (unsigned x = 0; x < 124; ++x) legend[mp_ia4_at(124, x, y)] = (uint8_t) (x * 5 + y * 11 + 3);
    uint8_t bar = z[mp_ia4_at(80, 12, 27)], ink = z[mp_ia4_at(80, 7, 27)], edge = z[mp_ia4_at(80, 16, 25)];
    mp_shoot_label(z, legend, out);
    for (unsigned y = 0; y < 36; ++y)
        for (unsigned x = 0; x < 80; ++x) {
            uint8_t v = out[mp_ia4_at(80, x, y)];
            if (y < 25 || y > 34 || x < 5 || x > 78) assert(v == z[mp_ia4_at(80, x, y)]);
            else if (x >= 6 && x < 18) assert(v == legend[mp_ia4_at(124, 80 + x - 6, y)]); /* S */
            else if (x >= 62 && x < 75) assert(v == z[mp_ia4_at(80, 33 + x - 62, y)]);     /* T */
            else if (x >= 20 && x < 32) {
                char c = mp_shoot_h[y - 25][x - 20];
                assert(v == (c == '#' ? ink : bar));
            } else if ((x >= 34 && x < 46) || (x >= 48 && x < 60)) {
                char c = mp_shoot_o[y - 25][(x - 34) % 14];
                assert(v == (c == '#' ? ink : c == '+' ? edge : bar));
            } else assert(v == bar); /* letter gaps and the cleared ends */
        }
    puts("SHOOT legend: IA4 tiles, untouched button rows, S/T copied, H/O drawn in RETRY's colors");
}

/* ---- MPO files ---- */
static uint32_t be32(const uint8_t* p) { return (uint32_t) p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static unsigned be16(const uint8_t* p) { return (unsigned) p[0] << 8 | p[1]; }
static size_t fake_jpeg(uint8_t* p, unsigned seed)
{
    static const uint8_t jfif[] = {0xff, 0xd8, 0xff, 0xe0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0};
    memcpy(p, jfif, sizeof(jfif));
    size_t n = sizeof(jfif);
    p[n++] = 0xff; p[n++] = 0xdb; p[n++] = 0; p[n++] = 4; p[n++] = (uint8_t) seed; p[n++] = 1;
    for (unsigned i = 0; i < 50 + seed; ++i) p[n++] = (uint8_t) (i * seed);
    p[n++] = 0xff; p[n++] = 0xd9;
    return n;
}
static const uint8_t* find_app2(const uint8_t* jpeg)
{
    size_t at = 2;
    while (jpeg[at] == 0xff && jpeg[at + 1] != 0xe2) at += 2 + be16(jpeg + at + 2);
    assert(jpeg[at] == 0xff && jpeg[at + 1] == 0xe2 && !memcmp(jpeg + at + 4, "MPF", 4));
    return jpeg + at;
}
static void check_attributes(const uint8_t* tiff, uint32_t at, unsigned number)
{
    const uint8_t* ifd = tiff + at;
    assert(be16(ifd) == MP_MPO_ATTRIBUTE_ENTRIES);
    assert(be16(ifd + 2) == 0xb000 && !memcmp(ifd + 10, "0100", 4));
    assert(be16(ifd + 14) == 0xb101 && be32(ifd + 22) == number);
    uint32_t convergence = be32(ifd + 46), baseline = be32(ifd + 58);
    assert(be16(ifd + 38) == 0xb205 && be32(tiff + convergence) == 0 && be32(tiff + convergence + 4) == 1);
    assert(be16(ifd + 50) == 0xb206 && be32(tiff + baseline) == 35 && be32(tiff + baseline + 4) == 1000);
    assert(be32(ifd + 2 + MP_MPO_ATTRIBUTE_ENTRIES * 12) == 0);
}
static void mpo_tests(void)
{
    uint8_t left[256], right[256];
    size_t left_size = fake_jpeg(left, 3), right_size = fake_jpeg(right, 9);
    size_t size = mp_mpo_build(left, left_size, right, right_size, NULL);
    assert(size == left_size + right_size + MP_MPO_FIRST_APP2 + MP_MPO_SECOND_APP2);
    uint8_t* out = malloc(size);
    assert(mp_mpo_build(left, left_size, right, right_size, out) == size);
    /* First picture: SOI and JFIF kept, then the MPF segment. */
    assert(!memcmp(out, left, 20));
    const uint8_t* app = find_app2(out);
    assert(app == out + 20 && be16(app + 2) == MP_MPO_FIRST_APP2 - 2);
    const uint8_t* tiff = app + 8;
    assert(!memcmp(tiff, "MM\0*", 4) && be32(tiff + 4) == 8);
    const uint8_t* ifd = tiff + 8;
    assert(be16(ifd) == 3 && be16(ifd + 2) == 0xb000 && be16(ifd + 14) == 0xb001 && be32(ifd + 22) == 2);
    assert(be16(ifd + 26) == 0xb002 && be32(ifd + 30) == 32);
    const uint8_t* entries = tiff + be32(ifd + 34);
    size_t first = be32(entries + 4), second = be32(entries + 20);
    assert(be32(entries) == 0x20020002u && be32(entries + 8) == 0);
    assert(be32(entries + 16) == 0x00020002u && first + second == size);
    /* The second entry's offset counts from the TIFF header. */
    const uint8_t* next = tiff + be32(entries + 24);
    assert(next == out + first && next[0] == 0xff && next[1] == 0xd8);
    assert(out[first - 2] == 0xff && out[first - 1] == 0xd9);
    check_attributes(tiff, be32(ifd + 38), 1);
    /* The picture data follows the segment unchanged. */
    assert(!memcmp(app + MP_MPO_FIRST_APP2, left + 20, left_size - 20));
    /* Second picture: its own attributes only. */
    const uint8_t* app2 = find_app2(next);
    assert(app2 == next + 20 && be16(app2 + 2) == MP_MPO_SECOND_APP2 - 2);
    check_attributes(app2 + 8, be32(app2 + 12), 2);
    assert(!memcmp(app2 + MP_MPO_SECOND_APP2, right + 20, right_size - 20));
    free(out);
    /* Not a JPEG. */
    uint8_t bad[8] = {0};
    assert(!mp_mpo_build(bad, sizeof(bad), right, right_size, NULL));
    /* No APP0: the segment follows SOI directly. */
    assert(mp_mpo_insert_at(left + 18, left_size - 18) == 0); /* starts mid-segment */
    uint8_t plain[] = {0xff, 0xd8, 0xff, 0xdb, 0, 2, 0xff, 0xd9};
    assert(mp_mpo_insert_at(plain, sizeof(plain)) == 2);

    /* DCF names and numbering. */
    assert(mp_mpo_file_number("HNI_0042.MPO") == 42 && mp_mpo_file_number("HNI_0042.JPG") == 42);
    assert(!mp_mpo_file_number("HNIX0042.MPO") && !mp_mpo_file_number("HNI_42.MPO") && !mp_mpo_file_number("HNI_00a2.MPO"));
    assert(mp_mpo_folder_number("123NIN03") == 123 && !mp_mpo_folder_number("099NIN03"));
    assert(!mp_mpo_folder_number("123NIN04") && !mp_mpo_folder_number("12NIN03"));
    unsigned folder, file;
    assert(mp_mpo_next(0, 0, &folder, &file) && folder == 100 && file == 1);
    assert(mp_mpo_next(100, 41, &folder, &file) && folder == 100 && file == 42);
    assert(mp_mpo_next(100, 9999, &folder, &file) && folder == 101 && file == 1);
    assert(!mp_mpo_next(999, 9999, &folder, &file));
    puts("MPO: MPF index and attributes, entry sizes and offsets, JPEG data intact; DCF numbering");
}

/* ---- Exif ---- */
/* The entry for tag in the IFD at TIFF offset at: its type, count and value
 * (the TIFF offset of its data when that is over four bytes). */
static const uint8_t* exif_find(const uint8_t* tiff, uint32_t at, unsigned tag, unsigned type, uint32_t count)
{
    unsigned n = be16(tiff + at);
    for (unsigned i = 0; i < n; ++i) {
        const uint8_t* e = tiff + at + 2 + i * 12;
        if (i) assert(be16(e) > be16(e - 12)); /* in tag order */
        if (be16(e) == tag) {
            assert(be16(e + 2) == type && be32(e + 4) == count);
            return e + 8;
        }
    }
    assert(!"tag missing");
    return NULL;
}
static void exif_text(const uint8_t* tiff, uint32_t at, unsigned tag, const char* text)
{
    uint32_t n = (uint32_t) strlen(text) + 1;
    const uint8_t* v = exif_find(tiff, at, tag, 2, n);
    assert(!memcmp(n > 4 ? tiff + be32(v) : v, text, n));
}
static void exif_rational(const uint8_t* tiff, uint32_t at, unsigned tag)
{
    const uint8_t* v = tiff + be32(exif_find(tiff, at, tag, 5, 1));
    assert(be32(v) == 72 && be32(v + 4) == 1);
}
/* The checks of one eye's Exif segment; returns the thumbnail. */
static const uint8_t* check_exif(const uint8_t* app1, unsigned width, const char* date, size_t thumb_size)
{
    assert(be16(app1) == 0xffe1 && be16(app1 + 2) == MP_EXIF_SEGMENT_BYTES(thumb_size) - 2);
    assert(!memcmp(app1 + 4, "Exif\0\0", 6));
    const uint8_t* tiff = app1 + 10;
    assert(!memcmp(tiff, "MM\0*", 4) && be32(tiff + 4) == 8);
    assert(be16(tiff + 8) == 9);
    exif_text(tiff, 8, 0x010f, "Nintendo");
    exif_text(tiff, 8, 0x0110, "Nintendo 3DS");
    exif_rational(tiff, 8, 0x011a);
    exif_rational(tiff, 8, 0x011b);
    assert(be16(exif_find(tiff, 8, 0x0128, 3, 1)) == 2);
    exif_text(tiff, 8, 0x0131, "f4d45");
    exif_text(tiff, 8, 0x0132, date);
    assert(be16(exif_find(tiff, 8, 0x0213, 3, 1)) == 2);
    uint32_t sub = be32(exif_find(tiff, 8, 0x8769, 4, 1)), ifd1 = be32(tiff + 8 + 2 + 9 * 12);
    assert(sub == 188); /* where the 3DS's own screenshots have it */
    assert(be16(tiff + sub) == 9);
    assert(!memcmp(exif_find(tiff, sub, 0x9000, 7, 4), "0220", 4));
    exif_text(tiff, sub, 0x9003, date);
    exif_text(tiff, sub, 0x9004, date);
    assert(!memcmp(exif_find(tiff, sub, 0x9101, 7, 4), "\x01\x02\x03\x00", 4));
    assert(!memcmp(exif_find(tiff, sub, 0xa000, 7, 4), "0100", 4));
    assert(be16(exif_find(tiff, sub, 0xa001, 3, 1)) == 1);
    assert(be32(exif_find(tiff, sub, 0xa002, 4, 1)) == width && be32(exif_find(tiff, sub, 0xa003, 4, 1)) == 240);
    uint32_t interop = be32(exif_find(tiff, sub, 0xa005, 4, 1));
    assert(be32(tiff + sub + 2 + 9 * 12) == 0);
    assert(be16(tiff + interop) == 3);
    exif_text(tiff, interop, 0x0001, "R98");
    assert(!memcmp(exif_find(tiff, interop, 0x0002, 7, 4), "0100", 4));
    exif_text(tiff, interop, 0x1000, "JPEG Exif Ver 2.2");
    assert(be32(tiff + interop + 2 + 3 * 12) == 0);
    /* IFD1: the thumbnail, the last thing in the segment. */
    assert(be16(tiff + ifd1) == 6 && be16(exif_find(tiff, ifd1, 0x0103, 3, 1)) == 6);
    exif_rational(tiff, ifd1, 0x011a);
    exif_rational(tiff, ifd1, 0x011b);
    assert(be16(exif_find(tiff, ifd1, 0x0128, 3, 1)) == 2);
    uint32_t thumb = be32(exif_find(tiff, ifd1, 0x0201, 4, 1));
    assert(be32(exif_find(tiff, ifd1, 0x0202, 4, 1)) == thumb_size);
    assert(be32(tiff + ifd1 + 2 + 6 * 12) == 0);
    assert(thumb == MP_EXIF_FIXED_BYTES && 10 + thumb + thumb_size == MP_EXIF_SEGMENT_BYTES(thumb_size));
    return tiff + thumb;
}
static void exif_tests(void)
{
    const char* date = "2026:12:21 14:38:21";
    uint8_t thumb[300];
    size_t thumb_size = fake_jpeg(thumb, 7);
    static uint8_t app1[MP_EXIF_SEGMENT_BYTES(300)];
    memset(app1, 0xcc, sizeof(app1)); /* padding must come out zero */
    size_t app1_size = mp_exif_segment(400, 240, date, "f4d45", thumb, thumb_size, app1);
    assert(app1_size == MP_EXIF_SEGMENT_BYTES(thumb_size));
    assert(!memcmp(check_exif(app1, 400, date, thumb_size), thumb, thumb_size));
    assert(app1[10 + 122 + 9] == 0); /* after "Nintendo" */
    for (size_t i = 0; i < app1_size; ++i) assert(app1[i] != 0xcc || i >= 10 + MP_EXIF_FIXED_BYTES);
    /* Bad input: no segment. */
    assert(!mp_exif_segment(400, 240, "2026:12:21", "f4d45", thumb, thumb_size, app1));
    assert(!mp_exif_segment(400, 240, date, "f4d4", thumb, thumb_size, app1));
    assert(!mp_exif_segment(400, 240, date, "f4d45", thumb, MP_EXIF_THUMB_MAX + 1, app1));
    assert(MP_EXIF_SEGMENT_BYTES(MP_EXIF_THUMB_MAX) - 2 == 0xffff);

    /* The eye: Exif in place of JFIF, the rest unchanged. */
    uint8_t left[256], right[256], eyes[2][1024];
    size_t left_size = fake_jpeg(left, 3), right_size = fake_jpeg(right, 9);
    size_t eye_size[2];
    eye_size[0] = mp_exif_jpeg(left, left_size, app1, app1_size, NULL);
    assert(eye_size[0] == left_size - 18 + app1_size);
    assert(mp_exif_jpeg(left, left_size, app1, app1_size, eyes[0]) == eye_size[0]);
    assert(eyes[0][0] == 0xff && eyes[0][1] == 0xd8 && !memcmp(eyes[0] + 2, app1, app1_size));
    assert(!memcmp(eyes[0] + 2 + app1_size, left + 20, left_size - 20));
    eye_size[1] = mp_exif_jpeg(right, right_size, app1, app1_size, eyes[1]);
    uint8_t plain[] = {0xff, 0xd8, 0xff, 0xdb, 0, 2, 0xff, 0xd9}; /* no JFIF: Exif goes in after SOI */
    uint8_t with[sizeof(plain) + sizeof(app1)];
    assert(mp_exif_jpeg(plain, sizeof(plain), app1, app1_size, with) == sizeof(plain) + app1_size);
    assert(!memcmp(with + 2, app1, app1_size) && !memcmp(with + 2 + app1_size, plain + 2, sizeof(plain) - 2));
    uint8_t bad[8] = {0};
    assert(!mp_exif_jpeg(bad, sizeof(bad), app1, app1_size, NULL));

    /* The MPO of those eyes: MPF after each Exif, sizes and offsets with it. */
    size_t size = mp_mpo_build(eyes[0], eye_size[0], eyes[1], eye_size[1], NULL);
    uint8_t* out = malloc(size);
    assert(mp_mpo_build(eyes[0], eye_size[0], eyes[1], eye_size[1], out) == size);
    check_exif(out + 2, 400, date, thumb_size);
    const uint8_t* app = find_app2(out);
    assert(app == out + 2 + app1_size);
    const uint8_t* tiff = app + 8;
    const uint8_t* entries = tiff + be32(tiff + 8 + 34);
    size_t first = be32(entries + 4), second = be32(entries + 20);
    assert(first == eye_size[0] + MP_MPO_FIRST_APP2 && second == eye_size[1] + MP_MPO_SECOND_APP2);
    assert(first + second == size && tiff + be32(entries + 24) == out + first);
    check_exif(out + first + 2, 400, date, thumb_size);
    assert(find_app2(out + first) == out + first + 2 + app1_size);
    assert(out[size - 2] == 0xff && out[size - 1] == 0xd9);
    free(out);

    /* Thumbnails: 112x64 WIDE, 160x120 4:3; each pixel the average it covers. */
    unsigned tw, th;
    mp_exif_thumb_size(400, 240, &tw, &th);
    assert(tw == 112 && th == 64);
    mp_exif_thumb_size(320, 240, &tw, &th);
    assert(tw == 160 && th == 120);
    static uint8_t rgb[400 * 240 * 3], small[160 * 120 * 3];
    for (unsigned y = 0; y < 240; ++y)
        for (unsigned x = 0; x < 400; ++x) {
            uint8_t* q = rgb + (y * 400 + x) * 3;
            q[0] = x < 200 ? 0 : 200; q[1] = (uint8_t) y; q[2] = (x + y) & 1 ? 100 : 0;
        }
    mp_exif_thumb(rgb, 400, 240, 112, 64, small);
    for (unsigned ty = 0; ty < 64; ++ty)
        for (unsigned tx = 0; tx < 112; ++tx) {
            const uint8_t* q = small + (ty * 112 + tx) * 3;
            unsigned x0 = tx * 400 / 112, x1 = (tx + 1) * 400 / 112, y0 = ty * 240 / 64, y1 = (ty + 1) * 240 / 64;
            if (x1 <= 200) assert(q[0] == 0);
            if (x0 >= 200) assert(q[0] == 200);
            assert(q[1] + 1u >= (y0 + y1 - 1) / 2 && q[1] <= (y0 + y1) / 2 + 1);
            assert(q[2] >= 40 && q[2] <= 60); /* 3x3 boxes: 4 or 5 of 9 */
        }
    for (unsigned y = 0; y < 240; ++y) /* the same picture 320 wide */
        for (unsigned x = 0; x < 320; ++x) {
            uint8_t* q = rgb + (y * 320 + x) * 3;
            q[0] = x < 200 ? 0 : 200; q[1] = (uint8_t) y; q[2] = (x + y) & 1 ? 100 : 0;
        }
    mp_exif_thumb(rgb, 320, 240, 160, 120, small); /* exactly half: 2x2 averages */
    assert(small[0] == 0 && small[1] == 1 && small[2] == 50);
    puts("Exif: Nintendo 3DS fields in each eye, thumbnail last, padding zeroed; in place of JFIF; MPF after it; thumbnails");
}

/* ---- Eye reads ---- */
static void image_tests(void)
{
    /* The GPU readback of a 400x240 eye: words column by column, each from
     * the bottom row up, R in the top byte. Screen pixel (x, y):
     * R = x >> 8, G = y, B = x & 255. */
    static uint32_t words[400 * 240];
    for (unsigned x = 0; x < 400; ++x)
        for (unsigned y = 0; y < 240; ++y)
            words[x * 240 + 239 - y] = (x >> 8) << 24 | y << 16 | (x & 255) << 8 | 0xff;
    static uint8_t rgb[400 * 240 * 3];
    mp_shot_rgb_rows(words, 0, 400, rgb); /* WIDE: the whole screen */
    for (unsigned y = 0; y < 240; y += 7)
        for (unsigned x = 0; x < 400; x += 3) {
            const uint8_t* q = rgb + (y * 400 + x) * 3;
            assert(q[0] == x >> 8 && q[1] == y && q[2] == (uint8_t) x);
        }
    mp_shot_rgb_rows(words, 40, 320, rgb); /* 4:3: the middle 320 columns */
    for (unsigned y = 0; y < 240; y += 5)
        for (unsigned x = 0; x < 320; x += 3) {
            const uint8_t* q = rgb + (y * 320 + x) * 3;
            assert(q[0] == (x + 40) >> 8 && q[1] == y && q[2] == (uint8_t) (x + 40));
        }
    /* The memory card copy: always 640x480, the 4:3 middle of the screen. */
    static uint8_t texture[640 * 480 * 2];
    assert(mp_efb_rgb565(texture, words, 640, 480, 0, 0, 640, 480, 320));
    for (unsigned y = 0; y < 480; y += 37)
        for (unsigned x = 0; x < 640; x += 29) {
            const uint8_t* t = texture + (y / 4) * 160 * 32 + (x / 4) * 32 + (y % 4) * 8 + (x % 4) * 2;
            unsigned v = (unsigned) t[0] << 8 | t[1], sx = 40 + x / 2, sy = y / 2;
            assert((v >> 11) == ((sx >> 8) >> 3) && ((v >> 5) & 63) == (sy >> 2) && (v & 31) == ((sx & 255) >> 3));
        }
    puts("Eye reads: top-down RGB rows for WIDE and 4:3, 4:3 640x480 memory card copy");
}

static void allowed_tests(void)
{
    assert(mp_shot_pause_allowed(1, 0, 0));
    assert(!mp_shot_pause_allowed(0, 0, 0));
    assert(!mp_shot_pause_allowed(1, 1, 0)); /* a Slippi match */
    assert(!mp_shot_pause_allowed(0, 1, 0));
    assert(mp_shot_pause_allowed(1, 1, 1)); /* a group's match runs on the online driver */
    assert(!mp_shot_pause_allowed(0, 1, 1));
    puts("Allowed: the regular pause screen, never in a Slippi match");
}

int main(void)
{
    allowed_tests();
    state_tests();
    hold_tests();
    label_tests();
    mpo_tests();
    exif_tests();
    image_tests();
    return 0;
}
