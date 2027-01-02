"""The renderer, menu and match tests in tools/ that watch the real game in an emulator, several at once.

    docker/emu-test.sh live                        # every session below (Windows: docker\\emu-test.cmd live)
    docker/emu-test.sh live --only fixtures,menus  # some sessions
    docker/emu-test.sh live --tests blend_gpu_test # the sessions' scene, and only these tests in it
    docker/emu-test.sh live --list

The tests talk to one game on the debugger port 24689 and read its SD card in the folder of a portable Windows Azahar.
This starts a console for each session (tools/slippi/emu.py) and gives its tests a private copy of tools/ in which that
port and that folder are the session's own, so they run unchanged, on any computer with Docker. A session boots the
development build, brings the game to a scene, then runs its tests in order.

Results: $MELEE_TEST_OUT/live/<session>/ has each test's log and a build/ folder with its reports and pictures.
"""
import argparse
import os
import shutil
import signal
import socket
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/slippi'))
import emu  # noqa: E402

OUT = Path(os.environ.get('MELEE_TEST_OUT') or ROOT / 'build/emu-test') / 'live'
WORK = Path('/tmp/live')
DSX = Path(os.environ.get('MELEE_DSX') or ROOT / 'dist/3ds/melee/melee-development.3dsx')
ELF = Path(os.environ.get('MELEE_ELF') or ROOT / 'build/game-opt/melee.elf')
SD_PARENT = '.toolchain/azahar/azahar-windows-msys2-2126.1'   # where the tests look for user/sdmc
SECOND_TRY = 'PASS on a second try'
TEST_PORT = 24689                                             # the port the tests connect to

TRAINING = ['select_test_stage', '8', '--character', '1', '--cpu', '1', '--fresh']
PAUSED_VERSUS = ['performance_match_test']
MAIN_MENU = ['reach_main_menu']
# name: (how the scene is reached, the tests in it)
SESSIONS = {
    'fixtures': (MAIN_MENU, [
        ['blend_gpu_test'], ['cull_gpu_test'], ['point_gpu_test'], ['shader_gpu_test'], ['shield_gpu_test'],
        ['layered_gpu_test'], ['raster_state_gpu_test'], ['stereo_gpu_test'], ['lighting_gpu_test'],
        ['test_clamped_gpu'], ['native_memory_test'], ['efb_discard_gpu_test'],
        ['results_capture_gpu_test', '--output', 'build/results-capture'], ['early_queue_gpu_test']]),
    'training': (TRAINING, [
        ['gameplay_test'], ['damage_source_test'], ['command_buffer_test'], ['streaming_buffer_test'], ['qol_live_test'], ['geometry_cache_test'],
        ['native_geometry_test', '--native-only'], ['texture_index_live_test'], ['display_mode_test'],
        ['cpu_attack_test'], ['async_menu_test']]),
    'menus': (MAIN_MENU, [['menu_visual_test']]),
    'menu_pages': (MAIN_MENU, [['menu_refinement_test', '--rounds', '2']]),
    'menu_events': (MAIN_MENU, [['event_menu_test']]),
    'menu_depth': (None, [['menu_depth_test']]),
    'menu_pause': (MAIN_MENU, [['menu_display_pause_test']]),
    'menu_boot': (MAIN_MENU, [['final_menu_boot_test']]),
    'menu_rules': (MAIN_MENU, [['match_fix_menu_test']]),
    'paused': (PAUSED_VERSUS, [
        ['test_stereo_reuse_repeat'], ['source_cache_gpu_test'], ['render_update15_test']]),
    'match': (['performance_match_test', '--players', '4'], [['lighting_match_test'], ['render_update14_test']]),
    'bottom': (None, [['bottom_screen_test']]),
    'results': (['performance_match_test', '--players', '4'], [['results_profile_test'], ['results_capture_scene_test', '--output', 'build/results-scene'], ['results_copy_test']]),
    'classic': (None, [['classic_scenario_test']]),
    'fox': (['select_test_stage', '8', '--character', '10', '--cpu', '1', '--fresh'], [['effect_cleanup_live_test']]),
    'zelda': (['select_test_stage', '8', '--character', '15', '--cpu', '1', '--fresh'], [['transformation_test']]),
    'peach': (None, [['peach_turnip_test', '--prepare', '--fresh']]),
    'boot': (None, [['async_file_test']]),
    'attract': (['reach_main_menu', '--title'], [['attract_cycle_test', '--seconds', '420']]),
    'textures': (TRAINING, [['texture_visibility_test', '--stages', '18,8']]),
    'stereo': (TRAINING, [['stereo_gameplay_test']]),
    'stereo_limits': (TRAINING, [['early_queue_pressure_test', '--output', 'build/early-queue-pressure'],
                                  ['stereo_pressure_test']]),
    'character_select': (MAIN_MENU, [['css_slot_test']]),
    'names': (MAIN_MENU, [['name_entry_test']]),
    'menu_cache': (MAIN_MENU, [['menu_cache_capacity_test']]),
    'uploads': (['select_test_stage', '18', '--character', '1', '--cpu', '1', '--fresh'],
                [['texture_repack_live_test'], ['efb_rgb565_test', '--copies', '32'], ['texture_budget_test']]),
}

