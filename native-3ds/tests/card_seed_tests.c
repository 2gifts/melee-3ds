/* The Slippi beta's first copy of the unlocked build's saves (port/3ds/
 * card_storage.c), interrupted and failing at each step, in a temporary
 * folder (tools/test_card.py). Each start() is a launch of the game. */
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* The step that goes wrong: the nth call of its kind fails, or the console
 * is switched off there (a write is then half done). */
enum { NONE, OPEN, READ, WRITE, RENAME, STEPS };
static int fault_step, fault_at, fault_off;
static int fault(int step)
{
    if (step != fault_step || --fault_at) return 0;
    return 1;
}
static FILE* test_fopen(const char* path, const char* mode)
{
    if (fault(OPEN)) {
        if (fault_off) _exit(0);
        return NULL;
    }
    return fopen(path, mode);
}
static size_t test_fread(void* p, size_t size, size_t n, FILE* f)
{
    if (fault(READ)) {
        if (fault_off) _exit(0);
        return 0;
    }
    return fread(p, size, n, f);
}
static size_t test_fwrite(const void* p, size_t size, size_t n, FILE* f)
{
    if (fault(WRITE)) {
        n = fwrite(p, size, n / 2, f);
        fflush(f);
        if (fault_off) _exit(0);
        return n;
    }
    return fwrite(p, size, n, f);
}
static int test_rename(const char* from, const char* to)
{
    if (fault(RENAME)) {
        if (fault_off) _exit(0);
        return -1;
    }
    return rename(from, to);
}
#define fopen test_fopen
#define fread test_fread
#define fwrite test_fwrite
#define rename test_rename
#define MP_PROFILE_SLIPPI
#include "../port/3ds/card_storage.c"
#undef fopen
#undef fread
#undef fwrite
#undef rename
void mp_native_log(const char* text) { (void) text; }

#define UNLOCKED "sdmc:/3ds/melee/saves/unlocked/"
#define SLIPPI "sdmc:/3ds/melee/saves/slippi/"
enum { SAVES = 3, SIZE = 5000 };
static const char* const saves[SAVES] = { "01-GALE-A.gci", "01-GALE-B.gci", "01-GALE-C.gci" };

static void put(const char* folder, const char* name, int value, int size)
{
    char path[200];
    FILE* f;
    snprintf(path, sizeof path, "%s%s", folder, name);
    f = fopen(path, "wb");
    assert(f);
    while (size--) fputc(value, f);
    assert(!fclose(f));
}
/* Its value; -1 absent, -2 not whole. */
static int value(const char* name)
{
    char path[200];
    int first, c, n = 0;
    FILE* f;
    snprintf(path, sizeof path, "%s%s", SLIPPI, name);
    f = fopen(path, "rb");
    if (!f) return -1;
    for (first = c = fgetc(f); c == first && c != EOF; c = fgetc(f)) ++n;
    fclose(f);
    return c == EOF && n == SIZE ? first : -2;
}
/* A launch: 1 if the card then lists count saves and nothing else. */
static int start(int step, int at, int off, int count)
{
    int status;
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        static char names[4096];
        int n;
        fault_step = step;
        fault_at = at;
        fault_off = off;
        n = mp_native_card_list(names, sizeof names);
        _exit(count >= 0 && n != count ? 1 : 0);
    }
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status));
    return !WEXITSTATUS(status);
}
static void fresh_sd(int with_unlocked)
{
    assert(!system("rm -rf sdmc:"));
    assert(!system("mkdir -p sdmc:/3ds/melee/saves"));
    if (!with_unlocked) return;
    assert(!mkdir(UNLOCKED, 0777));
    for (int i = 0; i < SAVES; ++i) put(UNLOCKED, saves[i], 'a' + i, SIZE);
    put(UNLOCKED, "01-GALE-A.gci.bak", 'x', SIZE);
}
static void all_copied(void)
{
    for (int i = 0; i < SAVES; ++i) assert(value(saves[i]) == 'a' + i);
}
static int leftovers(void) { return !system("ls " SLIPPI " | grep -q seed$"); }

int main(void)
{
    /* The normal first start; later starts copy nothing. */
    fresh_sd(1);
    assert(start(NONE, 0, 0, SAVES));
    all_copied();
    put(UNLOCKED, "01-GALE-D.gci", 'd', SIZE);
    put(UNLOCKED, saves[0], 'z', SIZE);
    assert(!remove(SLIPPI "01-GALE-B.gci"));
    assert(start(NONE, 0, 0, SAVES - 1));
    assert(value(saves[0]) == 'a' && value(saves[1]) == -1 && value("01-GALE-D.gci") == -1);

    /* Every step, failed or cut short: no damaged save, and the next start
     * finishes the copy. */
    for (int step = OPEN; step < STEPS; ++step)
        for (int off = 0; off < 2; ++off)
            for (int at = 1; at <= 12; ++at) {
                fresh_sd(1);
                start(step, at, off, -1);
                for (int i = 0; i < SAVES; ++i) assert(value(saves[i]) == -1 || value(saves[i]) == 'a' + i);
                assert(off || !leftovers());
                assert(start(NONE, 0, 0, SAVES));
                all_copied();
                assert(!leftovers());
            }

    /* A save made, and one deleted, before the copy is finished. */
    fresh_sd(1);
    start(WRITE, 1, 1, -1);
    put(SLIPPI, saves[0], 'n', SIZE);
    put(SLIPPI, "01-GALE-B.gci.deleted", 'b', SIZE);
    if (value(saves[1]) != -1) assert(!remove(SLIPPI "01-GALE-B.gci"));
    assert(start(NONE, 0, 0, 2));
    assert(value(saves[0]) == 'n' && value(saves[1]) == -1 && value(saves[2]) == 'c');

    /* A folder in use since before the markers: left as it is, for good. */
    fresh_sd(1);
    assert(!mkdir(SLIPPI, 0777));
    put(SLIPPI, saves[0], 'o', SIZE);
    for (int i = 0; i < 2; ++i) {
        assert(start(NONE, 0, 0, i ? 0 : 1));
        assert(value(saves[0]) == (i ? -1 : 'o') && value(saves[1]) == -1 && value(saves[2]) == -1);
        if (!i) assert(!remove(SLIPPI "01-GALE-A.gci"));
    }
    /* The same with every save deleted in the game. */
    fresh_sd(1);
    assert(!mkdir(SLIPPI, 0777));
    put(SLIPPI, "01-GALE-A.gci.deleted", 'a', SIZE);
    assert(start(NONE, 0, 0, 0));

    /* No unlocked saves: done at once, and not done again. */
    fresh_sd(0);
    assert(start(NONE, 0, 0, 0));
    assert(!mkdir(UNLOCKED, 0777));
    put(UNLOCKED, saves[0], 'a', SIZE);
    assert(start(NONE, 0, 0, 0));

    /* Deleting the folder asks for a new copy (docs/slippi/SLIPPI_BETA.md). */
    assert(!system("rm -r " SLIPPI));
    assert(start(NONE, 0, 0, 1));
    puts("card seed tests passed");
    return 0;
}
