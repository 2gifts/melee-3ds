# Building in Docker (macOS / Linux)

Builds both CIAs and the SD card folder from your own Melee **US v1.02** disc
image (`.iso`, `.gcm` or `.ciso`) without installing anything on the host except
Docker. This is a port of the Windows builder's toolchain to Linux; it uses the
same pinned compiler, SDK and source revisions.

```sh
native-3ds/docker/build.sh "/path/to/Melee 1.02.ciso" [output-dir]            # without Slippi
native-3ds/docker/build.sh --slippi "/path/to/Melee 1.02.ciso" [output-dir]   # with Slippi online play
```

Both make the same two games (everything unlocked, and a fresh save). `--slippi` adds
Slippi's menu files to the SD card folder; without them the games hide **Online Play**.
Copy your `user.json` to the card yourself ([Slippi guide](../docs/slippi/SLIPPI_BETA.md)).

The first build downloads and compiles everything. It took under 3 minutes on an
8-core Apple Silicon Mac with a fast connection and the Docker image already
made; expect longer on slower computers and connections. The image builds natively for your CPU
(arm64 or x86-64). Give Docker at least 8 GB of RAM and ~15 GB of disk.
Results land in `<output-dir>/Melee for 3DS/` (default: `out` in the
repository's top folder): `Copy to SD card/` (3ds + cias folders), `Licenses/` and
`What to do next.txt`.

Ctrl-C stops the build. Re-running reuses the work volume, so it resumes quickly;
unfinished downloads are fetched again. The disc is read
through a read-only mount and is never modified.

## What it touches

| Thing | Name | Purpose |
|---|---|---|
| Docker image | `melee3ds-builder` | Ubuntu + compilers |
| Docker volume | `melee3ds-work` | Toolchain, downloaded sources, extracted disc (~5 GB), objects |
| Output folder | your choice | Final SD card files; never deleted by cleanup |

Nothing else is written outside those. The container itself is `--rm`.

## Cleanup

```sh
native-3ds/docker/build.sh --clean
```

That removes the image and the work volume. Equivalent to:

```sh
docker volume rm melee3ds-work
docker rmi melee3ds-builder
```

Docker may keep some build cache from making the image. `docker builder prune`
clears it, but for every project on your computer, so the script leaves it alone.

## CISO support

`tools/assets.py` reads `.ciso` files directly (see `tools/ciso.py`), so no
conversion step is needed. Other formats (RVZ, WIA, NKit, GCZ) must still be
converted to a plain ISO in Dolphin first.

## Tests

The tests run in Docker too, with the same commands on Linux, macOS and Windows; only Docker is needed (on Windows,
Docker Desktop with Linux containers). GitHub does not run them. Everything to check before a merge:

| Linux, macOS | Windows | What runs |
|---|---|---|
| `docker/check.sh host` | `docker\check.cmd host` | the host tests, under a minute; works on a fresh clone without a disc |
| `docker/check.sh` | `docker\check.cmd` | host tests, group play between PC consoles, Slippi's network: about 4 minutes |
| `docker/check.sh setup DISC` | `docker\check.cmd setup DISC` | once: a release build from your disc, for everything below and the host tests that read the disc or a build |
| `docker/check.sh emulator` | `docker\check.cmd emulator` | `build-dev`, then group play and Slippi in the emulator (also needs Python 3) |
| `docker/check.sh live` | `docker\check.cmd live` | `build-dev`, then the renderer, menu and match tests in the emulator |
| `docker/check.sh all` | `docker\check.cmd all` | everything |

The first `host` run downloads the pinned compiler and sources (about 1 GB, into the `melee3ds-slippi-work` volume).
A test whose files are missing is listed as skipped, with what to run to get them (`NEEDS` in
`tools/run_host_tests.py`). Two tests cannot run anywhere but on their author's computer: `test_home_release.py` and
`test_home_cosmetic.py` compare a hand-made HOME Menu banner, which contains game art and is not in the repository. The
banner that builds make now is checked by `test_home_banner.py` and `test_home_banner_texture.py`.

`docker/emu-test.sh` (Windows: `docker\emu-test.cmd`, same arguments) runs one of the emulator tests, or a test of the PC
consoles. The examples below are written for Linux and macOS:

```sh
docker/check.sh setup "<disc>"     # once
docker/emu-test.sh build-dev       # the development build the tests need
docker/emu-test.sh pair --games 1 --end-frame 600
docker/emu-test.sh net pc-pair
```

The renderer, menu and match tests (`tools/*_test.py`) each watch the running game: GPU pictures against references,
caches against fresh decoding, every menu, Training, Classic, Results. `tools/live_tests.py` boots a console for each
group of them, brings it to the scene they start from and runs them, several consoles at once:

```sh
docker/emu-test.sh live --list
docker/emu-test.sh live --only fixtures,menus
docker/emu-test.sh live --tests blend_gpu_test
```

The whole set takes about 25 minutes with four consoles (`--jobs`, about 1 GB of memory each). A failed test leaves its
log, and the game's log at that moment, in `build/emu-test/live/<session>/`. The few tests that are in no session, and
why, are listed in `tools/live_tests.py`. When the emulator itself crashes, the test gets a second try, and the last line
of the output names it: look at its `.first-try` logs if that happens often.

Builds and the tests' downloads lock the work volume while they write to it, so a second one waits for the first. Give a
checkout its own volume with `MELEE_VOLUME` to run them side by side.

Slippi's menus, code entry, chat and a match against a fake PC, with screenshots of each step in `slippi-ui/`:

```sh
docker/emu-test.sh run tools/slippi/ui/ui_test.py
```

Group play (Melee -> Group, local wireless lobbies; `port/3ds/group`, `tools/group`), in three tiers (details in
`port/3ds/group/README.md`):

```sh
python3 tools/test_group.py                                  # host C: every rule, sanitized, seconds (no Docker)
docker/emu-test.sh run tools/group/run_pc_suite.py           # PC consoles: every group_test.py scenario, lw_lobby, menu art
python3 tools/group/run_azahar_suite.py                      # Azahar: smoke, picker, lobby, quad, Mii, scan, link (at most 6 emulators)
```

One scenario or test alone:

```sh
docker/emu-test.sh group --players 4 --games 2 --drop 50        # PC consoles: lobby, doors, Start, stage, matches
docker/emu-test.sh group --players 4 --games 1 --crash 3:200    # a console vanishes mid-match: the others make it a CPU
docker/emu-test.sh group --players 3 --via-menu                 # meeting through the Solo / Group pages
docker/emu-test.sh group --players 4 --fifth                    # a fifth console sees the game as full and is refused
docker/emu-test.sh group --players 3 --games 2 --late 3         # a console joins during game 1, watches, plays game 2
docker/emu-test.sh group --players 3 --games 2 --results-hold 3:2000     # nobody's results end before the last ready
docker/emu-test.sh group --players 3 --games 2 --results-linger 2:2500   # Start waits for a console still on its results
docker/emu-test.sh group --players 4 --games 2 --results-leave 3[:vanish] # a console leaves on the results screen
docker/emu-test.sh group --players 3 --games 2 --stale-view 2    # a joiner's results start on a view from before the match
docker/emu-test.sh group --lost host-left        # (or host-vanish) the joiner's "Choose a game." shows why the session ended
docker/emu-test.sh group --last-leaves           # the last joiner leaves: the host's session is not lost
docker/emu-test.sh group --wireless-off          # "Please enable wireless and try again", and a retry fails the same way
docker/emu-test.sh group --players 3 --games 2 --frames 900 --rejoin 3:200   # a console drops mid-match and comes back during it
docker/emu-test.sh group --players 3 --games 2 --results-rejoin 2            # a console leaves on the results and comes back
docker/emu-test.sh group --cycles 3              # port 2 changes hands after every game; nobody inherits a door
docker/emu-test.sh group --players 2 --games 1 --via-menu --link-delay 500   # a slow link thread: open, scans, close
docker/emu-test.sh run tools/localwireless/lw_lobby_test.py     # the localwireless module alone (incl. menu input)
docker/emu-test.sh run tools/group/menu_art_test.py             # the submenu's art over the disc's MnMaAll archives (PC, no emulator)
docker/emu-test.sh run tools/group/group_smoke_test.py          # two emulated consoles and a PC one: the glue, end to end
docker/emu-test.sh run tools/group/group_lobby_test.py           # Azahar hosts, a PC console joins: doors, Rules, Start, stage, match
docker/emu-test.sh run tools/group/group_picker_test.py          # Turns: the picker leaves mid stage select; the pick passes on
docker/emu-test.sh run tools/group/group_quad_test.py --players 3 --end-frame 1500 --pause-kill 3:300 --timeout-ms 20000   # a paused console drops
docker/emu-test.sh run tools/group/group_mii_test.py              # five PC hosts: Mii heads, the emblem, pages of games
docker/emu-test.sh run tools/group/group_scan_test.py             # the real UDS scan does not stall the engine
docker/emu-test.sh run tools/group/group_link_test.py             # a PC host, test_link_delay_ms=500: no engine stall on Group, Back, Join, Host, leaving
```

Names and the bottom screen's group pages, no emulator:

```sh
python3 tools/test_name_text.py                  # the name converter and its generated glyph table (host C compiler)
python3 tools/localwireless/lw_lobby_test.py --scenario names   # 10-kana and accented names whole in every roster
# the bottom screen's pages drawn on the host with the disc's art (build/bottom-host-*.png); the assets come from the
# work volume, mounted over an empty assets/ folder that is removed afterwards:
docker run --rm -v "$PWD":/src --mount type=volume,src=melee3ds-slippi-work,dst=/src/assets,volume-subpath=src/assets,readonly \
    -w /src --entrypoint sh melee3ds-builder -c 'CC=gcc python3 tools/test_bottom_screen.py'; rmdir assets
python3 tools/dump_stock_icons.py --usd <IfAll.usd>   # the stock icon contact sheet (build/stock-icons.png)
```

The Azahar tests read the emulated console's memory through Azahar's GDB stub while it runs (the CSS doors, READY,
the slider knobs: `tools/group/emu_group.py`, `tools/group/css_probe.py`) and save screenshots of each step. Nothing
presses buttons by itself in these builds (`no-scripted-input`), so each test drives the console from the title
screen; give a test about 2 to 5 minutes (`group_smoke_test.py`, two emulated consoles and a sudden death, about 10).
Do not run them while the browser session (`emu-web.sh`) is up: both compete for the CPU.

Results land in `native-3ds/build/emu-test/` (set `MELEE_TEST_OUT` to change it).
It uses the `linuxserver/azahar` image (about 5 GB, amd64 only, so it is
emulated on Apple Silicon) with Azahar headless: by default the OpenGL renderer,
Azahar running as a Wayland client of a headless labwc compositor started in the
test container (about full speed). `MELEE_GRAPHICS=software` selects Qt
`offscreen` and Azahar's CPU rasterizer instead, which is about 1 engine frame a
second in busy scenes such as the character select.
The PC tools (`slippi_fake_peer`, `slippi_client`) are compiled with the image's
gcc into the container's `/tmp` on every run.
`docker/emu-test.sh --clean` removes the image. The emulator profiles live in the
container's `/tmp`, so nothing else is left behind.

## Play in the browser (Azahar over localhost)

Interactive testing of the development build, no emulator installed on the host.

    docker/build.sh ...            # once, as above (the work volume has the disc extract and toolchain)
    docker/emu-test.sh build-dev   # after every code change: rebuilds melee-development.3dsx into the work volume
    docker/emu-web.sh              # (re)starts the container on the latest build; open http://localhost:3188
    docker/emu-web.sh stop         # removes it (the profile and saves live in the container and go with it)
    docker/emu-web-hosts.sh        # PC hosts in that container (Mii heads, the emblem, an IN MATCH row, two pages)

Two consoles in one desktop, for testing the Melee group lobby (they reach each other over the loopback link, which
needs one network namespace): `MELEE_WEB_INSTANCES=2 MELEE_WEB_RES=1600x900 docker/emu-web.sh`. Console A opens in the
right half and console B in the left; each has its own save. Host from one (Melee -> Group -> Host) and join from the
other. Console A's user name (its Mii name in the game) is Alice and console B's is Bob: the session script
writes them into each profile's CFG config savegame at every start (Azahar has no setting for it). Do not run an `emu-test.sh` test at the same time (CPU).

Restart `emu-web.sh` after each `build-dev`: Azahar loads the `.3dsx` when it starts. The game takes about a minute to
boot. `docker/emu-web.sh logs` shows the container log.

What it is: the stock `linuxserver/azahar` image (a Selkies web desktop on Wayland) with Azahar launched on
`melee-development.3dsx` from the read-only work volume. Bound to 127.0.0.1 only. At each start the session script
(`docker/emu-web-session.sh`) writes `slippi/group.ini` (`menu=1`, `udp=1`, `port=44100`) and `slippi/config.ini` (
`prefetch=0`, `delay=2`) and links the builder's Slippi menu files.

Controls (click the page first so it captures the keyboard): the mouse is the touch screen; arrows = circle pad
(Shift = half tilt); T / G / F / H = D-pad up / down / left / right; A S Z X = A B X Y; Q / W = L / R; M / N = Start /
Select; 1 / 2 = ZL / ZR; I / K / J / L = C-stick up / down / left / right (Shift = half tilt). Rebind with `MELEE_KEYS="A=Space,B=Left" docker/emu-web.sh` (buttons are listed in the script
header).

Speed (learned the hard way, 2026-11-24): **it must use the OpenGL renderer** (the script's default,
`MELEE_GRAPHICS=opengl`, Azahar's `graphics_api=1`). With `MELEE_GRAPHICS=software` the game ran at about 1.4 engine
frames a second (2% of full speed) because every pixel is rasterized on the CPU under x86 emulation; it is not a
resource limit (the Docker VM already has all 8 cores, Rosetta is on, the container uses about 1 GB) and not the game
(the release build was just as slow). The headless tests (`docker/emu-test.sh`) use the OpenGL renderer too, by default.

Other options (environment variables of `emu-web.sh`):
- `MELEE_WEB_DSX=/path/to/melee.3dsx` runs another build instead (for example the release `.3dsx` from
  `melee-3ds-build/out/.../3ds/melee/`, to compare).
- `MELEE_WEB_GDB=1` opens Azahar's GDB stub inside the container (port 24861) so a script can read the game's memory.
  To measure speed, copy `tools/gdb_probe.py` into the container and read the `engine_frames` counter twice, a few
  seconds apart (60 per second is full speed). `docker/emu-test.sh run tools/slippi/emu_speed.py` does the same
  against a headless instance.
- `MELEE_WEB_PORT`, `MELEE_WEB_NAME` (to run a second container for two consoles), `MELEE_WEB_RES`, `MELEE_VOLUME`.

A second container (another port and name, for example
`MELEE_WEB_NAME=melee3ds-emu-web2 MELEE_WEB_PORT=3189 docker/emu-web.sh`) runs a console of its own, but it cannot meet
the first one: UDS between separate emulators does not work headless, and the loopback link of `udp=1` is **not shared
between containers**. For two consoles that play together use `MELEE_WEB_INSTANCES=2` (one container, above) or the PC
tools.
