# Apple Catch — final project on the lesson 19 template

**Track A (game).** Target: ST Nucleo-C031C6 (STM32C031C6, Cortex-M0+ at
48 MHz) on the app board, in Wokwi. Built from `19_Final_Project`: the
platform (`Main.c`, `shell.c`, `health.c`, `wdog.c`, `prof.c`) is the
template's, with the display task changed in `Main.c`; the game is `app.c`;
`_lib/oled.c` gained column windows, a byte-budget flush and byte-wide
drawing.

Report, slide and logs: [`docs/`](docs/) — `report.pdf` is the one handed in.

## What it is

Apples fall from the top of the screen, one at a time. Move the basket under
each one before it lands. **Catch 10 and you win; miss 5 and the game is
over.** It is made so that anyone can win, first time:

- the apple always drops within half of what the basket can travel while it
  falls, so a player who starts moving halfway through the fall still gets
  there;
- it falls slowly (15.6 px/s, about 3 s to the basket), a little faster after
  each catch, and slower again after a miss;
- the basket is 21 px wide and catches anything within 13 px of its centre;
- the button that started the game does not also move the basket.

| Control | Does |
|---|---|
| A (held) — the left button, blue | basket left |
| B (held) — the right button, red | basket right |
| A or B | start / play again |
| stick left / right | basket left / right, as fast as it is pushed |
| knob | turn it and the basket follows, left end to right end |
| SEL (stick press) | the robot plays, and back |

Station keys: `a`, `b`, arrows, `1`-`5` = knob, `s` = robot.

## What was upgraded in the template, and why

1. **steer → Apple Catch.** The same shape as steer: one state struct, an
   integer step driven only by `dt_ms` and the pad, a draw function, one
   telemetry line. Positions and speeds are Q8 fixed point; no floats.
2. **Frame cost — Lab Part 5 of the template.** The template's display task
   cleared the screen and redrew it every frame: 1088 bytes on I²C even when
   nothing moved — about 106 ms in Wokwi's I²C, longer than the 50 ms frame,
   so the CPU was 0 % idle and the watchdog task never ran.
   - `app_draw()` repaints only when the scene changes (title, play, win,
     game over). Otherwise it erases the apple and the basket where they were
     and draws them where they are; the HUD rewrites only the letters and
     hearts that changed.
   - **Column windows** (`_lib/oled.c`). The library already sent only dirty
     pages; now it also remembers which columns of each page changed, and
     `oled_flush_budget()` sends only that window. A falling apple costs ~8
     data bytes a page, not 129. **A playing frame costs 32 bytes on average,
     a still frame 0.**
   - **A byte budget.** At most 272 bytes a frame (two full pages). A new scene
     (8 pages) goes out as a wipe over 5 frames instead of one frame that
     overruns its period.
   - **Byte-wide drawing** (`_lib/oled.c`). Sprites, rectangles, lines and text
     now write a whole column byte at a time instead of one `oled_pixel()` per
     pixel. Traced in Wokwi: drawing a screen of text took 23–36 ms under
     `app_lock`, which delayed the app task and made the display miss its
     deadline. Same pixels (host test [11]), far fewer operations.
     `oled_text2x()` draws the big words.
3. **The template's PD bot → a robot in the game.** SEL hands the basket to
   it; it is also the test that every apple is reachable.

## Requirements and results

| # | Requirement | Limit | Measured | Method | Pass |
|---|---|---|---|---|---|
| R1 | I²C bytes per playing frame, mean | ≤ 100 B | **32 B** (template 1088) | host test [8] | yes |
| R2 | I²C bytes, worst frame, new scenes too | ≤ 272 B | **272 B** | host test [8] | yes |
| R3 | Bytes for a frame where nothing moved | 0 | **0** over 388 frames | host test [8] | yes |
| R4 | Every apple reachable: the robot, 100 games | 0 misses | **1000 caught, 0 missed**; Wokwi 21 caught, 0 missed | host test [4], Wokwi | yes |
| R5 | A slow player (sees each apple 1 s late) wins | ≥ 95 / 100 | **100 / 100**, buttons or knob | host test [5] | yes |
| R6 | 1 h of random input: state out of range | 0 | **0** of 180 000 steps | host test [6] | yes |
| R7 | Display deadlines missed (`over`) | 0 | **0 of 1246** in Wokwi (Lunar Lander: 30) | `stats` | yes |
| R8 | Stacks after 60 s of play | ≤ 75 % | **max 63 %** (display 140/224 words) | `stats` | yes |
| R9 | Watchdog fed during play | no starved check | **257 feeds, 0 starved** | `health` | yes |
| R10 | A new scene fully on the screen | ≤ 300 ms | **250 ms** (5 frames) | host test [8] | yes |

R5 in more detail (host test [5], 100 games each): a player who reacts 0.5 s
or 1.0 s after each apple appears misses nothing; at 1.2 s they miss 25
apples over 100 games and still win all 100; at 1.5 s, 135 misses, still
100 wins — the slowdown after a miss carries them.

### Measured in Wokwi (wokwi-cli 0.29.1, 2026-12-03)

