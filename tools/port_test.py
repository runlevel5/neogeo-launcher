#!/usr/bin/env python3
"""Regression runs for the port work (experimental; src/port.c):
  port_test.py <set.zip> <game.so> [--frames N] [--state slot.state] [--mvs] [--no-interpreter DIR]

Runs the game headless with the same scripted input several times and checks:
  1. translated = interpreter      the per-frame RAM/VRAM hashes of both runs are identical
  2. --port-check                  every call of every native routine matches the original code
  3. --untimed, --untimed --port   no logic tick takes longer than the game's own rate
  4. --port-render-limit           (games with a host renderer) same game state, same picture as the video chip
  5. --port-lift                   (if lift.so lies beside the game library) lifted code gives the same game
                                   state and picture in every frame as the translated code
  7. --port-only                   (with lift.so) the lifted code alone, without the translation: same game state
                                   and picture in every frame, and no instruction run by the 68000 interpreter
  8. --no-interpreter DIR          (with lift.so) the launcher built without the 68000 interpreter
                                   (cmake -DNGL_NO_INTERPRETER=ON, in DIR) gives the same as check 7
  6. --port-probe                  (games with constructed inputs) the paths no run reaches: native routine and
                                   original give the same result from inputs made to take them
The launcher is taken from NGL_BIN_DIR or build/. Output files go to a temporary folder.
"""
import argparse, collections, os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(os.environ.get('NGL_BIN_DIR', os.path.join(ROOT, 'build')), 'neogeo-launcher')
# per set: key script up to the game, frame from which the auto player takes over, the RAM byte in which the
# game keeps the vblanks of the last logic tick, and its normal value
GAMES = {
    'mslug3': dict(press=['700:s', '900:s', '1000:a', '1100:s', '1200:a', '1400:a', '1600:a'], autoplay=1800,
                   tick_byte='10541b', tick_normal=2),
    'mslugx': dict(press=['700:s', '900:s', '1000:a', '1100:s', '1200:a', '1400:a', '1600:a'], autoplay=1800,
                   tick_byte='10008a', tick_normal=2, opts=['--aes'], render=True),
}

ap = argparse.ArgumentParser()
ap.add_argument('set'); ap.add_argument('lib'); ap.add_argument('--frames', type=int, default=14000)
ap.add_argument('--state', help='start every run from this save state (the auto player takes over at once)')
ap.add_argument('--mvs', action='store_true', help='arcade mode (a state of the arcade mode needs it)')
ap.add_argument('--no-interpreter', metavar='DIR', help='folder of a launcher built with -DNGL_NO_INTERPRETER=ON')
a = ap.parse_args()
name = os.path.splitext(os.path.basename(a.set))[0]
if name not in GAMES: sys.exit('no test data for ' + name)
g = dict(GAMES[name])
if a.state:
    g['press'] = []; g['autoplay'] = 0
    g['opts'] = [o for o in g.get('opts', []) if o != '--aes']
if a.mvs: g['opts'] = [o for o in g.get('opts', []) if o != '--aes'] + ['--mvs']
tmp = tempfile.mkdtemp(prefix='ngl-port-test-')

ok = True
def result(good, text):
    global ok
    ok &= bool(good)
    print(('PASS  ' if good else 'FAIL  ') + text)

