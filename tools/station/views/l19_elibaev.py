"""
l19_elibaev.py - LUNAR LANDER (projects2026_arm/19_Project_Elibaev).

    $LDR,<ms>,<x px>,<y px>,<vx Q8>,<vy Q8>,<fuel %>,<state>,<level>,<score>,<auto>   10 Hz
    $SYS  - unchanged from the template, so its half of the view is inherited.

Left, the flight: the lander's path at the board's 128 x 64 pixels (the
terrain is on the OLED beside this view - it is not in the telemetry), the
fuel, and the two numbers that decide a landing, each against its limit from
app.h: falling speed (LAND_VY = 64 Q8) and drift (LAND_VX = 48 Q8).
Right, the system: the template's $SYS dashboard, as it was.
"""

import time

from . import l19_final as tpl
from .base import COLOURS, DIM, FG, FONT, FONT_BIG, GRID, Strip

STEP_HZ = tpl.STEP_HZ
LAND_VY, LAND_VX = 64, 48                  # app.h, Q8 per step
STATES = {0: ("TITLE", DIM), 1: ("FLYING", FG), 2: ("LANDED", tpl.GOOD), 3: ("CRASHED", tpl.BAD)}


def pxs(q8):
    """Q8 px per 20 ms step -> px per second."""
    return q8 / 256 * STEP_HZ


class Lander(tpl.Final):
    name = "lander"
    title = "Lunar Lander - flight and health"
    frames = ("LDR", "SYS")
    help = ("arrows = engines (up = main), a = start, b = title, s = autopilot, "
            "1-5 = gravity;  shell: stats, health, quiet, loud")

    def __init__(self, canvas, station):
        super().__init__(canvas, station)
        self.app = None                       # [ms, x, y, vx, vy, fuel, state, level, score, auto]
        self.fall = Strip(["fall px/s", "limit"], span=20)

    def frame(self, name, f, t):
        if name == "LDR":
            self._ldr(f, t)
        elif name == "SYS":
            self._sys(f, t)

    def _ldr(self, f, t):
        v = tpl.ints(f, 10)
        if v is None:
            self.bad += 1
            return
        if self.app is not None and (v[0] < self.app[0] or v[6] != self.app[6]):
            self.trail.clear()                # a reset, or a new flight
        if self.app is not None and v[0] < self.app[0]:
            self.restarts += 1
        self.app, self.app_t = v, t
        self.trail.append((t, v[1], v[2]))
        while self.trail and self.trail[0][0] < t - 20:
            self.trail.popleft()
        self.fall.add(t, **{"fall px/s": pxs(v[4]), "limit": pxs(LAND_VY)})

    def _bar(self, x, y, w, label, value, limit, top, unit):
        """A horizontal gauge: |value| against a limit, green under it, red over."""
        c = self.c
        c.create_text(x, y, anchor="nw", fill=DIM, font=FONT, text=label)
        bx, bw, bh = x + 110, w - 110 - 120, 14
        c.create_rectangle(bx, y, bx + bw, y + bh, outline=GRID)
        frac = min(abs(value) / top, 1.0)
        ok = limit is None or abs(value) <= limit
        c.create_rectangle(bx, y, bx + bw * frac, y + bh, outline="",
                           fill=tpl.GOOD if ok else tpl.BAD)
        if limit is not None:
            lx = bx + bw * limit / top
            c.create_line(lx, y - 3, lx, y + bh + 3, fill=FG, width=2)
        c.create_text(bx + bw + 8, y, anchor="nw", fill=FG, font=FONT, text=f"{value:+6.1f} {unit}")

    def _draw_app(self, x0, y0, w, h):
        c = self.c
        a = self.app
        if a is None:
            c.create_text(x0 + w / 2, y0 + h / 2, fill=DIM, font=FONT_BIG,
                          text="waiting for $LDR ...  (quiet?  type loud)")
            return
        ms, bx, by, vx, vy, fuel, state, level, score, auto = a
        label, colour = STATES.get(state, ("?", tpl.BAD))
        c.create_text(x0, y0, anchor="nw", fill=FG, font=tpl.FONT_HUGE, text=f"L{level}  {score}")
        c.create_text(x0 + w, y0 + 2, anchor="ne", fill=colour, font=tpl.FONT_HUGE,
                      text=label + ("  AUTO" if auto else ""))
        if time.monotonic() - self.app_t > 1.0:
            c.create_text(x0 + w, y0 + 40, anchor="ne", fill=tpl.BAD, font=FONT,
                          text=f"no $LDR for {self._age(self.app_t)} - quiet, or a task hung?")

        # The flight path at the board's pixels.
        top = y0 + 52
        sh = max(h - 52 - 200, 60)
        s = max(min(w / tpl.OLED_W, sh / tpl.OLED_H), 0.5)
        ox, oy = x0 + (w - tpl.OLED_W * s) / 2, top

        def P(px, py):
            return ox + px * s, oy + py * s

        c.create_rectangle(*P(0, 0), *P(tpl.OLED_W, tpl.OLED_H), outline=GRID, fill="#05080b")
        c.create_line(*P(0, tpl.HUD_H), *P(tpl.OLED_W, tpl.HUD_H), fill=GRID)
        pts = []
        for _, tx, ty in self.trail:
            pts += P(tx + 0.5, ty + 0.5)
        if len(pts) >= 4:
            c.create_line(*pts, fill=COLOURS[0], width=2, dash=(4, 3))
        lx, ly = P(bx - 3, by - 5)                       # app.c: x-3..x+3, y-5..y
        rx, ry = P(bx + 4, by + 1)
        c.create_rectangle(lx, ly, rx, ry, outline=colour, width=2)

        y = oy + tpl.OLED_H * s + 12
        self._bar(x0, y, w, "fuel", fuel, None, 100, "%")
        self._bar(x0, y + 24, w, "falling", pxs(vy), pxs(LAND_VY), pxs(256), "px/s")
        self._bar(x0, y + 48, w, "drift", pxs(vx), pxs(LAND_VX), pxs(256), "px/s")
        sy = y + 76
        if y0 + h - sy > 40:
            self.fall.draw(c, x0, sy, w, y0 + h - sy, "falling speed vs the safe limit")
