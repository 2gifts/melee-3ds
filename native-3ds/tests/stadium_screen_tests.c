/* The big screen's live views: what is captured, when, and when it may show.
 * Drives the production file, and through it grpstadium.c's callbacks as
 * tools/engine_overlays.py patches them (stadium_functions.inc). */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
typedef unsigned u32; typedef unsigned short u16; typedef short s16; typedef unsigned char u8;
typedef u8 GXBool; enum { GX_FALSE, GX_TRUE };
typedef struct { void* image_ptr; u16 width, height; u32 format; u32 mipmap; } HSD_ImageDesc;
#define HSD_ASSERT(line, cond) assert(cond)

/* ---- stand-ins for the camera ---- */
typedef struct { float x, y, z; } Vec3;
typedef struct HSD_CObj { Vec3 eye, interest; float fov, near, far; } HSD_CObj;
static void HSD_CObjGetEyePosition(HSD_CObj* c, Vec3* v) { *v = c->eye; }
static void HSD_CObjGetInterest(HSD_CObj* c, Vec3* v) { *v = c->interest; }
static float HSD_CObjGetFov(HSD_CObj* c) { return c->fov; }
static float HSD_CObjGetNear(HSD_CObj* c) { return c->near; }
static float HSD_CObjGetFar(HSD_CObj* c) { return c->far; }
static void HSD_CObjSetEyePosition(HSD_CObj* c, Vec3* v) { c->eye = *v; }
static void HSD_CObjSetInterest(HSD_CObj* c, Vec3* v) { c->interest = *v; }
static void HSD_CObjSetFov(HSD_CObj* c, float f) { c->fov = f; }
static void HSD_CObjSetNear(HSD_CObj* c, float f) { c->near = f; }
static void HSD_CObjSetFar(HSD_CObj* c, float f) { c->far = f; }
static HSD_CObj camera, copy_camera;
static HSD_CObj camera_at(float n) { return (HSD_CObj) { { n, n + 1, n + 2 }, { n + 3, n + 4, n + 5 }, n + 6, n + 7, n + 8 }; }
static float camera_is(void) { HSD_CObj c = camera_at(camera.eye.x); assert(!memcmp(&c, &camera, sizeof(c))); return camera.eye.x; }
static float margin = 1; float mp_display_stereo_margin(void) { return margin; }
static float game_at = 100, copied_from; /* where the game step put it; where the picture was taken from */

/* ---- stand-ins for GX ---- */
static struct { int x, y, w, h; } src;
static struct { int w, h; } dst;
static u32 mode, copies, dirty_copies; static void* copied; static int copied_x, copied_y, copied_w, copied_h, copied_dw, copied_dh;
static u32 GXGetTexBufferSize(int w, int h, u32 format, int mip, int lod) { (void)mip; (void)lod; assert(format == 4); return (w + 3) / 4 * ((h + 3) / 4) * 32; }
static void GXSetTexCopySrc(int x, int y, int w, int h) { src.x = x; src.y = y; src.w = w; src.h = h; }
static void GXSetTexCopyDst(int w, int h, u32 format, int mip) { assert(format == 4 && !mip); dst.w = w; dst.h = h; }
void mp_gx_copy_mode(u32 m) { mode = m; }
static void GXCopyTex(void* image, GXBool clear) {
    assert(mode == 4 && !clear); copied_from = camera_is(); ++copies; copied = image;
    copied_x = src.x; copied_y = src.y; copied_w = src.w; copied_h = src.h; copied_dw = dst.w; copied_dh = dst.h;
}
static unsigned slow; /* the last frame was late because of its work (frame_rate_tests.c) */
unsigned mp_platform_frame_slow(void) { return slow; }
static unsigned draws = 370;
unsigned mp_platform_frame_draws(void) { return draws; }
static int paused;
int mp_performance_match_paused(void) { return paused; }
static u32 held; void mp_gx_hold_frame(void) { ++held; } /* frames drawn but not shown */
static void GXPixModeSync(void) {}
static void GXInvalidateTexAll(void) { ++dirty_copies; }
#include "../port/engine/stadium_screen.c"

/* ---- stand-ins for the stage ---- */
enum { PsType_Display = 1 };
typedef struct Ground { struct { struct { s16 xE4; bool xF8_0; } display; struct { s16 xDC; } stadium; } u; } Ground;
typedef struct HSD_GObj { void* user_data; } HSD_GObj, Ground_GObj;
static Ground ground, stage; static HSD_GObj display_gobj = { &ground }, stage_gobj = { &stage };

