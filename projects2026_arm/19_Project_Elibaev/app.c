/*
 * app.c - LUNAR LANDER, built on the lesson 19 template's steer.
 *
 * Steer's ball becomes a lander: the same Q8 fixed-point physics, plus
 * gravity, a main engine (stick up), side jets (stick left/right) and a fuel
 * tank.  Touch the flat pad slowly enough and you score; anywhere else, or
 * too fast, you crash.  Every level brings new terrain and a narrower pad.
 *
 *   stick up      main engine (there is no engine pushing down)
 *   stick l/r     side jets
 *   knob          gravity, 2..6 Q8 px/step^2 - the difficulty
 *   A             start / try again
 *   B             back to the title (best score kept)
 *   SEL           hand the stick to the autopilot, and back
 *
 * The shape is steer's, kept on purpose:
 *   state      one struct (app.h), printable and testable
 *   step       integer arithmetic on it, driven only by dt_ms and the pad
 *   draw       reads the state, writes pixels - and erases only what moved
 *   telemetry  one "LDR,..." line for the station
 *
 * Pure C: host/test_app.c compiles this exact file with the PC's gcc.
 */
#include <stdio.h>
#include <string.h>
#include "oled.h"
#include "app.h"

#define HUD_H     9                    /* rows 0..8: the HUD line           */
#define X_MIN     (3 << 8)             /* the lander is 7 px wide: x-3..x+3 */
#define X_MAX     ((OLED_W - 4) << 8)
#define Y_MIN     ((HUD_H + 5) << 8)   /* and 6 px tall: y-5..y, under HUD  */
#define HOLD_Y    18                   /* autopilot's cruise height, px     */

static app_state_t s;
static uint32_t    rng;                /* xorshift32 state - never 0        */

