#!/usr/bin/env python3
"""REPAIR_PLAN R8: compare the port with the original running under Wine.

For every screen in the screen list (tests/regress/screens.txt) the harness
  1. starts the original fresh under Wine on a private Xvfb display,
  2. replays the screen's clicks with xdotool, waiting after each one until
     the picture stops changing,
  3. checks it arrived: the window of the expected form is up,
  4. captures the form's client area (the X cursor is never in the capture),
  5. runs the port with --original through the same clicks (virtual time),
  6. compares the two pictures pixel by pixel outside the masks.
A report with side-by-side diff images goes to WORK/report/index.html.

Before trusting the results the harness checks itself: it compares two
captures that must differ (the hub against the letter-A screen) and refuses
to report if they compare equal.

Nothing written here may be committed: the captures are pictures of the disc
(PORTING_GUIDELINES rule 2).  WORK defaults to ~/.cache/abc-sdl/regress.

The original refuses to start below 256 colours and Wine cannot map windows
on an 8-bit X server, so the harness runs a 24-bit Xvfb and a copy of ABC.EXE
with the colour check patched out (one byte, see docs/abc-re/tools/patch_abc.py
and docs/abc-re/analysis/APPROACH.md section 6).  The copy lives in WORK.

Usage:
    tools/regress.py --data DIR [--port build/abc-sdl] [--work DIR]
                     [--screens FILE] [--only NAME[,NAME...]]

Requires: wine (with Win16 support), Xvfb, xdotool, ImageMagick (import),
Python 3 with Pillow.
"""
import argparse
import html
import os
import shutil
import subprocess
import sys
import tempfile
import time

from PIL import Image, ImageChops

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W, H = 640, 480

# cmp word ptr [0xc88], 0x100 ; jnc +0x19 ; mov di, 0x40   (ABC.EXE 1000:0066)
COLOUR_CHECK = bytes.fromhex('813e880c00017319bf4000')

STABLE_MS = 600        # picture unchanged this long = settled
SETTLE_TIMEOUT = 12.0  # give up waiting for a still picture after this
PORT_STEP_MS = 3000    # virtual time the port gets after each click


class Screen:
    def __init__(self, name, form):
        self.name = name
        self.form = form
        self.steps = []          # ('click'|'move', x, y) or ('wait', ms)
        self.rest = (320, 2)     # pointer parks here before the capture
        self.masks = []          # (x, y, w, h, reason)
        self.note = ''
        self.known = ''          # a known port difference, still to be fixed


def parse_screens(path):
    screens, global_masks = [], []
    cur = None
    for lineno, raw in enumerate(open(path, encoding='utf-8'), 1):
        line = raw.split('#', 1)[0].strip()
        if not line:
            continue
        f = line.split()
        op = f[0]
        try:
            if op == 'screen':
                cur = Screen(f[1], f[2])
                screens.append(cur)
            elif op == 'mask':
                m = (int(f[1]), int(f[2]), int(f[3]), int(f[4]), ' '.join(f[5:]))
                (cur.masks if cur else global_masks).append(m)
            elif cur is None:
                raise ValueError('step before the first "screen"')
            elif op in ('click', 'move', 'quick'):
                cur.steps.append((op, int(f[1]), int(f[2])))
            elif op == 'drag':
                cur.steps.append(('drag', int(f[1]), int(f[2]), int(f[3]), int(f[4])))
            elif op == 'wait':
                cur.steps.append(('wait', int(f[1])))
            elif op == 'rest':
                cur.rest = (int(f[1]), int(f[2]))
            elif op == 'note':
                cur.note = ' '.join(f[1:])
            elif op == 'known':
                cur.known = ' '.join(f[1:])
            else:
                raise ValueError(f'unknown command "{op}"')
        except (IndexError, ValueError) as e:
            sys.exit(f'{path}:{lineno}: {e}')
    return screens, global_masks


