"""3DS presentation edits (applied after engine_overlays, like gameplay_mods).

Stereo depth of dialog text: the notice window (NtMsgWin: the memory card
prompts and other notices) is a model 29 units in front of a camera whose
convergence plane is 64 units away, so it pops out of the screen. Its SIS
text lies on the convergence plane and therefore stays flat, visibly behind
the window it is written on. Text drawn through that camera gets the
window's parallax instead (port/engine/display.c, mp_display_text_plane).

Name entry: a keyboard on the touch screen whenever the game's name entry is
up (port/engine/name_entry.c).

Same edit format as layout_fixes: {'path/suffix.c': [(old, new, count)]}.
"""
FIXES = {
    # Pause-screen pictures (port/engine/pause_shot.c): Z or the bottom
    # screen's button while paused, and a 3D copy of Camera Mode's photos.
    'melee/gm/gmvs.c': [
        ('void gm_DoUnpauseChecksAndRoutine(VsSceneController* arg0, int arg1)\n{\n',
         'static void mp_vanilla_unpause_checks(VsSceneController* arg0, int arg1);\n'
         '/* A frame that unpauses is no longer a pause-screen frame. The game\n'
         ' * stays paused until a picture is saved. */\n'
         'void gm_DoUnpauseChecksAndRoutine(VsSceneController* arg0, int arg1)\n{\n'
         '    extern void mp_pause_shot_paused(VsSceneController*, int);\n'
         '    extern int mp_pause_shot_holds_pause(void);\n'
         '    if (!mp_pause_shot_holds_pause()) {\n'
         '        mp_vanilla_unpause_checks(arg0, arg1);\n'
         '    }\n'
         '    mp_pause_shot_paused(arg0, arg1);\n'
         '}\n'
         'static void mp_vanilla_unpause_checks(VsSceneController* arg0, int arg1)\n{\n', 1),
        ('void gm_DoPauseChecksAndRoutine(VsSceneController* arg0, int arg1)\n{\n',
         'extern int mp_pause_shot_legend(VsSceneController*, int);\n'
         'void gm_DoPauseChecksAndRoutine(VsSceneController* arg0, int arg1)\n{\n', 1),
        # The Z legend also shows where Z takes a picture (labelled SHOOT).
        ('                if (arg0->start.x3_3) {\n                    var_r4 |= 2;\n',
         '                if (mp_pause_shot_legend(arg0, arg1) || arg0->start.x3_3) {\n                    var_r4 |= 2;\n', 1),
    ],
    'melee/gm/gmpause.c': [
        ('    lbl_80479B10.slot = 99;\n}\n',
         '    lbl_80479B10.slot = 99;\n'
         '    {\n'
         '        extern void mp_pause_shot_match_start(void);\n'
         '        mp_pause_shot_match_start();\n'
         '    }\n'
         '}\n'
         'HSD_JObj* mp_pause_z_joint(void) { return lbl_80479B10.z; }\n'
         'HSD_JObj* mp_pause_legend_joint(void) { return lbl_80479B10.lras; }\n', 1),
    ],
    'melee/lb/lbcardnew.c': [
        ('void lbCardNew_AllocWorkArea(void)\n{\n',
         '/* A pause picture lends the card code its own work areas. */\n'
         'void mp_card_swap_work_area(void** work, void** lib)\n{\n'
         '    void* w = _p(work_area);\n'
         '    void* l = _p(lib_area);\n'
         '    _p(work_area) = *work;\n'
         '    _p(lib_area) = *lib;\n'
         '    *work = w;\n'
         '    *lib = l;\n'
         '}\n'
         'void lbCardNew_AllocWorkArea(void)\n{\n', 1),
        # Between scenes: a picture gives its work areas back first.
        ('void lb_8001C5A4(void)\n{\n',
         'void lb_8001C5A4(void)\n{\n'
         '    extern void mp_pause_shot_scene_change(void);\n'
         '    mp_pause_shot_scene_change();\n', 1),
    ],
    # The memory card copy's icons are loaded once, into memory of the
    # port's own, not into Melee's heap (again in every match).
    'melee/lb/lbsnap.c': [
        ('void lbSnap_8001E27C(void)\n{\n',
         '#include <melee/lb/lbfile.h>\n'
         'int mp_snap_setup(void* snap, struct Unk80433380_48* slot)\n{\n'
         '    extern void* mp_platform_alloc(unsigned size);\n'
         '    extern void mp_platform_free(void* ptr);\n'
         '    static HSD_Archive* archive;\n'
         '    static LbMcSnapMemSnapIconData* icons;\n'
         '    if (archive == NULL) {\n'
         '        size_t length;\n'
         '        void* data = mp_platform_alloc(OSRoundUp32B(lbFileGetSize("LbMcSnap.")));\n'
         '        HSD_Archive* loaded = mp_platform_alloc(sizeof(HSD_Archive));\n'
         '        if (data == NULL || loaded == NULL) {\n'
         '            mp_platform_free(data);\n'
         '            mp_platform_free(loaded);\n'
         '            return 0;\n'
         '        }\n'
         '        lbFile_8001668C("LbMcSnap.", data, &length);\n'
         '        lbArchive_InitializeDAT(loaded, data, length);\n'
         '        lbArchive_LoadSections(loaded, (void**) &icons, "MemSnapIconData", 0);\n'
         '        archive = loaded;\n'
         '    }\n'
         '    _p(snap) = snap;\n'
         '    _p(slot) = slot;\n'
         '    _p(slot)->card_result = 8;\n'
         '    _p(slot)[1].card_result = 8;\n'
         '    _p(icon_data) = icons;\n'
         '    return 1;\n'
         '}\n'
         'void lbSnap_8001E27C(void)\n{\n', 1),
    ],
    # Camera Mode's photo is held while 3D comes on, for its 3D copy.
    'melee/cm/cmsnap.c': [
        ('    case CmSnapStatus_Unk1:\n',
         '    case CmSnapStatus_Unk1:\n'
         '        if (mp_pause_shot_camera_wait()) {\n'
         '            break;\n'
         '        }\n', 1),
        ('void cmSnap_80031640(HSD_GObj* arg0, int code)\n{\n',
         'extern int mp_pause_shot_camera_wait(void);\n'
         'void cmSnap_80031640(HSD_GObj* arg0, int code)\n{\n', 1),
    ],
    'sysdolphin/baselib/hsd_3A76.c': [
        ('void HSD_SisLib_803A84BC(HSD_GObj* gobj, int pass)\n{\n',
         'static void mp_sis_render(HSD_GObj* gobj, int pass);\n'
         '/* Text may take the depth of the panel it is drawn on (display.c). */\n'
         'void HSD_SisLib_803A84BC(HSD_GObj* gobj, int pass)\n{\n'
         '    extern void mp_display_text_begin(void);\n'
         '    extern void mp_display_text_end(void);\n'
         '    mp_display_text_begin();\n'
         '    mp_sis_render(gobj, pass);\n'
         '    mp_display_text_end();\n'
         '}\n'
         'static void mp_sis_render(HSD_GObj* gobj, int pass)\n{\n', 1),
    ],
    'melee/gm/gm_1ADD.c': [
        ('        HSD_GObjObject_80390A70(gobj, HSD_GObj_CameraKind, desc);\n',
         '        HSD_GObjObject_80390A70(gobj, HSD_GObj_CameraKind, desc);\n'
         '        {\n'
         '            /* The window models sit at z = 35; its text at z = 0. */\n'
         '            extern void mp_display_text_plane(HSD_CObj*, float);\n'
         '            mp_display_text_plane(desc, 35.0F);\n'
         '        }\n', 1),
    ],
    # The bottom-screen keyboard for the name entry (port/engine/name_entry.c):
    # when it opens and closes, its labels, and touches as its buttons.
    'melee/mn/mnnamenew.c': [
        # A name confirmed by touch takes the rumble setting of the port the
        # name entry was opened for: no port pressed A.
        ('(s32) mn_802295AC());\n', '(s32) mp_name_entry_port());\n', 2),
        ('s32 WriteCharactersForNameAtIndex(u8 arg0, s32 arg1)\n{\n',
         'extern int mp_name_entry_port(void);\n'
         's32 WriteCharactersForNameAtIndex(u8 arg0, s32 arg1)\n{\n', 1),
        # After the reads, which stay as they are (group play routes their port).
        ('    buttons = (mn_804A04F0.buttons = mn_80229624((u32) mnNameNew_PortInUse));\n',
         '    buttons = (mn_804A04F0.buttons = mn_80229624((u32) mnNameNew_PortInUse));\n'
         '    {\n'
         '        extern u32 mp_name_entry_buttons(u32);\n'
         '        buttons = (mn_804A04F0.buttons = mp_name_entry_buttons(buttons));\n'
         '    }\n', 1),
        ('    buttons = mn_80229624((u32) mnNameNew_PortInUse);\n',
         '    buttons = mn_80229624((u32) mnNameNew_PortInUse);\n'
         '    {\n'
         '        extern u32 mp_name_entry_buttons(u32);\n'
         '        buttons = mp_name_entry_buttons(buttons);\n'
         '    }\n', 1),
        ('    mnNameNew_804D6C08 = gobj;\n',
         '    mnNameNew_804D6C08 = gobj;\n'
         '    {\n'
         '        extern void mp_name_entry_opened(void);\n'
         '        mp_name_entry_opened();\n'
         '    }\n', 1),
        ('    name_index = data->name_index;\n',
         '    name_index = data->name_index;\n'
         '    {\n'
         '        extern void mp_name_entry_closed(void);\n'
         '        mp_name_entry_closed();\n'
         '    }\n', 1),
        ('char* mnNameNew_803EE724[] = { (char*) mnNameNew_804D4F98 };\n',
         'char* mnNameNew_803EE724[] = { (char*) mnNameNew_804D4F98 };\n'
         '\n'
         '/* The keyboard\'s labels: table 0-2 the keys of mode 0-2, 3 and 4 the\n'
         ' * lower and upper variant rows of a key. */\n'
         'const char* mp_name_entry_glyph(int table, int key, int variant)\n'
         '{\n'
         '    MnNameNewDataLayout* layout = mp_name_keyboard_layout();\n'
         '    switch (table) {\n'
         '    case 0:\n'
         '        return layout->x34[key];\n'
         '    case 1:\n'
         '        return layout->xFC[key];\n'
         '    case 2:\n'
         '        return layout->character_bytes[key];\n'
         '    case 3:\n'
         '        return layout->lower_glyphs[key][variant];\n'
         '    default:\n'
         '        return layout->upper_glyphs[key][variant];\n'
         '    }\n'
         '}\n', 1),
    ],
}


def edits_for(source):
    from pathlib import Path
    path = Path(source).as_posix()
    return [edit for key, edits in FIXES.items() if path.endswith('/' + key) for edit in edits]