static uint32_t rand32(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

static int32_t clamp(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int32_t iabs(int32_t v) { return v < 0 ? -v : v; }

const app_state_t *app_state(void) { return &s; }

/* ============================================================================
 *  Terrain and levels
 * ============================================================================ */

/* Nine random heights 16 px apart, joined by straight lines, then one flat
 * pad cut into them.  The pad narrows by 2 px a level, from 24 down to 12;
 * the lander's feet span 7, so on the narrowest pad it has 5 px to spare. */
static void new_terrain(void)
{
    int w = 24 - 2 * ((int)s.level - 1);
    if (w < 12) { w = 12; }
    s.pad_w = (uint8_t)w;
    s.pad_x = (uint8_t)(4u + rand32() % (uint32_t)(OLED_W - 8 - w + 1));
    s.pad_y = (uint8_t)(44u + rand32() % 15u);                 /* rows 44..58 */

    int32_t h[9];
    for (int i = 0; i < 9; i++) { h[i] = 36 + (int32_t)(rand32() % 25u); } /* 36..60 */
    for (int c = 0; c < OLED_W; c++) {
        int i = c / 16, f = c % 16;
        s.ground[c] = (uint8_t)(h[i] + (h[i + 1] - h[i]) * f / 16);
    }
    for (int c = s.pad_x; c < s.pad_x + s.pad_w; c++) { s.ground[c] = s.pad_y; }
    s.terrain_id++;
}

static void set_state(uint8_t st)
{
    s.state = st;
    s.state_ms = 0;
    s.thrust = 0;
}

/* A fresh level: new ground, a full tank, the lander at the top somewhere
 * random with a small sideways drift to correct. */
static void new_level(void)
{
    new_terrain();
    s.x = (int32_t)(10u + rand32() % 108u) << 8;
    s.y = Y_MIN;
    s.vx = (int32_t)(rand32() % 129u) - 64;
    s.vy = 0;
    s.fuel = FUEL_MAX;
    set_state(ST_FLY);
}

static void start_game(void)
{
    s.score = 0;
    s.level = 1;
    new_level();
    app_sound(660, 60);
}

static void to_title(void)
{
    s.level = 1;
    new_terrain();                     /* a backdrop for the title          */
    s.x = (OLED_W / 2) << 8;
    s.y = Y_MIN;
    s.vx = s.vy = 0;
    set_state(ST_TITLE);
}

void app_init(uint32_t seed)
{
    rng = seed ? seed : 0x1234567u;
    memset(&s, 0, sizeof s);
    s.g = 4;
    to_title();
}

/* ============================================================================
 *  The autopilot - a PD controller (lesson 17) that writes the stick
 * ============================================================================ */
static int16_t clamp100(int32_t v) { return (int16_t)clamp(v, -100, 100); }

/* Sideways: push towards the pad's centre, minus a velocity term so it does
 * not overshoot.  Down: pick a wanted falling speed - hold HOLD_Y while not
 * over the pad, descend once over it, slower the nearer the ground - and
 * give the engine what hovering needs (g) plus a share of the error. */
static void autopilot(pad_t *p)
{
    int32_t tx = ((int32_t)s.pad_x * 2 + s.pad_w - 1) * 128;    /* centre, Q8 */
    int32_t ex = tx - s.x;
    /* The velocity gain is large on purpose: side jets give SIDE_MAX * stick
     * / 100, so any stick under 25 rounds to no push at all. */
    p->x = clamp100(ex / 16 - 4 * s.vx);

    int32_t vdes;
    if (iabs(ex) < (4 << 8)) {
        int32_t h = (((int32_t)s.pad_y - 1) << 8) - s.y;       /* height, Q8 */
        vdes = clamp(16 + h / 64, 16, 120);
    } else {
        vdes = clamp(((HOLD_Y << 8) - s.y) / 16, -128, 128);
    }
    p->y = clamp100(s.g * 100 / THRUST_MAX + (s.vy - vdes));
}

/* ============================================================================
 *  One step of flight
 * ============================================================================ */
static void touchdown(void)
{
    int px = (int)(s.x >> 8);
    int on_pad = px - 3 >= s.pad_x && px + 3 <= s.pad_x + s.pad_w - 1;
    int soft   = s.vy <= LAND_VY && iabs(s.vx) <= LAND_VX;

    if (on_pad && soft) {
        s.y = ((int32_t)s.pad_y - 1) << 8;             /* feet on the pad   */
        s.last_points = 100u * s.level + (uint32_t)s.fuel / 1000u;
        s.score += s.last_points;
        s.landings++;
        app_sound(1320, 300);
        set_state(ST_LANDED);
    } else {
        s.crashes++;
        app_sound(110, 600);
        set_state(ST_CRASHED);
    }
    s.vx = s.vy = 0;
    if (s.score > s.best) { s.best = s.score; }
}

static void fly(const pad_t *pad)
{
    pad_t p = *pad;
    if (s.autopilot) { autopilot(&p); }

    int32_t up   = p.y > 0 ? p.y : 0;                  /* no downward engine */
    int32_t side = p.x;
    if (s.fuel <= 0) { up = 0; side = 0; }
    s.thrust = up;
    s.fuel -= up * 2 + iabs(side);                     /* full main: 10 s   */
    if (s.fuel < 0) { s.fuel = 0; }

    s.vy += s.g - up * THRUST_MAX / 100;               /* Q8 per step       */
    s.vx += side * SIDE_MAX / 100;
    s.vx = clamp(s.vx, -V_MAX, V_MAX);
    s.vy = clamp(s.vy, -V_MAX, V_MAX);
    s.x += s.vx;
    s.y += s.vy;

    /* The screen's sides and top are walls that stop you, not bounce you. */
    if (s.x < X_MIN) { s.x = X_MIN; s.vx = 0; }
    if (s.x > X_MAX) { s.x = X_MAX; s.vx = 0; }
    if (s.y < Y_MIN) { s.y = Y_MIN; if (s.vy < 0) { s.vy = 0; } }

    if (up > 0 && s.time_ms % 120u == 0u) { app_sound(60u + (uint32_t)up, 40); }
    if (s.fuel > 0 && s.fuel < FUEL_MAX / 5 && s.time_ms % 1000u == 0u) { app_sound(2000, 30); }

    /* Ground: the feet are the bottom row, x-3..x+3.  The terrain is one
     * height per column, so if every foot is above it, all of the lander is. */
    int px = (int)(s.x >> 8), py = (int)(s.y >> 8);
    for (int c = px - 3; c <= px + 3; c++) {
        if (py >= s.ground[c] - 1) { touchdown(); return; }
    }
}

void app_step(uint32_t dt_ms, const pad_t *pad)
{
    s.time_ms  += dt_ms;
    s.state_ms += dt_ms;
    s.g = 2 + pad->knob * 4 / 1000;                    /* knob: 2..6        */

    if (pad->pressed & PAD_SEL) {
        s.autopilot ^= 1u;
        app_sound(s.autopilot ? 1760u : 880u, 40);
    }
    if (pad->pressed & PAD_B) {
        to_title();
        app_sound(440, 80);
        return;
    }

    switch (s.state) {
    case ST_TITLE:
        if ((pad->pressed & PAD_A) || s.autopilot) { start_game(); }
        break;
    case ST_FLY:
        fly(pad);
        break;
    case ST_LANDED:
        if (s.state_ms >= LANDED_MS) {
            if (s.level < 99u) { s.level++; }
            new_level();
        }
        break;
    case ST_CRASHED:
        if ((pad->pressed & PAD_A) || (s.autopilot && s.state_ms >= LANDED_MS)) { start_game(); }
        break;
    default:
        to_title();
        break;
    }
}

/* ============================================================================
 *  Drawing - only what changed
 *
 *  Steer's display task cleared the whole screen and redrew it every frame,
 *  so every frame sent all 8 pages, 1088 bytes, even when nothing moved.  In
 *  Wokwi's ~100 kHz I2C that is ~106 ms - longer than the 50 ms frame.
 *
 *  Here the screen is cleared only when the scene changes (a new level, a
 *  landing, a crash).  Otherwise draw erases the lander where it WAS, mends
 *  the ground under it, and draws it where it IS; the HUD is rewritten only
 *  when its text changes.  oled.c marks a page dirty only when one of its
 *  bytes really changed, so a frame now sends only the pages the lander and
 *  the HUD touch - and a still frame sends nothing.
 *
 *  `drawn` remembers what is on the screen.  It is the display's memory, not
 *  game state: app_step() never reads it.
 * ============================================================================ */
static struct {
    uint8_t  valid, state, lander_on, hud_age;
    uint32_t terrain_id;
    int      x, y, flame;
    char     hud[40];
} drawn;

static void draw_ground(int x0, int x1)
{
    if (x0 < 0) { x0 = 0; }
    if (x1 > OLED_W - 1) { x1 = OLED_W - 1; }
    for (int c = x0; c <= x1; c++) {
        if (c > 0) { oled_line(c - 1, s.ground[c - 1], c, s.ground[c], OLED_ON); }
        else       { oled_pixel(c, s.ground[c], OLED_ON); }
        if (c >= s.pad_x && c < s.pad_x + s.pad_w) {
            oled_pixel(c, s.ground[c] + 1, OLED_ON);   /* the pad: 2 px thick */
        }
    }
}

/* 7 x 6 px, (x, y) = the middle of the feet; the flame hangs 1..3 px under
 * the cabin, so the erase box is x-3..x+3, y-5..y+1. */
static void draw_lander(int x, int y, int flame)
{
    oled_fill_rect(x - 2, y - 5, 5, 3, OLED_ON);       /* cabin             */
    oled_pixel(x, y - 4, OLED_OFF);                    /* its window        */
    oled_line(x - 2, y - 2, x - 3, y, OLED_ON);        /* legs              */
    oled_line(x + 2, y - 2, x + 3, y, OLED_ON);
    if (flame) { oled_vline(x, y - 2, flame + 1, OLED_ON); }
}

static void draw_debris(int x, int y)
{
    oled_line(x - 4, y, x - 1, y - 3, OLED_ON);
    oled_line(x + 1, y - 3, x + 4, y, OLED_ON);
    oled_pixel(x, y - 6, OLED_ON);
    oled_pixel(x - 3, y - 5, OLED_ON);
    oled_pixel(x + 3, y - 7, OLED_ON);
}

static void text_centred(int y, const char *t)
{
    oled_text((OLED_W - 6 * (int)strlen(t)) / 2, y, t, OLED_ON);
}

static void draw_scene(void)
{
    char line[24];
    oled_clear();
    draw_ground(0, OLED_W - 1);
    switch (s.state) {
    case ST_TITLE:
        text_centred(13, "LUNAR LANDER");
        text_centred(24, "A start  SEL auto");
        break;
    case ST_LANDED:
        snprintf(line, sizeof line, "LANDED +%lu", (unsigned long)s.last_points);
        text_centred(14, line);
        break;
    case ST_CRASHED:
        text_centred(14, "CRASHED");
        text_centred(24, s.autopilot ? "auto retry" : "A: again");
        draw_debris((int)(s.x >> 8), (int)(s.y >> 8));
        break;
    default:
        break;
    }
}

static void hud_text(char *t, size_t n)
{
    const char *a = s.autopilot ? " A" : "";
    if (s.state == ST_TITLE) {
        snprintf(t, n, "BEST %lu%s", (unsigned long)s.best, a);
    } else {
        /* fuel %, falling speed in px/s, level, score.  The short casts tell
         * the compiler how wide each number can be: 33 bytes at most. */
        snprintf(t, n, "F%d V%+d L%u %lu%s", (short)(s.fuel / 1000),
                 (short)(s.vy * 50 / 256), (unsigned)s.level, (unsigned long)s.score, a);
    }
}

void app_draw(void)
{
    if (!drawn.valid || drawn.state != s.state || drawn.terrain_id != s.terrain_id) {
        draw_scene();                                  /* the one full repaint */
        drawn.valid = 1;
        drawn.state = s.state;
        drawn.terrain_id = s.terrain_id;
        drawn.lander_on = 0;
        drawn.hud[0] = '\0';
    }

    int px = (int)(s.x >> 8), py = (int)(s.y >> 8);
    int flame = s.state == ST_FLY && s.thrust > 0 ? 1 + s.thrust / 34 : 0;
    int show = s.state == ST_FLY || s.state == ST_LANDED;
    if (show && (!drawn.lander_on || px != drawn.x || py != drawn.y || flame != drawn.flame)) {
        if (drawn.lander_on) {
            oled_fill_rect(drawn.x - 3, drawn.y - 5, 7, 7, OLED_OFF);
            draw_ground(drawn.x - 4, drawn.x + 4);
        }
        draw_lander(px, py, flame);
        drawn.lander_on = 1;
        drawn.x = px;  drawn.y = py;  drawn.flame = flame;
    }

    /* The HUD is one page: 136 bytes on the bus.  In flight its numbers change
     * almost every frame, so it is rewritten at most every 4th frame (5 Hz) -
     * still faster than anyone reads it.  Measured in Wokwi, where a byte
     * costs ~0.1 ms of CPU: this is what keeps the health task fed. */
    if (drawn.hud_age < 255u) { drawn.hud_age++; }
    char hud[40];
    hud_text(hud, sizeof hud);
    if (strcmp(hud, drawn.hud) != 0 && (drawn.hud[0] == '\0' || drawn.hud_age >= 4u)) {
        oled_fill_rect(0, 0, OLED_W, 8, OLED_OFF);
        oled_text(0, 0, hud, OLED_ON);
        strcpy(drawn.hud, hud);
        drawn.hud_age = 0;
    }
}

/* Tests call this after their own oled_clear(), as steer's display task did:
 * it forgets what was on the screen so the next app_draw() repaints all. */
void app_draw_reset(void) { drawn.valid = 0; }

int app_telemetry(char *body, size_t n)
{
    /* LDR,<ms>,<x px>,<y px>,<vx Q8>,<vy Q8>,<fuel %>,<state>,<level>,<score>,<auto> */
    return snprintf(body, n, "LDR,%lu,%ld,%ld,%ld,%ld,%ld,%u,%u,%lu,%u",
                    (unsigned long)s.time_ms, (long)(s.x >> 8), (long)(s.y >> 8),
                    (long)s.vx, (long)s.vy, (long)(s.fuel / 1000), (unsigned)s.state,
                    (unsigned)s.level, (unsigned long)s.score, (unsigned)s.autopilot);
}
