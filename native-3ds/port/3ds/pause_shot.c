#include <3ds.h>
#include <citro3d.h>
#include <dirent.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "controls.h"
#include "efb_rgb565.h"
#include "mpo.h"
/* Pause-screen pictures, native side (the engine side, which decides when,
 * is port/engine/pause_shot.c).
 *
 * Engine thread: the local trigger (this console's Z, or the bottom
 * screen's SHOOT button) and 3D on request, even with the slider down; the
 * screen then keeps its last frame rather than show one eye of it.
 * Renderer: the marked frame's left and right eyes are read back once it is
 * drawn. Worker thread: the memory card copy (640x480 RGB565, always
 * the 4:3 middle of the screen) for the engine to save, then both eyes as
 * JPEGs in an MPO on the SD card, as wide as the screen shows, each with
 * the Exif the Camera app needs to list it. */

extern unsigned mp_native_expanded;
extern unsigned mp_native_frame_number(void);
extern void mp_native_log(const char*);
extern int mp_native_jpeg_encode_rgb(const unsigned char* rgb, unsigned width, unsigned height,
                                     unsigned char** jpeg, unsigned long* size); /* jpeg_still.c */
extern void mp_game_shot_tick(void);

#define SHOT_DEPTH 1000u /* 3D for a picture taken with the slider down */
#define EYE_BYTES (MP_SCREEN_WIDTH * MP_SCREEN_HEIGHT * 4)
extern unsigned mp_renderer_read_eye(unsigned eye, u32* out); /* renderer.c */
#define CARD_IMAGE_BYTES (640 * 480 * 2)

static unsigned kind, forced, slider_down, z_held, z_pressed, touch_pending;
static unsigned available_frame; /* the last frame a picture could be taken, plus one (0: never) */
static volatile unsigned armed, status, worker_busy, worker_stop;
static void* volatile card_image; /* NULL: converting; 1: failed */
static u32* eyes[2]; /* linear memory, for the GPU's copy */
static unsigned shot_kind, shot_width;
static Thread worker;
static LightEvent wake;

/* ---- Engine thread ---- */
/* Once per engine frame (game.c): the depth to show, and the engine's turn. */
unsigned mp_native_shot_depth(unsigned depth)
{
    u32 keys = hidKeysHeld();
#ifdef MP_SMOKE_TEST
    extern volatile u32 mp_test_keys;
    keys |= mp_test_keys;
#endif
    unsigned z = mp_native_map_keys(keys, 0) & 0x10; /* GameCube Z, standard layout */
    z_pressed = z && !z_held;
    z_held = z;
    /* A tap lasts one frame: one the pause screen did not take (the game
     * unpaused) must not take a picture in a later pause. */
    touch_pending = 0;
    mp_game_shot_tick();
    slider_down = !depth;
    if (forced && !depth) depth = SHOT_DEPTH;
    return depth;
}

/* Each frame the pause screen can take a picture: 1 to take one now.
 * Only the pauser takes pictures: the engine asks only on the console that
 * plays the pausing port (pauser), which on one console is always this one. */
unsigned mp_native_shot_poll(unsigned z_allowed, unsigned pauser)
{
    (void) pauser;
    available_frame = mp_native_frame_number() + 1;
    unsigned trigger = (z_allowed && z_pressed) || touch_pending;
    touch_pending = 0;
    z_pressed = 0;
    return trigger && !__atomic_load_n(&worker_busy, __ATOMIC_ACQUIRE);
}

void mp_native_shot_begin(unsigned picture)
{
    kind = picture;
    __atomic_store_n(&status, 0, __ATOMIC_RELEASE);
    forced = 1;
}
void mp_native_shot_end(void) { forced = 0; }
/* Renderer, each frame: keep the screen's last frame (a picture's 3D with
 * the slider down). */
unsigned mp_native_shot_hidden(void) { return forced && slider_down; }
unsigned mp_native_shot_status(void) { return __atomic_load_n(&status, __ATOMIC_ACQUIRE); }

void* mp_native_shot_card_image(void) { return __atomic_load_n(&card_image, __ATOMIC_ACQUIRE); }
void mp_native_shot_card_release(void)
{
    void* image = __atomic_exchange_n(&card_image, NULL, __ATOMIC_ACQ_REL);
    if (image != NULL && image != (void*) 1) free(image);
}

/* ---- Bottom screen ---- */
/* 0: hidden; 1: SHOOT; 2: busy, from the press until the files are written. */
unsigned mp_native_shot_button(void)
{
    if (!available_frame || mp_native_frame_number() + 1 - available_frame > 1) return 0;
    return forced || __atomic_load_n(&worker_busy, __ATOMIC_ACQUIRE) ? 2 : 1;
}
#define BUTTON_LEFT 222u
#define BUTTON_BOTTOM 29u
unsigned mp_native_shot_touch(unsigned x, unsigned y)
{
    if (!mp_native_shot_button() || x < BUTTON_LEFT || y >= BUTTON_BOTTOM) return 0;
    touch_pending = 1;
    return 1;
}

