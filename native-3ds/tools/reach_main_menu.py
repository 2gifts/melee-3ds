"""From a fresh boot of the development build to the main menu, with controller input (a scene of tools/live_tests.py).
--title: only past the notice about the new save, to the title screen."""
import argparse
import select_test_stage as select
import bottom_screen_test as bottom


def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--title',action='store_true');title=ap.parse_args().title
    select.observe((0,1,0,0));noticed=False
    for _ in range(90):
        state=bottom.snapshot();scene=state['scene']
        if scene==42:
            select.act(0x100,2);noticed=True
        elif title:
            # With a save from an earlier boot there is no notice.
            if noticed or state['engine_frames']>600:return
        elif 'menu' in select.observe():break
        else:select.act(0x1000,2)
        select.act(frames=20)
    else:raise AssertionError('Main menu did not open')
    select.act(frames=60)


if __name__=='__main__':main()
