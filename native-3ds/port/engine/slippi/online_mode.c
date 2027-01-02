/* Slippi online Direct mode: the menu flow, engine side.
 *
 * Like Slippi's "Slippi Online Scene" (Online/Slippi Online Scene/main.asm),
 * this takes over the unused major scene GM_HANYU_CSS (8):
 *   CSS (the 1P-style CSS with only your door, as Slippi's EVENT_MATCH prep)
 *   -> SSS (only the loser of the last game picks a stage)
 *   -> VS splash (what only the match needs loads while it plays)
 *   -> VS (the match; the game info block negotiated with the opponent)
 *   -> back to the CSS, still connected (Slippi has no results screen here).
 * The session logic (code entry, search, lock-in, chat) is native, in
 * port/3ds/slippi/slippi_ui.c. Each CSS frame this hands it the local choice
 * and the port's buttons and gets back what to do.
 * Entered from 1P -> Online Play (tools/slippi_edits/online_ui.py).
 *
 * Each match counts towards this save's unlocks (slippi_unlocks.h) and is saved
 * before the CSS returns; what it earned (a new challenger, notices, trophies)
 * is shown on leaving the CSS, as in group play: a match never waits for it.
 */
#include <stdio.h>
#include <string.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_16F1.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gm_1B03.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/gmvsmelee.h>
#include <melee/gm/types.h>
#include <melee/if/if_2FD9.h>
#include <melee/lb/inlines.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbarchive.h>
#include <melee/lb/lbdvd.h>
#include <melee/lb/types.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/initialize.h>
#include <sysdolphin/baselib/sislib.h>
#include <group_bridge.h>
#include <group_engine.h>
#include <menu_dialog.h>
#include <slippi_engine.h>
#include <slippi_net_bridge.h>
#include <slippi_unlocks.h>

int mp_dvd_pending(void);   /* dvd.c */
int mp_card_idle(void);     /* card.c */
void mp_platform_log(const char* text);

enum { ST_CSS, ST_SSS, ST_VS, ST_SPLASH, ST_SUDDEN, ST_RESULTS, ST_PRIZE };

static CSSData online_css;
static s8 saved_ckind = CKind_Fox;
static s8 saved_color;
static u8 next_state = ST_VS;
volatile int mp_slippi_test_lose;   /* development: count every game as lost */
static HSD_Text* css_text;
static int slpcss_loaded;
static void** slpcss;   /* slpCSS.dat: chat select, chat message, MODE, connect help */

int mp_slippi_sss_alt_mode(void)
{
    return mp_platform_slippi_ui_alt(0);
}

/* Z on the online SSS (FrozenStadiumToggle). */
void mp_slippi_sss_toggle_alt(void)
{
    lbAudioAx_80024030(mp_platform_slippi_ui_alt(1) ? 1 : 0);
}

/* Shutting the lid on the stage select closes the connection. */
int mp_slippi_sss_abandoned(void)
{
    return mp_slippi_css_online() && !mp_platform_slippi_ui_connected();
}

static void css_enter(GameModeState* state);
static void css_exit(GameModeState* state);
static void sss_enter(GameModeState* state);
static void sss_exit(GameModeState* state);
static void vs_enter(GameModeState* state);
static void vs_exit(GameModeState* state);
static void splash_enter(GameModeState* state);
static void splash_exit(GameModeState* state);
static void sudden_exit(GameModeState* state);
static void results_enter(GameModeState* state);
static void results_exit(GameModeState* state);
static void prize_enter(GameModeState* state);
static void prize_exit(GameModeState* state);
static u8 splash_data[0x20];
static u32 splash_exit_data;