62 s of the robot playing, then `stats` (full log: `docs/logs/`):

```
task     pri  cpu%   stack used/size   period  runs  resp avg/max us  late  over
input      5   0.0    32/160   words   10 ms  6231    228/262       0 ms    0
app        4   0.0    32/256   words   20 ms  3115    158/4991      0 ms    0
telem      3   3.2   170/288   words  100 ms   623   3095/5585      0 ms    0
display    2   8.7   140/224   words   50 ms  1246   4563/47437     6 ms    0
health     1   0.0    48/256   words
shell      1   0.0   160/320   words
idle       0  87.9    16/64    words
switches 121376, i2c errors 0, oled 20382 bytes in 1247 flushes, uart tx waits 1703, rx dropped 0
watchdog fed 257 times, 0 checks starved, missing now 0x00
```

Against the template's steer and the earlier Lunar Lander, same simulator:

| | template (steer) | Lunar Lander | Apple Catch |
|---|---|---|---|
| idle CPU | **0 %** | 59 % | **88 %** |
| OLED traffic | 7.7 kB/s | 2.4 kB/s | **0.33 kB/s** |
| display `over` in 62 s | — (shell never answered) | 30 | **0** |
| app worst response | — | 20.5 ms | **5.0 ms** |
| watchdog feeds | **0** — health never runs | 4 per second | 4 per second |

A longer soak, as long as the free `wokwi-cli` session allows (248 s, no
reset): the robot played for 200 s, won 7 games and lost no life; `$SYS` idle
stayed between 75 % and 96 % (median 89 %); health never stopped feeding. Log:
`docs/logs/wokwi_248s_soak.txt`.

The worst display frame, 47.4 ms, is a scene change: a 272-byte flush is
~30 ms of Wokwi's I²C (traced with a temporary timing print), plus drawing and
pre-emption by input, app and telem. It fits the 50 ms period with 5 %
to spare. On silicon at 400 kHz the same 272 bytes take ~6.1 ms.

## Build, test, run

Open this folder in VS Code (`.vscode/` is set up for it): **Cmd/Ctrl+Shift+B**
builds, **F1 → Wokwi: Start Simulator** runs it, and the tasks *Host tests* and
*Station* are under *Terminal → Run Task*. Or from a terminal:

```
build.bat            # Windows;  macOS: tools/macos/build.sh projects2026_arm/19_Project_Elibaev
host\run.bat         # Windows;  macOS/Linux: sh host/run.sh   -> 32 checks, 0 failed
simulate.bat         # or in VS Code: Wokwi: Start Simulator, pick this folder's wokwi.toml
uv run tools/station/station.py      # from the repository root: OLED large + the game view
```

Build (Arm GNU Toolchain 15.3, macOS): **FLASH 20 284 B / 32 KB (61.9 %),
RAM 10 680 B / 12 KB (86.9 %), zero warnings** — 1.6 KB of RAM headroom.

Station view: `tools/station/views/l19_elibaev.py`, frames `$CAT` and `$SYS`.

`$CAT,<ms>,<basket px>,<apple x>,<apple y>,<vy Q8>,<caught>,<lives>,<state>,<wins>,<auto>`
at 10 Hz (apple x, y = -1 while none falls); `$SYS` as in the template.
State: 0 title, 1 playing, 2 won, 3 game over.

### The shared library change

`_lib/oled.c` is shared by lessons 12-19. Its output is unchanged — the same
pixels (host test [11]: 2000 random shapes against the old pixel-at-a-time
code) and the same panel contents (host test [9]: a pretend SSD1306 fed by the
column windows matches RAM). `oled_flush()` still sends whole dirty pages, so
the other lessons behave as before. All of them build with zero warnings; their
flash grows by 184–244 B (lesson 16: 31 560 B of 32 768). Host tests of 12, 14,
15, 16, 17, 18 and 19_Final_Project pass (18's `run.sh` needs bash 4 or later:
macOS's own bash 3.2 stops on an empty array under `set -u`).

## Faults

| Fault | Defined behaviour | Seen in Wokwi |
|---|---|---|
| `hang display` (a task stops) | health stops feeding; IWDG resets ≤ 1000 ms on silicon; software reset after 1500 ms where there is no IWDG | `missing: display`, then `NVIC_SystemReset()`, banner again — **the demo fault** |
| `spin app` (a runaway at priority 4) | everything below app starves, health too; only the IWDG can reset | `$CAT` stops, nothing more: Wokwi has no IWDG, so it stays frozen (silicon: reset ≤ 1000 ms, not verified) |
| no OLED on the bus | banner says `no ACK at 0x3C`; the game, telemetry and shell run on | robot played 9 s, `oled 0 bytes`, `i2c errors 0`, 0 `over` |
| nobody plays | five apples land, GAME OVER, the board waits for A or B | host test [1]: over after 27.4 s; Wokwi: GAME OVER screen, 3 caught |

## Not verified

- Anything on real silicon: the silicon timings are estimates, and so is the
  IWDG reset after `spin`.
- `build.bat` and `host\run.bat` on Windows: built and tested with the macOS
  equivalents from the same sources.
