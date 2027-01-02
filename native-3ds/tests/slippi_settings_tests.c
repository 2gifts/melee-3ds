/* Online settings kept in config.ini: the text change (port/3ds/slippi/
 * slippi_config_text.h) and slippi_ui.c's use of it, with the SD writer
 * thread's queue as a stand-in (tools/test_slippi_settings.py). */
/* libctru buttons slippi_ui.c names; no test presses them. */
enum { KEY_A, KEY_B, KEY_CPAD_DOWN, KEY_CPAD_LEFT, KEY_CPAD_RIGHT, KEY_CPAD_UP, KEY_DDOWN, KEY_DLEFT, KEY_DRIGHT, KEY_DUP, KEY_L, KEY_R, KEY_START, KEY_X, KEY_ZL, KEY_ZR };
#include "../port/3ds/slippi/slippi_ui.c"
#include <assert.h>

/* ---- the SD card and its writer ---- */
static char *disk, *queued;                 /* config.ini; NULL: no file, nothing queued */
static unsigned disk_size, queued_size, loaded_size;
static int unreadable, writes, disk_at_start;
static void set_disk(const char *text, size_t size)
{
    free(disk);
    disk = text ? malloc(size + 1) : NULL;
    if (disk) memcpy(disk, text, size);
    disk_size = (unsigned) size;
    if (disk) {
        FILE *f = fopen(CONFIG_PATH, "wb");
        assert(f && fwrite(disk, 1, size, f) == size && !fclose(f));
    } else {
        remove(CONFIG_PATH);
    }
}
int mp_native_card_idle(void) { return 1; }
void mp_native_card_sync(void)
{
    if (queued) set_disk(queued, queued_size);
    free(queued);
    queued = NULL;
}
int mp_native_file_write_async(const char *path, const void *src, unsigned size)
{
    if (strcmp(path, CONFIG_PATH)) return 0;
    free(queued);
    queued = malloc(size + 1);
    memcpy(queued, src, size);
    queued_size = size;
    writes++;
    return 0;
}
void *mp_native_slippi_file_load(const char *path)
{
    char *copy_;
    loaded_size = 0;
    if (strcmp(path, CONFIG_PATH) || !disk || !disk_size || unreadable) return NULL;
    copy_ = malloc(disk_size);   /* exactly: a read past the end is caught */
    memcpy(copy_, disk, disk_size);
    loaded_size = disk_size;
    return copy_;
}
unsigned mp_native_slippi_file_size(void) { return loaded_size; }

/* ---- the rest of what slippi_ui.c needs ---- */
slippi_state g_slippi;
void mp_native_log(const char *text) { (void) text; }
int mp_native_lid(void) { return 0; }
int mp_native_refuse_home(unsigned on) { (void) on; return 0; }
void mp_native_keep_awake(unsigned who, unsigned on) { (void) who; (void) on; }
void sp_lock(void) {}
void sp_unlock(void) {}
uint32_t sp_random(void) { return 0; }
int slippi_net_start(const char *code) { (void) code; disk_at_start = queued == NULL; return 0; }
int slippi_net_status(void) { return 0; }
const char *slippi_net_error(void) { return ""; }
void slippi_net_poll(void) {}
void slippi_net_stop(void) {}
int slippi_net_remote_ready(void) { return 0; }
int slippi_net_ping_ms(void) { return 0; }
int slippi_net_remote_character(void) { return -1; }
const short slippi_ui_key_rects[SLIPPI_KEYS][4];
void slippi_send_chat(int id) { (void) id; }
int slippi_chat_poll(void) { return 0; }
void slippi_set_selections(int c, int color_, int s, int alt_) { (void) c; (void) color_; (void) s; (void) alt_; }
int slippi_remote_selections(unsigned char out[13]) { memset(out, 0, 13); return 0; }
void slippi_config_defaults(slippi_config *cfg) { memset(cfg, 0, sizeof *cfg); cfg->delay = 2; cfg->chat_enabled = 1; }
int slippi_config_load(slippi_config *cfg, const char *path) { (void) cfg; (void) path; return -1; }
int slippi_user_load(slippi_user *u, const char *p, char *e, int n) { (void) u; (void) p; (void) e; (void) n; return -1; }

/* What the settings page wrote for a file, from a fresh launch. */
static void launch(void)
{
#ifdef SLIPPI_CONFIG_TEXT_H
    free(config_text);
    config_text = NULL;
    config_size = 0;
#endif
    mp_native_card_sync();
    unreadable = writes = 0;
    ui.delay = 2;
    ui.chat_enabled = 1;
}
static void change(const char *before, size_t size, const char *key, int value, const char *after, size_t after_size)
{
    launch();
    set_disk(before, size);
    save_setting(key, value);
    mp_native_card_sync();
    if (disk_size != after_size || memcmp(disk, after, after_size)) {
        printf("%s=%d: got %u bytes, wanted %u\n", key, value, disk_size, (unsigned) after_size);
        abort();
    }
}
#define CHANGE(before, key, value, after) change(before, sizeof before - 1, key, value, after, sizeof after - 1)