/* ---- Renderer ---- */
/* From the GX stream: the frame being recorded is the picture. */
void mp_native_shot_mark(void) { armed = 1; }

/* After each frame is drawn (game.c), before the next begins. */
void mp_native_shot_frame_end(void)
{
    if (!armed) return;
    armed = 0;
    unsigned ok = !__atomic_load_n(&worker_busy, __ATOMIC_ACQUIRE);
    for (unsigned i = 0; ok && i < 2; ++i)
        if (!eyes[i] && !(eyes[i] = linearAlloc(EYE_BYTES))) ok = 0;
    if (ok) {
        /* Wait for the frame, then copy both eyes out of the render target
         * (shown or not, so the picture never depends on the screen). */
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        for (unsigned i = 0; ok && i < 2; ++i) ok = mp_renderer_read_eye(i, eyes[i]);
        C3D_FrameEnd(0);
        /* The copies are only queued; the next FrameBegin waits for them. */
        C3D_FrameBegin(0);
        for (unsigned i = 0; ok && i < 2; ++i) GSPGPU_InvalidateDataCache(eyes[i], EYE_BYTES);
        C3D_FrameEnd(0);
    }
    if (ok && !worker) {
        s32 priority = 0x30;
        svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
        extern void mp_native_shot_worker(void*);
        LightEvent_Init(&wake, RESET_ONESHOT);
        worker = threadCreate(mp_native_shot_worker, NULL, 32768, priority < 0x3f ? priority + 1 : priority, -2, false);
        if (!worker) ok = 0;
    }
    if (!ok) {
        mp_native_log("Pause picture: capture failed\n");
        __atomic_store_n(&status, 2, __ATOMIC_RELEASE);
        return;
    }
    shot_kind = kind;
    shot_width = mp_native_expanded ? MP_SCREEN_WIDTH : 320;
    mp_native_shot_card_release(); /* one the engine never collected */
    __atomic_store_n(&worker_busy, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&status, 1, __ATOMIC_RELEASE);
    LightEvent_Signal(&wake);
}

/* ---- Worker thread ---- */
static void card_copy(void)
{
    void* image = memalign(32, CARD_IMAGE_BYTES);
    if (!image || !mp_efb_rgb565(image, eyes[0], 640, 480, 0, 0, 640, 480, 320)) {
        free(image);
        image = (void*) 1;
    }
    __atomic_store_n(&card_image, image, __ATOMIC_RELEASE);
}

/* The next free DCF name: the highest nnnNIN03 folder, its highest file. */
static unsigned picture_path(char* path, size_t size)
{
    unsigned folder = 0, file = 0;
    mkdir(MP_MPO_FOLDER, 0777);
    DIR* dir = opendir(MP_MPO_FOLDER);
    if (dir) {
        struct dirent* e;
        while ((e = readdir(dir)))
            if (mp_mpo_folder_number(e->d_name) > folder) folder = mp_mpo_folder_number(e->d_name);
        closedir(dir);
    }
    if (folder) {
        char name[64];
        snprintf(name, sizeof(name), MP_MPO_FOLDER "/%03u" MP_MPO_FOLDER_SUFFIX, folder);
        if ((dir = opendir(name))) {
            struct dirent* e;
            while ((e = readdir(dir)))
                if (mp_mpo_file_number(e->d_name) > file) file = mp_mpo_file_number(e->d_name);
            closedir(dir);
        }
    }
    if (!mp_mpo_next(folder, file, &folder, &file)) return 0;
    snprintf(path, size, MP_MPO_FOLDER "/%03u" MP_MPO_FOLDER_SUFFIX, folder);
    mkdir(path, 0777);
    snprintf(path, size, MP_MPO_FOLDER "/%03u" MP_MPO_FOLDER_SUFFIX "/" MP_MPO_PREFIX "%04u.MPO", folder, file);
    return 1;
}

/* The Exif date, from the console's clock: "YYYY:MM:DD HH:MM:SS". */
static void exif_date(char* date, size_t size)
{
    time_t now = time(NULL);
    struct tm t;
    if (!gmtime_r(&now, &t)) memset(&t, 0, sizeof(t));
    snprintf(date, size, "%04d:%02d:%02d %02d:%02d:%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour,
             t.tm_min, t.tm_sec);
}
/* The Exif software: this title's unique ID, as the 3DS's own screenshots
 * name theirs (each install profile has its own). */
