"""
l19_elibaev.py - APPLE CATCH (projects2026_arm/19_Project_Elibaev).

    $CAT,<ms>,<basket px>,<apple x>,<apple y>,<vy Q8>,<caught>,<lives>,<state>,<wins>,<auto>,<bomb>   10 Hz
         apple x and y are -1 while nothing is falling; bomb = 1: it is a bomb
    $SYS  - unchanged from the template, so its half of the view is inherited.

Left, the game, big enough to read across a room: apples caught out of 15,
the lives as hearts, the field at the board's 128 x 64 pixels with the apple
(or bomb),
its path and the basket, and the apple's falling speed - which rises with
every catch and drops after a miss.
Right, the system: the template's $SYS dashboard, as it was.
"""

import time
from collections import deque

from . import l19_final as tpl
from .base import COLOURS, DIM, FG, FONT, FONT_BIG, GRID, Strip

STEP_HZ = tpl.STEP_HZ
TO_WIN, LIVES = 15, 3                       # app.h: APPLES_TO_WIN, LIVES
BASKET_Y, BASKET_HALF = 57, 10              # app.h: the rim row; the basket is 21 px
STATES = {0: ("TITLE", DIM), 1: ("PLAYING", FG), 2: ("YOU WIN!", tpl.GOOD), 3: ("GOOD TRY", tpl.BAD)}
APPLE = "#e0524a"
BASKET = "#d9a441"
BOMB = "#6b7280"
FUSE = "#ff9f1c"


class Apples(tpl.Final):
    name = "apples"
    title = "Apple Catch - the game and health"
    frames = ("CAT", "SYS")
    help = ("a = left, b = right (and start), arrows = move, s = robot, "
            "1-5 = knob;  shell: stats, health, quiet, loud")

    def __init__(self, canvas, station):
        super().__init__(canvas, station)
        self.app = None              # [ms, basket, ax, ay, vy, caught, lives, state, wins, auto, bomb]
        self.fall = Strip(["apple px/s"], span=30, lo=0)

    def frame(self, name, f, t):
        if name == "CAT":
            self._cat(f, t)
        elif name == "SYS":
            self._sys(f, t)

    def _cat(self, f, t):
        v = tpl.ints(f, 11)
        if v is None:
            self.bad += 1
            return
        if self.app is not None and v[0] < self.app[0]:
            self.restarts += 1
        if v[2] < 0 or (self.app is not None and self.app[2] >= 0 and v[3] < self.app[3]):
            self.trail.clear()                # no apple, or a new one at the top
        self.app, self.app_t = v, t
        if v[2] >= 0:
            self.trail.append((t, v[2], v[3]))
        self.fall.add(t, **{"apple px/s": v[4] / 256 * STEP_HZ})

    def _draw_app(self, x0, y0, w, h):
        c = self.c
        a = self.app
        if a is None:
            c.create_text(x0 + w / 2, y0 + h / 2, fill=DIM, font=tpl.FONT_HUGE,
                          text="waiting for $CAT ...  (quiet?  type loud)")
            return
        ms, bx, ax, ay, vy, caught, lives, state, wins, auto, bomb = a
        label, colour = STATES.get(state, ("?", tpl.BAD))
        c.create_text(x0, y0, anchor="nw", fill=FG, font=tpl.FONT_HUGE,
                      text=f"{caught} / {TO_WIN}   " + "♥" * lives + "♡" * (LIVES - lives))
        # The state on a line of its own: beside the hearts, a long label
        # ("PLAYING  ROBOT") covered them in a narrow window.
        c.create_text(x0, y0 + 46, anchor="nw", fill=colour, font=FONT_BIG,
                      text=label + ("  ROBOT" if auto else ""))
        c.create_text(x0 + w, y0 + 50, anchor="ne", fill=DIM, font=FONT, text=f"games won: {wins}")
        if time.monotonic() - self.app_t > 1.0:
            c.create_text(x0, y0 + 72, anchor="nw", fill=tpl.BAD, font=FONT,
                          text=f"no $CAT for {self._age(self.app_t)} - quiet, or a task hung?")

        # The field at the board's pixels.
        top = y0 + 92
        sh = max(h - 92 - 150, 60)
        s = max(min(w / tpl.OLED_W, sh / tpl.OLED_H), 0.5)
        ox, oy = x0 + (w - tpl.OLED_W * s) / 2, top

        def P(px, py):
            return ox + px * s, oy + py * s

        c.create_rectangle(*P(0, 0), *P(tpl.OLED_W, tpl.OLED_H), outline=GRID, fill="#05080b")
        c.create_line(*P(0, 8), *P(tpl.OLED_W, 8), fill=GRID)
        pts = []
        for _, tx, ty in self.trail:
            pts += P(tx + 0.5, ty + 0.5)
        if len(pts) >= 4:
            c.create_line(*pts, fill=COLOURS[0], width=2, dash=(4, 3))
        if ax >= 0 and bomb:
            c.create_oval(*P(ax - 3, ay - 3), *P(ax + 4, ay + 4), fill=BOMB, outline="")
            c.create_line(*P(ax + 2, ay - 2), *P(ax + 3.5, ay - 4.5), fill=FUSE, width=3)
        elif ax >= 0:
            c.create_oval(*P(ax - 3, ay - 3), *P(ax + 4, ay + 4), fill=APPLE, outline="")
            c.create_line(*P(ax + 0.5, ay - 3), *P(ax + 1.5, ay - 5), fill=tpl.GOOD, width=3)
        c.create_polygon(*P(bx - BASKET_HALF, BASKET_Y), *P(bx + BASKET_HALF + 1, BASKET_Y),
                         *P(bx + 8, tpl.OLED_H), *P(bx - 7, tpl.OLED_H), fill=BASKET, outline="")

        y = oy + tpl.OLED_H * s + 12
        if y0 + h - y > 40:
            self.fall.draw(c, x0, y, w, y0 + h - y, "apple falling speed: up a little per catch, down after a miss")