GameModeState mp_slippi_online_states[] = {
    { ST_CSS, lbDvdPreload_3, 0, css_enter, css_exit, { GS_CSS, &online_css, &online_css } },
    { ST_SSS, lbDvdPreload_3, 0, sss_enter, sss_exit, { GS_SSS, &gmVsMelee_SssData, &gmVsMelee_SssData } },
    { ST_VS, lbDvdPreload_3, 0, vs_enter, vs_exit, { GS_VS, &gmVsMelee_StartData, &gmVsMelee_VsExitInfo } },
    { ST_SPLASH, lbDvdPreload_3, 0, splash_enter, splash_exit, { GS_INTRO_EASY, splash_data, &splash_exit_data } },
    /* group play only (port/engine/group/group.c): a sudden death after a tied match, and the results screen, as in
     * vanilla's VS mode */
    { ST_SUDDEN, lbDvdPreload_3, 0, vs_enter, sudden_exit, { GS_SUDDEN_DEATH, &gmVsMelee_StartData, &gmVsMelee_SuddenDeathExitInfo } },
    { ST_RESULTS, lbDvdPreload_3, 0, results_enter, results_exit, { GS_RESULTS, &gmVsMelee_ResultsEnterData, NULL } },
    /* group play only: vanilla's prize screen (notices and trophies) after a match that earned some */
    { ST_PRIZE, lbDvdPreload_2, 0, prize_enter, prize_exit, { GS_PRIZE_INTERFACE, &if_Scene_Prize_EnterData, NULL } },
    { GM_GAMEMODESTATE_TERMINATE },
};

static void play_sfx(int flags)
{
    if (flags & 0x400) {
        lbAudioAx_80024030(3);
    } else if (flags & 0x100) {
        lbAudioAx_80024030(1);
    } else if (flags & 0x200) {
        lbAudioAx_80024030(0);
    } else if (flags & 0x800) {
        lbAudioAx_80024030(2);
    }
}

/* CSSScenePrep: restore the last fighter, 1P-style CSS (match type 14, the
 * event-match layout Slippi uses), clear the preload cache. */
/* Set when the CSS comes back from the stage pick: no announcer. */
static int css_quiet;

int mp_slippi_css_quiet(void)
{
    return mp_slippi_css_online() && css_quiet;
}

/* Fighters whose sounds have been queued for reading ahead. */
static int ahead_local, ahead_remote;

int mp_slippi_load_held;

void mp_slippi_load_release(void)
{
    BOOL enabled;
    if (!mp_slippi_load_held) {
        return;
    }
    enabled = OSDisableInterrupts();
    mp_slippi_load_held = 0;
    lbDvd_80017CC4();
    mp_slippi_sounds_resume();
    OSRestoreInterrupts(enabled);
}

/* The dialogs that say this console is offline. The session holds back every
 * button meanwhile (slippi_ui_pad) and decides when it closes, so neither the
 * CSS nor the dialog sees the press. */
static int notice_shown;

static void css_notice_frame(void)
{
    char text[64];
    int notice = mp_platform_slippi_ui_notice(text, sizeof text);
    if (notice == notice_shown) {
        return;
    }
    notice_shown = notice;
    mp_dialog_close();
    if (notice != 0) {
        text[sizeof text - 1] = 0;
        (void) mp_dialog_open(text, "OK", NULL, 0);
    }
}

/* The stages this save has not unlocked, for the random first stage. */
static int locked_stages(void)
{
    u32 locked = 0;
    int id;
    for (id = 1; id <= 32; id++) {
        if (!gm_80164430((u16) id)) {
            locked |= 1u << (id - 1);
        }
    }
    return (int) locked;
}

static void css_enter(GameModeState* state)
{
    CSSData* css = gm_GetGameModeStateEnterData(state);
    mp_slippi_load_release();
    if (mp_group_mode()) {
        mp_group_css_enter(state);   /* the lobby is the vanilla four-door CSS; none of the online CSS's text */
        css_text = NULL;
        slpcss_loaded = 0;
        slpcss = NULL;
        return;
    }
    gm_801B06B0(css, 14, saved_ckind, 4, saved_color, 0x78, 0, 0);
    css->vs.start.players[1].slot_type = Gm_PKind_NA;
    lbDvd_SetupVsPreloadCache();
    next_state = ST_VS;
    css_text = NULL;   /* the CSS's SIS texts are freed with each scene */
    slpcss_loaded = 0;   /* and its archives */
    slpcss = NULL;
    notice_shown = 0;
    mp_dialog_scene();
    mp_platform_slippi_ui_event(6 /* LOCKED_STAGES */, locked_stages());
    mp_platform_slippi_ui_event(1 /* CSS_ENTER */, 0);
    ahead_local = ahead_remote = -1;
    mp_platform_slippi_ahead_shared();
}

