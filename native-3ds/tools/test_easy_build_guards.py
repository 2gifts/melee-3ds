"""Check the one-click builder's plain-language guards (no network, no disc)."""
import shutil
import ssl
import tempfile
import urllib.error
import urllib.request
from pathlib import Path

import easy_build as e
import fetch


def stop_message(path):
    try:
        e.check_iso(path)
    except e.Stop as stop:
        return str(stop)
    return None


def source_copy():
    """Build.source(): an update, a copy cut short, and folders it must not touch."""
    def files(root, names):
        for name in names:
            (root/name).parent.mkdir(parents=True, exist_ok=True)
            (root/name).write_text(name)
    def tree(root):
        return sorted(p.relative_to(root).as_posix() for p in root.rglob('*') if p.is_file())
    def stopped(build):
        try:
            build.source()
        except e.Stop:
            return True
        return False
    kept = ['.toolchain/cc', 'assets/disc.bin', 'references/sdk.zip', 'upstream/melee/a.c']
    rebuilt = ['build/a.o', 'dist/a.cia']
    real_here = e.HERE
    top = Path(tempfile.mkdtemp())
    try:
        e.HERE = here = top/'zip/builder'
        new = ['port/a.c', 'tools/build_game.py', 'tools/edits/new.py']
        files(here, new + ['tools/__pycache__/x.pyc'])
        # a checkout has its own: never copied
        files(here, [f'{name}/own' for name in ('.toolchain', 'assets', 'build', 'dist', 'references', 'upstream')])
        (here/'BUILDER_VERSION').write_text('2\n')
        want = sorted(new + ['BUILDER_VERSION'])
        work = top/'work'
        src = work/'source'

        e.Build(work, None).source()  # the first build
        assert tree(src) == want
        # an update: a file the new version dropped goes and the build starts over;
        # downloads and a file the user put there stay
        kept += ['Melee.iso']
        files(src, kept + rebuilt + ['tools/edits/gone.py'])
        files(top, ['elsewhere/mine.txt'])
        try:
            (src/'tools/link').symlink_to(top/'elsewhere')
            shutil.rmtree(src/'port')
            (src/'port').symlink_to(top/'elsewhere')
        except OSError:
            print('skipped: links (Windows needs Developer Mode to make one)')
        (src/'BUILDER_VERSION').write_bytes(b'1\xff\r\n')
        (src/'BUILDER_VERSION').chmod(0o400)
        (work/'progress.json').write_text('{"version": "2", "done": ["compile"]}')
        build = e.Build(work, None)
        assert build.done
        build.source()
        assert tree(src) == sorted(want + kept) and not build.done and not e.Build(work, None).done
        assert (top/'elsewhere/mine.txt').exists() and not (src/'port').is_symlink()
        # the same version again: nothing is touched, unless its tools are gone
        files(src, rebuilt + ['tools/extra.py'])
        build = e.Build(work, None)
        build.done = {'compile'}
        build.source()
        assert tree(src) == sorted(want + kept + rebuilt + ['tools/extra.py']) and build.done
        shutil.rmtree(src/'tools')
        build.source()
        assert tree(src) == sorted(want + kept + rebuilt)
        # the folder deleted to start over, its progress left behind: everything is built again
        build.mark('compile')
        shutil.move(src, top/'moved')
        build = e.Build(work, None)
        assert build.done
        build.source()
        assert tree(src) == want and not build.done and not e.Build(work, None).done
        files(src, kept)
        # cut short anywhere, an update or a first copy is made again
        def cut_short(name, target, after):
            """Run source() with target's call number `after` interrupted."""
            real, left = getattr(*target), [after]
            def cut(*args, **kw):
                if not left[0]:
                    raise KeyboardInterrupt
                left[0] -= 1
                return real(*args, **kw)
            defaults = e.shutil.copytree.__defaults__  # copytree holds copy2 as one
            setattr(*target, cut)
            e.shutil.copytree.__defaults__ = tuple(cut if d is real else d for d in defaults)
            try:
                e.Build(name, None).source()
                raise AssertionError('not cut short')
            except KeyboardInterrupt:
                pass
            finally:
                setattr(*target, real)
                e.shutil.copytree.__defaults__ = defaults
            assert (name/'source/BUILDER_VERSION').read_text() == 'copying\n', (target, after)
            e.Build(name, None).source()
        for after in range(len(new)):
            (src/'BUILDER_VERSION').write_text('1\n')
            cut_short(work, (e.shutil, 'copy2'), after)
            assert tree(src) == sorted(want + kept), after
            cut_short(top/f'first{after}', (e.shutil, 'copy2'), after)
            assert tree(top/f'first{after}/source') == want, after
        for after in range(2):
            (src/'BUILDER_VERSION').write_text('1\n')
            cut_short(work, (e, 'remove_entry'), after)
            assert tree(src) == sorted(want + kept), after
        # a checkout has no version: always copied again, and its old copy is known by its tools
        (here/'BUILDER_VERSION').unlink()
        (src/'BUILDER_VERSION').unlink()
        for text in ('one', 'two'):
            (here/'port/a.c').write_text(text)
            e.Build(work, None).source()
            assert (src/'port/a.c').read_text() == text
        # somebody else's "source" folder, and a builder extracted inside its own
        other = top/'projects'
        files(other/'source', ['thesis.txt', 'build/mine'])
        assert stopped(e.Build(other, None)) and tree(other/'source') == ['build/mine', 'thesis.txt']
        assert stopped(e.Build(top, None)) is False  # top/source: not there yet
        inside = top/'inside'
        e.HERE = inside/'source/builder'
        files(e.HERE, new)
        files(inside/'source', ['BUILDER_VERSION'])  # even in a folder that is the builder's
        before = tree(inside)
        assert stopped(e.Build(inside, None)) and tree(inside) == before
        assert stopped(e.Build(e.HERE/'work', None)) and tree(inside) == before
    finally:
        e.HERE = real_here
        shutil.rmtree(top)


