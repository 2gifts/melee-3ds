# Contributing

The project is complete for now. Community forks and contributions are welcome, but active maintenance and review turnaround are not promised.

Work on the `3ds` branch. The port is in `native-3ds/`; preserve the original decompilation at the repository root. Follow the [build guide](README.md) and keep game files, fonts, firmware, generated packages, toolchains, and personal logs out of commits. Retain upstream and third-party notices.

Preserve gameplay and collision behavior when changing rendering. Validate 2D and both stereo eyes, and label console performance separately from emulator results. Report rendered FPS separately from the game update rate.

Most host tests are asset-free: after bootstrap, run any `python tools/test_*.py` on Windows, Linux or in the Docker image (`tools/test_small_units.py` runs the smallest ones together). Others read your extracted disc in `assets/`, or a finished build: `test_be8_image.py`, `test_classic_layout.py`, `test_menu_layout.py` and `test_results_layout.py` take `--release` for a release build. `test_ppc_math.py` needs `--fetch-reference` once. Other developer scripts may require a configured emulator and local assets; use `--release` for console builds.

For bug reports, include the source commit, console model, launch method, stage and fighters, display mode, and steps to reproduce. Do not attach ROMs, extracted assets, firmware, or raw memory dumps.