/* ---- unlocks ---- */

/* This console's part in the last match, for a challenger fight on leaving. */
static int last_played;
static u8 last_ckind, last_color;

static void logf_(const char* fmt, int a, int b, int c)
{
    char line[160];
    snprintf(line, sizeof line, fmt, a, b, c);
    mp_platform_log(line);
}

/* After every match, before the CSS: count it in the save and have it written.
 * Not vanilla's VS functions: both players are Human to them, so they would
 * count the opponent, and they add to the VS. totals. */
static void count_match(MatchEnd* end, int local)
{
    const MatchPlayerData* me = &end->player_standings[local];
    struct gmm_retval_ED98* fighters = gmMainLib_8015ED98();
    struct gmm_retval_EDB0* stages = gmMainLib_8015EDB0();
    struct gmm_retval_EDBC* trophies = gmMainLib_8015EDBC();
    struct gmm_x1868_1A8_t* score_display = gmMainLib_8015EDC8();
    u8 selkind = gm_CKindToSelKind(me->ckind);
    SlippiUnlockMatch match;
    SlippiUnlockCounters c;
    int finished, i;

    match.outcome = end->outcome;
    match.seconds = end->frame_count / GM_FPS;
    match.kos = me->x20;
    match.distance = me->x50;
    c.fighter_matches = fighters->x0;
    c.mewtwo_seconds = fighters->x4;
    c.stage_matches = stages->x0;
    c.trophy_matches = trophies->x0;
    c.trophy_kos = trophies->xC;
    c.distance = trophies->x10;
    c.fighter_uses = trophies->x18[selkind];
    c.score_display_kos = score_display->x0;
    finished = slippi_unlock_count(&c, &match);
    fighters->x0 = c.fighter_matches;
    fighters->x4 = c.mewtwo_seconds;
    stages->x0 = c.stage_matches;
    trophies->x0 = c.trophy_matches;
    trophies->xC = c.trophy_kos;
    trophies->x10 = c.distance;
    trophies->x18[selkind] = c.fighter_uses;
    score_display->x0 = c.score_display_kos;

    /* as the modes for one player do */
    gm_80162968(match.seconds);
    gm_8016247C(me->xE);   /* coins */
    if (finished) {
        gmMainLib_8015D00C(selkind);
        if (fn_801701B8() == 0) {   /* the game worked out the bonuses */
            for (i = 0; i < (int) sizeof end->x44C[local].x0; i++) {
                if (end->x44C[local].x0[i] != 0) {
                    fn_8016F140(i);
                }
            }
        }
    }
    last_played = 1;
    last_ckind = me->ckind;
    last_color = me->x3;
    logf_("Slippi online: counted for unlocks: outcome %d, %d s, %d KOs\n", match.outcome, match.seconds, match.kos);
    logf_("Slippi online: this save: %d matches, %d s towards Mewtwo, %d KOs\n", c.fighter_matches, c.mewtwo_seconds,
          c.trophy_kos);
    logf_("Slippi online: saving (%d KB of the heap free)\n", (int) (OSCheckHeap(HSD_GetHeap()) / 1024), 0, 0);
    lbCardGame_SetupArchive();   /* done before the CSS loads (gm_801A4014); the SD card follows (slippi_ui.c) */
}

/* On leaving the CSS: vanilla's checks after a VS match (gmVsMelee_ExitResults),
 * and the mode that comes next: the challenger's fight, which shows the
 * notices and trophies itself, those alone, or the menus. */
