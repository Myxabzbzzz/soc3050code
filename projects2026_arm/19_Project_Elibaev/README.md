# Apple Catch — final project on the lesson 19 template

**Team:** Muhammadali Elibaev (U2310073), Vyacheslav Arzumanyants (U2310034), Matvei Aukhadeev (U2310043), Amal Bulatov (U2310065).

**Track A (game).** Target: ST Nucleo-C031C6 (STM32C031C6, Cortex-M0+ at
48 MHz) on the app board, in Wokwi. Built from `19_Final_Project`: the
platform (`Main.c`, `shell.c`, `health.c`, `wdog.c`, `prof.c`) is the
template's, with the display task changed in `Main.c`; the game is `app.c`;
`_lib/oled.c` gained column windows, a byte-budget flush and byte-wide
drawing.

Report, slide and logs: [`docs/`](docs/) — `report.pdf` is the one handed in.

## What it is

Apples fall from the top of the screen, one at a time. Move the basket under
each one before it lands. About one drop in four is a **bomb** instead (a
hollow ring with a fuse): keep the basket away from it. **Catch 15 apples and
you win. You have 3 lives: a missed apple or a caught bomb costs one.** It is
made so that anyone can win, first time:

- the apple always drops within half of what the basket can travel while it
  falls, so a player who starts moving halfway through the fall still gets
  there;
- it falls slowly (15.6 px/s, about 3 s to the basket), a little faster after
  each catch, and slower again after a lost life;
- the basket is 21 px wide and catches an apple within 13 px of its centre,
  but a bomb hits only within 10 px — dodging needs 11 px of travel;
- a bomb is never the first drop of a game and never two in a row;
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
   it: it steers under each apple and to the nearer clear side of each bomb.
   It is also the test that every apple is reachable and every bomb avoidable.

## Requirements and results

| # | Requirement | Limit | Measured | Method | Pass |
|---|---|---|---|---|---|
| R1 | I²C bytes per playing frame, mean | ≤ 100 B | **31 B** (template 1088) | host test [8] | yes |
| R2 | I²C bytes, worst frame, new scenes too | ≤ 272 B | **272 B** | host test [8] | yes |
| R3 | Bytes for a frame where nothing moved | 0 | **0** over 361 frames | host test [8] | yes |
| R4 | Every apple reachable and every bomb avoidable: the robot, 100 games | 0 lives lost | **1500 caught, 0 missed; 342 bombs, 0 hit**; Wokwi: 15 caught, 6 bombs dodged | host test [4], Wokwi | yes |
| R5 | A slow player (sees each drop 1 s late) wins | ≥ 95 / 100 | **100 / 100**, no life lost, buttons or knob | host test [5] | yes |
| R6 | 1 h of random input: state out of range | 0 | **0** of 180 000 steps | host test [6] | yes |
| R7 | Display deadlines missed (`over`) | 0 | **0 of 5142** in 257 s of Wokwi (Lunar Lander: 30 of 1242) | `stats` | yes |
| R8 | Stacks after 60 s of play | ≤ 75 % | **max 63 %** (display 140/224 words) | `stats` | yes |
| R9 | Watchdog fed during play | no starved check | **1034 feeds in 257 s, 0 starved** | `health` | yes |
| R10 | A new scene fully on the screen | ≤ 300 ms | **250 ms** (5 frames) | host test [8] | yes |

R5 in more detail (host test [5], 100 games each): a player who reacts 0.5 s
or 1.0 s after each drop appears loses no life at all; at 1.2 s they lose 30
lives over 100 games and still win all 100; at 1.5 s, 179 lives lost and 85
wins — the slowdown after a lost life carries them.

### Measured in Wokwi (wokwi-cli 0.29.1, 2026-12-03)

64 s of the robot playing (one whole game, won), then `stats` (full log:
`docs/logs/`):

