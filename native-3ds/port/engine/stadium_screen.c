/* Pokemon Stadium's big screen: its two live views.
 *
 * Mode 7 shows the whole stage and mode 8 a close-up of one player. Both are
 * copies of the frame just drawn, which the renderer makes on the GPU
 * (gpu_efb_copy in port/3ds/renderer.c) without a CPU readback. What is left
 * to pay for is kept small:
 *
 *  - The whole view is stored at half the resolution the 3DS renders, not at
 *    the GameCube's 640x406. The big screen is never drawn larger, and the
 *    image stays small enough to be handled every frame.
 *  - A view is captured on one drawn frame in three, and on fewer the more
 *    there is to draw, while the stage transforms, or while frames are late
 *    (picture_interval).
 *  - The text window, about 100 draws, is redrawn on one drawn frame in
 *    three, and not at all while a live view covers it.
 *
 * A pause stops the pictures, as it stops the stage. But it also brings the
 * fighters' full models (performance.c), so its first drawn frame gives one
 * more picture, and another follows once those models are there (pause_models.c).
 * That stays until the game goes on. The pause camera has
 * already moved by then, so that one frame is drawn from where the camera was
 * in the last game step before it (mp_stadium_screen_step). Not in the last
 * drawn frame: several steps can pass between two of those, and the crop of
 * the close-up is always the last step's. The game sets its camera object
 * again whenever it draws, so the old view goes in right after that
 * (mp_stadium_screen_camera), and the pause camera is put back once the
 * picture is taken. That frame is for the big screen alone and is not shown:
 * a picture is only on the big screen in the frame after it, so this one still
 * has the last live picture there, from up to 30 frames before the pause.
 *
 * With 3D on, the world is drawn slightly narrower to cover the edges of both
 * eyes (display.c). The copied rectangle is narrowed with it, so a picture
 * holds what the game meant to be in it.
 *
 * The view of the whole stage shows the screen itself, with the picture before
 * it, and so on. That depth is free: one capture copies one finished frame,
 * whatever is on it. But it would make the second picture of a pause move: each
 * picture in it would be one older. So the pause has a memory of its own, and
 * both its pictures are drawn with the same last live one on the screen.
 *
 * An image is only shown once the current view has been captured. Until then
 * the big screen keeps its previous picture; the original shows whatever the
 * image held before, which here could be memory that was never written.
 *
 * Only the picture is decided here. Which mode comes next, for how long, and
 * the random numbers behind both stay the game's own, so consoles that play
 * the same match stay in step whatever each of them draws.
 *
 * Call sites: grpstadium.c and camera.c in tools/engine_overlays.py.
 * Tests: tools/test_stadium_screen.py. */
#ifndef MP_STADIUM_SCREEN_TEST
#include <dolphin/gx.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <string.h>
#endif

/* Drawn frames per picture, from normal to heavily loaded. At 60 frames a
 * second: 20, 10, 5 and 2 pictures a second. Measured on a New 3DS in fights
 * with 3D on, a picture every third frame left as many frames late as the
 * text window does; every second frame, twice as many. */
static const unsigned char intervals[] = { 3, 6, 12, 30 };
enum { LEVELS = sizeof(intervals), LEVEL_TRANSFORMING = 2 };
/* Where the first levels end, in draws of the last frame (as
 * mp_platform_frame_draws weighs them). A fight in a live view has 300-400;
 * from 400 on, most seconds have late frames whatever the big screen does.
 * (The text window adds about 100 draws of its own.) */
static const unsigned short draw_limits[] = { 400, 480 };
enum { DRAW_LEVELS = sizeof(draw_limits) / sizeof(draw_limits[0]) };
/* One step slower when LATE_FRAMES of the last 32 frames were late, one step
 * faster after ON_TIME_FRAMES without a late one. The fastest rate waits for
 * longer, or a match that can only just not keep it would go back and forth.
 * Late means too slow: waiting for another console does not count.
 * Fewer draws also bring one step after ON_TIME_FRAMES; more count at once. */
enum { LATE_FRAMES = 4, ON_TIME_FRAMES = 60, ON_TIME_FRAMES_TOP = 300 };

/* The text: drawn frames per redraw, and how many a new mode gets in a row
 * first, as its text may only be complete after the next game step. */
enum { TEXT_INTERVAL = 3, TEXT_FIRST = 2 };

/* The whole view has 640x406 pixels of memory and uses 160x102 (grpstadium.c). */
enum { WHOLE_WIDTH = 160, SPARE_OFFSET = 0x20000 };