static void leave(void)
{
    static MatchEnd none;   /* gm_80173DE4 adds a match's distance; ours is counted already */
    u16 stage;
    u8 ck;
    if (last_played) {
        last_played = 0;
        ck = gm_80172DD4(gmMainLib_8015ED98()->x0);
        if (ck == ChKind_None) {
            ck = gm_80172D78();
        }
        if (ck == ChKind_None) {
            ck = gm_80172E74();
        }
        while ((stage = gm_80172F00(gmMainLib_8015EDB0()->x0)) != 328) {
            logf_("Slippi online: stage %d unlocked\n", stage, 0, 0);
            gm_80164504(stage);
        }
        gm_80173DE4(&none);
        gm_80172898(1);
        gm_80173EEC();
        if (ck != ChKind_None) {
            logf_("Slippi online: a new challenger approaches (fighter %d)\n", ck, 0, 0);
            gm_InitChallengerData(last_ckind, last_color, 0, 0x78, ck, GM_MENU);
            gm_ChangeGameModeAfterCurrentScene(GM_CHALLENGER_APPROACH);
            return;
        }
        if (gm_80173754(GM_MENU, 0)) {
            logf_("Slippi online: notices or trophies to show\n", 0, 0, 0);
            return;
        }
    }
    gm_ChangeGameModeAfterCurrentScene(GM_MENU);
}

static void css_exit(GameModeState* state)
{
    CSSData* css = gm_GetGameModeStateExitData(state);
    s8 ckind;
    u8 color;
    if (mp_group_mode()) {
        mp_group_css_exit(state, ST_SSS);
        return;
    }
    if (css->pending_scene_change == 2) {
        /* B held: back to the menus. The connection closes. */
        mp_platform_slippi_ui_event(2 /* LEAVE */, 0);
        mp_platform_slippi_ahead_end();
        css_quiet = 0;
        mp_slippi_css_sheik(0);   /* the vanilla CSS keeps Zelda */
        leave();
        return;
    }
    gm_801B0730(css, &ckind, NULL, &color, NULL, NULL);
    saved_ckind = ckind;
    saved_color = (s8) color;
    if (next_state == ST_SSS) {
        gm_SetNextGameModeStateId(ST_SSS);
        return;
    }
    /* Both locked in: load what the match needs (both fighters, the stage,
     * their sound banks), as Slippi's game-setup preload does. The splash
     * comes first; what only the match needs is read while it plays. */
    mp_slippi_load_held = 1;
    mp_slippi_prepare_match_files(mp_slippi_online_pending_block());
    gm_SetNextGameModeStateId(ST_SPLASH);
}

/* ---- the online CSS text (LoadCSSText.asm, UserDisplayFunctions.asm) ----
 * One SIS text on the CSS's canvas 0, scaled 0.1 like Slippi's; the lines
 * come from the native session (slippi_ui_text). Positions, sizes and
 * colours are Slippi's. */
