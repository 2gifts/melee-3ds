/* The virtual memory card and its SD files together: port/engine/card.c on
 * port/3ds/card_storage.c, in a temporary folder (tools/test_card.py). Each
 * launch() forgets the card in memory and reads the SD card again. */
#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>
#include "../port/3ds/card_storage.c"
#include "../port/engine/card.c"

static unsigned now = 1;
static int failing_writes; /* SD writes that fail before they are queued */
void mp_native_log(const char* text) { (void) text; }
void mp_platform_log(const char* text) { (void) text; }
void OSReport(const char* format, ...) { (void) format; }
void HSD_Panic(const char* file, int line, const char* text)
{
    fprintf(stderr, "%s:%d: %s\n", file, line, text);
    abort();
}
void* mp_platform_alloc(unsigned size) { return malloc(size); }
void mp_platform_free(void* p) { free(p); }
unsigned mp_platform_ticks(void) { return now; }
void mp_gx_cache_range(void* p, unsigned n, unsigned written) { (void) p; (void) n; (void) written; }
int mp_platform_card_list(char* names, unsigned capacity) { return mp_native_card_list(names, capacity); }
int mp_platform_card_size(const char* name) { return mp_native_card_size(name); }
int mp_platform_card_read(const char* n, void* d, unsigned s, unsigned o) { return mp_native_card_read(n, d, s, o); }
int mp_platform_card_write(const char* n, const void* s, unsigned size) { return failing_writes ? -1 : mp_native_card_write(n, s, size); }
int mp_platform_card_remove(const char* name) { return mp_native_card_remove(name); }
void mp_platform_card_sync(void) { mp_native_card_sync(); }
unsigned mp_platform_card_time(void) { return mp_native_card_time(); }

static u8 sector[CARD_SECTOR];
static void launch(void)
{
    for (int i = 0; i < CARD_MAX_FILE; ++i) release(i);
    loaded = mounted = 0;
    last_access = 0;
    assert(CARDMount(0, NULL, NULL) == CARD_RESULT_READY);
}
static void settle(void) /* the card is left alone: written files persist */
{
    now += PERSIST_DELAY_TICKS + 2;
    mp_card_pump();
}
static int on_sd(const char* name, const char* suffix)
{
    char path[192];
    snprintf(path, sizeof(path), MP_SAVE_DIR "01-GALE-%s.gci%s", name, suffix);
    return exists(path);
}
static void create(const char* name)
{
    CARDFileInfo info;
    assert(CARDCreateAsync(0, name, 2 * CARD_SECTOR, &info, NULL) == CARD_RESULT_READY);
    CARDClose(&info);
}
static void fill(char* name, int value)
{
    CARDFileInfo info;
    assert(CARDOpen(0, name, &info) == CARD_RESULT_READY);
    memset(sector, value, sizeof(sector));
    for (int i = 0; i < 2; ++i) assert(CARDWrite(&info, sector, CARD_SECTOR, i * CARD_SECTOR) == CARD_RESULT_READY);
    CARDClose(&info);
}
/* The file's contents, -1 if it is not on the card. */
static int content(char* name)
{
    CARDFileInfo info;
    if (CARDOpen(0, name, &info) != CARD_RESULT_READY) return -1;
    for (int i = 0; i < 2; ++i) {
        assert(CARDRead(&info, sector, CARD_SECTOR, i * CARD_SECTOR) == CARD_RESULT_READY);
        for (unsigned k = 1; k < CARD_SECTOR; ++k) assert(sector[k] == sector[0]);
    }
    CARDClose(&info);
    return sector[0];
}

/* Nothing waits for a save: what holds back an online match (slippi_ui.c). */
static void idle_tests(void)
{
    assert(mp_card_idle() && mp_native_card_idle());
    create("70");
    fill("70", 8);
    assert(!mp_card_idle());
    settle();
    assert(mp_card_idle());
    mp_native_card_sync();
    assert(mp_native_card_idle());
    /* A write that fails is not tried again: it must not wait for ever. */
    failing_writes = 1;
    fill("70", 9);
    settle();
    failing_writes = 0;
    assert(files[find("70")].dirty && mp_card_idle() && mp_native_card_idle());
    assert(CARDDelete(0, "70") == CARD_RESULT_READY);
}

int main(void)
{
    mkdir("sdmc:", 0777);
    launch();
    idle_tests();

    /* A new file reaches the SD card with its data, never empty. */
    create("39");
    assert(!on_sd("39", ""));
    fill("39", 1);
    settle();
    assert(on_sd("39", "") && !on_sd("39", ".bak"));
    launch();
    assert(content("39") == 1);

    /* Saved again, then deleted: it stays deleted, with a copy kept. */
    fill("39", 2);
    settle();
    assert(on_sd("39", ".bak"));
    assert(CARDDelete(0, "39") == CARD_RESULT_READY);
    assert(!on_sd("39", "") && !on_sd("39", ".bak") && on_sd("39", ".deleted"));
    launch();
    assert(content("39") == -1);

    /* A file deleted before it was written leaves that copy alone. */
    create("39");
    assert(CARDDelete(0, "39") == CARD_RESULT_READY);
    settle();
    assert(!on_sd("39", "") && on_sd("39", ".deleted"));

    /* Renamed (reordered pictures): the old name does not come back. */
    create("47");
    fill("47", 3);
    settle();
    fill("47", 4);
    settle();
    assert(CARDRename(0, "47", "52") == CARD_RESULT_READY);
    launch();
    assert(content("47") == -1 && content("52") == 4);

    /* Formatted: nothing comes back. */
    fill("52", 5);
    settle();
    assert(on_sd("52", ".bak"));
    assert(CARDFormat(0) == CARD_RESULT_READY);
    launch();
    assert(content("52") == -1);

    /* A save interrupted between its two renames is still restored. */
    create("SuperSmashBros0110290334");
    fill("SuperSmashBros0110290334", 6);
    settle();
    assert(!rename(MP_SAVE_DIR "01-GALE-SuperSmashBros0110290334.gci",
                   MP_SAVE_DIR "01-GALE-SuperSmashBros0110290334.gci.bak"));
    launch();
    assert(content("SuperSmashBros0110290334") == 6);

    /* Leaving the app at once still writes the file. */
    create("59");
    fill("59", 7);
    mp_card_flush();
    launch();
    assert(content("59") == 7);
    puts("card tests passed");
    return 0;
}
