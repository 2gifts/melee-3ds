"""Slippi Direct menu flow (port/engine/slippi/online_mode.c): 1P -> Online
Play, the online mode in GM_HANYU_CSS's place, and the online CSS hooks, at
the sites Slippi's Online/Menus and Online/CSS codes patch."""
DECL = '#include <slippi_engine.h>\n#include <slippi_net_bridge.h>\n'

CSS_SHEIK = r'''
/* Slippi online (InitSheikSelector / MajorSceneLoad): the Zelda icon picks
 * Sheik or Zelda (Sheik by default); the online CSS switches it. */
void mp_slippi_css_sheik(int sheik)
{
    u8 want = sheik ? CKind_Seak : CKind_Zelda;
    unsigned i;
    for (i = 0; i < sizeof icons / sizeof icons[0]; i++) {
        if (icons[i].char_kind == CKind_Zelda || icons[i].char_kind == CKind_Seak) {
            if (icons[i].char_kind != want) {
                icons[i].char_kind = want;
                if (mnCharSel_804D6CB0 != NULL && mnCharSel_803F0DFC.doors[0].sel_icon == i) {
                    mnCharSel_804D6CB0->vs.start.players[(u8) mnCharSel_804D6CF0].ckind = want;
                    mnCharSel_8025DB34(0);
                }
            }
            return;
        }
    }
}
'''

CSS_TITLE = r'''
/* Slippi's online CSS title (LoadCSSText's "Add CSS Mode Anim"): joint 36
 * gets slpCSS.dat's MODE material animation at frame 0 (MELEE); without
 * the file the EVENT MATCH title is hidden. */
volatile int mp_slippi_title_frame = 0;   /* MELEE (later frames: TEAM BATTLE) */
void mp_slippi_css_title(void* matanim)
{
    HSD_JObj* jobj = NULL;
    if (mnCharSel_804D6CC0 == NULL) {
        return;
    }
    lb_80011E24(mnCharSel_804D6CC0, &jobj, 36, -1);
    if (jobj == NULL) {
        return;
    }
    if (matanim == NULL) {
        HSD_JObjSetFlagsAll(jobj, JOBJ_HIDDEN);
        return;
    }
    HSD_JObjRemoveAnimAll(jobj);
    HSD_JObjAddAnimAll(jobj, NULL, matanim, NULL);
    /* As the CSS sets its own title (mnCharSel_8025EE8C): the texture frame. */
    HSD_ForeachAnim(jobj, JOBJ_TYPE, TOBJ_MASK, HSD_AObjReqAnim, AOBJ_ARG_AF, (float) mp_slippi_title_frame);
    HSD_JObjAnimAll(jobj);
    HSD_ForeachAnim(jobj, JOBJ_TYPE, TOBJ_MASK, HSD_AObjStopAnim, AOBJ_ARG_AOV, 0, 0);
}
'''