enum { TEXT_LINES = 29 };
static const struct {
    float x, y, size;
    int fit;   /* characters that fit at this size; longer lines are narrowed */
} text_layout[TEXT_LINES] = {
    { 70, 23, 0.5f },                                                     /* header */
    { -112, 20, 0.4f }, { -112, 40, 0.5f }, { -112, 65, 0.4f }, { -112, 85, 0.5f }, /* user */
    { 90, 52, 0.4f }, { 70, 52, 0.45f }, { 90, 75, 0.4f }, { 70, 75, 0.45f },
    { 90, 98, 0.4f }, { 70, 98, 0.45f },                                  /* status lines */
    { 70, 132.5f, 0.4f }, { 70, 152.5f, 0.4f },                           /* Z, chat */
    { -130, -246, 0.5f }, { -50, -246, 0.5f },                            /* Playing: name */
    { 90, 52, 0.4f }, { 90, 70, 0.4f }, { 90, 88, 0.4f }, { 90, 106, 0.4f }, /* error */
    /* Chat messages and the open chat page, larger than Slippi's 0.4: on the
     * 3DS's top screen 0.4 is a 7-pixel font. */
    { 70, 180, 0.55f, 22 }, { 70, 205, 0.55f, 22 }, { 70, 230, 0.55f, 22 }, { 70, 255, 0.55f, 22 },
    { 70, 280, 0.55f, 22 },
    { 70, 128, 0.5f, 24 }, { 70, 154, 0.5f, 24 }, { 70, 180, 0.5f, 24 }, { 70, 206, 0.5f, 24 },
    { 70, 232, 0.5f, 24 },
};
static const GXColor text_colors[7] = {
    { 0xFF, 0xFF, 0xFF, 0xFF }, { 0x8E, 0x91, 0x96, 0xFF }, { 0xFF, 0x00, 0x00, 0xFF },
    { 0x33, 0xFF, 0x2F, 0xFF }, { 0x3C, 0xBC, 0xFF, 0xFF },
    { 229, 76, 76, 0xFF }, { 59, 189, 255, 0xFF },   /* chat: P1, P2 (SPT_CHAT_P1/P2) */
};
static int text_ids[TEXT_LINES], text_color_now[TEXT_LINES];
static char text_now[TEXT_LINES][64];

static void css_text_frame(void)
{
    int i;
    char buf[64];
    if (css_text == NULL) {
        css_text = HSD_SisLib_803A6754(0, 0);
        if (css_text == NULL) {
            return;
        }
        css_text->default_kerning = 1;
        css_text->default_alignment = 0;
        css_text->pos_z = 0.0f;
        css_text->font_size.x = 0.1f;
        css_text->font_size.y = 0.1f;
        for (i = 0; i < TEXT_LINES; i++) {
            text_ids[i] = HSD_SisLib_803A6B98(css_text, text_layout[i].x, text_layout[i].y, "");
            HSD_SisLib_803A7548(css_text, text_ids[i], text_layout[i].size, text_layout[i].size);
            text_color_now[i] = -1;
            text_now[i][0] = 0;
        }
    }
    for (i = 0; i < TEXT_LINES; i++) {
        int color = mp_platform_slippi_ui_text(i, buf, sizeof buf);
        buf[sizeof buf - 1] = 0;
        if (strcmp(buf, text_now[i]) != 0) {
            strcpy(text_now[i], buf);
            HSD_SisLib_803A70A0(css_text, text_ids[i], "%s", buf);
            if (text_layout[i].fit > 0) {
                /* Narrow a long line to the panel's width (characters, a
                 * Shift-JIS pair counting once), keeping its height. */
                int chars = 0, k;
                float sx = text_layout[i].size;
                for (k = 0; buf[k] != 0; k++) {
                    u8 c = (u8) buf[k];
                    if (((c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xEF)) && buf[k + 1] != 0) {
                        k++;
                    }
                    chars++;
                }
                if (chars > text_layout[i].fit) {
                    sx = sx * (float) text_layout[i].fit / (float) chars;
                }
                HSD_SisLib_803A7548(css_text, text_ids[i], sx, text_layout[i].size);
            }
        }
        if (color != text_color_now[i] && color >= 0 && color < 7) {
            text_color_now[i] = color;
            HSD_SisLib_803A74F0(css_text, text_ids[i], (GXColor*) &text_colors[color]);
        }
    }
}

/* Called from mnCharSel_Scene_OnFrame (tools/slippi_edits/online_ui.py) while
 * the CSS runs normally. Returns 1 to leave the CSS (match or stage pick). */