# Not in a session:
# - combat, versus_flow, versus_return, bottom_training: play against a real-time CPU or clock, which needs an emulator at
#   full speed (this one runs at a fraction of it)
# - efb_copy: run by command_buffer and streaming_buffer, which turn on the shadow pass it needs
# - affine_gpu, unlit_affine_gpu, audio_capture, casual_scenario, feasibility_frozen, render_update16,
#   render_rework_scene: read counters that only an experimental build has (build_game.py's options)
# - audio_flush: a build and an emulator with sound
# - render_worker_pair, render_worker_failure: the separate render thread, which the game leaves off since its renderer
#   runs on the GX translator's thread
# Read by every Python the tests start: their debugger port is this session's.
SITE = f'''import os, socket
_connect = socket.create_connection
def create_connection(address, *args, **kwargs):
    if address == ('127.0.0.1', {TEST_PORT}):
        address = ('127.0.0.1', int(os.environ['MELEE_LIVE_PORT']))
    return _connect(address, *args, **kwargs)
socket.create_connection = create_connection
'''


class Relay:
    """The debugger port the tests use. They connect, stop the console and let it go for every access, which leaves the
    Linux emulator at about one frame a second (see Stub in tools/group/emu_group.py). This keeps one connection to the
    emulator and the console running, answers their stop, continue and detach requests itself, and passes on the rest.
    So a test that reads several values gets them from a running game, not from one moment."""

    def __init__(self, port, target):
        self.target, self.lock, self.sock = target, threading.Lock(), None
        self.server = socket.create_server(('127.0.0.1', port), backlog=16)
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            try:
                client, _ = self.server.accept()
            except OSError:
                return
            threading.Thread(target=self.serve, args=(client,), daemon=True).start()

    @staticmethod
    def send(sock, text):
        raw = text.encode()
        sock.sendall(b'$' + raw + b'#' + f'{sum(raw) & 255:02x}'.encode())

    @staticmethod
    def packets(sock):
        """The packets that arrive on a connection, without their acknowledgements."""
        data = b''
        while True:
            start = data.find(b'$')
            end = data.find(b'#', start + 1) if start >= 0 else -1
            if end >= 0 and len(data) >= end + 3:
                yield data[start + 1:end].decode()
                data = data[end + 3:]
                continue
            part = sock.recv(65536)
            if not part:
                return
            data += part

    def close(self):
        self.server.close()
        if self.sock is not None:
            self.sock.close()

    def ask(self, text):
        if self.sock is None:
            self.sock = socket.create_connection(('127.0.0.1', self.target), 10)
            self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            self.sock.settimeout(60)
            self.replies = self.packets(self.sock)
            self.send(self.sock, '?')
            next(self.replies)              # connecting stopped the console
            self.sock.sendall(b'+')
            self.send(self.sock, 'c')
        self.send(self.sock, text)
        reply = next(self.replies)
        self.sock.sendall(b'+')
        if reply[:1] in ('S', 'T'):         # the console stopped by itself: connect again
            raise ConnectionError(f'debugger: {reply}')
        return reply

    def serve(self, client):
        client.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        try:
            for text in self.packets(client):
                if text == 'c':
                    continue
                if text == '?':
                    reply = 'S05'
                elif text == 'D':
                    reply = 'OK'
                else:
                    with self.lock:
                        try:
                            reply = self.ask(text)
                        except (OSError, StopIteration, RuntimeError):
                            if self.sock is not None:
                                self.sock.close()
                            self.sock = None    # the next request connects again
                            return
                client.sendall(b'+')
                self.send(client, reply)
        except (OSError, RuntimeError):
            pass                                # the test left
        finally:
            client.close()