def main():
    advice = {
        'urlopen error [SSL: CERTIFICATE_VERIFY_FAILED] certificate verify failed: certificate has expired': 'date',
        '<urlopen error [Errno 11001] getaddrinfo failed>': 'reach the internet',
        'ConnectionResetError: [WinError 10054] An existing connection was forcibly closed': 'dropped',
        'HTTP Error 429: Too Many Requests': 'busy',
        'OSError: [Errno 28] No space left on device': 'disk is full',
        "PermissionError: [WinError 5] Access is denied: 'C:\\MeleeBuild\\x'": 'antivirus',
    }
    for text, expected in advice.items():
        assert expected in (e.hint_for(text) or ''), (text, e.hint_for(text))
    assert e.hint_for('Compiled 1429 files') is None, 'Ordinary output must not look like an error'

    source_copy()

    folder = Path(tempfile.mkdtemp())
    def disc(name, game=b'GALE01', revision=2, size=e.DISC_BYTES, magic=None, nkit=False):
        header = bytearray(0x440)
        header[:6] = game
        header[7] = revision
        if magic:
            header[:4] = magic
        if nkit:
            header[0x200:0x204] = b'NKIT'
        path = folder/name
        with path.open('wb') as f:
            f.write(header)
            f.truncate(size)
        return path
    cases = [
        (disc('good.iso'), None),
        (disc('pal.iso', b'GALP01'), 'European'),
        (disc('jp.iso', b'GALJ01'), 'Japanese'),
        (disc('v100.iso', revision=0), 'version 1.00'),
        (disc('other.iso', b'GMSE01'), 'does not look like'),
        (disc('packed.iso', magic=b'RVZ\x01'), 'compressed'),
        (disc('shrunk.iso', nkit=True), 'shrunk'),
        (disc('trimmed.iso', size=500 << 20), 'shrunk'),
        (disc('game.rvz'), 'compressed or packed'),
        (disc('game.zip'), 'extract it first'),
        (folder, 'is a folder'),
        (folder/'missing.iso', 'was not found'),
    ]
    tiny = folder/'tiny.iso'
    tiny.write_bytes(b'GALE01')
    cases.append((tiny, 'far too small'))
    for path, expected in cases:
        message = stop_message(path)
        assert (message is None) if expected is None else (expected in (message or '')), (path.name, message)

    # Downloads: a dropped connection is retried; a missing file is not.
    calls = []
    def flaky(request, timeout):
        calls.append(request.full_url)
        if len(calls) < 3:
            raise urllib.error.URLError(ConnectionResetError(10054, 'reset'))
        raise urllib.error.HTTPError(request.full_url, 404, 'Not Found', {}, None)
    real, sleep = urllib.request.urlopen, fetch.time.sleep
    urllib.request.urlopen, fetch.time.sleep = flaky, lambda s: None
    try:
        try:
            fetch.fetch('https://example.invalid/file')
        except urllib.error.HTTPError as error:
            assert error.code == 404 and len(calls) == 3, calls
        calls.clear()
        def expired(request, timeout):
            calls.append(1)
            raise urllib.error.URLError(ssl.SSLCertVerificationError(1, 'certificate has expired'))
        urllib.request.urlopen = expired
        fallback = []
        real_curl = fetch._curl
        fetch._curl = lambda curl, url, dest, headers, timeout: (fallback.append(url), Path(dest).write_bytes(b'ok'))
        try:
            if fetch._windows_curl():
                assert fetch.fetch('https://example.invalid/cert') == b'ok' and fallback
        finally:
            fetch._curl = real_curl
    finally:
        urllib.request.urlopen, fetch.time.sleep = real, sleep
    print(f'PASS: {len(advice)} error hints, {len(cases)} disc-image checks, download retry and certificate fallback')


if __name__ == '__main__':
    main()