int mp_slippi_css_frame(int ready, PlayerInitData* local, PlayerInitData* remote, u32 trigger, u32 held)
{
    int packed = (ready ? 1 : 0) | (mp_card_idle() ? 0 : 2) | ((u8) local->ckind << 8) | ((u8) local->color << 16);
    int flags = mp_platform_slippi_ui_css(packed, (int) trigger, (int) held);
    int opponent = mp_platform_slippi_ui_remote();
    play_sfx(flags);
    css_text_frame();
    css_notice_frame();
    if (!slpcss_loaded) {
        /* SceneLoadCSS: Slippi's CSS art, when slippi_files.py installed it. */
        slpcss_loaded = 1;
        if (mp_platform_slippi_has_file("slpCSS.dat")) {
            lbArchive_LoadSymbols("slpCSS.dat", &slpcss, "slpCSS", NULL);
        }
    }
    mp_slippi_css_title(slpcss != NULL ? slpcss[2] : NULL);
    mp_slippi_css_sheik((flags & 8) != 0);
    /* The opponent's fighter, once known, preloads while we wait, so the
     * match loads faster; it is never shown. Straight into the preload
     * cache's second slot: marking players[1] present would make the 1-door
     * CSS read a cursor token that this layout never creates. */
    (void) remote;
    {
        struct GameCache* cache = &lbDvd_GetPreloadCacheScene()->game_cache;
        if (opponent >= 0) {
            cache->entries[1].char_id = (s8) (opponent & 0xFF);
            cache->entries[1].color = (u8) (opponent >> 8);
        } else {
            cache->entries[1].char_id = ChKind_None;
        }
    }
    /* The sounds of both fighters, once each player has locked in. */
    if ((flags & 1 /* LOCKED */) && ahead_local != local->ckind) {
        ahead_local = local->ckind;
        mp_platform_slippi_ahead_sounds(ahead_local);
    }
    if (opponent >= 0 && ahead_remote != (opponent & 0xFF)) {
        ahead_remote = opponent & 0xFF;
        mp_platform_slippi_ahead_sounds(ahead_remote);
    }
    mp_platform_slippi_ahead_tick(!mp_dvd_pending());
    if (flags & 4 /* SSS */) {
        next_state = ST_SSS;
        return 1;
    }
    if ((flags & 2 /* START */) && mp_slippi_online_take_match()) {
        next_state = ST_VS;
        return 1;
    }
    return 0;
}

int mp_slippi_css_online(void)
{
    return gm_GetCurrentGameMode() == GM_HANYU_CSS && !mp_group_mode();
}

static void sss_enter(GameModeState* state)
{
    SSSData* sss = gm_GetGameModeStateEnterData(state);
    if (mp_group_mode()) {
        mp_group_sss_enter(state);
        return;
    }
    sss->vs = online_css.vs;
    sss->force_stage_id = -1;
    sss->no_lras = 1;
    sss->start_game = 0;
}

static void sss_exit(GameModeState* state)
{
    SSSData* sss = gm_GetGameModeStateExitData(state);
    if (mp_group_mode()) {
        mp_group_sss_exit(state, ST_CSS, ST_VS);
        return;
    }
    if (sss->start_game) {
        int stage = sss->vs.start.rules.stkind;
        mp_platform_slippi_ui_event(3 /* STAGE */, stage | (mp_slippi_sss_alt_mode() << 16));
    } else {
        mp_platform_slippi_ui_event(3 /* STAGE */, -1);
    }
    css_quiet = 1;
    gm_SetNextGameModeStateId(ST_CSS);
}

static void vs_enter(GameModeState* state)
{
    if (mp_group_mode()) {
        mp_group_vs_enter(state);
        return;
    }
    (void) state;
    gm_LoadAnnouncer();
    mp_platform_slippi_ui_event(5 /* MATCH */, 0);
}

