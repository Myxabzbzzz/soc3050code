# Lunar Lander — final project on the lesson 19 template

**Track A (game).** Target: ST Nucleo-C031C6 (STM32C031C6, Cortex-M0+ at
48 MHz) on the app board, in Wokwi. Built from `19_Final_Project`: the
platform (`Main.c`, `shell.c`, `health.c`, `wdog.c`, `prof.c`) is the
template's, with two changes in `Main.c`; the game is `app.c`; one function
was added to `_lib/oled.c`.

Report, slide and design documents: [`docs/`](docs/) — `report.pdf` is the
one handed in.

## What it is

The template's demo, *steer*, moves a ball with the stick. Here the ball
becomes a lander: the same Q8 fixed-point physics plus **gravity**, a **main
engine**, **side jets** and a **fuel tank**. Touch the flat pad slowly enough
and you score; touch the rocks, or the pad too fast, and you crash. Every
level brings new terrain and a narrower pad (24 px down to 12).

| Control | Does |
|---|---|
| stick up | main engine (nothing pushes down) |
| stick left / right | side jets |
| knob | gravity 2..6 Q8 px/step² — the difficulty |
| A | start / try again |
| B | back to the title (best score kept) |
| SEL (stick press) | autopilot on / off |

Station keys: arrows = stick, `a`, `b`, `s` = SEL, `1`-`5` = knob.

## What was upgraded in the template, and why

1. **steer → lander.** Physics in three lines a step:
   `vy += g - thrust`, `vx += side`, `x += vx; y += vy` (all Q8, no floats).
   A landing counts when every foot is on the pad, falling ≤ `LAND_VY`
   (64 Q8 = 12.5 px/s) and drifting ≤ `LAND_VX` (48 Q8 = 9.4 px/s).
2. **Frame cost — Lab Part 5 of the template.** The template's display task
   cleared the screen and redrew it every frame: 1088 bytes on I²C even when
   nothing moved — about 106 ms in Wokwi's I²C, longer than the 50 ms frame.
   - `Main.c` no longer calls `oled_clear()`; `app_draw()` repaints
     everything only when the scene changes, and otherwise erases the lander
     where it was, mends the ground under it and draws it where it is. The
     HUD is rewritten at most every 4th frame (5 Hz), and only when its text
     changes. A flying frame costs **165 bytes on average**, a still frame **0**.
   - **A page budget.** The display task sends at most 2 changed pages a
     frame (`oled_flush_max(2)`, new in `_lib/oled.c`). A new scene (8 pages)
     goes out as a wipe over 4–5 frames instead of one frame that overruns
     its period. Display deadlines missed in Wokwi dropped from 116 to 30.
3. **The template's PD bot → an autopilot inside the game.** SEL hands the
   stick to it: hold height until over the pad, then descend slower the
   nearer the ground, with hover thrust (g) as feed-forward. The same code
   runs on the board and in the host test.

## Requirements and results

| # | Requirement | Limit | Measured | Method | Pass |
|---|---|---|---|---|---|
| R1 | I²C bytes per flying frame, mean | ≤ 450 B | **165 B** (template 1088) | host test [8] | yes |
| R2 | I²C bytes, worst frame, new scenes too | ≤ 544 B (4 pages) | **272 B** (2 pages) | host test [8] | yes |
| R3 | Bytes for a still frame (on the pad) | 0 | **0** over 324 frames | host test [8] | yes |
| R4 | Autopilot landings, 4 gravities × 25 | ≥ 95 / 100 | **100 / 100** host, up to level 25; **8 / 8** in 62 s of Wokwi | host test [7], Wokwi | yes |
| R5 | Landing rule exact at its limits | 64 lands, 65 crashes | **as specified** | host test [3] | yes |
| R6 | 1 h of random input: state out of range | 0 | **0** of 180 000 steps | host test [5] | yes |
| R7 | Display deadlines missed (`over`) | 0 | **30 of 1242 (2.4 %) in Wokwi** (116 before the page budget); silicon estimate 0 | `stats` | **no** (Wokwi) |
| R8 | Stacks after 60 s of play | ≤ 75 % | **max 65 %** (display 146/224 words) | `stats` | yes |
| R9 | Watchdog fed during play | no starved check | **256 feeds, 0 starved** | `health` | yes |
| R10 | A new scene fully on the screen | ≤ 300 ms | **250 ms** (5 frames) | host test [8] | yes |

