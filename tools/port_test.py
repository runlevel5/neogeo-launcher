#!/usr/bin/env python3
"""Regression runs for the port work (experimental; src/port.c): port_test.py <set.zip> <game.so> [--frames N]

Runs the game headless with the same scripted input several times and checks:
  1. translated = interpreter      the per-frame RAM/VRAM hashes of both runs are identical
  2. --port-check                  every call of every native routine matches the original code
  3. --untimed, --untimed --port   no logic tick takes longer than the game's own rate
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
                   tick_byte='10008a', tick_normal=2, opts=['--aes']),
}

ap = argparse.ArgumentParser()
ap.add_argument('set'); ap.add_argument('lib'); ap.add_argument('--frames', type=int, default=14000)
a = ap.parse_args()
name = os.path.splitext(os.path.basename(a.set))[0]
if name not in GAMES: sys.exit('no test data for ' + name)
g = GAMES[name]
tmp = tempfile.mkdtemp(prefix='ngl-port-test-')

def run(tag, *opts):
    cmd = [BIN, a.set, '--no-card', '--headless', str(a.frames)] + g.get('opts', [])
    for p in g['press']: cmd += ['--press', p]
    env = dict(os.environ, NGL_AUTOPLAY=str(g['autoplay']), NGL_HASHLOG=os.path.join(tmp, tag + '.hash'),
               NGL_WATCH='%s:%s' % (g['tick_byte'], os.path.join(tmp, tag + '.tick')))
    r = subprocess.run(cmd + list(opts), env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return r.stdout

def slowed(tag):
    v = [int(l.split()[1]) for l in open(os.path.join(tmp, tag + '.tick'))][g['autoplay']:]
    return 100.0 * sum(1 for x in v if x > g['tick_normal']) / max(1, len(v)), max(v)

ok = True
def result(good, text):
    global ok
    ok &= bool(good)
    print(('PASS  ' if good else 'FAIL  ') + text)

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
    if 'MISMATCH' in l or l.startswith('   '): print('      ' + l)

for tag, opts in (('unt', ['--untimed']), ('unp', ['--untimed', '--port'])):
    out = run(tag, '--recomp', a.lib, *opts)
    s, m = slowed(tag)
    result(s < 0.1, '%s: %.2f %% of the frames in slowed ticks, longest tick %d vblanks' % (' '.join(opts), s, m))
    for l in out.splitlines():
        if l.startswith('untimed:'): print('      ' + l)
print('files in ' + tmp)
sys.exit(0 if ok else 1)
