# Contributing

The project is complete for now. Community forks and contributions are welcome, but active maintenance and review turnaround are not promised.

Work on the `3ds` branch. The port is in `native-3ds/`; preserve the original decompilation at the repository root. Follow the [build guide](README.md) and keep game files, fonts, firmware, generated packages, toolchains, and personal logs out of commits. Retain upstream and third-party notices.

Preserve gameplay and collision behavior when changing rendering. Validate 2D and both stereo eyes, and label console performance separately from emulator results. Report rendered FPS separately from the game update rate.

GitHub does not run the port's tests, so run them yourself before a merge. They need only Docker, on Linux, macOS or Windows: `docker/check.sh` (Windows: `docker\check.cmd`) runs the host tests, group play between PC consoles and the Slippi network tests in about four minutes, and `docker/check.sh all` adds the emulator tests ([all the commands](docker/README.md#tests)). `docker/check.sh host` works on a fresh clone, without a disc. Group play's own tests are described in [its README](port/3ds/group/README.md#tests).

Without Docker, most host tests are asset-free: after bootstrap, run any `python tools/test_*.py` on Windows or Linux, or all of them with `python tools/run_host_tests.py`, which names the ones it skips and what they need. Some read your extracted disc in `assets/`, or a finished build: `test_be8_image.py`, `test_classic_layout.py`, `test_menu_layout.py` and `test_results_layout.py` take `--release` for a release build. `test_ppc_math.py` needs `--fetch-reference` once. Tests that drive the game in an emulator are `tools/*_test.py`; add new ones to `tools/live_tests.py`. Use `--release` for console builds.

For bug reports, include the source commit, console model, launch method, stage and fighters, display mode, and steps to reproduce. Do not attach ROMs, extracted assets, firmware, or raw memory dumps.