# --- the original under Wine -------------------------------------------------

class Original:
    def __init__(self, work, data):
        self.work = work
        self.game = os.path.join(work, 'game')
        self.prefix = os.path.join(work, 'prefix')
        self.xvfb = None
        self.display = None
        self._prepare(data)

    def _prepare(self, data):
        os.makedirs(self.game, exist_ok=True)
        for name in os.listdir(data):
            if name.upper() in ('ABC24.EXE', 'ABC.INI'):
                continue        # our own patched copy; no INI = data in cwd
            link = os.path.join(self.game, name)
            if not os.path.lexists(link):
                os.symlink(os.path.join(os.path.abspath(data), name), link)
        exe = None
        for name in os.listdir(data):
            if name.upper() == 'ABC.EXE':
                exe = os.path.join(data, name)
        if not exe:
            sys.exit(f'{data}: no ABC.EXE (--data must be the extracted disc folder)')
        blob = bytearray(open(exe, 'rb').read())
        pos = blob.find(COLOUR_CHECK)
        if pos < 0:
            sys.exit(f'{exe}: colour-check signature not found')
        blob[pos + 6] = 0xEB    # JNC -> JMP
        open(os.path.join(self.game, 'ABC24.EXE'), 'wb').write(bytes(blob))
        # Win16 cannot start a program whose path exceeds a DOS command line,
        # so the game folder gets a drive letter of its own.
        # Create the prefix first: a prefix folder without drive_c (e.g. one
        # holding only dosdevices/) is taken as existing and never gets a C:.
        if not os.path.isdir(os.path.join(self.prefix, 'drive_c')):
            env = {k: v for k, v in os.environ.items() if k != 'DISPLAY'}
            env.update(WINEPREFIX=self.prefix, WINEDEBUG='-all')
            subprocess.run(['wineboot', '-i'], env=env, capture_output=True, timeout=300)
            subprocess.run(['wineserver', '-w'], env=env, capture_output=True, timeout=300)
            if not os.path.isdir(os.path.join(self.prefix, 'drive_c')):
                sys.exit(f'{self.prefix}: wineboot did not create the prefix')
        dos = os.path.join(self.prefix, 'dosdevices')
        os.makedirs(dos, exist_ok=True)
        drive = os.path.join(dos, 'm:')
        if os.path.lexists(drive):
            os.remove(drive)
        os.symlink(os.path.abspath(self.game), drive)

    def env(self):
        e = dict(os.environ)
        e.update(DISPLAY=self.display, WINEPREFIX=self.prefix, WINEDEBUG='-all')
        return e

    def start_x(self):
        r, w = os.pipe()
        self.xvfb = subprocess.Popen(
            ['Xvfb', '-displayfd', str(w), '-screen', '0', '800x600x24', '-ac', '-nolisten', 'tcp'],
            pass_fds=(w,), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        os.close(w)
        num = b''
        while not num.endswith(b'\n'):
            c = os.read(r, 1)
            if not c:
                sys.exit('Xvfb did not start')
            num += c
        os.close(r)
        self.display = ':' + num.decode().strip()

    def stop(self):
        if self.display:
            subprocess.run(['wineserver', '-k'], env=self.env(), capture_output=True)
        if self.xvfb:
            self.xvfb.terminate()
            self.xvfb.wait()

    def xdo(self, *args):
        return subprocess.run(['xdotool', *args], env=self.env(),
                              capture_output=True, text=True).stdout

    def window(self, name):
        ids = self.xdo('search', '--onlyvisible', '--name', f'^{name}$').split()
        for wid in ids:
            geo = dict(l.split('=', 1) for l in
                       self.xdo('getwindowgeometry', '--shell', wid).splitlines() if '=' in l)
            if int(geo.get('WIDTH', 0)) == W and int(geo.get('HEIGHT', 0)) == H:
                return int(geo['X']), int(geo['Y'])
        return None

    def forms(self):
        names = []
        for wid in self.xdo('search', '--onlyvisible', '--name', '.+').split():
            n = self.xdo('getwindowname', wid).strip()
            if n:
                names.append(n)
        return names

    def grab(self, origin):
        x, y = origin
        out = subprocess.run(['import', '-window', 'root', '-crop', f'{W}x{H}+{x}+{y}',
                              '+repage', '-depth', '8', 'rgb:-'], env=self.env(), capture_output=True)
        if len(out.stdout) != W * H * 3:
            return None
        return Image.frombytes('RGB', (W, H), out.stdout)

    def settle(self, origin, min_s=0.0):
        """Wait until the picture is unchanged for STABLE_MS; return it."""
        time.sleep(min_s)
        t0 = time.time()
        last, since = None, time.time()
        while True:
            img = self.grab(origin)
            now = time.time()
            if img is None or last is None or img.tobytes() != last.tobytes():
                last, since = img, now
            elif (now - since) * 1000 >= STABLE_MS:
                return last, True
            if now - t0 > SETTLE_TIMEOUT:
                return last, False
            time.sleep(0.1)

    def launch(self):
        subprocess.run(['wineserver', '-k'], env=self.env(), capture_output=True)
        log = open(os.path.join(self.work, 'wine.log'), 'w')
        proc = subprocess.Popen(['wine', 'M:\\ABC24.EXE'], cwd=self.game, env=self.env(),
                                stdout=log, stderr=log, start_new_session=True)
        t0 = time.time()
        while time.time() - t0 < 90:
            org = self.window('FCiuchcia')
            if org:
                return org
            if proc.poll() is not None and not self.forms():
                break
            time.sleep(0.3)
        sys.exit(f'the original did not reach the train hub; see {log.name}')

    def run(self, scr):
        org = self.launch()
        self.settle(org, 0.5)
        stable = True
        for st in scr.steps:
            if st[0] == 'wait':
                time.sleep(st[1] / 1000)
                continue
            if st[0] == 'drag':
                _, x1, y1, x2, y2 = st
                self.xdo('mousemove', str(org[0] + x1), str(org[1] + y1))
                time.sleep(0.3)
                self.xdo('mousedown', '1')
                time.sleep(0.2)
                self.xdo('mousemove', str(org[0] + x1 + 20), str(org[1] + y1 - 20))
                time.sleep(0.2)
                self.xdo('mousemove', str(org[0] + x2), str(org[1] + y2))
                time.sleep(0.3)
                self.xdo('mouseup', '1')
                _, ok = self.settle(org, 1.0)
                stable &= ok
                continue
            _, x, y = st
            self.xdo('mousemove', str(org[0] + x), str(org[1] + y))
            if st[0] != 'quick':
                time.sleep(0.3)
            if st[0] in ('click', 'quick'):
                self.xdo('click', '1')
                time.sleep(0.5)
                # the form may have been replaced: find it again
                for _ in range(50):
                    found = None
                    for name in self.forms():
                        found = self.window(name) or found
                    if found:
                        org = found
                        break
                    time.sleep(0.1)
                _, ok = self.settle(org, 1.0)
                stable &= ok
        self.xdo('mousemove', str(org[0] + scr.rest[0]), str(org[1] + scr.rest[1]))
        img, ok = self.settle(org, 1.0)
        return img, stable and ok, self.window(scr.form) is not None, self.forms()


# --- the port ----------------------------------------------------------------

def port_shot(port, data, scr, out, tmp):
    script = os.path.join(tmp, scr.name + '.txt')
    with open(script, 'w') as f:
        f.write('scene 1001\nwait 1000\n')
        last = None
        for st in scr.steps:
            if st[0] == 'drag':
                last = (st[3], st[4])
            elif st[0] != 'wait':
                last = (st[1], st[2])
            if st[0] == 'wait':
                f.write(f'wait {st[1]}\n')
            elif st[0] == 'quick':
                f.write(f'click {st[1]} {st[2]}\nwait {PORT_STEP_MS}\n')
            elif st[0] == 'drag':
                _, x1, y1, x2, y2 = st
                f.write(f'move {x1} {y1}\nwait 300\ndown {x1} {y1}\nwait 200\n'
                        f'move {x1 + 20} {y1 - 20}\nwait 200\nmove {x2} {y2}\nwait 300\n'
                        f'up {x2} {y2}\nwait {PORT_STEP_MS}\n')
            else:
                f.write(f'move {st[1]} {st[2]}\nwait 300\n')
                if st[0] == 'click':
                    f.write(f'click {st[1]} {st[2]}\nwait {PORT_STEP_MS}\n')
        # Parking where the pointer already is is no mouse move (xdotool sends
        # no motion either), so the port gets no move then.
        if last != scr.rest:
            f.write(f'move {scr.rest[0]} {scr.rest[1]}\n')
        f.write(f'wait {PORT_STEP_MS}\nshot {out}\n')
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    p = subprocess.run([port, '--data', data, '--mute', '--original', '--start', '1001',
                        '--script', script], env=env, capture_output=True, text=True)
    if p.returncode != 0 or not os.path.exists(out):
        sys.exit(f'port failed on {scr.name}:\n{p.stdout}{p.stderr}')
    scenes = [l.split()[2] for l in (p.stdout + p.stderr).splitlines() if ' loaded (' in l]
    return Image.open(out).convert('RGB'), scenes[-1] if scenes else '?'


# --- comparison --------------------------------------------------------------

def compare(a, b, masks):
    diff = ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v else 0)
    mask = Image.new('L', (W, H), 255)
    for x, y, w, h, _ in masks:
        mask.paste(0, (x, y, x + w, y + h))
    diff = ImageChops.multiply(diff, mask)
    return diff.histogram()[255], diff.getbbox(), diff, mask


