"""Gameplay mods shipped in both builds (applied after engine_overlays).

C-stick in single-player modes: vanilla Melee ignores a human player's
C-stick in 1P modes (Classic, Adventure, All-Star, Events, Stadium) and uses
C-stick up/down to zoom the camera instead. Like the popular Gecko code,
human players get C-stick smash and aerial attacks there too, and the 1P
camera zoom no longer reads the C-stick. CPU fighters keep their vanilla
1P behaviour.

Pause camera: the C-stick pans it, as in Brawl. Same behaviour as Achilles'
Gecko code "C-Stick Panning while Paused", plus a working dead zone. The stick
(rotate), X/Y (zoom) and L/R (next fighter, which also recenters) are
unchanged, and the D-pad does nothing.

Tap jump option: the bottom screen's CONTROLS page can turn tap jump off.
Then a human player's stick-up no longer jumps (on the ground, from ledges,
dashes and tumble, or in the air); X/Y still jump. See port/engine/tap_jump.c.

Remembered name tags: each mode's name tag, which the game keeps in memory, is
kept after the game is closed too, and comes back on the player's door after
CPU or closed (the game blanks it), also while its list is open (a lobby may
blank it then). A lobby has Versus' tag. Deleting a name or erasing all data
clears it from every mode, as in the game. See port/engine/name_tag.c;
group_edits/group_css.py does the door in a lobby.

Sound Test with the lid shut: with headphones in, a started song keeps
playing (port/3ds/sound_test.c). L and R then start the previous or next song,
from any row, and no longer act as the volume triggers. With the lid open the
menu is unchanged.

Same edit format as layout_fixes: {'path/suffix.c': [(old, new, count)]}.
"""
TAP_JUMP_DECL = ('#include <melee/ft/types.h>\n',
                 '#include <melee/ft/types.h>\n'
                 'extern bool mp_tap_jump_allowed(const Fighter* fp);\n', 1)
