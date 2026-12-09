#!/usr/bin/env python3
"""Map of a translated cartridge game for port work (stays local, like everything derived from the game).

  port_map.py <recomp work dir> [--prof FILE ...] [--top N] [--names FILE]

Reads the instruction listing the translator leaves as comments in <work>/gen/m0 (the first MiB of the P-ROM)
and builds the routines from it: a routine starts at every target of a direct jsr/bsr, at the interrupt vectors
and the cartridge header's entries, and after an rts/rte/jmp that no earlier branch leads past (routines reached
only through pointers). Each --prof FILE is a cycle profile of the interpreter
(NGL_PCPROF=FILE@from-to); the table then shows every routine's share of the 68000 work in it, without the
instructions of the wait loops (--idle, default the main wait loop of the profile's hottest pair).
--names FILE: lines "hexaddr name" for routines that have been identified.
Output: Markdown tables on stdout.
"""
import argparse, bisect, glob, os, re, struct, sys

ap = argparse.ArgumentParser()
ap.add_argument('work'); ap.add_argument('--prof', action='append', default=[])
ap.add_argument('--top', type=int, default=40); ap.add_argument('--names')
ap.add_argument('--idle', default='', help='hex addresses of wait loop instructions, comma separated')
a = ap.parse_args()

ins = {}                                         # addr -> (mnemonic, operands)
rx = re.compile(r'^L_([0-9A-F]{6}): /\* [0-9A-F]{6}: (\S+)\s*(.*?) \*/')
for f in glob.glob(os.path.join(a.work, 'gen', 'm0', '*.c')):
    for l in open(f, errors='replace'):
        m = rx.match(l)
        if m: ins[int(m.group(1), 16)] = (m.group(2), m.group(3))
if not ins: sys.exit('no listing in %s/gen/m0' % a.work)

prom = None
for f in glob.glob(os.path.join(a.work, 'prg', 'PROM@*.bin')): prom = open(f, 'rb').read()
starts, callers, indirect = {}, {}, 0
def add(t, why):
    if t in ins: starts.setdefault(t, why)
if prom:
    for v, why in ((0x64, 'vector $64'), (0x68, 'vector $68'), (0x6C, 'vector $6C')):
        add(struct.unpack('>I', prom[v:v + 4])[0] & 0xFFFFFF, why)
    for h in (0x122, 0x128, 0x12E, 0x134):       # header: jmp USER / PLAYER_START / DEMO_END / COIN_SOUND
        if prom[h:h + 2] == b'\x4e\xf9': add(struct.unpack('>I', prom[h + 2:h + 6])[0] & 0xFFFFFF, 'header $%X' % h)
for ad, (mn, op) in ins.items():
    if mn in ('jsr', 'bsr'):
        m = re.match(r'^\$([0-9a-fA-F]+)(\.[lw])?$', op)
        if m:
            t = int(m.group(1), 16)
            add(t, 'call'); callers.setdefault(t, set()).add(ad)
        else: indirect += 1

# Routines that are only reached indirectly (jsr (a0), jump tables) have no direct caller: the instruction after
# an rts/rte/jmp also starts a routine, unless a branch from before it leads past it (then the routine goes on).
addrs = sorted(ins)
br = re.compile(r'^(b[a-z]{2}|bra|db[a-z]{1,2})$')
fwd = []                                         # (from, to) of forward branches
for ad in addrs:
    mn, op = ins[ad]
    if br.match(mn) and mn != 'bsr':
        m = re.search(r'\$([0-9a-fA-F]+)$', op)
        if m and int(m.group(1), 16) > ad: fwd.append((ad, int(m.group(1), 16)))
fwd.sort()
reach = 0; fi = 0; cur = None
for i, ad in enumerate(addrs):
    if ad in starts or cur is None or (i and ad - addrs[i - 1] > 16): cur = ad; reach = 0
    while fi < len(fwd) and fwd[fi][0] <= ad:
        if fwd[fi][0] >= cur: reach = max(reach, fwd[fi][1])
        fi += 1
    mn = ins[ad][0]
    if mn in ('rts', 'rte', 'jmp') and reach <= ad and i + 1 < len(addrs):
        nxt = addrs[i + 1]
        if nxt - ad <= 8: starts.setdefault(nxt, 'after ' + mn); cur = nxt; reach = 0
order = sorted(starts)
def routine(pc):
    i = bisect.bisect_right(order, pc) - 1
    return order[i] if i >= 0 else None

names = {}
if a.names:
    for l in open(a.names):
        p = l.split(None, 1)
        if len(p) == 2 and not l.startswith('#'): names[int(p[0], 16)] = p[1].strip()

idle = set(int(x, 16) for x in a.idle.split(',') if x)
profs = []
for pf in a.prof:
    cyc, cnt, tot = {}, {}, 0
    for l in open(pf):
        ad, c, n = l.split(); ad = int(ad, 16); c = int(c)
        if ad in idle: continue
        tot += c
        r = routine(ad) if ad < 0x100000 else -1          # -1: bank window / RAM
        cyc[r] = cyc.get(r, 0) + c
        if ad == r: cnt[r] = int(n)
    profs.append((os.path.basename(pf), cyc, cnt, tot))

size = {}
for ad in ins:
    r = routine(ad)
    if r is not None: size[r] = size.get(r, 0) + 1
callees = {}
for t, cs in callers.items():
    for c in cs:
        r = routine(c)
        if r is not None: callees.setdefault(r, set()).add(t)

print('Routines found in the first MiB: %d (from %d listed instructions; %d indirect calls not followed).' %
      (len(order), len(ins), indirect))
if profs:
    ex = set(r for _, cyc, _, _ in profs for r in cyc if r not in (None, -1))
    print('Routines executed in the profiles: %d.' % len(ex))
    for nm, cyc, _, tot in profs:
        out = cyc.get(-1, 0) + cyc.get(None, 0)
        print('Profile %s: %.1f%% of the work outside these routines (bank window, RAM).' % (nm, 100.0 * out / tot if tot else 0))
    print()
    key = profs[0]
    print('| Routine | Name | Instr. | Callers | Calls | ' + ' | '.join('Work %s' % p[0] for p in profs) + ' |')
    print('|---|---|---|---|---|' + '---|' * len(profs))
    top = sorted((r for r in key[1] if r not in (None, -1)), key=lambda r: -key[1][r])[:a.top]
    for r in top:
        print('| `$%06X` | %s | %d | %d | %d | %s |' % (r, names.get(r, ''), size.get(r, 0), len(callers.get(r, ())), key[2].get(r, 0),
              ' | '.join('%.1f %%' % (100.0 * p[1].get(r, 0) / p[3]) for p in profs)))
    acc = sum(key[1][r] for r in top)
    print('\nThese %d routines: %.1f %% of the work in %s.' % (len(top), 100.0 * acc / key[3], key[0]))