MENU_CODE = r'''
/* ---- Slippi's Online submenu (OnMenuPrep.asm, FN_OnlineSubmenuThink) ----
 * Menu kind 8 is unused in vanilla; Slippi's MnMaAll art has the online
 * options there (Ranked, Unranked, Direct, Teams, Party, Log-in, Log-out,
 * Update). This port supports Direct only: the others stay hidden. */
static u16 mp_slippi_online_descriptions[8] = { 0x645, 0x646, 0x647, 0x64B, 0x64C, 0x648, 0x649, 0x64A };
void mp_slippi_online_menu_think(HSD_GObj* gp);
void mp_slippi_group_menu_think(HSD_GObj* gp);

/* Online Play is shown: an account and Slippi's menu files (its label and the
 * Online submenu) are on the SD card. Read when the menu loads, not each time
 * the 1P menu asks what it shows. */
static int mp_slippi_available;
static void mp_slippi_menu_scene(void)
{
    mp_slippi_available = mp_platform_slippi_account() && mp_platform_slippi_menu_files();
}

void mp_slippi_menu_prepare(void)
{
    if (!mp_platform_slippi_menu_files()) {
        return;
    }
    mn_803EB66C[2] = 0x644; /* 1P: "Online Play" description */
    mn_803EB6B0[8].anim_loop = mn_803EB57C;
    mn_803EB6B0[8].start_frame = 140;
    mn_803EB6B0[8].description_indices = mp_slippi_online_descriptions;
    mn_803EB6B0[8].selection_count = 8;
    mn_803EB6B0[8].think = mp_slippi_online_menu_think;
    /* Melee -> Solo / Group: menu kind 11 is unused in vanilla (its header art is VS. Mode with a Tournament Melee tab,
     * its colour the VS menu's). It shows the first two art slots of kind 8, which are Slippi's Ranked and Unranked
     * labels (never shown in the Online submenu). Placeholder art until Solo / Group artwork exists. */
    mn_803EB6B0[11].anim_loop = mn_803EB57C;
    mn_803EB6B0[11].start_frame = 140;
    mn_803EB6B0[11].description_indices = NULL;
    mn_803EB6B0[11].selection_count = 2;
    mn_803EB6B0[11].think = mp_slippi_group_menu_think;
}

/* ---- Melee -> Solo / Group (the VS menu's Melee row, menu kind 11) ----
 * A / touch picks (slippi_group.c does the rest: Solo is vanilla VS, Group opens the lobby), B goes back one level
 * (the Group list's Back first), and the bottom screen shows the Group list once Group is chosen. */
void mp_slippi_group_menu_think(HSD_GObj* gp)
{
    u32 buttons;
    MenuExitData* data;
    void (*think)(HSD_GObj*);
    HSD_GObjProc* proc;

    buttons = mn_80229624(4);
    mn_804A04F0.buttons = buttons;
    if (buttons & MenuInput_Confirm) {
        sfxForward();
        mp_platform_slippi_group_pick(mn_804A04F0.hovered_selection);
    } else if (buttons & (MenuInput_Up | MenuInput_Down)) {
        sfxMove();
        mn_804A04F0.hovered_selection = mn_804A04F0.hovered_selection == 0 ? 1 : 0;
    }
    switch (mp_platform_slippi_group_poll((buttons & MenuInput_Back) != 0)) {
    case 1:
        data = gm_GetCurrentSceneExitData();
        data->pending_mode = GM_VS;
        gm_801A4B60();
        break;
    case 2:
        data = gm_GetCurrentSceneExitData();
        data->pending_mode = GM_HANYU_CSS;
        gm_801A4B60();
        break;
    case -1:
        sfxBack();
        mn_804A04F0.entering_menu = 0;
        mn_804D6BC8.cooldown = 5;
        mn_804A04F0.prev_menu = mn_804A04F0.cur_menu;
        mn_804A04F0.cur_menu = MENU_KIND_VS;
        mn_804A04F0.hovered_selection = SEL_VS_MELEE;
        HSD_GObj_80390CD4(mn_8022B3A0(3));
        HSD_GObjFree(HSD_GObj_CurrentInvokedProcGObj);
        if ((think = mn_803EB6B0[MENU_KIND_VS].think)) {
            proc = HSD_GObj_SetupProc(GObj_Create(0, 1, 0x80), think, 0);
            proc->flags_3 = HSD_GObj_804D783C;
        }
        break;
    }
    (void) gp;
}

void mp_slippi_online_menu_think(HSD_GObj* gp)
{
    u32 buttons;
    MenuExitData* data;
    void (*think)(HSD_GObj*);
    HSD_GObjProc* proc;

    buttons = mn_80229624(4);
    mn_804A04F0.buttons = buttons;
    if (buttons & MenuInput_Confirm) {
        if (mn_804A04F0.hovered_selection == 2) {
            mn_804A04F0.entering_menu = 1;
            sfxForward();
            data = gm_GetCurrentSceneExitData();
            data->pending_mode = GM_HANYU_CSS;
            gm_801A4B60();
        } else {
            lbAudioAx_80024030(3);
        }
    } else if (buttons & MenuInput_Back) {
        sfxBack();
        mn_804A04F0.entering_menu = 0;
        mn_804D6BC8.cooldown = 5;
        mn_804A04F0.prev_menu = mn_804A04F0.cur_menu;
        mn_804A04F0.cur_menu = MENU_KIND_1P;
        mn_804A04F0.hovered_selection = SEL_1P_2;
        HSD_GObj_80390CD4(mn_8022B3A0(3));
        HSD_GObjFree(HSD_GObj_CurrentInvokedProcGObj);
        if ((think = mn_803EB6B0[MENU_KIND_1P].think)) {
            proc = HSD_GObj_SetupProc(GObj_Create(0, 1, 0x80), think, 0);
            proc->flags_3 = HSD_GObj_804D783C;
        }
    }
    (void) gp;
}
'''

