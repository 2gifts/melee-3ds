"""Select a stage through controller input, using read-only menu observations."""
import argparse,json,math,socket,struct,time
from gameplay_test import ROOT,symbols,packet,receive

def observe(control=None):
    for attempt in range(5):
        try:return read_state(control)
        except ValueError:
            # While a menu opens or closes, a pointer can lead to no memory,
            # and the debugger answers with an error.
            if attempt==4:raise
            control=None;time.sleep(.2)

def read_state(control=None):
    with socket.create_connection(('127.0.0.1',24689),3) as sock:
        sock.settimeout(5);packet(sock,'?');receive(sock)
        # Snapshot complete mapped pages while paused. The pinned Azahar
        # stub has a 10,000-byte reply buffer: 4 KiB plus hex encoding fits.
        # Staying page-aligned avoids spanning an unmapped adjacent page.
        # CSS's nearby linked objects otherwise cause many tiny round trips.
        blocks={}
        def read(a,n):
            result=b''
            while n:
                base=a&~4095;offset=a-base;size=min(n,4096-offset)
                if base not in blocks:
                    packet(sock,f'm{base:x},1000');blocks[base]=bytes.fromhex(receive(sock))
                    if len(blocks[base])!=4096:raise RuntimeError(f'Invalid menu page {base:x}')
                result+=blocks[base][offset:offset+size];a+=size;n-=size
            return result
        def word(a,endian='big'):return int.from_bytes(read(a,4),endian)
        def xyz(a):return struct.unpack('>fff',read(a,12))
        try:
            if control:
                if 'mp_test_frame_limit' in symbols:
                    packet(sock,f'M{symbols["mp_test_frame_limit"]:x},4:00000000');assert receive(sock)=='OK'
                data=struct.pack('<IIIii',time.time_ns()&0xffffffff,*control)
                packet(sock,f'M{symbols["mp_test_control"]:x},{len(data):x}:'+data.hex());assert receive(sock)=='OK'
            state={'frame':word(symbols['engine_frames'],'little'),'failed':word(symbols['engine_failed'],'little')}
            if state['frame']<30:return state
            head=word(symbols['HSD_GObjPLinkHead']);gobjs=[]
            if not head:return state
            for link in (5,7):
                gobj=word(head+link*4)
                for _ in range(100):
                    if not gobj:break
                    gobjs.append(gobj);gobj=word(gobj+8)
            for gobj in gobjs:
                proc=word(gobj+0x18)
                for __ in range(10):
                    if not proc:break
                    if word(proc+0x14)==symbols['fn_8025A310']:
                        joint=word(gobj+0x28);m=struct.unpack('>12f',read(joint+0x44,48))
                        state['cursor']=(m[3],m[7]);state['local']=xyz(joint+0x38)
                    if word(proc+0x14)==symbols['mnCharSel_CursorThink']:
                        cursor_data=word(gobj+0x2c);cursor=read(cursor_data,20)
                        if cursor[4]==0:
                            state['hand']={'state':cursor[5],'door':cursor[6],
                                           'xy':struct.unpack('>ff',cursor[12:20]),'address':cursor_data}
                    if word(proc+0x14)==symbols['fn_8022AFEC']:
                        menu_data=word(gobj+0x2c)
                        menu=read(menu_data,4) if menu_data else b''
                        if len(menu)==4 and menu[0]==read(symbols['mn_804A04F0'],1)[0]:
                            state['menu']={'kind':menu[0],'selection':menu[1],'state':menu[2]}
                    proc=word(proc)
            if 'hand' in state:
                state['doors']=[]
                door_count=read(symbols['mnCharSel_804D6CF5'],1)[0]
                if read(symbols['state_machine'],1)[0]==28:door_count=2
                for i in range(min(4,door_count)):
                    door=read(symbols['mnCharSel_803F0DFC']+36*i,36)
                    token_pointer=word(symbols['mnCharSel_804A0BD0']+4*i)
                    if not token_pointer:
                        # The hand's proc is linked before token creation
                        # finishes during a CSS transition.
                        state.pop('hand',None);return state
                    token=read(token_pointer,24)
                    state['doors'].append({'kind':door[11],'icon':door[14],'costume':door[13],
                        'selected':door[9],'held':token[5],'xy':struct.unpack('>ff',token[8:16]),
                        'toggle':struct.unpack('>ff',door[20:28])})
                state['characters']=[]
                for i in range(25):
                    icon=read(symbols['icons']+28*i,28)
                    left,right,top,bottom=struct.unpack('>ffff',icon[12:28])
                    state['characters'].append({'id':i,'character_kind':icon[1],'available':icon[2],
                                                'xy':((left+right)/2,(top+bottom)/2)})
            if 'cursor' in state:
                state['selection']=read(symbols['mnStageSel_804D6CAE'],1)[0]
                state['phase']=read(symbols['mnStageSel_804D6CAF'],1)[0]
                state['icons']=[]
                for i in range(29):
                    row=symbols['mnStageSel_803F06D0']+i*28;joint=word(row)
                    m=struct.unpack('>12f',read(joint+0x44,48))
                    state['icons'].append({'id':i,'available':read(row+8,1)[0],
                        'stage_kind':read(row+11,1)[0],'xy':(m[3],m[7])})
            return state
        finally:packet(sock,'c');packet(sock,'D');receive(sock)

