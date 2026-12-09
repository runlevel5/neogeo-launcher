# Metal Slug 3: port map

Working notes for the experimental source port (`src/port.c`, `src/port_mslug3.c`). Set `mslug3` (NGH 256);
all addresses are 68000 addresses in the decrypted P-ROM, whose first MiB has the hash `cf85be5b`
(`recomp_hash`). Everything here was measured with the launcher's own tools; what is marked *guess* has not
been traced.

## How to reproduce

- Translate: `NGL_BIN_DIR=build python3 tools/recomp_ngcd.py mslug3.zip --work WORK`
- Regression runs: `python3 tools/port_test.py mslug3.zip WORK/game.so`
- Cycle profile (interpreter): `NGL_PCPROF=file@from-to`, map: `python3 tools/port_map.py WORK --prof file`
- Watch a RAM byte per frame: `NGL_WATCH=addr:file`; scripted play: `--press`, `NGL_AUTOPLAY=frame`
- Options: `--untimed`, `--port`, `--port-check` (translated game only for the last two)

The standard test run is 14,000 frames: a key script to mission 1, then the auto player until the game is over,
then the attract mode (title, demos of four scenes, ranking).

## Program structure

| Address | What | Evidence |
|---|---|---|
| `$C00402` | reset vector: the BIOS (HLE in the launcher) | vector `$04` |
| `$0027CE` | USER entry, `$0029C8` PLAYER_START | header jumps at `$122`, `$128` |
| `$002654` | vblank interrupt handler (vector `$64`) | runs exactly once per frame in the profile |
| `$0026D8` | timer interrupt handler (vector `$68`) | never ran in the test run: no raster effects there |
| `$005CDC` | main loop: wait for 2 vblanks, then one logic tick from `$005CFA` | idle address; patching the `2` to `1` doubles the speed |
| `$005D34` | main loop variant that waits for 1 vblank | *guess*: screens that run at 60 Hz |
| `$003C26`, `$002ABC` | called at the start of every tick | call counts equal the tick count |
| `$00A2E6`, `$01483E`, `$014D58` | called once per tick | call counts equal the tick count |
| `$014D6C` | waits until the vblank handler has emptied a buffer | idle address once the main wait is patched |
| `$00131C` | sound command with handshake over `$320000` | disassembly; times out after `$8000` rounds |
| `$007682` | clears the video RAM, several frames of work | disassembly |
| `$100984` | routine in work RAM that waits for the vblank handler | disassembly of a RAM dump |

The game runs its logic at 30 ticks per second on a 59.19/59.60 Hz screen. In between, the vblank handler
only updates about 25 sprite Y words. No code in the bank window `$200000`-`$2FFFFF` ran in the test run; the
translator's bank modules have not been examined (*guess*: mostly data, and code of later missions).

## Variables (A5 = `$108000`)

| Address | A5 offset | What |
|---|---|---|
| `$105418` | `-$2BE8` | vblank counter, cleared at the start of a tick |
| `$10541B` | `-$2BE5` | vblanks the last tick took: 2 normally, 3 or more is slowdown |
| `$105419` | `-$2BE7` | load figure from the line counter `$3C0006` at the end of a tick |
| `$109BCA`, `$109BCC` | `$1BCA`, `$1BCC` | read and write position of the buffer the vblank handler empties |
| `$10800E` | `$000E` (long) | pointer the vblank handler calls |
| `$10E8E0`, `$10E8E3`, `$10E8EE` | `$68E0`... | limit, flag and status word of the ground probe |
| `$10A0A0`, `$10C120` | | two objects the ground probe treats specially (*guess*: players 1 and 2) |
| `$10FD80`, `$10FDAE` | | BIOS variables (system mode, user request) |

## Slowdown

Share of frames that belong to a tick of more than 2 vblanks, frames 1,800-14,000 of the test run:

| Mode | Slowed frames | Longest tick |
|---|---|---|
| as on the hardware | 8.9 % | 12 vblanks |
| CPU speed 150 % | 0.9 % | 8 |
| CPU speed 200 % | 0.1 % | 5 |
| CPU speed 300 % | 0.0 % | 3 |
| `--untimed` | 0.02 % | 3 |
| `--untimed --port` | 0.00 % | 2 |

The worst scene is the forest demo (frames 10,200-10,800): 63 % slowed frames, about 21.8 ticks per second.