FIXES = {
    'melee/ft/kinds/ftCommon/ftCo_Jump.c': [
        TAP_JUMP_DECL,
        ('    if ((fp->input.lstick[0].y >= p_ftCommonData->tap_jump_threshold) &&\n'
         '        (fp->x671_timer_lstick_tilt_y < p_ftCommonData->tap_jump_window))\n'
         '    {\n'
         '        return JumpInput_LStick;\n',
         '    if ((fp->input.lstick[0].y >= p_ftCommonData->tap_jump_threshold) &&\n'
         '        (fp->x671_timer_lstick_tilt_y < p_ftCommonData->tap_jump_window) &&\n'
         '        mp_tap_jump_allowed(fp))\n'
         '    {\n'
         '        return JumpInput_LStick;\n', 1),
        ('         p_ftCommonData->relaxed_tap_jump_threshold) &&\n'
         '        (fp->x671_timer_lstick_tilt_y < p_ftCommonData->tap_jump_window))\n',
         '         p_ftCommonData->relaxed_tap_jump_threshold) &&\n'
         '        (fp->x671_timer_lstick_tilt_y < p_ftCommonData->tap_jump_window) &&\n'
         '        mp_tap_jump_allowed(fp))\n', 1),
    ],
    'melee/ft/kinds/ftCommon/ftCo_JumpAerial.c': [
        TAP_JUMP_DECL,
        ('        ((fp->input.lstick[0].y >= p_ftCommonData->tap_jump_threshold &&\n'
         '          fp->x671_timer_lstick_tilt_y < p_ftCommonData->tap_jump_window) ||\n',
         '        ((fp->input.lstick[0].y >= p_ftCommonData->tap_jump_threshold &&\n'
         '          fp->x671_timer_lstick_tilt_y < p_ftCommonData->tap_jump_window &&\n'
         '          mp_tap_jump_allowed(fp)) ||\n', 1),
    ],
    'melee/ft/fighter.c': [
        ('                if (DbLevel < DbLKind_DebugRom &&\n'
         '                    gm_IsCurrently1PMode_inline() == 0)\n'
         '                {\n'
         '                    SET_STICKS(\n'
         '                        fp->input.cstick[0].x, fp->input.cstick[0].y,\n'
         '                        HSD_PadGameStatus[fp->x618_player_id].nml_subStickX,',
         '                /* Mod: human C-stick also in single-player modes. */\n'
         '                if (DbLevel < DbLKind_DebugRom)\n'
         '                {\n'
         '                    SET_STICKS(\n'
         '                        fp->input.cstick[0].x, fp->input.cstick[0].y,\n'
         '                        HSD_PadGameStatus[fp->x618_player_id].nml_subStickX,', 1),
    ],
    'melee/cm/camera.c': [
        ('            var_f1 = HSD_PadCopyStatus[idx].nml_subStickY;',
         '            /* Mod: the C-stick attacks in 1P modes; no camera zoom. */\n'
         '            (void) idx;\n'
         '            var_f1 = 0.0f;', 1),
        # Camera_PauseThink. x314 is the focus point's offset from the fighter;
        # Camera_8002C5B4 keeps it inside the stage's camera bounds.
        ('    if (dir != 0) {\n        slot = &camera->x2C4;\n',
         '    /* Mod: the C-stick pans the pause camera. */\n'
         '    if (ABS(inputs.substick_x) > 0.125) {\n'
         '        camera->x314.x += inputs.substick_x;\n'
         '    }\n'
         '    if (ABS(inputs.substick_y) > 0.125) {\n'
         '        camera->x314.y += inputs.substick_y;\n'
         '    }\n\n'
         '    if (dir != 0) {\n        slot = &camera->x2C4;\n', 1),
    ],
    'melee/gm/gm_1A3F.c': [
        ('#include "gm_1A3F.h"\n', '#include <name_tag.h>\n#include "gm_1A3F.h"\n', 1),
        ('    if (mode->on_load != NULL) {\n', '    mp_name_tag_mode();\n    if (mode->on_load != NULL) {\n', 1),
    ],
    'melee/gm/gmvs.c': [
        ('    Player_SetNametagSlotID(arg0, arg1->nametag);\n',
         '    Player_SetNametagSlotID(arg0, arg1->nametag);\n'
         '    {\n'
         '        extern void mp_name_tag_played(int human, int tag);\n'
         '        mp_name_tag_played(arg1->slot_type == Gm_PKind_Human, arg1->nametag);\n'
         '    }\n', 1),
    ],
    'melee/mn/mncharsel.c': [
        ('#include "mncharsel.h"\n', '#include <name_tag.h>\n#include "mncharsel.h"\n', 1),
        ('    mnCharSel_804D6CB0 = (CSSData*) arg0;\n',
         '    mnCharSel_804D6CB0 = (CSSData*) arg0;\n    mp_name_tag_css(mnCharSel_804D6CB0);\n', 1),
        ('    mnCharSel_804D6CB0->pending_scene_change = mnCharSel_804D6CF6;\n',
         '    mnCharSel_804D6CB0->pending_scene_change = mnCharSel_804D6CF6;\n'
         '    mp_name_tag_css_exit(mnCharSel_804D6CF6 == 2);\n', 1),
        # "No tag", a tag from the list, and a new one from name entry.
        ('                mnCharSel_804D6CB0->vs.start.players[port].nametag = 0x78;\n'
         '                tag->use_tag = 0;\n',
         '                mnCharSel_804D6CB0->vs.start.players[port].nametag = 0x78;\n'
         '                mp_name_tag_picked(0x78);\n'
         '                tag->use_tag = 0;\n', 1),
        ('                            row - 1;\n                        tag->use_tag = 1;\n',
         '                            row - 1;\n'
         '                        mp_name_tag_picked(row - 1);\n'
         '                        tag->use_tag = 1;\n', 1),
        ('                mnCharSel_804D6CF8 - 1;\n            mnCharSel_804D6CF8 = td->next_tag;\n',
         '                mnCharSel_804D6CF8 - 1;\n'
         '            mp_name_tag_picked(mnCharSel_804D6CF8 - 1);\n'
         '            mnCharSel_804D6CF8 = td->next_tag;\n', 1),
        # One of four doors: put the player's tag back whenever the door is
        # Human without it, drawn as the list does after a choice.
        ('void mnCharSel_CursorThink(HSD_GObj* gobj)\n{\n',
         'void mp_css_restore_tag(int d)\n'
         '{\n'
         '    PlayerInitData* p = &mnCharSel_804D6CB0->vs.start.players[d];\n'
         '    CSSDoor* door = &mnCharSel_803F0DFC.doors[d];\n'
         '    CSSTagData* td = mnCharSel_803F0E8C[d].data;\n'
         '    int tag;\n'
         '    if (td == NULL ||\n'
         '        (tag = mp_name_tag_restore(door->p_kind == 0, p->nametag)) < 0)\n'
         '    {\n'
         '        return;\n'
         '    }\n'
         '    p->nametag = tag;\n'
         '    td->use_tag = 1;\n'
         '    HSD_SisLib_803A70A0(td->text, 0, GetNameText(tag));\n'
         '    td->text->default_kerning = 0;\n'
         '    td->text->hidden = 0;\n'
         '    if (gmMainLib_GetGameRules()->handicap != 0 &&\n'
         '        !door->is_hold_handicap_slider)\n'
         '    {\n'
         '        s32 h = getHandicapValue(d);\n'
         '        HSD_JObj* j = animateJoint(mnCharSel_804D6CC0, door->cpuslider_joint,\n'
         '                                   TOBJ_MASK, (f32) h);\n'
         '        HSD_JObjSetTranslateX(j, 1.25f * (f32) (h - 1));\n'
         '    }\n'
         '}\n\n'
         'void mnCharSel_CursorThink(HSD_GObj* gobj)\n{\n', 1),
        # Alone, the only controller is port 1's. A lobby does its own door.
        ('    mnCharSel_804D6CEC += 1;\n',
         '    mnCharSel_804D6CEC += 1;\n'
         '    {\n'
         '        extern int mp_group_mode(void);\n'
         '        if (mnCharSel_804D6CF6 == 0 && mnCharSel_804D6CF5 == 4 &&\n'
         '            !mp_group_mode())\n'
         '        {\n'
         '            mp_css_restore_tag(0);\n'
         '        }\n'
         '    }\n', 1),
    ],
    'melee/mn/mnname.c': [
        ('#include "mnname.h"\n', '#include <name_tag.h>\n#include "mnname.h"\n', 1),
        ('                u8 term = *mnName_StringTerminator;\n                nameIdxInt = (u8) nameIdx;\n',
         '                u8 term = *mnName_StringTerminator;\n                nameIdxInt = (u8) nameIdx;\n'
         '                mp_name_tag_deleted(nameIdxInt);\n', 1),
    ],
    'melee/mn/mndatadel.c': [
        ('#include "mndatadel.h"\n', '#include <name_tag.h>\n#include "mndatadel.h"\n', 1),
        ('    gmMainLib_8015FBA4();\n', '    gmMainLib_8015FBA4();\n    mp_name_tag_erased();\n', 1),
    ],
    'melee/mn/mnsoundtest.c': [
        ('void mnSoundTest_8024A790(mnSoundTest_GObj* arg0)\n{\n',
         'extern void mp_sound_test_frame(unsigned song);\n'
         'extern unsigned mp_sound_test_lid_shut(void);\n'
         'extern unsigned mp_sound_test_next(unsigned started, unsigned highlighted,\n'
         '                                   unsigned forward);\n'
         'static bool mp_sound_test_skip(mnSoundTest_GObj* proc_gobj, u64 inputs);\n\n'
         'void mnSoundTest_8024A790(mnSoundTest_GObj* arg0)\n{\n', 1),
        ('    temp_f30 *= 1.0f - HSD_PadCopyStatus[3].nml_analogR;\n',
         '    temp_f30 *= 1.0f - HSD_PadCopyStatus[3].nml_analogR;\n'
         '    /* Mod: with the lid shut L and R change song, not volume. */\n'
         '    if (mp_sound_test_lid_shut()) {\n'
         '        temp_f30 = temp_f31 = 1.0f;\n'
         '    }\n', 1),
        # Sound-effect sub-screen.
        ('    PAD_STACK(28);\n'
         '    if (mn_804D6BC8.cooldown != 0) {\n',
         '    PAD_STACK(28);\n'
         '    mp_sound_test_frame(user_data->unk2);\n'
         '    if (mn_804D6BC8.cooldown != 0) {\n', 1),
        ('    events = Menu_GetAllInputs();\n',
         '    events = Menu_GetAllInputs();\n'
         '    if (!(events & MenuInput_Back) && mp_sound_test_skip(arg0, events)) {\n'
         '        return;\n'
         '    }\n', 1),
        # Main screen.
        ('void fn_8024B2B0(mnSoundTest_GObj* arg0)\n{\n',
         '/* Mod: L and R with the lid shut start the previous or next song. */\n'
         'static bool mp_sound_test_skip(mnSoundTest_GObj* proc_gobj, u64 inputs)\n'
         '{\n'
         '    soundtest_user_data* ud = mnSoundTest_804D6C40->user_data;\n'
         '    HSD_JObj* anim;\n'
         '    int volume;\n'
         '    u8* p;\n'
         '    if (!mp_sound_test_lid_shut() || mnSoundTest_804D6C44 != 0 ||\n'
         '        !(inputs & (MenuInput_LTrigger | MenuInput_RTrigger)))\n'
         '    {\n'
         '        return false;\n'
         '    }\n'
         '    if (ud->unk0 == 2) {\n'
         '        /* Leave the sound-effect screen as B does. */\n'
         '        HSD_GObjProc* proc;\n'
         '        ud->unk0 = 1;\n'
         '        mnSoundTest_8024AA70(mnSoundTest_804D6C40, ud->unk0);\n'
         '        HSD_GObjProc_RemoveProc(HSD_GObj_CurrentInvokedProc);\n'
         '        proc = HSD_GObj_SetupProc(proc_gobj, fn_8024B2B0, 0U);\n'
         '        proc->flags_3 = HSD_GObj_804D783C;\n'
         '    }\n'
         '    if (ud->unk0 != 0) {\n'
         '        lbAudioAx_80023694();\n'
         '        mnSoundTest_ToggleView(ud);\n'
         '    }\n'
         '    ud->unk1 = mp_sound_test_next(ud->unk2, ud->unk1,\n'
         '                                  (inputs & MenuInput_RTrigger) != 0);\n'
         '    mnSoundTest_8024A958(mnSoundTest_804D6C40);\n'
         '    /* Then as A on a song that is not playing. */\n'
         '    ud->unk8 = 1.0f;\n'
         '    volume = mnSoundTest_GetAudioVolume();\n'
         '    lbAudioAx_80024614(volume);\n'
         '    mnSoundTest_804D6C48 = volume;\n'
         '    p = &text_ids[ud->unk1];\n'
         '    lbAudioAx_80023F28(data_2[*p].idx);\n'
         '    ud->unk2 = ud->unk1;\n'
         '    mnSoundTest_PlaySampleAnim(GET_JOBJ(mnSoundTest_804D6C40), &anim, p);\n'
         '    return true;\n'
         '}\n\n'
         'void fn_8024B2B0(mnSoundTest_GObj* arg0)\n{\n', 1),
        ('    user_data = mnSoundTest_804D6C40->user_data;\n'
         '    if (mn_804D6BC8.cooldown != 0) {\n'
         '        mn_804D6BC8.cooldown -= 1;\n',
         '    user_data = mnSoundTest_804D6C40->user_data;\n'
         '    mp_sound_test_frame(user_data->unk2);\n'
         '    if (mn_804D6BC8.cooldown != 0) {\n'
         '        mn_804D6BC8.cooldown -= 1;\n', 1),
        ('    if (inputs & (MenuInput_Up | MenuInput_Down)) {\n'
         '        mnSoundTest_ToggleView(user_data);\n',
         '    if (mp_sound_test_skip(arg0, inputs)) {\n'
         '        return;\n'
         '    }\n'
         '    if (inputs & (MenuInput_Up | MenuInput_Down)) {\n'
         '        mnSoundTest_ToggleView(user_data);\n', 1),
    ],
}


def edits_for(source):
    from pathlib import Path
    path = Path(source).as_posix()
    return [edit for key, edits in FIXES.items() if path.endswith('/' + key) for edit in edits]