def progress():
    with socket.create_connection(('127.0.0.1',24689),3) as sock:
        sock.settimeout(5);packet(sock,'?');receive(sock)
        try:
            result={}
            for key,name in [('frame','engine_frames'),('failed','engine_failed')]:
                packet(sock,f'm{symbols[name]:x},4');result[key]=int.from_bytes(bytes.fromhex(receive(sock)),'little')
            return result
        finally:packet(sock,'c');packet(sock,'D');receive(sock)

def act(buttons=0,frames=2,x=0,y=0):
    s=observe((buttons,frames,x,y));target=s['frame']+frames+1
    deadline=time.monotonic()+120
    while s['frame']<target:
        if s['failed']:raise RuntimeError(s)
        if time.monotonic()>deadline:raise TimeoutError('Controller input did not advance')
        # Give long held/released inputs time to execute without repeatedly
        # stopping the emulator. Short cursor taps still get a short wait.
        time.sleep(min(.5,max(.02,(target-s['frame'])/60)));s=progress()
    return observe()


def move_hand(s,target):
    # Place the hand directly: its position is plain data the cursor logic
    # reads each frame. Steering with the stick remains the fallback.
    if 'hand' in s and 'address' in s['hand']:
        for _ in range(2):
            poke(s['hand']['address']+12,struct.pack('>ff',*target))
            s=act(frames=3)
            if 'hand' not in s:raise RuntimeError('Character selection closed while moving its hand')
            if max(abs(target[i]-s['hand']['xy'][i]) for i in range(2))<.6:return s
    for _ in range(120):
        if 'hand' not in s:raise RuntimeError('Character selection closed while moving its hand')
        dx,dy=(target[i]-s['hand']['xy'][i] for i in range(2))
        if max(abs(dx),abs(dy))<.6:
            s=act(frames=8)
            if max(abs(target[i]-s['hand']['xy'][i]) for i in range(2))<.6:return s
            continue
        # CSS has a quadratic stick response. Observe after each bounded input,
        # including the original PAD clamping, rather than timing a long sweep.
        axis=0 if abs(dx)>abs(dy) else 1;delta=(dx,dy)[axis]
        value=round(math.copysign(min(80,math.sqrt(200+abs(delta)/.0002)),delta))
        s=act(frames=1,x=value if axis==0 else 0,y=value if axis else 0)
    raise RuntimeError('Character hand failed to converge')


def select_character(s,door,icon,force=False):
    target=s['characters'][icon]
    if not target['available']:raise RuntimeError('Requested character is locked')
    existing=s['doors'][door]
    if not force and existing['icon']==icon and existing['selected'] and not existing['held'] and existing['kind']==(0 if door==0 else 1):
        return s
    if s['hand']['state']==1 and s['hand']['door']!=door:
        s=act(0x100);s=act()
    if door==0 and s['doors'][0]['kind']==1:
        bounds=s['doors'][0]['toggle'];s=move_hand(s,((bounds[0]+bounds[1])/2,-2.2))
        s=act(0x100,1);s=act(frames=5)
    if door!=0 and s['doors'][door]['kind']==3:
        bounds=s['doors'][door]['toggle'];s=move_hand(s,((bounds[0]+bounds[1])/2,-2.2))
        s=act(0x100,1);s=act(frames=5)
        if s['doors'][door]['kind']!=(0 if door==0 else 1):raise RuntimeError('Fighter door did not open')
    if s['hand']['state']!=1:
        if s['doors'][door]['icon']>=25 and door==0:
            s=move_hand(s,(-20,16))
        else:
            token=s['doors'][door]['xy']
            s=move_hand(s,(token[0]-3.8,token[1]+2.6))
            s=act(0x100);s=act()
    if s['hand']['state']!=1 or s['hand']['door']!=door:
        raise RuntimeError(f'Could not pick up character token: {s["hand"]}')
    s=move_hand(s,(target['xy'][0]-2.7,target['xy'][1]+2))
    s=act(0x100);s=act()
    if s['doors'][door]['icon']!=icon or s['doors'][door]['held'] or s['doors'][door]['kind']!=(0 if door==0 else 1):
        raise RuntimeError(f'Character selection failed: {s["doors"]}')
    print(json.dumps({'selected_character':icon,'door':door,'frame':s['frame']}),flush=True)
    return s