## Routines by work

From `tools/port_map.py`. "Work" is the share of the 68000 cycles outside the wait loops, for the whole test
run and for the forest scene. Routines are split at direct call targets and after returns, so a routine that
is only reached through pointers can still contain several (`$00DDC0` is such a block: object code behind jump
tables, not split yet).

Routines found in the first MiB: 4418 (from 207730 listed instructions; 4633 indirect calls not followed).
Routines executed in the profiles: 1002.
Profile whole-run: 0.0% of the work outside these routines (bank window, RAM).
Profile forest-scene: 0.0% of the work outside these routines (bank window, RAM).

| Routine | Name | Instr. | Callers | Calls | Work whole-run | Work forest-scene |
|---|---|---|---|---|---|---|
| `$00DDC0` |  | 11095 | 0 | 35426 | 15.7 % | 13.1 % |
| `$00A2E6` |  | 1715 | 3 | 5848 | 7.0 % | 3.7 % |
| `$01DF06` |  | 174 | 16 | 58145 | 5.0 % | 7.1 % |
| `$01B7F4` |  | 175 | 18 | 88020 | 4.1 % | 4.6 % |
| `$01B9DE` |  | 90 | 2 | 98631 | 3.9 % | 4.4 % |
| `$01485A` |  | 600 | 0 | 5848 | 3.9 % | 3.3 % |
| `$01BCEC` | ground_probe | 39 | 14 | 234954 | 3.6 % | 7.0 % |
| `$005534` |  | 40 | 6 | 144620 | 3.0 % | 2.7 % |
| `$0055B4` |  | 27 | 41 | 243185 | 2.8 % | 3.8 % |
| `$00DCB0` |  | 54 | 7 | 94967 | 2.5 % | 2.8 % |
| `$00935C` |  | 539 | 1 | 7705 | 1.7 % | 0.0 % |
| `$01DD6A` |  | 61 | 1 | 68751 | 1.5 % | 3.4 % |
| `$01D8A0` |  | 244 | 1 | 68884 | 1.5 % | 4.7 % |
| `$017DF4` |  | 441 | 4 | 47212 | 1.5 % | 0.8 % |
| `$0041F4` |  | 15 | 3 | 206578 | 1.4 % | 0.9 % |
| `$018204` | height_lookup_player | 11 | 1 | 227004 | 1.4 % | 2.7 % |
| `$014E9C` |  | 145 | 1 | 11803 | 1.3 % | 1.4 % |
| `$01B0EC` |  | 157 | 276 | 22537 | 1.3 % | 0.7 % |
| `$01EAA8` |  | 42 | 1 | 54049 | 1.3 % | 1.4 % |
| `$014D58` |  | 104 | 1 | 5848 | 1.3 % | 1.3 % |
| `$01DEDC` |  | 13 | 7 | 130933 | 1.2 % | 1.4 % |
| `$01A9E8` |  | 600 | 356 | 15947 | 1.2 % | 1.1 % |
| `$01E196` |  | 96 | 2 | 43434 | 1.2 % | 0.0 % |
| `$01E59E` |  | 143 | 34 | 3326 | 1.1 % | 1.6 % |
| `$01DB5C` |  | 181 | 1 | 64899 | 0.9 % | 2.0 % |
| `$01E7EC` |  | 27 | 1 | 52023 | 0.9 % | 1.0 % |
| `$0179AE` |  | 234 | 12 | 2779 | 0.7 % | 0.5 % |
| `$005A12` |  | 8 | 0 | 3 | 0.7 % | 0.5 % |
| `$01E740` |  | 39 | 0 | 62092 | 0.7 % | 0.8 % |
| `$02CE3E` |  | 108 | 0 | 0 | 0.6 % | 0.9 % |

These 30 routines: 75.1 % of the work in whole-run.

## Native routines so far

| Address | Name | Checked |
|---|---|---|
| `$01BCEC` | `ground_probe` | 236,009 calls in the test run, no mismatch |

## Open points

- Split `$00DDC0` and the other blocks behind jump tables (follow `jsr (a0)` targets at run time).
- What the bank modules contain, and which missions execute code there.
- Whether any scene uses the timer interrupt (`$0026D8`).
- The test run only covers the start of mission 1 and the attract demos.
