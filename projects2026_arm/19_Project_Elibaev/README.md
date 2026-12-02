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
   whose bytes changed, so a flying frame costs **235 bytes on average** and a
   still frame **0**.
3. **The template's PD bot → an autopilot inside the game.** SEL hands the
   stick to it: hold height until over the pad, then descend slower the
   nearer the ground, with hover thrust (g) as feed-forward. The same code
   runs on the board and in the host test.

## Requirements and results (host-measured so far)

| # | Requirement | Limit | Measured | Method |
|---|---|---|---|---|
| R1 | I²C bytes per flying frame, mean | ≤ 450 B | **235 B** (template 1088) | host test [8] |
| R2 | I²C bytes, worst flying frame | ≤ 544 B (4 pages) | **408 B** | host test [8] |
| R3 | Bytes for a still frame (on the pad) | 0 | **0** over 351 frames | host test [8] |
| R4 | Autopilot landings, 4 gravities × 25 | ≥ 95 / 100 | **100 / 100**, up to level 25 | host test [7] |
| R5 | Landing rule exact at its limits | 64 lands, 65 crashes | **as specified** | host test [3] |
| R6 | 1 h of random input: state out of range | 0 | **0** of 180 000 steps | host test [5] |
| R7 | Frame rate held: missed deadlines | `over` = 0 | *Wokwi, not yet run* | `stats` |
| R8 | Stacks after the demo | ≤ 75 % | *Wokwi, not yet run* | `stats` |

## Build, test, run

```
build.bat            # Windows;  macOS: tools/macos/build.sh projects2026_arm/19_Project_Elibaev
host\run.bat         # Windows;  macOS/Linux: sh host/run.sh   -> 25 checks, 0 failed
simulate.bat         # or in VS Code: Wokwi: Start Simulator, pick this folder's wokwi.toml
uv run tools/station/station.py      # from the repository root: OLED large + the lander view
```

Build (Arm GNU Toolchain 15.3, macOS): **FLASH 20 052 B / 32 KB (61 %),
RAM 10 824 B / 12 KB (88 %), zero warnings** — 1.4 KB of RAM headroom.

Station view: `tools/station/views/l19_elibaev.py`, frames `$LDR` and `$SYS`.

`$LDR,<ms>,<x px>,<y px>,<vx Q8>,<vy Q8>,<fuel %>,<state>,<level>,<score>,<auto>`
at 10 Hz; `$SYS` as in the template. State: 0 title, 1 flying, 2 landed,
3 crashed.

## Fault to demonstrate

`hang display` in the shell: the screen freezes, `health` names `display`
within ~500 ms, LD4 stops, and the board resets itself (Wokwi has no IWDG,
so the template's software fallback fires 1.5 s after the last feed).

## Not verified yet

Nothing here has run in Wokwi yet: the frame rate, the stacks' high-water
marks, the station route and the fault demo are still to be watched and
recorded. The frame-cost numbers are counted on the host with the same
`oled.c`; the time per byte in Wokwi is not measured.