/* The game's camera: its own functions set the object, at every drawing. */
typedef struct { Vec3 interest, position; float fov; } CameraTransformState;
typedef enum { CAMERA_STANDARD, CAMERA_PAUSE, CAMERA_TRAINING_MENU, CAMERA_CLEAR, CAMERA_FIXED, CAMERA_FREE, CAMERA_BOSS_INTRO, CAMERA_DEBUG_FOLLOW, CAMERA_DEBUG_FREE } CameraType;
static struct { CameraType mode; float nearz, farz; CameraTransformState transform, transform_copy; struct { float x, y; } translation; } game_camera;
static struct { float follow_fov, free_fov; Vec3 follow_eye_pos, follow_int_pos, free_int_pos, free_eye_pos; } cm_80453004;
static struct { int grkind; } stage_info; static HSD_CObj* cm_804D6464 = &copy_camera;
enum { Gr_Kind_Castle = 100, Gr_Kind_Corneria, Gr_Kind_Zebes, Gr_Kind_Garden, Gr_Kind_KinokoRoute, Gr_Kind_Homerun };
static float get_stage_floor_height(int kind) { (void)kind; return -1e6f; }
#define grCastle_801D0FF0() 0
#define grCorneria_801E2FCC() 0
#define grZebes_801DCCC8() 0
#define grGarden_80203624() 0
#define grKinokoRoute_802087B0() 0
#define grHomeRun_8021EF10() 0
typedef float f32;
#define GET_COBJ(g) ((void) (g), &camera)
static HSD_GObj* Ground_GetMapGObj(int id) { assert(id == PsType_Display || id == 2); return id == 2 ? &stage_gobj : &display_gobj; }
#define HSD_GObjGetUserData(g) ((g)->user_data)
#define GET_GROUND(g) ((Ground*) HSD_GObjGetUserData(g))
#include "stadium_functions.inc"

static u8 whole_memory[519680], close_memory[124 * 80 * 2];
static ImageDescWrapper whole = { { whole_memory, 640, 406, 4, 0 }, 0, 0, 0 }, closeup = { { close_memory, 124, 80, 4, 0 }, 0, 0, 0 };
static HSD_GObj whole_gobj = { &whole }, close_gobj = { &closeup };

static void enter(int next) { ground.u.display.xE4 = next; ground.u.display.xF8_0 = false; mp_stadium_screen_change(); }
/* The drawing of one frame: the text's callback, the main camera, the views. */
static float drawn_from; static void* shown;
/* A step moves the camera's state; the object still has the last drawing's. */
static void set_state(float n, float shake) {
    HSD_CObj c = camera_at(n);
    game_camera.transform = (CameraTransformState) { c.interest, c.eye, c.fov };
    game_camera.translation.x = shake; game_camera.translation.y = -shake;
    game_camera.transform.position.x -= shake; game_camera.transform.interest.x -= shake;
    game_camera.transform.position.y += shake; game_camera.transform.interest.y += shake;
    game_camera.nearz = c.near; game_camera.farz = c.far;
}
static void step(void) { ++game_at; set_state(game_at, (int) game_at % 3); mp_stadium_screen_record(); }
static void draw(void) {
    HSD_CObj game;
    mp_stadium_screen_frame(mp_stadium_screen_mode() == 7 || mp_stadium_screen_mode() == 8);
    Camera_8002A4AC(NULL); game = camera;
    mp_stadium_screen_camera(&camera);
    shown = (mp_stadium_screen_mode() == 8 ? closeup : whole).desc.image_ptr; /* on the big screen, as it is drawn */
    drawn_from = camera_is();
    grStadium_801D2FD0(&whole_gobj, 0); grStadium_801D3084(&close_gobj, 0);
    assert(!memcmp(&game, &camera, sizeof(game)) && camera_is() == game_at); /* always as the game left it */
}
/* One game step (it re-arms the current view), then one drawn frame. */
static int frame_in(unsigned taken) {
    u32 before = copies;
    slow = taken > 1;
    if (ground.u.display.xE4 == 7) whole.flag = false;
    if (ground.u.display.xE4 == 8) closeup.flag = false;
    step(); draw(); assert(drawn_from == game_at);
    return copies - before;
}
static int frame(void) { return frame_in(1); }
/* Pictures in N drawn frames of TAKEN refreshes each. */
static int pictures(int n, unsigned taken) { int c = 0; while (n--) c += frame_in(taken); return c; }