static void exif_software(char* software, size_t size)
{
    u64 program = 0;
    if (R_FAILED(APT_GetProgramID(&program))) program = 0;
    snprintf(software, size, "%05x", (unsigned) (program >> 8) & 0xfffffu);
}
/* One eye's JPEG with its Exif, its thumbnail from the same rows. */
static unsigned eye_jpeg(const unsigned char* rgb, unsigned width, const char* date, const char* software,
                         unsigned char** jpeg, unsigned long* size)
{
    unsigned thumb_width, thumb_height;
    mp_exif_thumb_size(width, MP_SCREEN_HEIGHT, &thumb_width, &thumb_height);
    unsigned char* small = malloc(thumb_width * thumb_height * 3);
    unsigned char *thumb = NULL, *plain = NULL, *app1 = NULL;
    unsigned long thumb_size = 0, plain_size = 0;
    size_t app1_size = 0, total = 0;
    unsigned ok = small != NULL;
    if (ok) {
        mp_exif_thumb(rgb, width, MP_SCREEN_HEIGHT, thumb_width, thumb_height, small);
        ok = mp_native_jpeg_encode_rgb(small, thumb_width, thumb_height, &thumb, &thumb_size) &&
             thumb_size <= MP_EXIF_THUMB_MAX && (app1 = malloc(MP_EXIF_SEGMENT_BYTES(thumb_size))) &&
             (app1_size = mp_exif_segment(width, MP_SCREEN_HEIGHT, date, software, thumb, thumb_size, app1)) &&
             mp_native_jpeg_encode_rgb(rgb, width, MP_SCREEN_HEIGHT, &plain, &plain_size) &&
             (total = mp_exif_jpeg(plain, plain_size, app1, app1_size, NULL)) && (*jpeg = malloc(total)) &&
             mp_exif_jpeg(plain, plain_size, app1, app1_size, *jpeg) == total;
    }
    *size = ok ? total : 0;
    free(small);
    free(thumb);
    free(app1);
    free(plain);
    return ok;
}

/* Written under another name first, so a full card or a crash never leaves
 * half a picture among the console's own. */
#define PICTURE_TEMPORARY "sdmc:/3ds/melee/picture.tmp"
static unsigned write_picture(const char* path, const void* data, size_t size)
{
    FILE* f = fopen(PICTURE_TEMPORARY, "wb");
    if (!f) return 0;
    unsigned ok = fwrite(data, 1, size, f) == size;
    if (fclose(f)) ok = 0;
    if (ok && rename(PICTURE_TEMPORARY, path)) ok = 0;
    if (!ok) remove(PICTURE_TEMPORARY);
    return ok;
}

static void save_mpo(void)
{
    unsigned width = shot_width, left = (MP_SCREEN_WIDTH - width) / 2;
    unsigned char* rgb = malloc(width * MP_SCREEN_HEIGHT * 3);
    unsigned char* jpeg[2] = {NULL, NULL};
    unsigned long size[2] = {0, 0};
    char date[24], software[8];
    exif_date(date, sizeof(date));
    exif_software(software, sizeof(software));
    unsigned ok = rgb != NULL;
    for (unsigned i = 0; ok && i < 2; ++i) {
        mp_shot_rgb_rows(eyes[i], left, width, rgb);
        ok = eye_jpeg(rgb, width, date, software, &jpeg[i], &size[i]);
    }
    free(rgb);
    size_t total = ok ? mp_mpo_build(jpeg[0], size[0], jpeg[1], size[1], NULL) : 0;
    unsigned char* mpo = total ? malloc(total) : NULL;
    char path[96], text[160];
    if (mpo && mp_mpo_build(jpeg[0], size[0], jpeg[1], size[1], mpo) == total && picture_path(path, sizeof(path))) {
        ok = write_picture(path, mpo, total);
        snprintf(text, sizeof(text), ok ? "Pause picture: saved %s (%u bytes)\n" : "Pause picture: could not write %s\n",
                 path, (unsigned) total);
    } else snprintf(text, sizeof(text), "Pause picture: could not encode the 3D picture\n");
    mp_native_log(text);
    free(mpo);
    free(jpeg[0]);
    free(jpeg[1]);
}

void mp_native_shot_worker(void* unused)
{
    (void) unused;
    for (;;) {
        LightEvent_Wait(&wake);
        if (__atomic_load_n(&worker_busy, __ATOMIC_ACQUIRE)) {
            if (shot_kind == 1) card_copy(); /* the engine is waiting for it */
            save_mpo();
            __atomic_store_n(&worker_busy, 0, __ATOMIC_RELEASE);
        }
        if (__atomic_load_n(&worker_stop, __ATOMIC_ACQUIRE)) return;
    }
}

/* The app is exiting and nothing renders any more: finish the picture being
 * saved, then end the worker. */
void mp_native_shot_exit(void)
{
    if (!worker) return;
    __atomic_store_n(&worker_stop, 1, __ATOMIC_RELEASE);
    LightEvent_Signal(&wake);
    threadJoin(worker, U64_MAX);
    threadFree(worker);
    worker = NULL;
}
