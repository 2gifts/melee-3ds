/* Which recent writes touch a piece of geometry (port/engine/geometry_dirty.h): it may say "changed" too often, but
 * must never say "unchanged" about bytes that were written. */
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include "../port/engine/geometry_dirty.h"

static const void *at(uintptr_t address) { return (const void *) address; }

int main(void)
{
    MPGeometryDirty t = { 0 };
    unsigned seen, random = 0x53524345, compared = 0;
    /* an unlimited history, to compare the ring with */
    static struct { uintptr_t address; unsigned size; } history[4000];

    /* Nothing written; ranges that only touch; one byte of overlap at each end. */
    assert(mp_geometry_dirty_unchanged(&t, 0, at(1000), 100));
    assert(!mp_geometry_dirty_add(&t, at(1100), 10));
    assert(!mp_geometry_dirty_add(&t, at(990), 10));
    assert(mp_geometry_dirty_unchanged(&t, 0, at(1000), 100));
    assert(!mp_geometry_dirty_unchanged(&t, 0, at(1099), 2));
    assert(!mp_geometry_dirty_unchanged(&t, 0, at(999), 2));
    /* A write inside the geometry, and one around it. */
    seen = t.revision;
    mp_geometry_dirty_add(&t, at(1050), 1);
    assert(!mp_geometry_dirty_unchanged(&t, seen, at(1000), 100));
    assert(mp_geometry_dirty_unchanged(&t, t.revision, at(1000), 100));   /* compared since: old writes do not count */
    seen = t.revision;
    mp_geometry_dirty_add(&t, at(500), 1000);
    assert(!mp_geometry_dirty_unchanged(&t, seen, at(1000), 100));

    /* A full ring still answers; one more write and the lost history counts as changed. */
    seen = t.revision;
    for (unsigned i = 0; i < MP_GEOMETRY_DIRTY_SLOTS; i++) mp_geometry_dirty_add(&t, at(2000 + i * 4), 4);
    assert(mp_geometry_dirty_unchanged(&t, seen, at(1000), 100));
    assert(!mp_geometry_dirty_unchanged(&t, seen, at(2000), 4));          /* the oldest entry is still there */
    mp_geometry_dirty_add(&t, at(4000), 4);
    assert(!mp_geometry_dirty_unchanged(&t, seen, at(1000), 100));
    assert(mp_geometry_dirty_unchanged(&t, seen + 1, at(1000), 100));

    /* Ranges past the end of memory count as changed, on either side. */
    assert(!mp_geometry_dirty_unchanged(&t, t.revision, at(UINTPTR_MAX - 3), 8));
    seen = t.revision;
    mp_geometry_dirty_add(&t, at(UINTPTR_MAX - 3), 8);
    assert(!mp_geometry_dirty_unchanged(&t, seen, at(1000), 100));

    /* The revision skips 0 when it wraps, and says so: revisions from before mean nothing then. */
    t.revision = UINT_MAX - 1;
    assert(!mp_geometry_dirty_add(&t, at(2000), 4) && t.revision == UINT_MAX);
    assert(mp_geometry_dirty_add(&t, at(2000), 4) && t.revision == 1);
    assert(!mp_geometry_dirty_add(&t, at(2000), 4) && t.revision == 2);

    /* Random writes and questions, against the unlimited history. */
    t = (MPGeometryDirty) { 0 };
    for (unsigned i = 0; i < sizeof history / sizeof *history; i++) {
        random = random * 1664525 + 1013904223;
        history[i].address = 1 + (random >> 8) % 4000;
        random = random * 1664525 + 1013904223;
        history[i].size = 1 + (random >> 8) % 60;
        mp_geometry_dirty_add(&t, at(history[i].address), history[i].size);
        for (unsigned j = 0; j < 20; j++) {
            unsigned ago, size;
            uintptr_t address;
            int unchanged;
            random = random * 1664525 + 1013904223;
            ago = (random >> 8) % (MP_GEOMETRY_DIRTY_SLOTS + 20);
            if (ago > i + 1) ago = i + 1;
            random = random * 1664525 + 1013904223;
            address = 1 + (random >> 8) % 4500;
            random = random * 1664525 + 1013904223;
            size = 1 + (random >> 8) % 80;
            unchanged = ago <= MP_GEOMETRY_DIRTY_SLOTS;
            for (unsigned k = i + 1 - ago; k <= i && unchanged; k++)
                unchanged = address >= history[k].address + history[k].size || history[k].address >= address + size;
            assert(mp_geometry_dirty_unchanged(&t, t.revision - ago, at(address), size) == unchanged);
            compared += unchanged ? 1 : 0x10000;
        }
    }
    assert((compared & 0xffff) > 5000 && compared >> 16 > 5000);          /* both answers came up often */
    puts("Geometry change history: edges, full ring, wrap and 80,000 random comparisons passed");
    return 0;
}
