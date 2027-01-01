"""The remembered name tag in Azahar (port/engine/name_tag.c), on the real character selects.

An emulated console starts with Versus' tag in its file, as after a power cycle, and two names in its save, that one
second (so it must be found by its text). The parts are independent, each with a fresh console, so they can run at the same time:

  solo      Solo Versus puts it on port 1's door, and back after CPU and closed; another tag chosen there but not played
            stays on the door and is not saved: the next visit offers the kept one again
  cpu       Versus with a CPU on port 1, after Home-Run Contest (the data its character select leaves is written here):
            the CPU gets no tag; then a tag chosen after "no tag" and left with L+R+Start, as the game keeps it
  training  a one-player character select never played with a tag offers none
  modes     with another tag kept for Training, each offers its own, also from a save that was cut off
  delete    deleting Versus' name in the Name menu clears it for Versus, also when the same name is made again, and not
            Training's
  lobby     in a lobby a PC console hosts it goes on this console's own port (2) and to the other consoles, also after
            the host switches the door to CPU and back
  lobbymatch  a match in that lobby saves the tag this console chose there
  lobbyrace  the same when the host opens this console's door and presses Start at once, before this console can answer
  lobbyjoin  the same for a console that has just joined and not opened its door: the lobby has its tag for that match
  match     starting a match saves the door's tag (the stage select alone does not); "no tag" clears it at once

    docker/emu-test.sh run tools/group/name_tag_test.py PART
Results: $MELEE_TEST_OUT/name-tag-PART/ (PNGs, game.log, the PC console's log)."""
import os
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / 'slippi'))
sys.path.insert(0, str(HERE.parent))
import emu  # noqa: E402
from css_probe import CLOSED, CPU, HUMAN  # noqa: E402
from emu_group import (CPAD_DOWN, CPAD_LEFT, CPAD_RIGHT, CPAD_UP, KEY_A, KEY_B, KEY_DOWN, KEY_START, KEY_UP, LINK_PORT,  # noqa: E402
                       MENU_VS, Console, to_main_menu)

TOOLS = Path(os.environ.get('MELEE_GROUP_TOOLS_DIR') or emu.ROOT / 'build/group-tools')
NONE = 0x78
TAG_B, TAG_A = b'\x82\x61', b'\x82\x60'        # the save's names 0 and 1
NAMES = 0x1898 + 0x1760                        # gmm_x0: the save data's name tag bank (gm/types.h)
FOX_TILE = (-24.4, -17.4, 6.0, 13.0)           # group_lobby_test.py
MENU_1P = 1
GDB_PORT = 24871