```
task     pri  cpu%   stack used/size   period  runs  resp avg/max us  late  over
input      5   0.0    32/160   words   10 ms  6416    228/262       0 ms    0
app        4   0.0    32/256   words   20 ms  3208    160/6427      0 ms    0
telem      3   3.2   174/288   words  100 ms   641   3271/5713      0 ms    0
display    2   7.9   140/224   words   50 ms  1283   4189/46112     6 ms    0
health     1   0.0    46/256   words
shell      1   0.0   160/320   words
idle       0  88.7    16/64    words
switches 125886, i2c errors 0, oled 17608 bytes in 1284 flushes, uart tx waits 1700, rx dropped 0
watchdog fed 264 times, 0 checks starved, missing now 0x00
```

Against the template's steer and the earlier Lunar Lander, same simulator:

| | template (steer) | Lunar Lander | Apple Catch |
|---|---|---|---|
| idle CPU | **0 %** | 59 % | **89 %** |
| OLED traffic | 7.7 kB/s | 2.4 kB/s | **0.27 kB/s** |
| display `over`, same ~60 s robot run | — (shell never answered) | 30 | **0** |
| app worst response | — | 20.5 ms | **6.4 ms** |
| watchdog feeds | **0** — health never runs | 4 per second | 4 per second |

A longer soak, as long as the free `wokwi-cli` session allows (257 s, no
reset): the robot played for 200 s, won 4 games, dodged 12 bombs and lost no
life; then keys, and the game ran out of lives. `stats` at the end: display
**0 `over` in 5142 frames**, worst 46.6 ms; idle 89.1 % (`$SYS` 75–96 %);
**1034 watchdog feeds, 0 starved**. Log: `docs/logs/wokwi_257s_soak.txt`.

The worst display frame, 46.1 ms, is a scene change: a 272-byte flush is
~30 ms of Wokwi's I²C (traced with a temporary timing print), plus drawing and
pre-emption by input, app and telem. It fits the 50 ms period with 8 %
to spare. On silicon at 400 kHz the same 272 bytes take ~6.1 ms.

## Build, test, run

**The demo in one go on Windows: `run-demo.bat`** — it builds, opens VS Code
with three Chromium switches (`--disable-renderer-backgrounding
--disable-background-timer-throttling --disable-backgrounding-occluded-windows`)
and, after you start Wokwi, the station. Without those switches Wokwi in VS Code
slows to ~7 % whenever its window is covered, e.g. by the station in full
screen; with them it keeps ~95 % (measured on macOS; minimising VS Code still
stops it).

Open this folder in VS Code (`.vscode/` is set up for it): **Cmd/Ctrl+Shift+B**
builds, **F1 → Wokwi: Start Simulator** runs it, and the tasks *Host tests* and
*Station* are under *Terminal → Run Task*. Or from a terminal:

```
build.bat            # Windows;  macOS: tools/macos/build.sh projects2026_arm/19_Project_Elibaev
host\run.bat         # Windows;  macOS/Linux: sh host/run.sh   -> 35 checks, 0 failed
simulate.bat         # or in VS Code: Wokwi: Start Simulator, pick this folder's wokwi.toml
uv run tools/station/station.py      # from the repository root: OLED large + the game view
```

Build (Arm GNU Toolchain 15.3, macOS): **FLASH 20 516 B / 32 KB (62.6 %),
RAM 10 688 B / 12 KB (87.0 %), zero warnings** — 1.6 KB of RAM headroom.

Station view: `tools/station/views/l19_elibaev.py`, frames `$CAT` and `$SYS`.

`$CAT,<ms>,<basket px>,<apple x>,<apple y>,<vy Q8>,<caught>,<lives>,<state>,<wins>,<auto>,<bomb>`
at 10 Hz (apple x, y = -1 while nothing falls; bomb = 1 when it is a bomb);
`$SYS` as in the template.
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
| nobody plays | three lives go, GAME OVER, the board waits for A or B | host test [1]: over after 18.1 s; Wokwi: GOOD TRY screen, 2 caught |
| a bomb is caught | one life lost, a low "boom", the next drop slower | host test [2]: hit at 10 px, dodged at 11 px |

## Not verified

- Anything on real silicon: the silicon timings are estimates, and so is the
  IWDG reset after `spin`.
- `build.bat` and `host\run.bat` on Windows: built and tested with the macOS
  equivalents from the same sources.