def diff_image(a, b, diff, mask, path):
    out = Image.new('RGB', (W * 3, H))
    out.paste(a, (0, 0))
    out.paste(b, (W, 0))
    dim = a.point(lambda v: v // 3)
    dim = Image.composite(dim, Image.new('RGB', (W, H), (0, 0, 96)), mask)
    out.paste(Image.composite(Image.new('RGB', (W, H), (255, 0, 0)), dim, diff), (W * 2, 0))
    out.save(path)


def write_report(path, rows, selfcheck):
    with open(path, 'w', encoding='utf-8') as f:
        f.write('<!doctype html><meta charset="utf-8"><title>R8 regression</title>'
                '<style>body{font:14px sans-serif;margin:16px;background:#fff;color:#111}'
                'img{max-width:100%;image-rendering:pixelated}'
                '.pass{color:#060}.fail{color:#b00}td,th{padding:2px 8px;text-align:left}</style>'
                '<h1>Port vs original (R8)</h1>'
                f'<p>Self-check: {html.escape(selfcheck)}</p>'
                '<p>Each image: original under Wine | port with --original | differences '
                '(red; masked areas tinted blue).</p><table><tr><th>screen<th>result'
                '<th>pixels<th>box<th>notes</tr>')
        for r in rows:
            cls = 'pass' if r['result'] == 'pass' else 'fail'
            f.write(f'<tr><td><a href="#{r["name"]}">{r["name"]}</a><td class={cls}>'
                    f'{r["result"]}<td>{r["px"]}<td>{r["bbox"] or ""}'
                    f'<td>{html.escape(r["notes"])}</tr>')
        f.write('</table>')
        for r in rows:
            f.write(f'<h2 id="{r["name"]}">{r["name"]}</h2><p>{html.escape(r["notes"])}</p>'
                    f'<img src="{r["name"]}.png" alt="{r["name"]}">')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--data', required=True, help='extracted disc folder (with ABC.EXE)')
    ap.add_argument('--port', default=os.path.join(ROOT, 'build', 'abc-sdl'))
    ap.add_argument('--work', default=os.path.join(
        os.environ.get('XDG_CACHE_HOME', os.path.expanduser('~/.cache')), 'abc-sdl', 'regress'))
    ap.add_argument('--screens', default=os.path.join(ROOT, 'tests', 'regress', 'screens.txt'))
    ap.add_argument('--only', help='comma-separated screen names')
    args = ap.parse_args()

    if not os.path.isdir(args.data):
        sys.exit('--data must be the extracted disc folder: Wine runs ABC.EXE from it')
    for tool in ('wine', 'wineserver', 'Xvfb', 'xdotool', 'import'):
        if not shutil.which(tool):
            sys.exit(f'missing tool: {tool}')
    screens, global_masks = parse_screens(args.screens)
    if args.only:
        want = set(args.only.split(','))
        unknown = want - {s.name for s in screens}
        if unknown:
            sys.exit(f'unknown screens: {", ".join(sorted(unknown))}')
        screens = [s for s in screens if s.name in want]

    report = os.path.join(args.work, 'report')
    os.makedirs(report, exist_ok=True)
    orig = Original(args.work, args.data)
    orig.start_x()
    rows = []
    shots = {}
    try:
        with tempfile.TemporaryDirectory() as tmp:
            for scr in screens:
                t0 = time.time()
                a, stable, arrived, forms = orig.run(scr)
                b, scene = port_shot(args.port, args.data, scr,
                                     os.path.join(tmp, scr.name + '.png'), tmp)
                if a is None:
                    a = Image.new('RGB', (W, H))
                shots[scr.name] = (a, b)
                a.save(os.path.join(report, scr.name + '-original.png'))
                b.save(os.path.join(report, scr.name + '-port.png'))
                px, bbox, diff, mask = compare(a, b, global_masks + scr.masks)
                diff_image(a, b, diff, mask, os.path.join(report, scr.name + '.png'))
                notes = [f'port scene {scene}']
                if not arrived:
                    notes.append(f'original not on {scr.form} (windows: {", ".join(forms)})')
                if not stable:
                    notes.append('original picture never settled')
                notes += [f'mask {m[4]}' for m in scr.masks]
                if scr.note:
                    notes.append(scr.note)
                match = arrived and px == 0
                if scr.known:
                    notes.insert(0, ('known difference: ' if not match else
                                     'PASSES although listed as known, update the list: ')
                                 + scr.known)
                    result = 'known' if not match else 'FIXED?'
                else:
                    result = 'pass' if match else 'FAIL'
                ok = result in ('pass', 'known')
                rows.append(dict(name=scr.name, ok=ok, result=result, px=px, bbox=bbox,
                                 notes='; '.join(notes)))
                print(f'{result:6} {scr.name:16} {px:7d} px  '
                      f'{time.time() - t0:4.1f}s  {"; ".join(notes)}', flush=True)

        # Self-check: two different screens must not compare equal.
        selfcheck = 'skipped (needs the "hub" and "letter-a" screens)'
        if 'hub' in shots and 'letter-a' in shots:
            px, _, _, _ = compare(shots['hub'][0], shots['letter-a'][1], global_masks)
            if px == 0:
                sys.exit('self-check failed: a deliberately wrong pair compared equal')
            selfcheck = f'a deliberately wrong pair (hub vs letter-a) differs in {px} px, as it must'
        print(selfcheck)
    finally:
        orig.stop()

    write_report(os.path.join(report, 'index.html'), rows, selfcheck)
    bad = [r['name'] for r in rows if not r['ok']]
    known = sum(1 for r in rows if r['result'] == 'known')
    print(f'{sum(1 for r in rows if r["result"] == "pass")}/{len(rows)} screens match, '
          f'{known} known differences, {len(bad)} failures; report: {report}/index.html')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
