# Metal Slug X: port map

Working notes for the experimental port data in `src/port_mslugx.c`. Set `mslugx` (NGH 250); addresses are
68000 addresses in the P-ROM after the launcher's protection patch, whose first MiB has the hash `ec135ed9`.
Tools and the test run are the same as for Metal Slug 3 (`mslug3.md`); the test run uses `--aes`.

## Program structure

| Address | What | Evidence |
|---|---|---|
| `$0022AC` | vblank interrupt handler | vector `$64` |
| `$002322` | timer interrupt handler | vector `$68`; not checked whether it runs |
| `$0039B0` | main loop: stirs the random number at `$700C(A5)` until the vblank handler sets bit 7 of `-$7F75(A5)`, then one logic tick from `$003A42` | idle addresses `$39B0`, `$39B6`, `$3A38`, `$3A3E` |
| `$001B4C`, `$001B8C` | sound commands with handshake over `$320000`, with a time limit | disassembly |
| `$003BB0` | sends data bit by bit through `(A4)`, several frames of work | disassembly; untimed mode falls back to the clock there |
| `$10091C` | routine in work RAM that waits for the vblank handler | disassembly of a RAM dump |

Same structure as Metal Slug 3: 30 logic ticks per second, counted in vblanks.

## Variables (A5 = `$108000`)

| Address | A5 offset | What |
|---|---|---|
| `$10F009` | `$7009` | vblank counter, cleared at the start of a tick |
| `$10008A` | `-$7F76` | vblanks the last tick took: 2 normally, 3 or more is slowdown |
| `$10008B` | `-$7F75` | bit 7: the vblank handler asks for the next tick |
| `$10F00C`, `$10F00A` | `$700C`, `$700A` | random number state, stirred while waiting |

## Slowdown

Share of frames that belong to a tick of more than 2 vblanks, frames 1,800-14,000 of the test run:

| Mode | Slowed frames | Longest tick |
|---|---|---|
| as on the hardware | 21.4 % | 10 vblanks |
| `--untimed` | 0.00 % | 2 |

## Routines by work

From `tools/port_map.py`; "Work" is the share of the 68000 cycles outside the main wait loop, for the whole
test run and for its heaviest stretch (frames 9,800-10,800). `$00A086` is object code behind jump tables, not
split yet; `$0038EC` contains the work the main loop does while it waits.

Routines found in the first MiB: 4809 (from 200319 listed instructions; 4580 indirect calls not followed).
Routines executed in the profiles: 908.
Profile whole-run: 0.0% of the work outside these routines (bank window, RAM).
Profile heavy-scene: 0.0% of the work outside these routines (bank window, RAM).

| Routine | Name | Instr. | Callers | Calls | Work whole-run | Work heavy-scene |
|---|---|---|---|---|---|---|
| `$00A086` |  | 10918 | 0 | 33250 | 15.8 % | 15.8 % |
| `$00698C` |  | 1793 | 3 | 5592 | 7.2 % | 4.3 % |
| `$0113EA` |  | 1120 | 0 | 5479 | 6.2 % | 4.8 % |
| `$0038EC` |  | 148 | 0 | 4 | 6.0 % | 2.7 % |
| `$013968` |  | 191 | 11 | 44358 | 4.2 % | 6.8 % |
| `$012938` | ground_probe (native) | 62 | 18 | 194046 | 3.5 % | 5.4 % |
| `$01ABCC` | obj_world_pos (native) | 35 | 6 | 171075 | 3.4 % | 4.0 % |
| `$004364` |  | 59 | 2 | 129805 | 3.3 % | 3.3 % |
| `$00427E` |  | 78 | 2 | 111099 | 3.2 % | 3.1 % |
| `$0059FE` |  | 536 | 1 | 9737 | 2.3 % | 0.0 % |
| `$0140C4` |  | 135 | 37 | 3397 | 2.1 % | 3.3 % |
| `$01382A` |  | 41 | 10 | 134086 | 1.9 % | 2.5 % |
| `$00A03E` |  | 22 | 4 | 111809 | 1.9 % | 1.9 % |
| `$013214` |  | 250 | 1 | 67637 | 1.5 % | 2.4 % |
| `$004C24` |  | 136 | 355 | 20550 | 1.5 % | 0.9 % |
| `$011E60` |  | 125 | 1 | 5592 | 1.4 % | 1.4 % |
| `$011CFE` |  | 98 | 1 | 5592 | 1.4 % | 1.4 % |
| `$0C79FE` | terrain_cell (native) | 12 | 1 | 186507 | 1.2 % | 2.0 % |
| `$01AC4C` | obj_distance (native) | 23 | 18 | 98682 | 1.2 % | 1.8 % |
| `$013776` |  | 53 | 1 | 50516 | 1.1 % | 1.6 % |
| `$03CF9A` |  | 13 | 3 | 144129 | 1.1 % | 0.6 % |
| `$01448C` |  | 53 | 2 | 32502 | 1.0 % | 1.2 % |
| `$0049E8` |  | 159 | 298 | 14023 | 1.0 % | 1.7 % |
| `$0A83CA` |  | 93 | 0 | 0 | 0.9 % | 0.0 % |
| `$0C75EE` |  | 406 | 4 | 22368 | 0.8 % | 0.6 % |
| `$01351A` |  | 198 | 1 | 33807 | 0.7 % | 1.4 % |
| `$008512` |  | 1400 | 1 | 12140 | 0.7 % | 0.3 % |
| `$004234` |  | 11 | 0 | 4 | 0.7 % | 0.7 % |
| `$019E40` |  | 18 | 2 | 4167 | 0.6 % | 0.7 % |
| `$0C6F9E` |  | 32 | 8 | 16712 | 0.6 % | 0.4 % |

These 30 routines: 78.3 % of the work in whole-run.

## Native routines so far

All four matched the original on every call of the test run (`--port-check`). `terrain_cell` is only called
from `ground_probe` there, so it is checked through it.

| Address | Name | Calls checked | What it does |
|---|---|---|---|
| `$0C79FE` | `terrain_cell` | 186,898 (through `ground_probe`) | byte of the terrain map for a pixel position |
| `$012938` | `ground_probe` | 194,437 | slope class of the ground under an object |
| `$01ABCC` | `obj_world_pos` | 176,750 | object position plus the position of the object it is attached to |
| `$01AC4C` | `obj_distance` | 99,073 | offset and extent between two objects |

Together about 9 % of the work in the whole run and 13 % in the heaviest stretch.

Object layout seen so far (16.16 fixed point): `$00/$04` own position, `$10` parent object, `$14/$18` world
position, `$1C/$20` world position of the previous frame, `$24` frame stamp, `$25` carry flags. The two objects
at `$10C72E` and `$10D7B6` use the terrain map (*guess*: players 1 and 2).

## Open points

- Next candidates by work: `$004364`, `$00427E`, `$01382A`, `$00A03E`, `$013968`, then splitting `$00A086`.
- The main wait loop stirs the random number, so untimed mode draws other random numbers than the hardware.
- The test run only covers the start of mission 1 and the attract demos.