/* VSSceneDecide + CheckIfWonLastGame: back to the CSS; who picks next. */
static void vs_exit(GameModeState* state)
{
    if (mp_group_mode()) {
        mp_group_vs_exit(state, ST_RESULTS, ST_SUDDEN);   /* the results screen, or a sudden death */
        return;
    }
    MatchExitInfo* exit = gm_GetGameModeStateExitData(state);
    MatchEnd* end = &exit->match_end;
    int local = mp_slippi_online_local_index();
    int won = 0;
    if (end->outcome == 7) {
        /* L+R+A+Start: whoever quit picks the next stage. */
        won = ((u8*) end)[0] != local;
    } else if (end->outcome != 0) {
        won = end->player_standings[local].is_big_loser == 0;
    }
    if (mp_slippi_test_lose) {
        won = 0;   /* UI tests: take the loser's path (stage pick) */
    }
    mp_platform_slippi_ui_event(4 /* RESULT */, won);
    count_match(end, local);
    css_quiet = 0;   /* after a game the announcer plays, as in VS mode */
    gm_SetNextGameModeStateId(ST_CSS);
}

/* Group play only: after a sudden death, its result is merged into the tied match's (vanilla), then the results. */
static void sudden_exit(GameModeState* state)
{
    mp_group_sudden_exit(state, ST_RESULTS);
}

static void results_enter(GameModeState* state)
{
    mp_group_results_enter(state);
}

static void results_exit(GameModeState* state)
{
    mp_group_results_exit(state, ST_CSS, ST_PRIZE);
}

static void prize_enter(GameModeState* state)
{
    mp_group_prize_enter(state);
}

static void prize_exit(GameModeState* state)
{
    (void) state;
    gm_SetNextGameModeStateId(ST_CSS);   /* as vanilla's (VS state 0): the lobby's character select */
}

/* ---- the VS splash before each game (Slippi's minor scene 4) ----
 * Classic mode's intro screen (GS_INTRO_EASY): this player on the left, the
 * opponent on the right, so the announcer calls the opponent's fighter.
 * SplashScenePrep's template and per-side slots; InitVsSplash's names. */

static void splash_enter(GameModeState* state)
{
    static const u8 template_[16] = { 0x01, 0x78, 0x01, 0x01, 0x01, 0xFF, 0x21, 0x21,
                                      0xFF, 0x21, 0x21, 0xEE, 0x00, 0x00, 0xEE, 0x00 };
    const u8* block = mp_slippi_online_pending_block();
    u8* d = splash_data + 8;
    int local = block != NULL ? block[0x138 + 4] & 3 : 0, i, left = 0, right = 0;
    (void) state;
    mp_slippi_load_mark("match files ready, splash starting");
    memset(splash_data, 0, sizeof splash_data);
    memcpy(d, template_, sizeof template_);
    d[2] = 2;
    d[6] = d[7] = d[9] = d[10] = d[12] = d[13] = d[15] = d[16] = 1;
    for (i = 0; i < 4 && block != NULL; i++) {
        const u8* p = block + 0x60 + 0x24 * i;
        if (p[1] >= 3) {
            continue;   /* no player */
        }
        if (i == local) {
            d[5 + left] = p[0];
            d[11 + left] = p[3];
            left++;
        } else {
            d[8 + right] = p[0];
            d[14 + right] = p[3];
            right++;
        }
    }
    d[3] = (u8) left;
    d[4] = (u8) right;
    splash_data[3] = 0;   /* not teams (the announcer would say "Team ...") */
    splash_data[7] = 0;   /* no event-match staging */
    if (block != NULL) {
        mp_platform_slippi_ahead_stage((block[0xE] << 8) | block[0xF]);
    }
}

static void splash_exit(GameModeState* state)
{
    const u8* block = mp_slippi_online_pending_block();
    (void) state;
    mp_slippi_load_mark("splash played");
    mp_slippi_load_release();
    mp_platform_slippi_ahead_drain();
    if (block != NULL) {
        mp_platform_slippi_stage_extras((block[0xE] << 8) | block[0xF]);
    }
    gm_SetNextGameModeStateId(ST_VS);
}

/* Each frame of the splash (gm_Scene_IntroEasy_OnFrame): the stage is read
 * while it plays. */
void mp_slippi_splash_frame(void)
{
    if (mp_slippi_css_online()) {
        mp_platform_slippi_ahead_tick(!mp_dvd_pending());
    }
}