def pick_character(s,door,icon,force=False):
    # A token dropped mid-move can land between icons; observe and retry.
    for attempt in range(3):
        try:return select_character(s,door,icon,force)
        except RuntimeError as error:
            if attempt==2 or 'locked' in str(error):raise
            print(json.dumps({'retry_door':door,'error':str(error)[:160]}),flush=True)
            s=act(frames=30)
            if 'hand' not in s:raise


def peek(address,size):
    with socket.create_connection(('127.0.0.1',24689),3) as sock:
        sock.settimeout(5);packet(sock,'?');receive(sock)
        try:
            packet(sock,f'm{address:x},{size:x}');return bytes.fromhex(receive(sock))
        finally:packet(sock,'c');packet(sock,'D');receive(sock)


def poke(address,data):
    with socket.create_connection(('127.0.0.1',24689),3) as sock:
        sock.settimeout(5);packet(sock,'?');receive(sock)
        try:
            packet(sock,f'M{address:x},{len(data):x}:'+data.hex());assert receive(sock)=='OK'
        finally:packet(sock,'c');packet(sock,'D');receive(sock)


def open_mode(s,versus):
    s=act()
    for _ in range(24):
        if 'hand' in s:return s
        if 'menu' not in s or s['menu']['state']!=0:s=act(frames=12);continue
        m=s['menu'];print(json.dumps({'menu':m}),flush=True)
        if m['kind']==0:
            desired=1 if versus else 0
            s=act(0x100 if m['selection']==desired else 4 if m['selection']<desired else 8)
        elif m['kind']==(2 if versus else 1):
            desired=0 if versus else 4
            s=act(0x100 if m['selection']==desired else 4 if m['selection']<desired else 8)
        else:s=act(0x200)
        s=act(frames=30)
    raise RuntimeError('Requested game mode did not open')

def open_versus(s):return open_mode(s,True)

def open_stage_select():
    """START on the finished character select, until the stage select is there: it ignores a press that comes too early."""
    s=observe()
    for _ in range(20):
        if 'icons' in s:return s
        if 'hand' in s:act(0x1000,4)
        s=act(frames=40)
    raise RuntimeError('Stage selection did not open')