/* A single line of n bytes, then the setting. */
static void long_line(size_t n)
{
    char *before = malloc(n + 16), *after = malloc(n + 16);
    memset(before, 'x', n);
    strcpy(before + n, "\ndelay=2\n");
    memcpy(after, before, n);
    strcpy(after + n, "\ndelay=7\n");
    change(before, n + 9, "delay", 7, after, n + 9);
    free(before);
    free(after);
}

int main(void)
{
    static char big[20000], big_after[20000];
    size_t n = 0, m = 0;
    int i;
    assert(!system("mkdir -p sdmc:/3ds/melee/slippi"));

    CHANGE("a=1\ndelay=2\nchat=1\n", "delay", 3, "a=1\ndelay=3\nchat=1\n");
    CHANGE("# note\n\nopponent=ABCD#123\n", "chat", 0, "# note\n\nopponent=ABCD#123\nchat=0\n");
    CHANGE("", "delay", 4, "delay=4\n");
    change(NULL, 0, "delay", 4, "delay=4\n", 8);
    /* No newline at the end. */
    CHANGE("a=1", "delay", 3, "a=1\ndelay=3\n");
    CHANGE("a=1\ndelay=2", "delay", 3, "a=1\ndelay=3");
    /* Windows line ends are kept. */
    CHANGE("a=1\r\ndelay=2\r\nchat=1\r\n", "delay", 3, "a=1\r\ndelay=3\r\nchat=1\r\n");
    CHANGE("a=1\r\n", "delay", 3, "a=1\r\ndelay=3\r\n");
    /* Only the whole key, not in a comment; blanks as the reader allows. */
    CHANGE("delay_max=9\nxdelay=8\ndelay\n#delay=7\n", "delay", 3, "delay_max=9\nxdelay=8\ndelay\n#delay=7\ndelay=3\n");
    CHANGE(" delay = 5\ndelay=2\n", "delay", 3, "delay=3\ndelay=3\n");
    /* Longer than the old value everywhere. */
    CHANGE("delay=\ndelay=\ndelay=", "delay", -2147483647 - 1, "delay=-2147483648\ndelay=-2147483648\ndelay=-2147483648");
    CHANGE("a\0b=1\ndelay=2\n", "delay", 3, "a\0b=1\ndelay=3\n");
    /* Files and lines of any size. */
    for (i = 0; i < 400; i++) {
        n += (size_t) sprintf(big + n, i == 390 ? "chat=1\n" : "; line %d of a long config\n", i);
        m += (size_t) sprintf(big_after + m, i == 390 ? "chat=0\n" : "; line %d of a long config\n", i);
    }
    change(big, n, "chat", 0, big_after, m);
    for (i = 1900; i < 2100; i++) long_line((size_t) i);
    long_line(100000);

    /* Two changes before the writer gets to the first: both are kept. */
    launch();
    set_disk("opponent=ABCD#123\n", 18);
    slippi_ui_set_delay(1);
    slippi_ui_toggle_chat();
    mp_native_card_sync();
    assert(disk_size == 33 && !memcmp(disk, "opponent=ABCD#123\ndelay=3\nchat=0\n", 33));
    /* And with the writer between removing the file and its replacement. */
    launch();
    set_disk("opponent=ABCD#123\n", 18);
    slippi_ui_set_delay(1);
    set_disk(NULL, 0);
    slippi_ui_toggle_chat();
    mp_native_card_sync();
    assert(disk_size == 33 && !memcmp(disk, "opponent=ABCD#123\ndelay=3\nchat=0\n", 33));

    /* A file that is there but cannot be read is left alone, then used. */
    launch();
    set_disk("opponent=ABCD#123\n", 18);
    unreadable = 1;
    slippi_ui_set_delay(1);
    assert(!writes && ui.delay == 3);
    unreadable = 0;
    slippi_ui_set_delay(1);
    mp_native_card_sync();
    assert(disk_size == 26 && !memcmp(disk, "opponent=ABCD#123\ndelay=4\n", 26));

    /* A search reads config.ini: what was just changed is there. */
    slippi_ui_set_delay(1);
    assert(queued);
    strcpy(ui.typed, "ABCD#123");
    slippi_ui_confirm();
    assert(disk_at_start && !memcmp(disk + 18, "delay=5\n", 8));
    puts("slippi settings tests passed");
    return 0;
}
