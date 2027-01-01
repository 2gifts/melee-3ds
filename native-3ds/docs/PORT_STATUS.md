# Project status

Development is complete for now at a hardware-tested playable milestone. This release records the game's graphics commands on the main CPU core and translates and renders them on another core of the New 3DS, with saves on a virtual memory card.

**Versus and Training on New 3DS have received the most testing.** Full matches, results, rematches, audio, the touch-screen dashboard, stereoscopic 3D, and HOME Menu launch have been exercised. The smaller New 3DS is the physically tested model. New 3DS XL and New 2DS XL are targets; original-model systems are unsupported.

The port preserves Melee's original gameplay code and stage collision while adapting rendering, audio, controls, and platform services. UCF input fixes and editable offline defaults are intentional additions, as is Sound Test playback with the lid closed (headphones in; L and R change song). So are the remembered name tags: each mode's tag, which a GameCube forgets when switched off, is kept (each build its own), and comes back on your door after CPU or closed. This is not a claim of exhaustive, tournament-certified equivalence across every mode.

Performance depends on the scene. With 3D on, 1v1 matches run at 60 FPS on most stages, and casual four-fighter matches on large stages hold a steady 30 FPS (the bottom screen's AUTO rate mode switches between the two). A few single-player stages with fighter teams can still drop into the teens or 20s. Game logic runs at full speed almost everywhere. [Overview and controls](../../README.md).

Known limits:

- One human player per console; up to four fighters using CPU opponents. [Local wireless](GROUP_PLAY.md) and [Slippi Direct](slippi/SLIPPI_BETA.md) (beta) connect several consoles. There is no rollback.
- Saves use a virtual memory card on the SD card (Dolphin-compatible `.gci` files). There are two builds: everything unlocked, or a fresh save that unlocks fighters, stages, trophies and events through play. Replay recording is not supported.
- Optional movies are skipped. Some materials, shadows, and other effects are simplified or approximate.
- Single-player modes have been swept in the emulator: every Classic round, Adventure stage and cutscene, event, Stadium mode, ending, trophy, stage and costume. They have had less hardware testing than Versus and Training, and full compatibility is not guaranteed.
- New 2DS XL has no stereoscopic display and has not been physically tested with this port.

## Slippi's gameplay rules, by mode

Slippi changes some of Melee's gameplay. Which of its rules apply depends on the kind of match, in every build:

- **Slippi online and Slippi replays:** all of them, since both sides must simulate the same game.
- **Local wireless:** only the rules that keep the consoles in step, such as off-screen damage that does not depend on the camera. Slippi's gameplay choices are off: wobbling and the freeze glitch work, and players start at the stage's own starting points.
- **Offline:** neither of those. Spawns, wobbling, the freeze glitch, off-screen damage, Whispy Woods and Pokémon Stadium's screen and loading follow the original game.

UCF is on everywhere, as described above. A few fixes that only clear leftover memory are on everywhere too.

Screen KO falls and the fighters' bone matrices follow Slippi's versions everywhere too, offline included. The originals take part of their result from what was drawn. The 3DS skips some draws and leaves out the fighters' shadows, so the originals would not reliably match the GameCube here.

[Slippi gameplay codes in the port](slippi/rules.md) lists every rule and its modes.

The repository remains available for community study and further work. No additional optimization work or release schedule is currently planned.