def run(tag, *opts, binary=None):
    cmd = [binary or BIN, a.set, '--no-card', '--headless', str(a.frames)] + g.get('opts', [])
    for p in g['press']: cmd += ['--press', p]
    env = dict(os.environ, NGL_AUTOPLAY=str(g['autoplay']), NGL_HASHLOG=os.path.join(tmp, tag + '.hash'),
               NGL_PICLOG=os.path.join(tmp, tag + '.pic'), **({'NGL_STATE_LOAD': a.state} if a.state else {}),
               NGL_WATCH='%s:%s' % (g['tick_byte'], os.path.join(tmp, tag + '.tick')))
    r = subprocess.run(cmd + list(opts), env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')
    if r.returncode and tag != 'int': result(False, 'run "%s" ended with exit code %d' % (' '.join(opts), r.returncode))
    return r.stdout

def slowed(tag):
    v = [int(l.split()[1]) for l in open(os.path.join(tmp, tag + '.tick'))][g['autoplay']:]
    return 100.0 * sum(1 for x in v if x > g['tick_normal']) / max(1, len(v)), max(v)

run('rec', '--recomp', a.lib)
run('int', '--interpreter')
same = open(os.path.join(tmp, 'rec.hash')).read() == open(os.path.join(tmp, 'int.hash')).read()
result(same, 'translated and interpreter runs are identical over %d frames' % a.frames)
s, m = slowed('rec')
print('      timed: %.2f %% of the frames in slowed ticks, longest tick %d vblanks' % (s, m))

out = run('chk', '--recomp', a.lib, '--port-check')
rows = [l for l in out.splitlines() if l.startswith('port:') and 'calls' in l]
calls = mism = unch = 0
for l in rows:
    w = l.replace(',', '').split()
    calls += int(w[w.index('calls') - 1]); mism += int(w[w.index('mismatches') - 1]); unch += int(w[w.index('unchecked') - 1])
if rows: result(mism == 0, '--port-check: %d native routine(s), %d calls, %d mismatches, %d unchecked' % (len(rows), calls, mism, unch))
else: print('      --port-check: no native routines for this game yet')
for l in out.splitlines():
    if 'MISMATCH' in l or l.startswith('   ') or 'first use' in l or 'did not return' in l or 'state:' in l: print('      ' + l)

for tag, opts in (('unt', ['--untimed']), ('unp', ['--untimed', '--port'])):
    out = run(tag, '--recomp', a.lib, *opts)
    s, m = slowed(tag)
    result(s < 0.1, '%s: %.2f %% of the frames in slowed ticks, longest tick %d vblanks' % (' '.join(opts), s, m))
    for l in out.splitlines():
        if l.startswith('untimed:') or 'first use' in l or 'state:' in l: print('      ' + l)
if g.get('render'):
    # host renderer: same game state, and (with the chip's sprite limit) the same picture as the video chip
    run('rnd', '--recomp', a.lib, '--untimed', '--port-render-limit')
    pa = open(os.path.join(tmp, 'unp.pic')).read().split('\n'); pb = open(os.path.join(tmp, 'rnd.pic')).read().split('\n')
    diff = sum(1 for x, y in zip(pa, pb) if x != y)
    same = open(os.path.join(tmp, 'unp.hash')).read() == open(os.path.join(tmp, 'rnd.hash')).read()
    result(same, '--port-render-limit: game state identical to --untimed --port')
    result(diff * 200 < len(pa), '--port-render-limit: picture differs from the video chip in %d of %d frames' % (diff, len(pa) - 1))
lift = os.path.join(os.path.dirname(os.path.abspath(a.lib)), 'lift.so')
if os.path.exists(lift):
    # lifted code (tools/port_lift.py): same game state and picture in every frame as the translated code
    # with the same native routines, both with the exact work phase
    run('exa', '--recomp', a.lib, '--untimed-exact', '--port')
    out = run('lif', '--recomp', a.lib, '--port-lift', lift)
    for ext, what in (('hash', 'game state'), ('pic', 'picture')):
        pa = open(os.path.join(tmp, 'exa.' + ext)).read().split('\n'); pb = open(os.path.join(tmp, 'lif.' + ext)).read().split('\n')
        diff = sum(1 for x, y in zip(pa, pb) if x != y) + abs(len(pa) - len(pb))
        result(diff == 0, '--port-lift: %s differs from --untimed-exact --port in %d of %d frames' % (what, diff, len(pa) - 1))
    for l in out.splitlines():
        if 'lifted' in l or l.startswith('untimed:'): print('      ' + l)
    # the lifted code alone, loaded in place of the translation
    cmd_lib, a.lib = a.lib, None
    out = run('onl', '--port-only', lift)
    a.lib = cmd_lib
    for ext, what in (('hash', 'game state'), ('pic', 'picture')):
        pa = open(os.path.join(tmp, 'exa.' + ext)).read().split('\n'); pb = open(os.path.join(tmp, 'onl.' + ext)).read().split('\n')
        diff = sum(1 for x, y in zip(pa, pb) if x != y) + abs(len(pa) - len(pb))
        result(diff == 0, '--port-only: %s differs from --untimed-exact --port in %d of %d frames' % (what, diff, len(pa) - 1))
    n = [l for l in out.splitlines() if 'run by the 68000 interpreter' in l]
    result(n and ' 0 instruction(s)' in n[0], '--port-only: ' + (n[0].split('loaded: ')[-1] if n else 'no count of interpreted instructions'))
    if a.no_interpreter:
        out = run('noi', '--port-only', lift, binary=os.path.join(a.no_interpreter, 'neogeo-launcher'))
        for ext, what in (('hash', 'game state'), ('pic', 'picture')):
            pa = open(os.path.join(tmp, 'onl.' + ext)).read().split('\n'); pb = open(os.path.join(tmp, 'noi.' + ext)).read().split('\n')
            diff = sum(1 for x, y in zip(pa, pb) if x != y) + abs(len(pa) - len(pb))
            result(diff == 0, 'without the interpreter: %s differs from --port-only in %d of %d frames' % (what, diff, len(pa) - 1))
        n = [l for l in out.splitlines() if 'run by the 68000 interpreter' in l]
        result(n and ' 0 instruction(s)' in n[0], 'without the interpreter: ' + (n[0].split('loaded: ')[-1].replace('run by the 68000 interpreter', 'it would have needed') if n else 'no count'))
out = run('prb', '--recomp', a.lib, '--port-probe')
tot = [l for l in out.splitlines() if l.startswith('port: constructed inputs:')]
if tot:
    w = tot[0].replace(',', '').split()
    paths = [l for l in out.splitlines() if l.startswith('port: probe ')]
    result(int(w[w.index('mismatches') - 1]) == 0, '--port-probe: %s constructed inputs compared, %s mismatches, %s not comparable; %d marked path(s) reached'
           % (w[w.index('compared') - 1], w[w.index('mismatches') - 1], w[w.index('not') - 1], len(paths)))
    for l in out.splitlines():
        if 'MISMATCH' in l or l.startswith('   ') or 'given up' in l: print('      ' + l)
print('files in ' + tmp)
sys.exit(0 if ok else 1)