typedef struct StadiumScreenLoad {
    unsigned history; /* one bit per drawn frame: was it late? */
    int level;
    int on_time; /* drawn frames since the last late one */
    int draw_level;
    int fewer_draws; /* drawn frames that would allow a faster draw_level */
} StadiumScreenLoad;

extern void mp_gx_copy_mode(u32 mode);
extern unsigned mp_platform_frame_draws(void);
extern unsigned mp_platform_frame_slow(void);
extern int mp_performance_match_paused(void);
extern float mp_display_stereo_margin(void);
extern void mp_gx_hold_frame(void);

static int captured; /* the current view has a picture */
static int since;    /* drawn frames since that picture */
static int text_new;   /* frames that still redraw the text at once */
static int text_since; /* drawn frames since the text was redrawn */
static StadiumScreenLoad load;
int mp_stadium_live; /* development: the big screen is in a live view */
static int pause_captured; /* this pause has its picture */
static int retaken; /* it has the full models */

typedef struct StadiumScreenView {
    Vec3 eye, interest;
    float fov, near, far;
} StadiumScreenView;

/* The two live views and where their pictures go; in a pause, to SPARE. */
static struct { HSD_ImageDesc* image; void* home; } views[2];
static void* spare;
static HSD_ImageDesc* pause_image; /* the view of this pause's picture, */
static void* behind;               /* and the live picture that is in it */

static StadiumScreenView step_view; /* the last game step before a pause */
static int step_known;
static int move_camera; /* this frame is to be drawn from step_view */
static StadiumScreenView pause_view;
static HSD_CObj* moved_camera; /* drawn from step_view, to be put back */

/* Account for one drawn frame. LATE: the frame before it was, because of its
 * own work; DRAWS: how many it had. Returns how many drawn frames a picture
 * should last.
 *
 * Late frames are the last resort. The draws tell what a frame costs before
 * it is late. The load of a transformation comes in bursts (loading, then two
 * terrains at once), so that slows the pictures from its start to its end. */
static int picture_interval(StadiumScreenLoad* load, int late, unsigned draws,
                            int transforming)
{
    int level = 0;
    while (level < DRAW_LEVELS && draws >= draw_limits[level]) {
        level++;
    }
    if (level >= load->draw_level) {
        load->draw_level = level;
        load->fewer_draws = 0;
    } else if (++load->fewer_draws >= ON_TIME_FRAMES) {
        load->draw_level--;
        load->fewer_draws = 0;
    }
    load->history = load->history << 1 | late;
    load->on_time = late ? 0 : load->on_time + 1;
    if (__builtin_popcount(load->history) >= LATE_FRAMES) {
        load->history = 0;
        if (load->level < LEVELS - 1) {
            load->level++;
        }
    } else if (load->on_time >=
               (load->level == 1 ? ON_TIME_FRAMES_TOP : ON_TIME_FRAMES))
    {
        load->on_time = 0;
        if (load->level > 0) {
            load->level--;
        }
    }
    level = load->level > load->draw_level ? load->level : load->draw_level;
    if (transforming && level < LEVEL_TRANSFORMING) {
        level = LEVEL_TRANSFORMING;
    }
    return intervals[level];
}

static void view_get(HSD_CObj* camera, StadiumScreenView* view)
{
    HSD_CObjGetEyePosition(camera, &view->eye);
    HSD_CObjGetInterest(camera, &view->interest);
    view->fov = HSD_CObjGetFov(camera);
    view->near = HSD_CObjGetNear(camera);
    view->far = HSD_CObjGetFar(camera);
}

static void view_set(HSD_CObj* camera, StadiumScreenView* view)
{
    HSD_CObjSetEyePosition(camera, &view->eye);
    HSD_CObjSetInterest(camera, &view->interest);
    HSD_CObjSetFov(camera, view->fov);
    HSD_CObjSetNear(camera, view->near);
    HSD_CObjSetFar(camera, view->far);
}

/* Each game step, drawn or not, once the main camera has moved: the view a
 * drawing of this step would have. The camera object cannot tell, as it is
 * only set when something is drawn. */
void mp_stadium_screen_step(const Vec3* eye, const Vec3* interest, float fov,
                            float near, float far)
{
    if (!mp_performance_match_paused()) {
        step_view.eye = *eye;
        step_view.interest = *interest;
        step_view.fov = fov;
        step_view.near = near;
        step_view.far = far;
        step_known = 1;
    }
}

/* Each drawn frame, before the main camera draws. LIVE: the big screen is in
 * a live view, so the first frame of a pause will be captured. */
void mp_stadium_screen_frame(int live)
{
    mp_stadium_live = live;
    moved_camera = NULL;
    move_camera = 0;
    if (!mp_performance_match_paused()) {
        pause_captured = 0;
        retaken = 0;
        pause_image = NULL;
    } else if (live && !pause_captured && step_known) {
        move_camera = 1;
    }
}