def main():
    part = sys.argv[1] if len(sys.argv) == 2 else ''
    if part not in ('solo', 'cpu', 'training', 'modes', 'delete', 'lobby', 'lobbymatch', 'lobbyrace', 'lobbyjoin', 'match'):
        raise SystemExit(__doc__)
    out = Path(os.environ.get('MELEE_TEST_OUT') or emu.ROOT / 'build/emu-test') / f'name-tag-{part}'
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    dsx = os.environ.get('MELEE_DSX') or str(emu.ROOT / 'dist/3ds/melee/melee-development.3dsx')
    sym = emu.elf_symbols(os.environ.get('MELEE_ELF') or str(emu.ROOT / 'build/game-opt/melee.elf'))
    tags_file = emu.sd(emu.prepare('name-tag-a', GDB_PORT)) / 'saves/unlocked/name-tags.txt'
    tags_file.parent.mkdir(parents=True, exist_ok=True)
    tags_file.write_text('02=' + TAG_A.hex() + '\n' +
                        ('1c=' + TAG_B.hex() + '\n' if part in ('modes', 'delete') else ''))
    results, pc = [], None
    c = Console('a', GDB_PORT, sym, out, dsx, False, prefix='name-tag')
    st = c.stub
    if not tags_file.exists():
        raise SystemExit('the profile was made again: the tags are gone')
    if part == 'modes':                        # as power lost just before the save's rename (card_storage.c file_now)
        tags_file.rename(tags_file.with_name('name-tags.txt.tmp'))

    def check(name, ok, detail=''):
        results.append(bool(ok))
        print(('PASS ' if ok else 'FAIL ') + name, detail, flush=True)
        return ok

    def until(pred, what, timeout=60):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if pred():
                return check(what, True)
            time.sleep(0.2)
        return check(what, False, detail())

    def players():
        """The open character select's (slot type, name tag) per port."""
        css = struct.unpack('>I', st.peek('mnCharSel_804D6CB0', 4))[0]
        b = st.read(css + 0x70, 4 * 0x24)
        return [(b[i * 0x24 + 1], b[i * 0x24 + 0xA]) for i in range(4)]

    def tag(port):
        return players()[port][1]

    def kind(port):
        return c.css.doors()[port]['p_kind']

    def tags_text():
        """The file; the game removes the old one just before it puts the new one in its place."""
        for _ in range(20):
            try:
                return tags_file.read_text()
            except FileNotFoundError:
                time.sleep(0.05)
        return ''

    def saved():
        for line in tags_text().splitlines():
            if line.startswith('02='):
                return line[3:]
        return ''

    def detail():
        return f'players {players()}, kinds {[d["p_kind"] for d in c.css.doors()]}, saved {saved()}, cursor {c.css.cursor(me)}'

    me = 1 if part.startswith('lobby') else 0           # this console's port
    speed = [0.5]                              # units a frame, as last seen

    def steer(inside, target, where=lambda: c.css.cursor(me)[1:], steps=80):
        for _ in range(steps):
            x, y = where()
            if inside(x, y):
                return True
            dx, dy = target[0] - x, target[1] - y
            keys, far = 0, []
            if abs(dx) > 0.4:
                keys |= CPAD_RIGHT if dx > 0 else CPAD_LEFT
                far.append(abs(dx))
            if abs(dy) > 0.4:
                keys |= CPAD_UP if dy > 0 else CPAD_DOWN
                far.append(abs(dy))
            hold = max(1, min(20, int(0.7 * min(far or [0]) / speed[0])))
            start = st.frames()
            st.press(keys, hold, 1)
            x1, y1 = where()
            moved = max(abs(x1 - x), abs(y1 - y)) / max(1, st.frames() - start - 1)
            if moved > 0.05:
                speed[0] = max(0.2, moved)
        print('steer: stopped at', where(), flush=True)
        return False

    def near(x, y, d=0.8):
        return steer(lambda a, b: abs(a - x) < d and abs(b - y) < d, (x, y))

    def toggle(door, want):
        x = (-32.1, -16.4)[door]
        near(x, -2.2)
        if kind(door) != want:                 # the cursor passing over the fighters opens a closed door
            st.press(KEY_A, 2, 20)
        return until(lambda: kind(door) == want, f'door {door + 1} switches to {want}')

    def choose(row, want):
        """Open this port's name tag list and press A on row (0 no tag, n the save's name n - 1)."""
        for y in (-18.0, -17.0, -19.0, -16.0):
            near(-31.0 + 15.7 * me, y, 0.45)
            y = c.css.cursor(me)[2]
            st.press(KEY_A, 2, 25)
            at = c.css.cursor(me)[1:]
            if abs(at[1] - y) > 0.6:           # an opening list moves the cursor to 5 below its top
                break
        x, top = at[0], at[1] + 5.0
        c.capture('list')
        near(x, top + 0.8 - 2 * (row + 0.5), 0.45)   # fn_802633B0: rows 2 units apart
        st.press(KEY_A, 2, 25)
        return check(f'the list gives {want}', tag(me) == want, detail())

    def scene(want, what, timeout=120, press=0):
        end = time.monotonic() + timeout
        while time.monotonic() < end and st.state()['scene'] != want:
            if press:
                st.press(press, 2, 30)
            time.sleep(0.2)
        return check(what, st.state()['scene'] == want, str(st.state()))

    def css_up(timeout=120):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            s = st.state()
            if s['scene'] == 8 and struct.unpack('>I', st.peek('mnCharSel_804D6CB0', 4))[0]:
                st.until_frames(60)
                return True
            time.sleep(0.3)
        return check('a character select opens', False, str(st.state()))

    def to_row(row, key):
        """One step in a menu, to a known row; a press the game missed is made again."""
        for _ in range(5):
            if st.menu()[1] == row:
                return
            st.press(key, 1, 30)
        check(f'row {row} of the menu', st.menu()[1] == row, str(st.menu()))

    def leave_css():
        st.poke('mp_test_keys', KEY_B)         # held: back
        st.until_frames(60)
        st.poke('mp_test_keys', 0)
        scene(1, 'back to the menus')
        st.until_frames(60)

    def open_door(door):
        while kind(door) != HUMAN and toggle(door, {CPU: CLOSED, CLOSED: HUMAN}[kind(door)]):
            pass

    def lob(port):
        """The lobby's door (MpGroupDoor)."""
        return st.read(sym['mp_lob'] + LOB_DOORS + 16 * port, 16)

    def place_token():
        """Put the held token down on Fox."""
        def token():
            ptr = struct.unpack('>I', st.peek('mnCharSel_804A0BD0', 16)[4 * me:4 * me + 4])[0]
            return struct.unpack('>ff', st.read(ptr + 8, 8))
        left, right, bottom, top = FOX_TILE
        steer(lambda x, y: left + 0.8 < x < right - 0.8 and bottom + 0.8 < y < top - 0.8,
              ((left + right) / 2, (bottom + top) / 2), token)
        st.press(KEY_A, 4, 60)

    def solo():
        st.goto_vs_menu()
        st.press(KEY_A)
        st.choose(group=False)
        css_up()

    try:
        time.sleep(15)
        st.poke('mp_test_frame_limit', 0)
        check('the main menu', to_main_menu(st))
        base = sym['gmMainLib_8045A6C0'] + NAMES
        for i, name in enumerate((TAG_B, TAG_A)):
            st.write(base + i * 0x1A4 + 0x198, name.ljust(8, b'\0'))

        if part == 'solo':
            solo()
            c.capture('01-solo')
            open_door(0)
            until(lambda: tag(0) == 1, 'the remembered tag is on port 1\'s door, found by its text')
            for want in (CPU, CLOSED, HUMAN):
                toggle(0, want)
                if want != HUMAN:
                    check('a door that is not Human has no tag', tag(0) == NONE, detail())
            until(lambda: tag(0) == 1, 'the tag is back once the door is Human again')
            c.capture('02-solo-back')
            choose(1, 0)
            check('a tag only chosen is not saved', saved() == TAG_A.hex(), detail())
            for want in (CPU, CLOSED, HUMAN):
                toggle(0, want)
            until(lambda: tag(0) == 0, 'the door keeps the tag chosen on it')
            leave_css()
            solo()
            open_door(0)
            until(lambda: tag(0) == 1, 'the next visit offers the remembered tag again')
        elif part == 'cpu':
            # port 1's door stored as a CPU, and the port Home-Run Contest's character select leaves in the same data
            vs = struct.unpack('>I', st.peek('gmMainLib_804D3EE0', 4))[0] + VS_MELEE
            st.write(vs + 0x68, b'\x02\x01')         # Fox
            st.write(sym['gmVsMelee_CssData'], b'\x00\x01')
            solo()
            check('a CPU on port 1 gets no tag', kind(0) == CPU and tag(0) == NONE, detail())
            c.capture('01-cpu')
            open_door(0)
            until(lambda: tag(0) == 1, 'and the player gets it once the door is Human')
            choose(0, NONE)
            choose(1, 0)
            st.poke('mp_test_keys', (1 << 9) | (1 << 8) | KEY_START)   # L+R+Start, which stores the doors; B does not
            st.until_frames(10)
            st.poke('mp_test_keys', 0)
            scene(1, 'L+R+Start leaves for the menus')
            st.until_frames(60)
            solo()
            open_door(0)
            until(lambda: tag(0) == 0, 'the tag chosen last is still there')
        elif part == 'delete':
            st.goto_vs_menu()
            to_row(4, KEY_UP)                      # wraps to Name Entry
            st.press(KEY_A, 2, 60)
            to_row(26, KEY_UP)                     # from New (24), wraps to Erase
            st.press(KEY_A, 2, 20)
            to_row(st.peek('mnName_NameDisplayOrder', 2).index(1), KEY_DOWN)
            c.capture('01-names')
            st.press(KEY_A, 2, 40)
            c.capture('02-delete')
            st.press(CPAD_LEFT, 2, 20)             # No to Yes
            st.press(KEY_A, 2, 40)
            c.capture('03-deleted')
            check('the name is gone', st.read(base + 0x1A4 + 0x198, 1) == b'\0' and st.read(base + 0x198, 2) == TAG_B)
            until(lambda: tags_text() == '1c=' + TAG_B.hex() + '\n', 'Versus has no tag now, Training its own')
            st.write(base + 0x1A4 + 0x198, TAG_A.ljust(8, b'\0'))   # made again
            for _ in range(8):
                kind_, row = st.menu()
                if kind_ == MENU_VS and row == 0:
                    break
                if kind_ == MENU_VS:
                    st.press(KEY_DOWN, 1, 20)      # from Name Entry, the last row, to Melee
                else:
                    st.press(KEY_B, 2, 40)
            solo()
            open_door(0)
            st.until_frames(60)
            check('the same name made again is not put on the door', tag(0) == NONE, detail())
        elif part in ('training', 'modes'):
            if part == 'modes':
                solo()
                open_door(0)
                until(lambda: tag(0) == 1, 'Versus offers its own tag')
                leave_css()
            for _ in range(12):
                m = st.menu()
                if m[0] == MENU_1P:
                    break
                if m[0] == 0 and m[1] == 0:
                    st.press(KEY_A, 2, 30)
                elif m[0] == 0:
                    st.press(KEY_UP, 1, 30)
                else:
                    st.press(KEY_B, 2, 30)
            to_row(4, KEY_UP)                      # wraps to the last row, Training
            st.press(KEY_A, 2, 30)
            css_up()
            mode = st.state()['mode']
            p = players()
            me = next((i for i, x in enumerate(p) if x[0] == 0), 0)
            check('Training offers ' + ('its own tag' if part == 'modes' else 'no tag'), p[me][1] == (0 if part == 'modes' else NONE) and mode == 0x1C, f'mode {mode:#x} {detail()}')
            c.capture('03-training')
            leave_css()
        elif part.startswith('lobby'):
            d = out / 'pc'
            d.mkdir()
            (d / 'group.ini').write_text('\n'.join(['role=host', 'udp=1', f'port={LINK_PORT}', 'delay=2', 'timeout_ms=15000',
                                                    'name=PCHost', 'test_control=1', 'test_character=8', 'test_players=9', '']))
            control = d / 'control.txt'
            control.write_text('')
            pc = subprocess.Popen([str(TOOLS / 'group_client'), '--dir', str(d)], stdout=open(out / 'pc.log', 'w'),
                                  stderr=subprocess.STDOUT)
            st.goto_vs_menu()
            st.press(KEY_A)
            st.choose()
            time.sleep(5)
            st.join_first()
            css_up()
            until(lambda: lob(0)[5] == 1, 'the host\'s door is here')
            check('joining opens no door', kind(1) == CLOSED, detail())

            def send(line):
                with open(control, 'a') as f:
                    f.write(line + '\n')
            if part == 'lobbyjoin':
                send('door 1 1 2 3 1 0')           # a CPU, with a fighter
                until(lambda: kind(1) == CPU and lob(1)[5] == 1, 'the host puts a CPU on this console\'s door')
                check('which has no tag', lob(1)[6:8] == b'\0\0', detail())
                st.until_frames(60)
                sends = c.log().count('GROUPCSS send door 1')
                send('door 1 0 2 3 1 0\nstart')    # done in one go by the host
                scene(9, 'the stage select', 60)
                check('this console sent nothing for its door', c.log().count('GROUPCSS send door 1') == sends, str(sends))
                check('the lobby has its tag, so every console shows it', lob(1)[0] == 0 and lob(1)[6:8] == TAG_A, str(lob(1)))
                c.capture('04-lobby-join')
                send('stage 31')
                until(lambda: "this console's tag 1 was not on its door yet" in c.log(), 'the match has it here too', 90)
                sys.exit(0 if all(results) else 1)
            open_door(1)
            until(lambda: tag(1) == 1 and kind(1) == HUMAN, 'the tag is on this console\'s own door, port 2')
            check('and on no other', [t for i, (_, t) in enumerate(players()) if i != 1] == [NONE] * 3, detail())
            until(lambda: lob(1)[6:8] == TAG_A, 'the lobby has it, so every console shows it')
            c.capture('04-lobby')
            # as the player joined, its token is in its hand, and a door whose token is held cannot be switched: put it down
            place_token()
            if part in ('lobbymatch', 'lobbyrace'):
                choose(1, 0)
                until(lambda: lob(1)[6:8] == TAG_B, 'the lobby has the chosen tag')
                check('not saved yet', saved() == TAG_A.hex(), detail())
                if part == 'lobbyrace':
                    send('door 1 1 2 3 1 0')
                    until(lambda: kind(1) == CPU and tag(1) == NONE, 'the host switches the door to CPU')
                    st.until_frames(60)
                    send('door 1 0 2 3 1 0\nstart')    # done in one go by the host
                else:
                    send('start')
                scene(9, 'the stage select', 60)
                check('the stage select alone saves nothing', saved() == TAG_A.hex(), detail())
                send('stage 31')
                until(lambda: saved() == TAG_B.hex(), 'starting the lobby match saves the tag', 90)
                if part == 'lobbyrace':
                    until(lambda: "this console's tag 0 was not on its door yet" in c.log(), 'before the door had it back here')
                c.capture('06-lobby-match')
            else:
                send('door 1 1 2 3 1 0')            # with its fighter, Fox, as a console's own switch
                until(lambda: kind(1) == CPU, 'the host switches the door to CPU')
                check('the CPU has no tag', tag(1) == NONE, detail())
                send('door 1 0 2 3 1 0')
                until(lambda: kind(1) == HUMAN, 'and back to Human')
                until(lambda: tag(1) == 1, 'the tag is back')
                until(lambda: lob(1)[6:8] == TAG_A, 'in the lobby too')
                st.until_frames(120)
                sends = c.log().count('GROUPCSS send door 1')
                st.until_frames(120)
                check('the door is quiet afterwards', c.log().count('GROUPCSS send door 1') == sends and tag(1) == 1, str(sends))
                c.capture('05-lobby-back')
            pc.kill()
            pc = None
        elif part == 'match':
            solo()
            open_door(0)
            choose(1, 0)
            check('not saved yet', saved() == TAG_A.hex(), detail())
            if kind(1) != CPU:
                near(-16.4, -2.2)
                for _ in range(3):
                    if kind(1) == CPU:
                        break
                    st.press(KEY_A, 2, 20)
            c.capture('06-before-match')
            if c.css.doors()[0]['sel_icon'] >= 0x19:
                st.press(KEY_B, 2, 20)             # takes the token
                place_token()
            scene(9, 'the stage select', 30, KEY_START)
            st.until_frames(60)
            check('the stage select alone saves nothing', saved() == TAG_A.hex(), detail())
            for _ in range(10):
                if st.state()['scene'] not in (8, 9):
                    break
                st.press(CPAD_UP, 6, 4)
                st.press(KEY_A, 4, 60)
            until(lambda: saved() == TAG_B.hex(), 'starting the match saves the tag', 120)
            sd = tags_file.parents[2]
            found = [str(f.relative_to(sd)) for f in sd.rglob('name-tags.txt')]
            other = sd / 'settings.txt'
            check('only beside this build\'s save', found == ['saves/unlocked/name-tags.txt'] and
                  not (other.exists() and 'name_tag' in other.read_text()), str(found))
            st.until_frames(200)
            c.capture('07-match')
            st.poke('mp_test_keys', 0)
            st.press(KEY_START, 2, 40)
            st.poke('mp_test_keys', (1 << 9) | (1 << 8) | KEY_A | KEY_START)
            st.until_frames(40)
            st.poke('mp_test_keys', 0)
            end = time.monotonic() + 200
            while time.monotonic() < end and st.state()['scene'] != 8:
                st.press(KEY_START, 4, 30)
                st.press(KEY_A, 4, 30)
            css_up()
            check('the tag is still on the door after the match', tag(0) == 0, detail())
            choose(0, NONE)
            until(lambda: saved() == '', '"no tag" clears the saved one at once')
            for want in (CPU, CLOSED, HUMAN):
                toggle(0, want)
            st.until_frames(30)
            check('and the door stays without one', tag(0) == NONE, detail())
            c.capture('08-none')
    finally:
        if pc is not None:
            pc.kill()
        if c.proc.poll() is not None:
            check('the emulator is still running', False, f'it ended with {c.proc.poll()}')
        emu.stop(c.proc)
        time.sleep(1)
        (out / 'game.log').write_text(c.log())
        print(f'{sum(results)}/{len(results)} checks passed ->', out)
    sys.exit(0 if results and all(results) else 1)


VS_MELEE = 0x590                               # gmm_x0.modes.vs_melee (gm/types.h)
# MpGroupLobby (group_bridge.h): the doors follow 17 single bytes and the rules (7 + 0x38 + 6)
LOB_DOORS = 17 + 7 + 0x38 + 6

if __name__ == '__main__':
    main()