### Measured in Wokwi (wokwi-cli 0.29.1, 2026-12-02)

62 s of autopilot play, then `stats` (full log: `docs/logs/`):

```
task     pri  cpu%   stack used/size   period  runs  resp avg/max us  late  over
input      5   0.0    32/160   words   10 ms  6213    231/290       0 ms    0
app        4   0.0    46/256   words   20 ms  3107    657/20460     0 ms    1
telem      3   3.2   170/288   words  100 ms   621   3170/5695      0 ms    0
display    2  37.9   146/224   words   50 ms  1242  19139/64328    13 ms   30
health     1   0.0    48/256   words
shell      1   0.0   156/320   words
idle       0  58.6    16/64    words
switches 86893, i2c errors 0, oled 151704 bytes in 1244 flushes, uart tx waits 1584, rx dropped 0
watchdog fed 256 times, 0 checks starved, missing now 0x00
```

Against the template's steer, same simulator:

| | template (steer) | Lunar Lander |
|---|---|---|
| idle, `$SYS` | **0 %** | 95 % on the title, 59 % mean in flight (min 31 %) |
| OLED traffic | 7.7 kB/s | 2.4 kB/s, 0 when still |
| watchdog feeds | **0** — health never runs | 4 per second |
| `stats` typed after 30 s | **no answer** — the shell never runs | answers |

Wokwi's I²C costs ~0.1 ms of CPU a byte (I2C1 is set to 400 kHz, which on
silicon is 22.5 µs a byte). The display's mean response, 19.1 ms, is its
122-byte mean frame plus pre-emption by input, app and telem. The 30 missed
deadlines are frames whose response reached up to 64 ms; a 2-page frame
alone is ~29 ms there. On silicon the same 2 pages take ~6.5 ms.

## Build, test, run

```
build.bat            # Windows;  macOS: tools/macos/build.sh projects2026_arm/19_Project_Elibaev
host\run.bat         # Windows;  macOS/Linux: sh host/run.sh   -> 26 checks, 0 failed
simulate.bat         # or in VS Code: Wokwi: Start Simulator, pick this folder's wokwi.toml
uv run tools/station/station.py      # from the repository root: OLED large + the lander view
```

Build (Arm GNU Toolchain 15.3, macOS): **FLASH 20 268 B / 32 KB (62 %),
RAM 10 824 B / 12 KB (88 %), zero warnings** — 1.4 KB of RAM headroom.

Station view: `tools/station/views/l19_elibaev.py`, frames `$LDR` and `$SYS`.

`$LDR,<ms>,<x px>,<y px>,<vx Q8>,<vy Q8>,<fuel %>,<state>,<level>,<score>,<auto>`
at 10 Hz; `$SYS` as in the template. State: 0 title, 1 flying, 2 landed,
3 crashed.

## Faults

| Fault | Defined behaviour | Seen in Wokwi |
|---|---|---|
| `hang display` (a task stops) | health stops feeding; IWDG resets ≤ 1000 ms on silicon; software reset after 1500 ms where there is no IWDG | `missing: display`, then `NVIC_SystemReset()`, banner again — **the demo fault** |
| `spin app` (a runaway at priority 4) | everything below app starves, health too; only the IWDG can reset | `$LDR` stops, nothing more: Wokwi has no IWDG, so it stays frozen (silicon: reset ≤ 1000 ms, not verified) |
| no OLED on the bus | banner says `no ACK at 0x3C`; the game, telemetry and shell run on | 2 autopilot landings in 9 s, `oled 0 bytes`, 0 `over` |
| empty tank | engine and jets do nothing; the lander falls | host test [4] |

## Not verified

- Anything on real silicon: R7 there is an estimate, and so is the IWDG
  reset after `spin`.
- Where exactly the 30 Wokwi overruns come from (max 64 ms against ~36 ms
  expected) was not traced.