/* External stage ids, as the splash names them. */
static const char* stage_name(int id)
{
    static const char* const names[33] = {
        NULL, NULL, "Fountain of Dreams", "Pokemon Stadium", "Princess Peach's Castle", "Kongo Jungle",
        "Brinstar", "Corneria", "Yoshi's Story", "Onett", "Mute City", "Rainbow Cruise", "Jungle Japes",
        "Great Bay", "Hyrule Temple", "Brinstar Depths", "Yoshi's Island", "Green Greens", "Fourside",
        "Mushroom Kingdom I", "Mushroom Kingdom II", NULL, "Venom", "Poke Floats", "Big Blue", "Icicle Mountain",
        NULL, "Flat Zone", "Dream Land", "Yoshi's Island N64", "Kongo Jungle N64", "Battlefield",
        "Final Destination",
    };
    return id >= 0 && id < 33 ? names[id] : NULL;
}

/* After the splash scene's set-up (gm_Scene_IntroEasy_OnEnter, 80186ec4). */
void mp_slippi_splash_text(void)
{
    static const GXColor ports[4] = {
        { 0xE5, 0x4C, 0x4C, 0xFF }, { 0x4B, 0x4C, 0xE5, 0xFF }, { 0xFF, 0xCB, 0x00, 0xFF }, { 0x00, 0xB2, 0x00, 0xFF },
    };
    static const GXColor white = { 0xFF, 0xFF, 0xFF, 0xFF };
    const u8* block = mp_slippi_online_pending_block();
    HSD_Text* t;
    int local, i, idx;
    char name[64];
    const char* stage;
    if (gm_GetCurrentGameMode() != GM_HANYU_CSS || block == NULL) {
        return;
    }
    mp_slippi_load_mark("splash set up");
    mp_slippi_load_release();
    local = block[0x138 + 4] & 3;
    t = HSD_SisLib_803A6754(0, 0);
    if (t == NULL) {
        return;
    }
    t->default_kerning = 1;
    t->default_alignment = 0;
    t->pos_z = 0.0f;
    t->font_size.x = 1.0f;
    t->font_size.y = 1.0f;
    for (i = 3; i >= 0; i--) {
        const u8* p = block + 0x60 + 0x24 * i;
        float x = i == local ? 60.0f : 420.0f, y = 80.0f;
        if (p[1] >= 3 || i > 1) {
            continue;
        }
        idx = HSD_SisLib_803A6B98(t, x, y, "P%d", i + 1);
        HSD_SisLib_803A7548(t, idx, 0.5f, 0.5f);
        HSD_SisLib_803A74F0(t, idx, (GXColor*) &ports[i]);
        if (mp_platform_slippi_ui_text(30 + i, name, sizeof name) >= 0) {
            name[sizeof name - 1] = 0;
            idx = HSD_SisLib_803A6B98(t, x + 36.0f, y, "%s", name);
            HSD_SisLib_803A7548(t, idx, 0.5f, 0.5f);
            HSD_SisLib_803A74F0(t, idx, (GXColor*) &white);
        }
    }
    stage = stage_name((block[0xE] << 8) | block[0xF]);
    if (stage != NULL) {
        HSD_Text* s = HSD_SisLib_803A6754(0, 0);
        if (s != NULL) {
            s->pos_x = 238.0f;
            s->pos_y = 440.0f;
            s->pos_z = 0.0f;
            s->box_size_x = 160.0f;
            s->box_size_y = 300.0f;
            s->font_size.x = 1.0f;
            s->font_size.y = 1.0f;
            s->default_alignment = 1;
            s->default_kerning = 1;
            mp_platform_slippi_ui_sis(stage, name, sizeof name);
            idx = HSD_SisLib_803A6B98(s, 0.0f, 0.0f, "%s", name);
            HSD_SisLib_803A7548(s, idx, 0.5f, 0.5f);
        }
    }
}