def prepare(name, ports):
    """A console and the tests' private checkout: (home, checkout)."""
    home = emu.prepare(f'live-{name}', ports[1])
    (emu.sd(home) / 'no-scripted-input').write_text('tests\n')
    checkout = WORK / name / 'native-3ds'
    for folder in ('tools', 'tests', 'port'):
        shutil.copytree(ROOT / folder, checkout / folder, ignore=shutil.ignore_patterns('__pycache__'))
    for file in ROOT.glob('*.json'):
        shutil.copy(file, checkout)
    out = OUT / name
    if out.exists():
        shutil.rmtree(out)
    (out / 'build/game').mkdir(parents=True)
    (checkout / 'build').symlink_to(out / 'build')
    (checkout / SD_PARENT).mkdir(parents=True)
    (checkout / SD_PARENT / 'user').symlink_to(emu.user_dir(home))
    site = WORK / name / 'site'
    site.mkdir()
    (site / 'sitecustomize.py').write_text(SITE)
    return home, checkout


def session(index, name, chosen, seconds):
    """[(test, status)] of one session: PASS, PASS on a second try, FAIL or not run."""
    scene, tests = SESSIONS[name]
    tests = [t for t in tests if not chosen or t[0] in chosen]
    ports = (25000 + 2 * index, 25001 + 2 * index)
    home, checkout = prepare(name, ports)
    out = OUT / name
    env = dict(os.environ, MP_TEST_ELF=str(ELF), MELEE_LIVE_PORT=str(ports[0]), PYTHONPATH=str(WORK / name / 'site'),
               PYTHONUNBUFFERED='1', PYTHONDONTWRITEBYTECODE='1')
    console = []            # the emulator and the relay to it
    results = []

    def boot():
        proc = emu.launch(home, DSX)
        console[:] = [proc, None]
        for _ in range(600):
            try:
                socket.create_connection(('127.0.0.1', ports[1]), .2).close()
                break
            except OSError:
                if proc.poll() is not None:
                    return
                time.sleep(.1)
        console[1] = Relay(*ports)

    def shut_down():
        if console and console[1]:
            console[1].close()
        if console:
            emu.stop(console[0])
        console.clear()

    def alive():
        """Whether the game still makes frames."""
        try:
            if console[0].poll() is not None:
                return False
            before = console[1].ask(f'm{FRAMES:x},4')
            for _ in range(20):
                time.sleep(.5)
                if console[1].ask(f'm{FRAMES:x},4') != before:
                    return console[1].ask(f'm{FAILED:x},4') == '00000000'
        except (OSError, StopIteration, RuntimeError, AttributeError):
            pass
        return False

    def run(command):
        """'PASS', 'FAIL', or 'stopped' when it took too long."""
        t0 = time.time()
        with open(out / f'{command[0]}.log', 'w', encoding='utf-8') as log:
            # A process group of its own: some tests start other scripts, which must not outlive them.
            test = subprocess.Popen([sys.executable, str(checkout / f'tools/{command[0]}.py'), *command[1:]], cwd=checkout,
                                    env=env, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
            try:
                status = 'PASS' if test.wait(seconds) == 0 else 'FAIL'
            except subprocess.TimeoutExpired:
                os.killpg(test.pid, signal.SIGKILL)
                test.wait()
                log.write(f'\nstopped after {seconds} s\n')
                status = 'stopped'
        print(f'{"PASS" if status == "PASS" else "FAIL"} {name}: {command[0]} ({time.time() - t0:.0f} s)', flush=True)
        if status != 'PASS':
            for line in (out / f'{command[0]}.log').read_text(errors='replace').splitlines()[-6:]:
                print('    ' + line[:400], flush=True)
            if (emu.sd(home) / 'game.log').exists():
                shutil.copy(emu.sd(home) / 'game.log', out / f'{command[0]}.game.log')
        return status

    def emulator_crash():
        """The assertion Azahar stopped on, or None. It happens now and then for no fault of the game, but what the game
        draws can cause one too."""
        log = home / 'data/azahar-emu/log/azahar_log.txt'
        lines = log.read_text(errors='replace').splitlines() if log.exists() else []
        return next((line for line in lines if '<Critical>' in line and 'Assertion Failed' in line), None)

    def second_try(command):
        """Whether the emulator crashed in what just failed; then the logs of this first try are kept."""
        crash = emulator_crash()
        if not crash:
            return False
        print(f'     {name}: the emulator crashed in {command[0]}; trying once more: {crash.strip()[:300]}', flush=True)
        for end in ('log', 'game.log'):
            if (out / f'{command[0]}.{end}').exists():
                (out / f'{command[0]}.{end}').rename(out / f'{command[0]}.first-try.{end}')
        shutil.copy(home / 'data/azahar-emu/log/azahar_log.txt', out / f'{command[0]}.first-try.azahar.log')
        return True

    def start():
        """Boots the console and brings it to the scene."""
        shut_down()
        boot()
        if not scene or run(scene) == 'PASS':
            return True
        if second_try(scene):
            shut_down()
            boot()
            if run(scene) == 'PASS':
                results.append((scene[0], SECOND_TRY))
                return True
        results.append((scene[0], 'FAIL'))
        return False

    try:
        ready = start()
        for i, test in enumerate(tests):
            if not ready:
                results.append((test[0], 'not run'))
                continue
            status = run(test)
            restart = status == 'stopped'           # whatever it had set is still set
            if status == 'FAIL' and second_try(test):
                ready = start()
                if not ready:
                    results.append((test[0], 'FAIL'))
                    continue
                status = run(test)
                restart = status == 'stopped'
                if status == 'PASS':
                    status = SECOND_TRY
            results.append((test[0], status if status.startswith('PASS') else 'FAIL'))
            if i + 1 < len(tests) and (restart or not status.startswith('PASS') and not alive()):
                print(f'     {name}: starting the game again for the rest', flush=True)
                ready = start()
        return name, results
    finally:
        shut_down()
        for log in (emu.sd(home) / 'game.log', home / 'azahar.out'):
            if log.exists():
                shutil.copy(log, out / log.name)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--only', default='', help='sessions, separated by commas')
    ap.add_argument('--tests', default='', help='tests, separated by commas')
    ap.add_argument('--jobs', type=int, default=4, help='emulators at once')
    ap.add_argument('--seconds', type=int, default=900, help='the most a test may take')
    ap.add_argument('--list', action='store_true')
    args = ap.parse_args()
    if args.list:
        for name, (scene, tests) in SESSIONS.items():
            print(f'{name}: {", ".join(t[0] for t in tests)}')
        return 0
    only = set(filter(None, args.only.split(',')))
    chosen = set(filter(None, args.tests.split(',')))
    unknown = (only - set(SESSIONS)) | (chosen - {t[0] for _, tests in SESSIONS.values() for t in tests})
    if unknown:
        print('unknown:', ', '.join(sorted(unknown)), '(see --list)')
        return 2
    global FRAMES, FAILED
    names = [n for n, (_, tests) in SESSIONS.items()
             if (not only or n in only) and (not chosen or chosen & {t[0] for t in tests})]
    if not names:
        print('none of those tests is in those sessions (see --list)')
        return 2
    for file, what in ((DSX, 'development build'), (ELF, 'development build')):
        if not file.exists():
            print(f'no {what} ({file}): run build-dev first')
            return 2
    symbols = emu.elf_symbols(ELF)
    FRAMES, FAILED = symbols['engine_frames'], symbols['engine_failed']
    t0 = time.time()
    with ThreadPoolExecutor(args.jobs) as pool:
        done = list(pool.map(lambda n: session(names.index(n), n, chosen, args.seconds), names))
    bad = [f'{name}/{test}' for name, results in done for test, status in results if not status.startswith('PASS')]
    again = [f'{name}/{test}' for name, results in done for test, status in results if status == SECOND_TRY]
    total = sum(len(results) for _, results in done)
    print(f'{total - len(bad)}/{total} passed in {time.time() - t0:.0f} s' + (f'; not passed: {", ".join(bad)}' if bad else ''))
    if again:
        print(f'passed only on a second try, after the emulator crashed: {", ".join(again)}. Our drawing can be the cause: '
              'compare the first-try logs, above all if it happens often.')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