def main():
    ap=argparse.ArgumentParser();ap.add_argument('stage',type=int,default=8,nargs='?')
    ap.add_argument('--character',type=int,default=1);ap.add_argument('--cpu',type=int,default=1)
    ap.add_argument('--versus',action='store_true')
    ap.add_argument('--extra-cpu',type=int,action='append',default=[],help='More CPU fighters (character icons) for ports 3 and 4')
    ap.add_argument('--costumes',default='',help='Comma-separated costume per port, set on character select')
    ap.add_argument('--fresh',action='store_true',help='Drive a fresh boot with prompts already skipped')
    ap.add_argument('--stop-at-stage-selection',action='store_true',help='Position cursor and leave final confirmation to a debugger')
    args=ap.parse_args();deadline=time.monotonic()+900;stopped=False;versus_open=False
    while time.monotonic()<deadline:
        try:s=observe()
        except ConnectionRefusedError:time.sleep(.1);continue
        if s['failed']:raise RuntimeError(s)
        if args.fresh and not stopped and not versus_open:
            # Disable the historical fixed-timing memory-card script. Title
            # input is controller-only and bounded; menu state drives the rest.
            if s['frame']<60:s=act(frames=10)
            elif 'menu' not in s and 'hand' not in s:
                s=act(0x1000,2);s=act(frames=30)
        if not versus_open and (s['frame']>=450 or args.fresh) and 'menu' in s:
            s=open_mode(s,args.versus);versus_open=True
        if 'hand' in s and not stopped:
            s=act();stopped=True
            # A colour only reaches the match with a fresh pick: an already
            # selected token keeps the last match's colours.
            force=bool(args.costumes)
            s=pick_character(s,0,args.character,force)
            s=pick_character(s,1,args.cpu,force)
            for door,icon in enumerate(args.extra_cpu[:2],2):s=pick_character(s,door,icon,force)
            # Costumes: the door's colour index, as X/Y on the portrait sets it.
            # The match takes each port's colour from the CSS data
            # (vs.start.players[port].color, entries 0x24 apart at +0x70);
            # the door's copy drives its portrait. Set both, until they hold.
            costumes=[int(c) for c in args.costumes.split(',') if c]
            if costumes:
                css=int.from_bytes(peek(symbols['mnCharSel_804D6CB0'],4),'big')
                for door in range(len(costumes)):
                    kind=peek(css+0x70+0x24*door,1)[0]
                    if kind!=s['characters'][s['doors'][door]['icon']]['character_kind']:
                        raise RuntimeError(f'CSS player data layout mismatch at port {door}: kind {kind}')
                for _ in range(10):
                    players=[peek(css+0x70+0x24*door+3,1)[0] for door in range(len(costumes))]
                    if players==costumes and [d['costume'] for d in s['doors'][:len(costumes)]]==costumes:break
                    for door,costume in enumerate(costumes):
                        poke(symbols['mnCharSel_803F0DFC']+36*door+0x0D,bytes([costume]))
                        poke(css+0x70+0x24*door+3,bytes([costume]))
                    s=act(frames=10)
                else:raise RuntimeError(f'Costumes did not hold: {players} {s["doors"]}')
            s=act(0x1000,4);s=act()
        if 'cursor' in s and s['phase']==0:break
        time.sleep(.1)
    else:raise TimeoutError('Stage selection did not appear')
    target=s['icons'][args.stage]
    print(json.dumps({'target':target,'cursor':s['cursor'],'selection':s['selection']}),flush=True)
    if target['available']!=2:raise RuntimeError('Requested test stage is locked')
    for attempt in range(100):
        if s['selection']==args.stage:
            # PAD queues can still contain the last cursor movement. Drain
            # them and verify the actual highlighted icon before pressing A.
            s=act(frames=12)
            if s['selection']!=args.stage:continue
            if args.stop_at_stage_selection:return
            observe((0x100,4,0,0));print('Selected stage through A input',flush=True)
            from gameplay_test import exchange
            match_deadline=time.monotonic()+90;retry=time.monotonic()+3
            while time.monotonic()<match_deadline:
                # While the stage loads, the object list holds non-fighters.
                try:state=exchange()
                except RuntimeError as error:
                    if 'not active' not in str(error):raise
                    time.sleep(.3);continue
                if state['failed']:raise RuntimeError(state)
                if len(state['fighters'])>=2:
                    assert state['stage_kind']==target['stage_kind'],(target,state)
                    print(json.dumps({'verified_stage_kind':state['stage_kind']}),flush=True)
                    return
                if time.monotonic()>=retry:
                    waiting=observe()
                    # Some stage icons finish their entrance animation after
                    # the cursor exists. Retry confirmation only while still
                    # on the same selected icon; never send it into gameplay.
                    if waiting.get('selection')==args.stage and 'cursor' in waiting:
                        act(frames=2);observe((0x100,4,0,0))
                    retry=time.monotonic()+3
                time.sleep(.1)
            raise TimeoutError(f'Selected match did not start: {observe()}')
        dx=target['xy'][0]-s['cursor'][0];dy=target['xy'][1]-s['cursor'][1]
        x=max(-80,min(80,round(dx/.03)));y=max(-80,min(80,round(dy/.03)))
        # A one-render-frame pulse can land between the original game's pad
        # polls. If it made no progress, hold the same real input for two
        # frames; do not alter the cursor or stage-selection memory.
        old_cursor=s['cursor']
        start=observe((0,2 if attempt and old_cursor==previous_cursor else 1,x,y))['frame']
        previous_cursor=old_cursor
        while s['frame']<=start+1:
            time.sleep(.02);s=progress()
            if s['failed']:raise RuntimeError(s)
        s=observe()
        if 'cursor' not in s:raise RuntimeError(s)
        print(json.dumps({'frame':s['frame'],'cursor':s['cursor'],'selection':s['selection']}),flush=True)
    raise RuntimeError('Stage cursor failed to converge')

if __name__=='__main__':main()