/* Drawn frames of a pause: no game step. Returns the pictures taken. */
static int pause_frames(int n) {
    u32 before = copies;
    while (n--) { step(); draw(); }
    return copies - before;
}

/* The adaptive interval on its own. */
static int level_of(int interval) { for (int i = 0; i < LEVELS; ++i) if (intervals[i] == interval) return i; assert(0); return -1; }
static void test_interval(void) {
    StadiumScreenLoad l = { 0 }; int last = 0;
    /* On time: normal rate. A rare late frame changes nothing. */
    for (int i = 0; i < 2000; ++i) assert(picture_interval(&l, i % 40 == 39, 370, 0) == intervals[0]);
    /* Persistently late: slower one step at a time, down to the slowest. */
    for (int i = 0; i < 100; ++i) { int n = level_of(picture_interval(&l, 1, 370, 0)); assert(n == last || n == last + 1); last = n; }
    assert(last == LEVELS - 1);
    /* On time again: back one step a second, but the last after five. */
    for (int i = 1; i <= ON_TIME_FRAMES * (LEVELS - 2); ++i) { int n = level_of(picture_interval(&l, 0, 370, 0)); assert(n == LEVELS - 1 - i / ON_TIME_FRAMES); }
    for (int i = 1; i <= ON_TIME_FRAMES_TOP; ++i) assert(level_of(picture_interval(&l, 0, 370, 0)) == (i < ON_TIME_FRAMES_TOP));
    /* More to draw: slower at once, on time or not. */
    static const struct { unsigned draws; int interval; } geometry[] = { { 0, 3 }, { 399, 3 }, { 400, 6 }, { 479, 6 }, { 480, 12 }, { 5000, 12 } };
    for (int i = 0; i < 6; ++i) { StadiumScreenLoad g = { 0 }; assert(picture_interval(&g, 0, geometry[i].draws, 0) == geometry[i].interval); }
    /* Less again: one step a second, and only after a whole second of it. */
    { StadiumScreenLoad g = { 0 }; picture_interval(&g, 0, 600, 0);
      for (int i = 1; i <= 2 * ON_TIME_FRAMES; ++i) assert(level_of(picture_interval(&g, 0, 370, 0)) == 2 - i / ON_TIME_FRAMES);
      picture_interval(&g, 0, 400, 0); for (int i = 0; i < 600; ++i) assert(picture_interval(&g, 0, i % 50 ? 399 : 401, 0) == 6); }
    /* The worse of the two counts, not their sum. */
    { StadiumScreenLoad g = { 0 }; for (int i = 0; i < 4; ++i) picture_interval(&g, 1, 410, 0); assert(g.level == 1 && picture_interval(&g, 0, 410, 0) == 6); }
    /* A transformation slows it at once, and not beyond a worse load. */
    assert(picture_interval(&l, 0, 370, 1) == intervals[LEVEL_TRANSFORMING] && picture_interval(&l, 0, 370, 0) == intervals[0]);
    for (int i = 0; i < 100; ++i) picture_interval(&l, 1, 370, 1);
    assert(picture_interval(&l, 0, 370, 1) == intervals[LEVELS - 1]);
}
int main(void) {
    test_interval();
    memset(whole_memory, 0xA5, sizeof(whole_memory)); memset(close_memory, 0xA5, sizeof(close_memory));
    mp_stadium_screen_image(&whole.desc, 160, 102); mp_stadium_screen_image(&closeup.desc, 124, 80);
    assert(whole.desc.width == 160 && whole.desc.height == 102 && closeup.desc.width == 124 && closeup.desc.height == 80);
    /* Black over the new size, tiles included, and nothing past it. */
    u32 size = 160 / 4 * 26 * 32;
    for (u32 i = 0; i < size; ++i) assert(!whole_memory[i]);
    for (u32 i = size; i < sizeof(whole_memory); ++i) assert(whole_memory[i] == 0xA5);
    for (u32 i = 0; i < sizeof(close_memory); ++i) assert(!close_memory[i]);
    { HSD_ImageDesc none = { NULL, 640, 406, 4, 0 }; mp_stadium_screen_image(&none, 160, 102); assert(none.width == 160); }

    /* Text: nothing is captured, though both views start or stay armed. */
    enter(1); whole.flag = closeup.flag = false;
    for (int i = 0; i < 10; ++i) { assert(!frame()); assert(!mp_stadium_screen_captured()); }

    /* The text itself: twice at once, then one drawn frame in three. */
    enter(1); for (int i = 0; i < 32; ++i) assert(mp_stadium_screen_text_due() == (i < 2 || (i - 1) % 3 == 0));
    /* Not in a pause, unless its mode is new; afterwards as before. */
    paused = 1; for (int i = 0; i < 9; ++i) assert(!mp_stadium_screen_text_due());
    enter(1); for (int i = 0; i < 9; ++i) assert(mp_stadium_screen_text_due() == (i < 2));
    paused = 0; for (int i = 1; i < 10; ++i) assert(mp_stadium_screen_text_due() == (i % 3 == 0));
    /* A live view covers it, but only from its first picture on. */
    enter(7); assert(mp_stadium_screen_text_due()); frame(); assert(!mp_stadium_screen_text_due());
    enter(1); assert(mp_stadium_screen_text_due());

    /* Whole stage: its first drawn frame, then one in three. */
    enum { NORMAL = 3 }; assert(intervals[0] == NORMAL);
    enter(7); assert(!mp_stadium_screen_captured());
    u32 total = 0;
    for (int i = 0; i < 30; ++i) { int n = frame(); assert(n == (i % NORMAL == 0)); total += n; assert(mp_stadium_screen_captured()); assert(ground.u.display.xF8_0); }
    assert(total == 30 / NORMAL && dirty_copies == copies);
    assert(copied == whole_memory && copied_x == 0 && copied_y == 36 && copied_w == 640 && copied_h == 406 && copied_dw == 160 && copied_dh == 102 && !mode);

    /* A transformation, from its load to its end: fewer pictures; a new view
     * is still captured at once. */
    pictures(12, 1); stage.u.stadium.xDC = 1; frame(); assert(pictures(120, 1) == 10);
    enter(8); assert(frame() == 1); enter(7); assert(frame() == 1);
    stage.u.stadium.xDC = 6; assert(pictures(120, 1) == 10);
    stage.u.stadium.xDC = 0; frame(); assert(pictures(120, 1) == 40);
    /* Both terrains on screen, then one: the draws set the rate. */
    draws = 600; frame(); assert(pictures(120, 1) == 10); draws = 370; pictures(180, 1); assert(pictures(120, 1) == 40);
    /* Frames running late: fewer, and back to normal afterwards. */
    pictures(100, 2); assert(pictures(120, 2) == 4);
    pictures(500, 1); assert(pictures(120, 1) == 40);
    /* A new match does not inherit a slow rate. */
    pictures(100, 2); assert(load.level == LEVELS - 1);
    mp_stadium_screen_begin(); enter(7); assert(pictures(120, 1) == 40 && !load.level);
    pictures(3, 1);

    /* Straight to the close-up: not shown until it has its own picture. */
    closeup.x1A = 200; closeup.x1C = 160;
    enter(8); assert(!mp_stadium_screen_captured());
    assert(frame() == 1 && mp_stadium_screen_captured());
    assert(copied == close_memory && copied_x == 200 && copied_y == 160 && copied_w == 124 && copied_h == 80 && copied_dw == 124 && copied_dh == 80);

    /* No game step re-arms the view: the picture stands still. */
    assert(!pause_frames(10));
    /* A pause: one picture on its first drawn frame, wherever the pictures
     * were in their turn, then none. Every pause gets its own. */
    for (int view = 7; view <= 8; ++view) for (int turn = 0; turn < 2 * NORMAL; ++turn) {
        enter(view); pictures(1 + turn, 1);
        float before = game_at; game_at += 1000; /* the pause camera jumps */
        held = 0; paused = 1; assert(pause_frames(1) == 1 && held == 1 && copied == whole_memory + SPARE_OFFSET);
        assert(copied_from == before && drawn_from == before); /* taken from where the game was seen last */
        assert(!pause_frames(1) && drawn_from == game_at); assert(!pause_frames(600) && drawn_from == game_at && held == 1);
        /* Afterwards the usual rate: the pause was not a late frame. */
        paused = 0; assert(pictures(120, 1) == 120 / NORMAL && !load.level);
    }
    /* Steps that were never drawn count too: the picture is the last one's. */
    for (int view = 7; view <= 8; ++view) for (int undrawn = 1; undrawn < 5; ++undrawn) {
        enter(view); frame(); for (int i = 0; i < undrawn; ++i) step();
        float last = game_at; paused = 1; step(); /* the pause begins between two drawn frames */
        assert(pause_frames(1) == 1 && copied_from == last && drawn_from == last); assert(!pause_frames(9)); paused = 0; frame();
    }
    /* Also when the game step before it was not drawn, or changed the view. */
    enter(8); frame(); closeup.flag = false; paused = 1; assert(pause_frames(10) == 1); paused = 0; frame();
    enter(7); whole.flag = false; paused = 1; assert(pause_frames(10) == 1 && mp_stadium_screen_captured()); paused = 0; frame();
    /* A picture from the pause screen takes it again, from the same place,
     * in a frame that is not shown. Only if the pause has one. */
    held = 0;
    for (int view = 7; view <= 8; ++view) {
        enter(view); frame(); float last = game_at; game_at += 1000; paused = 1; assert(pause_frames(20) == 1 && held == 1); held = 0;
        void* home = view == 7 ? whole_memory : close_memory; void* apart = whole_memory + SPARE_OFFSET;
        assert(shown == apart); /* the pause's own picture */
        /* The second one is drawn with the same live picture on the screen as the first, or those within it would move. */
        mp_stadium_screen_retake(); assert(pause_frames(1) == 1 && shown == home && copied == apart && held == 1 && copied_from == last && drawn_from == last);
        assert(!pause_frames(20) && held == 1 && drawn_from == game_at);
        mp_stadium_screen_retake(); assert(!pause_frames(5) && held == 1); /* it has them now */
        assert(shown == apart); paused = 0; assert(frame() == 1 && shown == apart && copied == home); frame(); assert(shown == home); held = 0;
    }
    enter(1); paused = 1; pause_frames(3); mp_stadium_screen_retake(); assert(!pause_frames(3) && !held); paused = 0; frame();
    /* Text takes none. */
    enter(1); paused = 1; assert(!pause_frames(1) && drawn_from == game_at); assert(!pause_frames(10) && !mp_stadium_screen_captured()); paused = 0;
    /* A view that starts just before a pause, after an earlier pause. */
    frame(); enter(7); paused = 1; assert(pause_frames(5) == 1); paused = 0; frame();

    /* 3D narrows the world by the margin; the rectangle follows, around the
     * middle of the screen, within a pixel. */
    for (int percent = 0; percent <= 4; ++percent) for (int x = 0; x <= 516; x += 2) {
        margin = 1 + percent / 100.F; closeup.x1A = x; enter(1); enter(8); assert(frame() == 1);
        float left = 320 + (x - 320) / margin, right = 320 + (x + 124 - 320) / margin;
        assert(copied_x - left <= .51F && left - copied_x <= .51F && copied_x + copied_w - right <= .51F && right - copied_x - copied_w <= .51F);
        assert(percent || (copied_x == x && copied_w == 124));
    }
    margin = 1; closeup.x1A = 200;

    /* Every camera of a running match is recorded as it would be drawn. */
    { static const CameraType running[] = { CAMERA_STANDARD, CAMERA_FIXED, CAMERA_FREE, CAMERA_TRAINING_MENU, CAMERA_CLEAR, CAMERA_BOSS_INTRO };
      for (int i = 0; i < 6; ++i) { game_camera.mode = running[i]; set_state(7, 2); mp_stadium_screen_record(); Camera_8002A4AC(NULL);
        assert(!memcmp(&camera.eye, &step_view.eye, sizeof(Vec3)) && !memcmp(&camera.interest, &step_view.interest, sizeof(Vec3)));
        assert(camera.fov == step_view.fov && camera.near == step_view.near && camera.far == step_view.far); }
      game_camera.mode = CAMERA_STANDARD; }

    /* Back to text, then the whole stage again: captured at once. */
    enter(1); assert(!mp_stadium_screen_captured() && !frame());
    enter(7); assert(frame() == 1 && copied == whole_memory);
    printf("Stadium screen: %u captures checked\n", copies);
    return 0;
}
