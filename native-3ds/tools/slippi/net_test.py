"""Local Slippi network tests. Never contacts Slippi: every config
written here points mm_url and stun_servers at tools/slippi/fake_mm.py on
127.0.0.1, with dummy credentials.

    python tools/slippi/net_test.py pc-pair      # fake MM + two Dolphin-like fake peers
    python tools/slippi/net_test.py pc-client    # fake MM + fake peer + PC build of the 3DS self-test
    python tools/slippi/net_test.py local-pair   # two PC self-tests over the local wireless stand-in (loopback UDP)
    python tools/slippi/net_test.py local-quad --players 4 [--crash 3:200] [--drop 50]   # host + 1..3 clients; --crash PLAYER:FRAME makes that client vanish
    python tools/slippi/net_test.py local-lobby --players 3 [--games 2] [--drop 30]   # the Melee group lobby: join, doors, Start, stage, two games
    python tools/slippi/net_test.py azahar DSX   # fake MM + fake peer + the 3DS self-test in Azahar
Options: --frames N, --drop PCT (fake peer drops that share of its pad
packets), --delay-a/--delay-b, --mm-port, --seconds (emulator run time),
--second-is-host, --code-encoding ascii, --tls (wss:// with a certificate made
for the run; needs openssl), --mm-drop N (cut the first N connections after
joined), --mm-hold-first MS.

Build the tools first: python tools/slippi/build_tools.py (Windows or Linux/macOS;
in Docker: docker/emu-test.sh)
Logs: build/slippi-tests/<mode>/*.log
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = Path(os.environ.get('MELEE_TOOLS_DIR') or ROOT / 'build/slippi-tools')
OUT = Path(os.environ.get('MELEE_TEST_OUT') or ROOT / 'build/slippi-tests')
EXE = '.exe' if sys.platform == 'win32' else ''

USERS = {
    'a': {'uid': 'local-test-uid-a', 'playKey': 'dummy-play-key-a', 'connectCode': 'TEST#001', 'displayName': 'Test 3DS',
          'latestVersion': '3.7.0'},
    'b': {'uid': 'local-test-uid-b', 'playKey': 'dummy-play-key-b', 'connectCode': 'PEER#002', 'displayName': 'Fake Dolphin',
          'latestVersion': '3.7.0'},
}


def fake_mm(args, *extra):
    """The command line of the fake matchmaking server."""
    return [sys.executable, ROOT / 'tools/slippi/fake_mm.py', '--port', args.mm_port, *extra]


def make_certificates(folder):
    """A root and a certificate for 127.0.0.1, for this run only."""
    def openssl(*a):
        subprocess.run(['openssl', *map(str, a)], check=True, capture_output=True)
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'san.txt').write_text('subjectAltName=IP:127.0.0.1,DNS:127.0.0.1\nextendedKeyUsage=serverAuth\n')
    openssl('req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', folder / 'ca.key', '-out', folder / 'ca.pem',
            '-days', 2, '-subj', '/CN=Local test root')
    openssl('req', '-newkey', 'rsa:2048', '-nodes', '-keyout', folder / 'mm.key', '-out', folder / 'mm.csr', '-subj', '/CN=127.0.0.1')
    openssl('x509', '-req', '-in', folder / 'mm.csr', '-CA', folder / 'ca.pem', '-CAkey', folder / 'ca.key', '-CAcreateserial',
            '-days', 2, '-extfile', folder / 'san.txt', '-out', folder / 'mm.pem')


def write_profile(folder, who, opponent, args, delay, extra=()):
    tls = getattr(args, 'tls', None)
    folder.mkdir(parents=True, exist_ok=True)
    if tls:
        shutil.copy(tls / 'ca.pem', folder / 'test-ca.pem')
    (folder / 'user.json').write_text(json.dumps(USERS[who], indent=2), encoding='utf-8')
    lines = [
        '# written by tools/slippi/net_test.py: local fake server only',
        f'opponent={opponent}',
        f'delay={delay}',
        f'mm_url={"wss" if tls else "ws"}://127.0.0.1:{args.mm_port}/v1/queue',
        f'stun_servers=127.0.0.1:{args.mm_port},127.0.0.1:{args.mm_port + 1}',
        *(['test_tls_ca=test-ca.pem'] if tls else []),
        f'code_encoding={args.code_encoding}',
        *extra,
    ]
    (folder / 'config.ini').write_text('\n'.join(lines) + '\n', encoding='utf-8')


def start(cmd, log):
    f = open(log, 'w', encoding='utf-8')
    return subprocess.Popen([str(c) for c in cmd], stdout=f, stderr=subprocess.STDOUT), f


def finish(procs, timeout):
    end = time.monotonic() + timeout
    codes = {}
    for name, (p, f) in procs.items():
        try:
            codes[name] = p.wait(max(1, end - time.monotonic()))
        except subprocess.TimeoutExpired:
            p.kill()
            codes[name] = 'timeout'
        f.close()
    return codes


def tail(path, pattern=None, n=12):
    lines = path.read_text(encoding='utf-8', errors='replace').splitlines()
    if pattern:
        lines = [l for l in lines if pattern in l]
    return '\n'.join(lines[-n:])


def local_pair(args, out):
    """Two self-test clients, opponent=@host and @join, no matchmaking server."""
    procs = {}
    try:
        for who, role in (('a', '@host'), ('b', '@join')):
            folder = out / who
            folder.mkdir(parents=True)
            lines = [f'opponent={role}', f'delay={args.delay_a if who == "a" else args.delay_b}', 'selftest=1',
                     f'selftest_frames={args.frames}', f'local_port={args.mm_port + 3000}']
            if args.drop:
                lines.append(f'test_drop_pct={args.drop}')
            (folder / 'config.ini').write_text('\n'.join(lines) + '\n', encoding='utf-8')
        procs['a'] = start([TOOLS / ('slippi_client' + EXE), '--dir', out / 'a'], out / 'client_a.log')
        time.sleep(0.5)
        procs['b'] = start([TOOLS / ('slippi_client' + EXE), '--dir', out / 'b'], out / 'client_b.log')
        codes = finish(procs, 120)
    finally:
        for p, f in procs.values():
            if p.poll() is None:
                p.kill()
                p.wait()
            if not f.closed:
                f.close()
    print('exit codes:', codes)
    for path in sorted(out.glob('*.log')):
        print(f'---- {path.name}')
        print(tail(path, 'selftest:', 8))
    ok = all(c == 0 for c in codes.values())
    print('RESULT:', 'PASS' if ok else 'FAIL', '->', out)
    return 0 if ok else 1


def local_quad(args, out, lobby=False):
    """Host plus players-1 clients over the loopback stand-in. --crash N:F makes client N (2..4) vanish without a
    goodbye at frame F (or N:F for the host as 1:F); the others must agree on every bundle and the CPU frame."""
    n = args.players
    crash = {}
    if args.crash:
        who, frame = args.crash.split(':')
        crash[int(who)] = int(frame)
    procs = {}
    try:
        for i in range(n):
            folder = out / f'p{i + 1}'
            folder.mkdir(parents=True)
            lines = [f'opponent={"@host" if i == 0 else "@join"}', f'delay={args.delay_a}', 'selftest=1',
                     f'selftest_frames={args.frames}', f'local_port={args.mm_port + 3000}', f'local_players={n}']
            if lobby:
                lines += ['local_lobby=1', f'selftest_games={args.games}']
                if args.group:
                    lines.append('local_group=1')   # join through the Melee -> Group menu code, not opponent=@...
            if args.drop:
                lines.append(f'test_drop_pct={args.drop}')
            if i + 1 in crash:
                lines.append(f'selftest_crash_frame={crash[i + 1]}')
            (folder / 'config.ini').write_text('\n'.join(lines) + '\n', encoding='utf-8')
        for i in range(n):
            procs[f'p{i + 1}'] = start([TOOLS / ('slippi_client' + EXE), '--dir', out / f'p{i + 1}'], out / f'player{i + 1}.log')
            time.sleep(0.5)
        codes = finish(procs, 180)
    finally:
        for p, f in procs.values():
            if p.poll() is None:
                p.kill()
                p.wait()
            if not f.closed:
                f.close()
    print('exit codes:', codes)
    hashes = {}
    for path in sorted(out.glob('player*.log')):
        text = path.read_text(encoding='utf-8', errors='replace')
        print(f'---- {path.name}')
        print(tail(path, 'selftest:', 4))
        for line in text.splitlines():
            if 'bundle hash' in line:
                hashes[path.name] = (hashes.get(path.name, '') + ' ' + line.split('bundle hash')[1].split(',')[0].strip()).strip()
    survivors = [f'player{i + 1}.log' for i in range(n) if i + 1 not in crash]
    ok = all(codes[f'p{i + 1}'] == 0 for i in range(n) if i + 1 not in crash)
    ok = ok and len({hashes.get(x) for x in survivors}) == 1 and None not in {hashes.get(x) for x in survivors}
    print('bundle hashes:', hashes)
    print('RESULT:', 'PASS' if ok else 'FAIL', '->', out)
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('mode', choices=('pc-pair', 'pc-client', 'azahar', 'local-pair', 'local-quad', 'local-lobby'))
    ap.add_argument('dsx', nargs='?')
    ap.add_argument('--frames', type=int, default=600)
    ap.add_argument('--drop', type=int, default=0)
    ap.add_argument('--delay-a', type=int, default=2)
    ap.add_argument('--delay-b', type=int, default=2)
    ap.add_argument('--mm-port', type=int, default=43113)
    ap.add_argument('--seconds', type=float, default=90)
    ap.add_argument('--second-is-host', action='store_true')
    ap.add_argument('--code-encoding', default='fullwidth')
    ap.add_argument('--label', default='')
    ap.add_argument('--tls', action='store_true')
    ap.add_argument('--mm-drop', type=int, default=0)
    ap.add_argument('--mm-hold-first', type=int, default=0)
    ap.add_argument('--players', type=int, default=4)
    ap.add_argument('--crash', default='')
    ap.add_argument('--games', type=int, default=2, help='local-lobby: games played back to back')
    ap.add_argument('--group', action='store_true', help='local-lobby: meet through the Melee -> Group menu (slippi_group.c)')
    args = ap.parse_args()

    out = OUT / (args.mode + (('-' + args.label) if args.label else ''))
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    if args.mode == 'local-pair':
        return local_pair(args, out)
    if args.mode == 'local-quad':
        return local_quad(args, out)
    if args.mode == 'local-lobby':
        return local_quad(args, out, lobby=True)
    if args.tls:
        args.tls = out / 'tls'
        make_certificates(args.tls)
    mm_cmd = fake_mm(args, *(['--second-is-host'] if args.second_is_host else []), '--drop-after-join', args.mm_drop,
                     '--delay-first-ms', args.mm_hold_first,
                     *(['--cert', args.tls / 'mm.pem', '--key', args.tls / 'mm.key'] if args.tls else []))
    procs = {'mm': start(mm_cmd, out / 'fake_mm.log')}
    time.sleep(0.5)
    drop = [f'test_drop_pct={args.drop}'] if args.drop else []
    write_profile(out / 'b', 'b', USERS['a']['connectCode'], args, args.delay_b, drop)
    peer_b = [TOOLS / ('slippi_fake_peer' + EXE), '--dir', out / 'b', '--frames', args.frames]
    try:
        if args.mode == 'pc-pair':
            write_profile(out / 'a', 'a', USERS['b']['connectCode'], args, args.delay_a)
            procs['a'] = start([TOOLS / ('slippi_fake_peer' + EXE), '--dir', out / 'a', '--frames', args.frames], out / 'peer_a.log')
            time.sleep(0.3)
            procs['b'] = start(peer_b, out / 'peer_b.log')
            codes = finish({k: v for k, v in procs.items() if k != 'mm'}, 120)
        elif args.mode == 'pc-client':
            write_profile(out / 'a', 'a', USERS['b']['connectCode'], args, args.delay_a,
                          ['selftest=1', f'selftest_frames={args.frames}'])
            procs['a'] = start([TOOLS / ('slippi_client' + EXE), '--dir', out / 'a'], out / 'client_a.log')
            time.sleep(0.3)
            procs['b'] = start(peer_b, out / 'peer_b.log')
            codes = finish({k: v for k, v in procs.items() if k != 'mm'}, 120)
        else:
            if not args.dsx:
                raise SystemExit('azahar mode needs the .3dsx path')
            sys.path.insert(0, str(ROOT / 'tools/slippi'))
            import emu
            home = emu.prepare('net', 24812)
            sd = emu.sd(home)
            write_profile(sd / 'slippi', 'a', USERS['b']['connectCode'], args, args.delay_a,
                          ['selftest=1', f'selftest_frames={args.frames}'])
            log = sd / 'game.log'
            if log.exists():
                log.unlink()
            procs['b'] = start(peer_b, out / 'peer_b.log')
            proc = emu.launch(home, Path(args.dsx).resolve())
            deadline = time.monotonic() + args.seconds
            verdict = None
            while time.monotonic() < deadline and proc.poll() is None:
                time.sleep(1)
                if log.exists():
                    text = log.read_text(errors='replace')
                    if 'selftest: PASS' in text or 'selftest: FAIL' in text:
                        verdict = text
                        time.sleep(3)
                        break
            emu.stop(proc)
            if log.exists():
                shutil.copy(log, out / 'game.log')
                azahar_log = emu.log_path(home)
                if azahar_log.exists():
                    shutil.copy(azahar_log, out / 'azahar_log.txt')
            codes = finish({'b': procs['b']}, 30)
    finally:
        for name, (p, f) in procs.items():
            if p.poll() is None:
                p.kill()
                p.wait()
            if not f.closed:
                f.close()
    print('exit codes:', codes)
    for path in sorted(out.glob('*.log')):
        print(f'---- {path.name}')
        if path.name == 'game.log':
            print(tail(path, '[slippi]', 40))
        else:
            print(tail(path, None, 14))
    ok = all(c == 0 for c in codes.values())
    if args.mode == 'azahar':
        ok = ok and (out / 'game.log').exists() and 'selftest: PASS' in (out / 'game.log').read_text(errors='replace')
    print('RESULT:', 'PASS' if ok else 'FAIL', '->', out)
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
