#!/usr/bin/env python3
"""Runs the host build of q2-miami as Q2 Pod would (fake /dev/fb0 from fbshim.so, input as text
datagrams on /tmp/q2-miami.input.sock, TERM to end it) through one scenario, and prints what it
logged. Frames are saved along the way as test/out/<scenario>-<name>.raw (test/view.py shows them).

Usage: drive.py BUILD_DIR OUT_DIR SCENARIO
Scenarios: idle, gas, release, drag, stick, map, foot, pad, quit-key"""
import os, shutil, signal, socket, subprocess, sys, tempfile, time

build, outdir, scenario = sys.argv[1:4]
SOCK = '/tmp/q2-miami.input.sock'
PAD = '/tmp/q2-devices.pad'
card = tempfile.mkdtemp()
app = os.path.join(card, '.miami')
os.mkdir(app)
shutil.copy(os.path.join(build, 'q2-miami'), app)
if os.environ.get('Q2A_QUALITY'):
    open(os.path.join(app, 'quality-' + os.environ['Q2A_QUALITY']), 'w').close()
if scenario in ('stick', 'drag'):
    open(os.path.join(app, 'controls-' + scenario), 'w').close()
dump = os.path.join(card, 'fb.raw')
env = dict(os.environ, LD_PRELOAD=os.path.join(build, 'fbshim.so'), FB_DUMP=dump,
           FB_FINAL=os.path.join(card, 'fb.final'), Q2A_THREADS='2')
if os.path.exists(SOCK):
    os.unlink(SOCK)
proc = subprocess.Popen([os.path.join(app, 'q2-miami'), 'plughw:0,0'], env=env)
log = os.path.join(app, 'miami.log')

def logged(text):
    return os.path.exists(log) and text in open(log).read()

def wait_for(cond, secs, what):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return
        time.sleep(0.05)
    proc.kill()
    sys.exit(f'FAIL: no {what} after {secs} s\n' + (open(log).read() if os.path.exists(log) else ''))

wait_for(lambda: os.path.exists(SOCK), 5, 'input socket')
wait_for(lambda: logged('Loaded in'), 20, 'load')
s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)

def send(m):
    s.sendto(m.encode(), SOCK)

def key(code, hold=0.08):
    send(f'k d {code}'); time.sleep(hold); send(f'k u {code}'); time.sleep(0.15)

def snap(name):
    time.sleep(0.1)
    for _ in range(50):  # fbshim rewrites the file each frame: take a whole one
        data = open(dump, 'rb').read()
        if len(data) == 320 * 375 * 4:
            break
        time.sleep(0.01)
    open(os.path.join(outdir, f'{scenario}-{name}.raw'), 'wb').write(data)

def drag(x0, y0, x1, y1, steps=6):
    send(f't d {x0} {y0}')
    for i in range(1, steps + 1):
        time.sleep(0.03)
        send(f't m {x0 + (x1 - x0) * i // steps} {y0 + (y1 - y0) * i // steps}')

time.sleep(0.5)
snap('start')
if scenario == 'idle':
    time.sleep(3)
elif scenario == 'release':           # a thumb down goes, lifting it stops
    send('t d 187 200')
    time.sleep(2); snap('going')
    send('t u 187 200')
    time.sleep(3); snap('stopped')
elif scenario in ('gas', 'drag'):
    drag(187, 220, 187, 150)          # thumb up: gas
    time.sleep(1.5); snap('driving')
    for _ in range(40):               # the wheel clockwise, a turn a second: steer right
        send('w -2'); time.sleep(0.01)
    time.sleep(0.6); snap('turning')
    send('t m 260 150')               # sideways on the screen: the camera swings right
    time.sleep(0.3); snap('look')
    send('t u 260 150')
elif scenario == 'stick':             # controls-stick: the first scheme, the touchscreen steers
    drag(187, 220, 187, 150)
    time.sleep(1.5)
    send('t m 230 150')
    time.sleep(1.5); snap('turning')
    send('t u 230 150')
elif scenario == 'map':
    key(222)                          # Previous: the map
    time.sleep(0.4); snap('open')
    for _ in range(4):
        send('w -40'); time.sleep(0.08)  # clockwise: zoom in
    time.sleep(0.4); snap('zoomed')
    drag(187, 160, 140, 120)          # drag moves it, sets nothing
    send('t u 140 120'); time.sleep(0.3)
    send('t d 260 110'); time.sleep(0.05); send('t u 260 110')  # a tap: a waypoint there
    time.sleep(0.4); snap('waypoint')
    key(170)                          # a short Return: closes the map
    time.sleep(0.5); snap('closed')
elif scenario == 'foot':
    key(171)                          # Play/Pause: out of the car
    time.sleep(1.0); snap('out')
    for _ in range(3):
        send('w 30'); time.sleep(0.05)  # anticlockwise: the camera swings left
    time.sleep(0.5); snap('look')
    key(170)                          # a short Return: the camera back behind
    drag(187, 220, 187, 160)          # walk
    time.sleep(1.5); send('t u 187 160')
    send('k d 218'); time.sleep(0.4); send('k u 218')  # Centre: a punch
    time.sleep(0.5); snap('punch')
    key(223)                          # Next: the next weapon (fists, with no SMG)
    time.sleep(0.3)
elif scenario == 'pad':                # a controller, as Devices sends it: "p BUTTONS LX LY RX RY LT RT"
    A, B, Y, RB, VIEW = 0x1, 0x2, 0x8, 0x20, 0x40
    wait_for(lambda: os.path.exists(PAD), 5, 'controller socket')
    def pad(btn=0, lx=0, ly=0, rx=0, ry=0, lt=0, rt=0):
        s.sendto(f'p {btn:x} {lx} {ly} {rx} {ry} {lt} {rt}'.encode(), PAD)
    def press(btn):
        pad(btn); time.sleep(0.15); pad(); time.sleep(0.25)
    pad(rt=1023)                      # RT: gas
    time.sleep(1.5); snap('gas')
    pad(lx=32767, rt=1023)            # and the stick right: steer right
    time.sleep(1.2); snap('steer')
    pad(rx=32767)                     # the right stick: the camera swings right
    time.sleep(0.4); snap('look')
    pad(); time.sleep(0.3)
    press(VIEW)                       # the map
    pad(lx=32767, ly=-32767)          # the stick pans the map: north-east
    time.sleep(0.6); pad(); time.sleep(0.2)
    snap('map')
    press(A)                          # a waypoint at the cross
    press(B)                          # closed
    press(Y)                          # out of the car
    time.sleep(0.8)
    press(RB)                         # the next weapon
    snap('foot')
elif scenario == 'quit-key':
    pass

proc.send_signal(signal.SIGTERM)       # as Q2 Pod's held Return does
try:
    status = proc.wait(5)
except subprocess.TimeoutExpired:
    proc.kill()
    sys.exit('FAIL: still running 5 s after TERM')
print(open(log).read().strip())
print('exit status:', status)
print('panel:', open(os.path.join(card, 'fb.final')).read().strip())
print('socket left:', os.path.exists(SOCK))
print('controller socket left:', os.path.exists(PAD))
shutil.rmtree(card)