FIXES = {
    # "Slippi Online Scene": the unused major scene 8 becomes the online mode.
    'melee/gm/gmscdata.c': [
        ('        gm_Mode_HanyuCss_States,\n',
         '        mp_slippi_online_states,\n', 1),
        ('static GameMode modes[] = {\n',
         'extern GameModeState mp_slippi_online_states[];\n\n'
         'static GameMode modes[] = {\n', 1),
    ],
    'melee/mn/mnmain.c': [
        # ShowHidden1pOption (802299c4): the hidden 1P entry is Online Play. It
        # stays hidden without a Slippi account or Slippi's menu files.
        ('    if (menu_kind == MENU_KIND_1P && selection == SEL_1P_2) {\n        return false;\n',
         '    if (menu_kind == MENU_KIND_1P && selection == SEL_1P_2) {\n        return mp_slippi_available;\n', 1),
        ('        HSD_SisLib_803A62A0(3, "SdToy.dat", "SIS_ToyData");\n        gm_801BA8FC();\n',
         '        HSD_SisLib_803A62A0(3, "SdToy.dat", "SIS_ToyData");\n'
         '        mp_slippi_menu_scene();\n        gm_801BA8FC();\n', 1),
        # OnlineModeOptionSelected (8022d88c). Slippi opens its Online submenu
        # first; Direct is the only mode this port supports.
        ('        case SEL_1P_TRAINING:\n',
         '        case SEL_1P_2:\n'
         '            sfxForward();\n'
         '            mp_slippi_menu_prepare();\n'
         '            mn_804D6BC8.cooldown = 5;\n'
         '            mn_804A04F0.prev_menu = mn_804A04F0.cur_menu;\n'
         '            mn_804A04F0.cur_menu = 8;\n'
         '            mn_804A04F0.hovered_selection = 2;\n'
         '            HSD_GObj_80390CD4(mn_8022B3A0(1));\n'
         '            HSD_GObjFree(HSD_GObj_CurrentInvokedProcGObj);\n'
         '            temp_r3_2 = HSD_GObj_SetupProc(GObj_Create(0, 1, 0x80), mp_slippi_online_menu_think, 0);\n'
         '            temp_r3_2->flags_3 = HSD_GObj_804D783C;\n'
         '            break;\n'
         '        case SEL_1P_TRAINING:\n', 1),
        # Melee -> Solo / Group: the Melee row asks on the bottom screen first (slippi_group.c); the page
        # polls from this think function. Solo is the vanilla flow; Group enters the lobby (GM_HANYU_CSS).
        ('    buttons = mn_80229624(4);\n    mn_804A04F0.buttons = buttons;\n    if (buttons & MenuInput_Confirm) {\n        mn_804D6BC8.cooldown = 5;\n        mn_804A04F0.entering_menu = 1;\n        switch (mn_804A04F0.hovered_selection) {\n        case SEL_VS_MELEE:\n            sfxForward();\n            data = gm_GetCurrentSceneExitData();\n            data->pending_mode = GM_VS;\n            gm_801A4B60();\n            break;\n',
         '    buttons = mn_80229624(4);\n    mn_804A04F0.buttons = buttons;\n'
         '    if (mp_platform_slippi_group_fresh()) {\n'
         '        mn_804A04F0.entering_menu = 0;   /* back from a lobby: the first A must work again */\n'
         '        mn_804D6BC8.cooldown = 5;\n'
         '    }\n'
         '    if (!mp_platform_slippi_group_waiting() && mp_platform_slippi_group_reopen()) {\n'
         '        mn_804A04F0.entering_menu = 1;   /* the session ended: back on the Host / Join page */\n'
         '    }\n'
         '    if (mp_platform_slippi_group_waiting()) {\n'
         '        switch (mp_platform_slippi_group_poll((buttons & MenuInput_Back) != 0)) {\n'
         '        case 1:\n'
         '            mn_804A04F0.entering_menu = 1;\n'
         '            data = gm_GetCurrentSceneExitData();\n'
         '            data->pending_mode = GM_VS;\n'
         '            gm_801A4B60();\n'
         '            break;\n'
         '        case 2:\n'
         '            mn_804A04F0.entering_menu = 1;\n'
         '            sfxForward();\n'
         '            data = gm_GetCurrentSceneExitData();\n'
         '            data->pending_mode = GM_HANYU_CSS;\n'
         '            gm_801A4B60();\n'
         '            break;\n'
         '        case -1:\n'
         '            sfxBack();\n'
         '            mn_804A04F0.entering_menu = 0;\n'
         '            mn_804D6BC8.cooldown = 5;\n'
         '            break;\n'
         '        }\n'
         '        return;\n'
         '    }\n'
         '    if (buttons & MenuInput_Confirm) {\n        mn_804D6BC8.cooldown = 5;\n        mn_804A04F0.entering_menu = 1;\n        switch (mn_804A04F0.hovered_selection) {\n        case SEL_VS_MELEE:\n            sfxForward();\n'
         '            if (mp_platform_slippi_group_open()) {\n'
         '                if (mp_platform_slippi_group_menu() && mp_platform_slippi_menu_files()) {\n'
         '                    mp_slippi_menu_prepare();\n'
         '                    mn_804D6BC8.cooldown = 5;\n'
         '                    mn_804A04F0.prev_menu = mn_804A04F0.cur_menu;\n'
         '                    mn_804A04F0.cur_menu = 11;\n'
         '                    mn_804A04F0.hovered_selection = 0;\n'
         '                    HSD_GObj_80390CD4(mn_8022B3A0(1));\n'
         '                    HSD_GObjFree(HSD_GObj_CurrentInvokedProcGObj);\n'
         '                    think = HSD_GObj_SetupProc(GObj_Create(0, 1, 0x80), mp_slippi_group_menu_think, 0);\n'
         '                    think->flags_3 = HSD_GObj_804D783C;\n'
         '                } else {\n'
         '                    mn_804A04F0.entering_menu = 0;   /* the bottom-screen page (touch) */\n'
         '                }\n'
         '                break;\n'
         '            }\n'
         '            data = gm_GetCurrentSceneExitData();\n            data->pending_mode = GM_VS;\n            gm_801A4B60();\n            break;\n', 1),
        # Online submenu: only Direct (index 2) is available.
        ('    if (menu_kind == MENU_KIND_TOY) {\n',
         '    if (menu_kind == 8) {\n        return selection == 2;\n    }\n'
         '    if (menu_kind == 11) {\n        return selection < 2;   /* Solo, Group */\n    }\n'
         '    if (menu_kind == MENU_KIND_TOY) {\n', 1),
        ('/// @brief checks if a menu selection is locked\n', MENU_CODE + '\n/// @brief checks if a menu selection is locked\n', 1),
        ('#include "mnmain.h"\n', DECL + '#include "mnmain.h"\n', 1),
    ],
    # IncreaseTextHeap (801a3f9c): the online CSS's text needs the menus' size.
    'melee/gm/gm_1A3F.c': [
        ('    case GS_CSS:\n        HSD_SisLib_803A6048(0x2400);\n',
         '    case GS_CSS:\n'
         '        HSD_SisLib_803A6048(state_machine.routing.curr_mode == GM_HANYU_CSS ? 0x4800 : 0x2400);\n', 1),
    ],
    # InitInGame (802f6694): names over the damage displays, Delay: Nf.
    # InitVsSplash (80186ec4): names and the stage on the VS splash.
    'melee/gm/gm_1832.c': [
        ('#include "gm_1832.h"\n', DECL + '#include "gm_1832.h"\n', 1),
        ('    gm_80168F88();\n}\n', '    gm_80168F88();\n    mp_slippi_splash_text();\n}\n', 1),
        ('void gm_Scene_IntroEasy_OnFrame(void)\n{\n',
         'void gm_Scene_IntroEasy_OnFrame(void)\n{\n    mp_slippi_splash_frame();\n', 1),
        # HideStageDisplay: no Classic mode progress map.
        ('static inline void gm_80186634_SetupModel(void)\n{\n    HSD_GObj* gobj;\n    HSD_JObj* jobj;\n\n',
         'static inline void gm_80186634_SetupModel(void)\n{\n    HSD_GObj* gobj;\n    HSD_JObj* jobj;\n\n'
         '    if (mp_slippi_css_online()) {\n        return;\n    }\n', 1),
        # HideStageText: "STAGE" (joints 9-13) never animates in, no stage number.
        ('        if (lbl_8047368C.xEE < 0xAU) {\n',
         '        if (mp_slippi_css_online()) {\n'
         '            for (i = 9; i < 14; i++) {\n'
         '                lb_80011E24(jobj, &sp110, i, -1);\n'
         '                HSD_JObjRemoveAnimAll(sp110);\n'
         '            }\n'
         '        } else if (lbl_8047368C.xEE < 0xAU) {\n', 1),
    ],
    # The fighters' battle animations (preload type 1) and the match's sound
    # banks wait until the VS splash is up (mp_slippi_load_held).
    'melee/lb/lbdvd.c': [
        ('#include "lbdvd.static.h"\n', DECL + '#include "lbdvd.static.h"\n', 1),
        ('                if (entry->load_score > max_load_score) {\n',
         '                if (mp_slippi_load_held && entry->type == 1) {\n'
         '                    break;\n'
         '                }\n'
         '                if (entry->load_score > max_load_score) {\n', 1),
        # Something waits for a held file (either wait): stop holding.
        ('        switch (entry->state) {\n        case 1:\n        case 2:\n            result = 1;\n',
         '        switch (entry->state) {\n        case 1:\n            if (mp_slippi_load_held && entry->type == 1) {\n'
         '                mp_slippi_load_release();\n            }\n        case 2:\n            result = 1;\n', 2),
    ],
    'melee/lb/lbaudio_ax.c': [
        ('static int fn_80026650(void)\n{\n',
         '#include <slippi_engine.h>\n'
         '/* Announcer banks have priority 4, fighters and stages less. */\n'
         '#define MP_BANK_HELD(i) (mp_slippi_load_held && s32_arr_803BB5D0[i][1] < 4)\n\n'
         'static int fn_80026650(void)\n{\n', 1),
        ('                lbl_80433984[i] == -1)\n            {\n                return i;\n',
         '                lbl_80433984[i] == -1 && !MP_BANK_HELD(i))\n            {\n                return i;\n', 1),
        ('        if (lbl_804338A4[i] == 1 && lbl_80433984[i] == -1) {\n            return 1;\n',
         '        if (lbl_804338A4[i] == 1 && lbl_80433984[i] == -1 && !MP_BANK_HELD(i)) {\n            return 1;\n', 1),
        ('void lbAudioAx_80027648(void)\n{\n',
         '/* The banks that were held, once mp_slippi_load_held is clear. */\n'
         'void mp_slippi_sounds_resume(void)\n{\n'
         '    if (HSD_SynthSFXGetPendingLoadCount() == 0) {\n'
         '        lbAudioAx_80027168_inline_2();\n    }\n}\n\n'
         'void lbAudioAx_80027648(void)\n{\n', 1),
    ],
    'melee/if/ifstatus.c': [
        ('#include "ifstatus.h"\n', DECL + '#include "ifstatus.h"\n', 1),
        ('    for (i = 0; i < 6; i++) {\n        ifStatus_802F6508(i);\n    }\n',
         '    for (i = 0; i < 6; i++) {\n        ifStatus_802F6508(i);\n    }\n'
         '    mp_slippi_hud_init();\n', 1),
    ],
    'melee/gm/gmmenumode.c': [
        ('#include "gm_1A3F.h"\n', DECL + '#include "gm_1A3F.h"\n', 1),
        ('    previous_mode = gm_GetPreviousGameMode();\n',
         '    previous_mode = gm_GetPreviousGameMode();\n'
         '    mp_slippi_menu_prepare();\n'
         '    if (previous_mode == GM_HANYU_CSS && mp_platform_slippi_group_returning()) {\n'
         '        data->menu_kind = MENU_KIND_VS;\n'
         '        data->hovered_selection = SEL_VS_MELEE;\n'
         '        return;\n'
         '    }\n'
         '    if (previous_mode == GM_HANYU_CSS) {\n'
         '        data->menu_kind = mp_platform_slippi_menu_files() ? 8 : MENU_KIND_1P;\n'
         '        data->hovered_selection = mp_platform_slippi_menu_files() ? 2 : SEL_1P_2;\n'
         '        return;\n'
         '    }\n', 1),
    ],
    'melee/mn/mnstagesel.c': [
        ('#include "mnstagesel.h"\n', DECL + '#include "mnstagesel.h"\n', 1),
        ('    if (mnStageSel_804D6CA4 != 0) {\n        mnStageSel_804D6CA4 -= 1;\n        return;\n    }\n',
         # Disconnected by the lid: back to the CSS with no stage, as with B,
         # even when a pick is already loading.
         '    if (mp_slippi_sss_abandoned()) {\n'
         '        mnStageSel_804D6CAF = 0;\n'
         '        gm_801A4B60();\n'
         '        return;\n'
         '    }\n'
         '    if (mp_slippi_css_online() && (mnStageSel_804D6CA0 & HSD_PAD_Z) && mnStageSel_804D6CAF == 0) {\n'
         '        mp_slippi_sss_toggle_alt();\n'
         '    }\n'
         '    if (mnStageSel_804D6CA4 != 0) {\n        mnStageSel_804D6CA4 -= 1;\n        return;\n    }\n', 1),
    ],
    'melee/mn/mncharsel.c': [
        ('#include "mncharsel.h"\n', DECL + '#include "mncharsel.h"\n', 1),
        # FetchMatchInfo / HandleInputsOnCSS: the session runs once per frame;
        # it leaves the CSS when both players are locked in (or for the SSS).
        ('    mnCharSel_804D6CEC += 1;\n',
         '    mnCharSel_804D6CEC += 1;\n'
         '    if (mnCharSel_804D6CF6 == 0 && mp_slippi_css_online()) {\n'
         '        u8 port = (u8) mnCharSel_804D6CF0;\n'
         '        if (mp_slippi_css_frame(\n'
         '                mnCharSel_804D6CF7 != 0,\n'
         '                &mnCharSel_804D6CB0->vs.start.players[port],\n'
         '                &mnCharSel_804D6CB0->vs.start.players[(u8) mnCharSel_804D6CF1],\n'
         '                HSD_PadCopyStatus[port].trigger, HSD_PadCopyStatus[port].button))\n'
         '        {\n'
         '            mnCharSel_804D6CF6 = 1;\n'
         '        }\n'
         '    }\n', 1),
        ('void mnCharSel_Scene_OnFrame(void)\n', CSS_SHEIK + CSS_TITLE + '\nvoid mnCharSel_Scene_OnFrame(void)\n', 1),
        # Back from the stage pick, the fighter is already chosen: no
        # "Choose your character!" (it sounded like a new selection).
        ('    if (match_type != 0) {\n'
         '        lbAudioAx_800237A8(mnCharSel_803F0A48.mode_info[match_type].enter_sfx,\n',
         '    if (match_type != 0 && mp_slippi_css_quiet()) {\n'
         '    } else if (match_type != 0) {\n'
         '        lbAudioAx_800237A8(mnCharSel_803F0A48.mode_info[match_type].enter_sfx,\n', 1),
        # The title (joint 36): Slippi's online CSS shows MELEE (its SLPCSS_MODE
        # frame 0), as the VS CSS does, not EVENT MATCH.
        ('        mode_frame = mnCharSel_803F0A48.mode_info[idx].mode_ffa_frame;\n'
         '        cc0 = mnCharSel_804D6CC0;\n        lb_80011E24(cc0, &sp14, 0x24, -1);\n',
         '        mode_frame = mnCharSel_803F0A48.mode_info[mp_slippi_css_online() ? 0 : idx].mode_ffa_frame;\n'
         '        cc0 = mnCharSel_804D6CC0;\n        lb_80011E24(cc0, &sp14, 0x24, -1);\n', 1),
        # DisableNametagBox (80261e5c): name entry would rebuild the CSS texts.
        ('                            if ((cursor->x4 != 3 ||\n',
         '                            if (!mp_slippi_css_online() && (cursor->x4 != 3 ||\n', 1),
        # DisableLRSTART (80266bc4).
        ('    if (mn_8022F218() != 0) {\n',
         '    if (!mp_slippi_css_online() && mn_8022F218() != 0) {\n', 1),
        # START belongs to the session (enter code / lock in / pick stage).
        ('        if (mnCharSel_804D6CF2 == 0 && (trigger & HSD_PAD_START)) {\n',
         '        if (!mp_slippi_css_online() && mnCharSel_804D6CF2 == 0 &&\n'
         '            (trigger & HSD_PAD_START))\n'
         '        {\n', 1),
    ],
}
