# Project status

Development is complete for now at a hardware-tested playable milestone. This release records the game's graphics commands on the main CPU core and translates and renders them on another core of the New 3DS, with saves on a virtual memory card.

**Versus and Training on New 3DS have received the most testing.** Full matches, results, rematches, audio, the touch-screen dashboard, stereoscopic 3D, and HOME Menu launch have been exercised. The smaller New 3DS is the physically tested model. New 3DS XL and New 2DS XL are targets; original-model systems are unsupported.

The port preserves Melee's original gameplay code and stage collision while adapting rendering, audio, controls, and platform services. UCF input fixes and editable offline defaults are intentional additions, as is Sound Test playback with the lid closed (headphones in; L and R change song). This is not a claim of exhaustive, tournament-certified equivalence across every mode.

Performance depends on the scene. With 3D on, 1v1 matches run at 60 FPS on most stages, and casual four-fighter matches on large stages hold a steady 30 FPS (the bottom screen's AUTO rate mode switches between the two). A few single-player stages with fighter teams can still drop into the teens or 20s. Game logic runs at full speed almost everywhere. [Overview and controls](../../README.md).

Known limits:

- One human player; up to four fighters using CPU opponents. No local wireless, online play, or rollback.
- Saves use a virtual memory card on the SD card (Dolphin-compatible `.gci` files). There are two builds: everything unlocked, or a fresh save that unlocks fighters, stages, trophies and events through play. Replay recording is not supported.
- Optional movies are skipped. Some materials, shadows, and other effects are simplified or approximate.
- Single-player modes have been swept in the emulator: every Classic round, Adventure stage and cutscene, event, Stadium mode, ending, trophy, stage and costume. They have had less hardware testing than Versus and Training, and full compatibility is not guaranteed.
- New 2DS XL has no stereoscopic display and has not been physically tested with this port.

## TODO: decide whether Slippi's gameplay rules apply offline

**Decision needed.** Slippi's gameplay rules are currently on in every build made from this branch (unlocked, fresh and Slippi), in offline matches as well as online. Offline play therefore differs from original Melee in more than the UCF input fixes described above. The main differences are:

- **Neutral spawns:** players start at fixed, even positions instead of the stage's own starting points (not in Training or Target Test).
- **No wobbling:** in singles, the fourth separate hit from Ice Climbers during a grab breaks the grab.
- **No freeze glitch:** the Ice Climbers' freeze glitch is disabled.
- **Off-screen damage:** it depends on the stage's fixed camera limits, not on what the camera is showing (never in Home-Run Contest).
- **Smaller consistency changes:** Whispy Woods ignores KO'd fighters when choosing which way to blow, and screen KO falls, Pokémon Stadium's screen and loading, and some stage and fighter setup follow Slippi's versions.

Online matches and Slippi replays need these rules: both players must simulate the same game.

**Local wireless multiplayer needs some of them too**, although its matches are not online ones. It must keep off-screen damage in particular: the original test asks whether a fighter is outside the live camera's view, which can differ between consoles, so they could disagree about damage and desync. The same goes for the other rules that stop the camera or rendering from affecting the match, such as screen KO falls and Pokémon Stadium's screen. Neutral spawns and the wobbling rule are different: they are gameplay choices, and only need to be the same on every console.

The ledge-grab limit message and the clearing of a held A at match start already apply online only.

Options:

1. Keep the rules on everywhere, and describe the difference to players.
2. Use the gameplay choices (neutral spawns, wobbling, freeze glitch) only online and in replays, and keep the rules that prevent desyncs on everywhere, or at least in every match between consoles.
3. As option 2, but also keep the gameplay choices on offline in the Slippi build, for practice under online rules.

For options 2 and 3, the rules must be on from match setup to the last simulated frame of every online match, or the two consoles can desync. Do not use "is this an online match" as the only test: it would turn off the desync protection in local wireless. Check each rule before turning it off anywhere. The switches are in `port/engine/slippi/rules.c` and `port/include/slippi_rules.h`; [Slippi gameplay codes in the port](slippi/rules.md) lists every rule.

The repository remains available for community study and further work. No additional optimization work or release schedule is currently planned.
