# Lunar Lander — final project on the lesson 19 template

**Track A (game).** Target: ST Nucleo-C031C6 (STM32C031C6, Cortex-M0+ at
48 MHz) on the app board, in Wokwi. Built from `19_Final_Project`: the
platform (`Main.c`, `shell.c`, `health.c`, `wdog.c`, `prof.c`) is the
template's, with one change in `Main.c`; the game is `app.c`.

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
   nothing moved — about 106 ms in Wokwi's ~100 kHz I²C, longer than the
   50 ms frame. Now `Main.c` no longer calls `oled_clear()`; `app_draw()`
   repaints everything only when the scene changes, and otherwise erases the
   lander where it was, mends the ground under it and draws it where it is.
   The HUD is rewritten only when its text changes. `oled.c` sends only pages
   whose bytes changed, so a flying frame costs **185 bytes on average** and a
   still frame **0**. The HUD is rewritten at most every 4th frame (5 Hz):
   in flight its numbers change almost every frame, and it is a whole page.
3. **The template's PD bot → an autopilot inside the game.** SEL hands the
   stick to it: hold height until over the pad, then descend slower the
   nearer the ground, with hover thrust (g) as feed-forward. The same code
   runs on the board and in the host test.

## Requirements and results

| # | Requirement | Limit | Measured | Method |
|---|---|---|---|---|
| R1 | I²C bytes per flying frame, mean | ≤ 450 B | **185 B** (template 1088) | host test [8] |
| R2 | I²C bytes, worst flying frame | ≤ 544 B (4 pages) | **408 B** | host test [8] |
| R3 | Bytes for a still frame (on the pad) | 0 | **0** over 351 frames | host test [8] |
| R4 | Autopilot landings, 4 gravities × 25 | ≥ 95 / 100 | **100 / 100** host, up to level 25; **8 / 8** in 60 s of Wokwi | host test [7], Wokwi |
| R5 | Landing rule exact at its limits | 64 lands, 65 crashes | **as specified** | host test [3] |
| R6 | 1 h of random input: state out of range | 0 | **0** of 180 000 steps | host test [5] |
| R7 | Display deadlines missed (`over`) | 0 | **116 of 1285 (9 %) in Wokwi** — not met there; silicon estimate 0 (worst frame 408 B × 22.5 µs = 9.2 ms of 50) | `stats` |
| R8 | Stacks after 60 s of play | ≤ 75 % | **max 69 %** (display 154/224 words) | `stats` |
| R9 | Watchdog fed during play | no starved check | **265 feeds, 0 starved** | `health` |

### Measured in Wokwi (wokwi-cli 0.29.1, 2026-12-02)

60 s of autopilot play, then `stats`:

```
task     pri  cpu%   stack used/size   period  runs  resp avg/max us  late  over
input      5   0.0    32/160   words   10 ms  6427    231/291       0 ms    0
app        4   0.0    46/256   words   20 ms  3214    540/20460     0 ms    1
telem      3   3.2   170/288   words  100 ms   642   3171/5724      2 ms    0
display    2  40.7   154/224   words   50 ms  1285  18385/65143   103 ms  116
health     1   0.0    48/256   words
shell      1   0.0   160/320   words
idle       0  55.8    16/64    words
switches 86416, i2c errors 0, oled 174021 bytes in 1287 flushes
```

Against the template's steer, same simulator:

| | template (steer) | Lunar Lander |
|---|---|---|
| idle, `$SYS` | **0 %** | 95 % on the title, 55 % mean in flight (min 16 %) |
| OLED traffic | 7.7 kB/s | 2.7 kB/s in flight, 0 when still |
| watchdog feeds | **0** — health never runs | 4 per second |
| `stats` typed after 30 s | **no answer** — the shell never runs | answers |

Wokwi's I²C is ~100 kHz: a byte costs ~0.1 ms of CPU (display's mean
response 18.4 ms for a 185-byte mean frame agrees). The display's missed
deadlines are the full repaints (1088 B ≈ 65 ms) and 3-page frames
pre-empted by higher tasks; on silicon at 400 kHz the same bytes take a
quarter of that.

## Build, test, run

```
build.bat            # Windows;  macOS: tools/macos/build.sh projects2026_arm/19_Project_Elibaev
host\run.bat         # Windows;  macOS/Linux: sh host/run.sh   -> 25 checks, 0 failed
simulate.bat         # or in VS Code: Wokwi: Start Simulator, pick this folder's wokwi.toml
uv run tools/station/station.py      # from the repository root: OLED large + the lander view
```

Build (Arm GNU Toolchain 15.3, macOS): **FLASH 20 072 B / 32 KB (61 %),
RAM 10 824 B / 12 KB (88 %), zero warnings** — 1.4 KB of RAM headroom.

Station view: `tools/station/views/l19_elibaev.py`, frames `$LDR` and `$SYS`.

`$LDR,<ms>,<x px>,<y px>,<vx Q8>,<vy Q8>,<fuel %>,<state>,<level>,<score>,<auto>`
at 10 Hz; `$SYS` as in the template. State: 0 title, 1 flying, 2 landed,
3 crashed.

## Fault to demonstrate

`hang display` in the shell. **Watched in Wokwi:** `health` printed
`missing: display`, then `no IWDG reset after 1500 ms ... NVIC_SystemReset()`,
and the board booted again (Wokwi has no IWDG, so the template's software
fallback fires; on silicon the IWDG resets within 1000 ms).

## Not verified yet

- The station route (`station.py` against Wokwi) — the view was only fed
  frames on the PC, good and garbled.
- Anything on real silicon: R7 there is an estimate.