/* Each drawn frame, on every stage: the game has just set its main CAMERA for
 * drawing, which is about to begin. */
void mp_stadium_screen_camera(HSD_CObj* camera)
{
    if (move_camera) {
        move_camera = 0;
        view_get(camera, &pause_view);
        view_set(camera, &step_view);
        moved_camera = camera;
        if (pause_image != NULL) {
            pause_image->image_ptr = behind;
        }
        mp_gx_hold_frame();
    }
}

/* The full models are there, or are about to be as a pause picture is taken.
 * This pause's picture was taken with the low-poly models, so take it again
 * from the same place, once. The player may
 * have moved the camera since, so the frame it takes is not shown. */
void mp_stadium_screen_retake(void)
{
    if (pause_captured && !retaken) {
        pause_captured = 0;
        retaken = 1;
    }
}

/* A match begins: what slowed the last one is over. */
void mp_stadium_screen_begin(void)
{
    memset(&load, 0, sizeof(load));
    mp_stadium_live = pause_captured = retaken = 0;
}

/* The big screen changes mode. */
void mp_stadium_screen_change(void)
{
    captured = 0;
    text_new = TEXT_FIRST;
}

int mp_stadium_screen_captured(void)
{
    return captured;
}

/* Each drawn frame: redraw the text window? What it shows stands still in a
 * pause, and is covered once a live view has its picture. */
int mp_stadium_screen_text_due(void)
{
    if (captured) {
        return 0;
    }
    if (text_new > 0) {
        text_new--;
    } else if (mp_performance_match_paused() ||
               ++text_since < TEXT_INTERVAL)
    {
        return 0;
    }
    text_since = 0;
    return 1;
}

/* Each drawn frame of a live view: may it be captured? TAKEN is the stage's
 * own flag, which each game step clears and a capture sets. */
int mp_stadium_screen_due(int taken)
{
    if (mp_performance_match_paused()) {
        return !pause_captured;
    }
    return !taken;
}

/* The other memory of a view: its own, or the spare one. */
static void* other_memory(const HSD_ImageDesc* image)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (views[i].image == image && spare != NULL) {
            return image->image_ptr == spare ? views[i].home : spare;
        }
    }
    return image->image_ptr;
}

/* Give a live view its size, and black instead of unwritten memory. The image
 * was allocated for the original size, so it must not grow. */
void mp_stadium_screen_image(HSD_ImageDesc* image, int width, int height)
{
    int view = width == WHOLE_WIDTH ? 0 : 1;
    image->width = width;
    image->height = height;
    if (image->image_ptr != NULL) {
        views[view].image = image;
        views[view].home = image->image_ptr;
        if (view == 0) {
            /* What the whole view does not need of its original size. */
            spare = (char*) image->image_ptr + SPARE_OFFSET;
        }
        memset(image->image_ptr, 0,
               GXGetTexBufferSize(width, height, image->format, 0, 0));
    }
}

/* Copy a rectangle of the frame (GameCube pixels) into a live view, if this
 * frame's turn has come. A new view gets its first picture at once. */
void mp_stadium_screen_capture(HSD_ImageDesc* image, int x, int y, int width,
                               int height, int transforming)
{
    void* memory = image->image_ptr;
    if (mp_performance_match_paused()) {
        pause_captured = 1;
        if (pause_image == NULL && captured) {
            pause_image = image;
            behind = image->image_ptr;
        }
        memory = other_memory(image);
    } else {
        int interval =
            picture_interval(&load, mp_platform_frame_slow(),
                             mp_platform_frame_draws(), transforming);
        int after_pause = spare != NULL && image->image_ptr == spare;
        if (captured && ++since < interval && !after_pause) {
            return;
        }
        if (after_pause) {
            memory = other_memory(image);
        }
    }
    since = 0;
    {
        float margin = mp_display_stereo_margin();
        int right = 320.5F + (x + width - 320) / margin;
        x = 320.5F + (x - 320) / margin;
        width = right - x;
    }
    GXSetTexCopySrc(x, y, width, height);
    GXSetTexCopyDst(image->width, image->height, image->format, GX_FALSE);
    mp_gx_copy_mode(4); /* a picture: the 4:3 view, averaged */
    image->image_ptr = memory;
    GXCopyTex(memory, GX_FALSE);
    mp_gx_copy_mode(0);
    GXPixModeSync();
    GXInvalidateTexAll();
    captured = 1;
    if (moved_camera != NULL) {
        view_set(moved_camera, &pause_view);
        moved_camera = NULL;
    }
}
