/*
 * host/test_app.c - host tests for LUNAR LANDER (the template's harness).
 *
 * It compiles the project's pure-C files - app.c, health.c, and _lib/oled.c's
 * drawing code - with the PC's gcc, drives them with scripted controls and a
 * fake clock, and checks numbers.  No board, no simulator, no RTOS: a test
 * run takes about a second, and plays several hours of game time.
 *
 * The pattern, kept from the template:
 *   1. a fake platform:  stubs for anything the app calls OUT to
 *                        (app_sound, i2c_write_read) that record calls;
 *   2. scripted inputs:  a pad_t filled in per step, random controls, or the
 *                        game's own autopilot (SEL);
 *   3. CHECK(cond, ...): prints PASS/FAIL with the measured numbers;
 *   4. exit status:      non-zero if anything failed, so a script can tell.
 *
 * Build and run:  run.bat  (Windows)   or   ./run.sh  (Git Bash, Linux, macOS)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "health.h"
#include "oled.h"
#include "i2c.h"

/* ============================================================================
 *  1. The fake platform
 * ============================================================================ */
static uint32_t sounds, sound_hz_last;
void app_sound(uint32_t hz, uint32_t ms) { (void)ms; sounds++; sound_hz_last = hz; }

/* oled.c's only hardware call.  Count the bytes so a test can see what a
 * flush would have cost on the real bus. */
static uint32_t i2c_bytes;
int i2c_write_read(uint8_t addr, const uint8_t *w, size_t wn, uint8_t *r, size_t rn)
{
    (void)addr; (void)w; (void)r; (void)rn;
    i2c_bytes += (uint32_t)wn;
    return I2C_OK;
}

/* ============================================================================
 *  3. CHECK
 * ============================================================================ */
static int failures, checks;
/* `cond` is evaluated ONCE - it may call the code under test. */
#define CHECK(cond, ...) do {                                         \
        int ok_ = (cond);                                             \
        checks++;                                                     \
        printf("  %s  ", ok_ ? "PASS" : "FAIL");                      \
        printf(__VA_ARGS__);                                          \
        printf("\n");                                                 \
        if (!ok_) { failures++; }                                     \
    } while (0)

/* ============================================================================
 *  2. Scripted inputs
 * ============================================================================ */
static pad_t pad_idle(void)
{
    pad_t p;
    memset(&p, 0, sizeof p);
    p.knob = 500;                       /* mid-travel: gravity 4             */
    p.adc_ok = 1;
    return p;
}

static void press(uint8_t button)
{
    pad_t p = pad_idle();
    p.pressed = button;
    app_step(APP_PERIOD_MS, &p);
}

/* A test that wants an exact situation writes the state directly.  The
 * state is a plain static struct in app.c; app.h hands out a const pointer
 * so that the GAME's callers cannot change it by accident. */
static app_state_t *W(void) { return (app_state_t *)app_state(); }

static uint32_t rng = 12345u;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static pad_t pad_random(void)
{
    pad_t p = pad_idle();
    p.x = (int16_t)((int32_t)(rnd() % 201u) - 100);
    p.y = (int16_t)((int32_t)(rnd() % 201u) - 100);
    p.knob = (int16_t)(rnd() % 1001u);
    if (rnd() % 50u == 0u)   { p.pressed |= PAD_A; }
    if (rnd() % 2000u == 0u) { p.pressed |= PAD_B; }
    if (rnd() % 3000u == 0u) { p.pressed |= PAD_SEL; }
    return p;
}

/* ============================================================================
 *  The tests
 * ============================================================================ */
static void test_free_fall(void)
{
    printf("\n[1] free fall: no engine from the start - how long, how fast, and does it crash?\n");
    app_init(1);
    press(PAD_A);
    pad_t p = pad_idle();
    uint32_t steps = 0;
    int32_t y0 = app_state()->y, vlast = 0;
    while (app_state()->state == ST_FLY && steps < 1000u) {
        vlast = app_state()->vy;
        app_step(APP_PERIOD_MS, &p);
        steps++;
    }
    vlast += app_state()->g;                          /* the step that hit   */
    CHECK(app_state()->state == ST_CRASHED, "crashed after %lu ms, fell %ld px, hit at %ld Q8 = %ld px/s (safe <= %d Q8)",
          (unsigned long)(steps * APP_PERIOD_MS), (long)((app_state()->y - y0) >> 8),
          (long)vlast, (long)(vlast * 50 / 256), LAND_VY);
}

static void test_hover(void)
{
    printf("\n[2] hover: gravity 4 and the stick at 40 %% - does it hang still?\n");
    app_init(2);
    press(PAD_A);
    W()->vx = 0;
    int32_t y0 = app_state()->y, f0 = app_state()->fuel;
    pad_t p = pad_idle();
    p.y = 40;                                          /* 40 * 10 / 100 = 4 = g */
    for (int i = 0; i < 100; i++) { app_step(APP_PERIOD_MS, &p); }
    CHECK(app_state()->vy == 0 && app_state()->y == y0, "after 2 s: vy %ld, y moved %ld Q8",
          (long)app_state()->vy, (long)(app_state()->y - y0));
    CHECK(f0 - app_state()->fuel == 100 * 80, "fuel used %ld of %d = %ld.%ld %% (80 per step expected)",
          (long)(f0 - app_state()->fuel), FUEL_MAX, (long)((f0 - app_state()->fuel) / 1000),
          (long)((f0 - app_state()->fuel) / 100 % 10));
}

/* Put the lander one Q8 unit above touching, falling at `vy` after this
 * step's gravity, drifting at `vx`.  Where: the pad's centre, one foot off
 * its left edge, or the rocks far from it - read from the level's own
 * terrain, which only exists after A starts it. */
enum { AT_CENTRE, AT_EDGE, AT_ROCKS };
static int touch_x;

static uint8_t touch_once(int where, int32_t vy, int32_t vx)
{
    app_init(3);
    press(PAD_A);
    const app_state_t *s = app_state();
    int x = where == AT_CENTRE ? s->pad_x + s->pad_w / 2
          : where == AT_EDGE   ? s->pad_x + 2
          : s->pad_x > 40 ? 10 : 117;
    int top = 99;
    for (int c = x - 3; c <= x + 3; c++) { if (s->ground[c] < top) { top = s->ground[c]; } }
    W()->x = (int32_t)x << 8;
    W()->y = ((int32_t)(top - 1) << 8) - 1;
    W()->vy = vy - s->g;
    W()->vx = vx;
    pad_t p = pad_idle();
    app_step(APP_PERIOD_MS, &p);
    touch_x = x;
    return s->state;
}

static void test_landing_rules(void)
{
    printf("\n[3] landing rules: exactly at the limits, and one unit past them\n");
    CHECK(touch_once(AT_CENTRE, LAND_VY, 0) == ST_LANDED, "on the pad, falling %d Q8 (the limit): LANDED", LAND_VY);
    CHECK(touch_once(AT_CENTRE, LAND_VY + 1, 0) == ST_CRASHED, "on the pad, falling %d Q8: CRASHED", LAND_VY + 1);
    CHECK(touch_once(AT_CENTRE, 16, LAND_VX) == ST_LANDED, "on the pad, drifting %d Q8 (the limit): LANDED", LAND_VX);
    CHECK(touch_once(AT_CENTRE, 16, -LAND_VX - 1) == ST_CRASHED, "on the pad, drifting %d Q8: CRASHED", -LAND_VX - 1);
    CHECK(touch_once(AT_ROCKS, 16, 0) == ST_CRASHED, "on the rocks at x %d, falling only 16 Q8: CRASHED", touch_x);
    CHECK(touch_once(AT_EDGE, 16, 0) == ST_CRASHED, "one foot over the pad's edge (x %d): CRASHED", touch_x);
}

static void test_empty_tank(void)
{
    printf("\n[4] empty tank: does a full stick still do anything?\n");
    app_init(4);
    press(PAD_A);
    W()->fuel = 0;
    W()->vy = 0;
    pad_t p = pad_idle();
    p.y = 100;
    p.x = 100;
    for (int i = 0; i < 20; i++) { app_step(APP_PERIOD_MS, &p); }
    CHECK(app_state()->vy == 20 * app_state()->g && app_state()->thrust == 0 && app_state()->fuel == 0,
          "20 steps at full stick: vy %ld Q8 (free fall gives %ld), thrust %ld, fuel %ld",
          (long)app_state()->vy, (long)(20 * app_state()->g), (long)app_state()->thrust,
          (long)app_state()->fuel);
}

static void test_fuzz(void)
{
    printf("\n[5] fuzz: one hour of random controls - does anything leave its range?\n");
    app_init(7);
    const uint32_t n = 3600u * 1000u / APP_PERIOD_MS;    /* 180 000 steps */
    uint32_t bad = 0, first_bad = 0;
    for (uint32_t i = 0; i < n; i++) {
        pad_t p = pad_random();
        app_step(APP_PERIOD_MS, &p);
        const app_state_t *s = app_state();
        int px = (int)(s->x >> 8), py = (int)(s->y >> 8);
        int ok = s->state <= ST_CRASHED && px >= 3 && px <= OLED_W - 4 && py >= 14 && py <= OLED_H - 1
              && s->fuel >= 0 && s->fuel <= FUEL_MAX && s->vx >= -V_MAX && s->vx <= V_MAX
              && s->vy >= -V_MAX && s->vy <= V_MAX && s->level >= 1 && s->level <= 99
              && s->pad_w >= 12 && s->pad_x + s->pad_w <= OLED_W - 4;
        if (!ok) { if (!bad) { first_bad = i; } bad++; }
    }
    CHECK(bad == 0u, "%lu steps (%lu s of play), %lu landings, %lu crashes, out of range on %lu (first at %lu)",
          (unsigned long)n, (unsigned long)(n * APP_PERIOD_MS / 1000u),
          (unsigned long)app_state()->landings, (unsigned long)app_state()->crashes,
          (unsigned long)bad, (unsigned long)first_bad);
}

static void test_determinism(void)
{
    printf("\n[6] determinism: same seed + same inputs = same game?\n");
    char a[80], b[80];
    for (int run = 0; run < 2; run++) {
        app_init(99);
        rng = 2024u;
        for (int i = 0; i < 20000; i++) { pad_t p = pad_random(); app_step(APP_PERIOD_MS, &p); }
        app_telemetry(run ? b : a, sizeof a);
    }
    CHECK(strcmp(a, b) == 0, "run 1 \"%s\"  run 2 \"%s\"", a, b);
}

static void test_autopilot(void)
{
    printf("\n[7] the autopilot: 100 landings in a row, 25 at each gravity\n");
    const int16_t knobs[4] = { 0, 333, 666, 1000 };
    uint32_t landed = 0, tries = 0, flight_ms = 0, worst_ms = 0;
    uint8_t  top_level = 0;
    for (int k = 0; k < 4; k++) {
        app_init(100u + (uint32_t)k);
        pad_t p = pad_idle();
        p.knob = knobs[k];
        p.pressed = PAD_SEL;                           /* autopilot on, starts */
        app_step(APP_PERIOD_MS, &p);
        p.pressed = 0;
        uint32_t ended = app_state()->landings + app_state()->crashes, t = 0;
        while (app_state()->landings + app_state()->crashes < ended + 25u && t < 3600000u) {
            app_step(APP_PERIOD_MS, &p);
            t += APP_PERIOD_MS;
            if (app_state()->state == ST_FLY) {
                flight_ms += APP_PERIOD_MS;
                if (app_state()->state_ms > worst_ms) { worst_ms = app_state()->state_ms; }
            }
            if (app_state()->level > top_level) { top_level = app_state()->level; }
        }
        printf("        gravity %ld: %lu landed, %lu crashed\n", (long)app_state()->g,
               (unsigned long)app_state()->landings, (unsigned long)app_state()->crashes);
        landed += app_state()->landings;
        tries  += app_state()->landings + app_state()->crashes;
    }
    CHECK(landed >= 95u && tries == 100u, "%lu of %lu landed (limit >= 95); reached level %u (pad %u px)",
          (unsigned long)landed, (unsigned long)tries, (unsigned)top_level,
          (unsigned)(top_level >= 7 ? 12 : 24 - 2 * (top_level - 1)));
    CHECK(worst_ms <= 20000u, "longest flight %lu ms, mean %lu ms (limit 20 000)",
          (unsigned long)worst_ms, (unsigned long)(flight_ms / (tries ? tries : 1u)));
}

#define FRAME_PAGES 2u                  /* Main.c: pages a frame may send */
#define PAGE_BYTES  136u                /* 1 control byte + 128 columns + window */

static void test_frame_cost(void)
{
    printf("\n[8] frame cost: I2C bytes per frame over 60 s of autopilot play\n");
    app_init(8);
    pad_t p = pad_idle();
    p.pressed = PAD_SEL;
    app_step(APP_PERIOD_MS, &p);
    p.pressed = 0;
    oled_clear();
    app_draw_reset();
    i2c_bytes = 0;

    /* The board's rates: app every 20 ms, display every 50 ms, and the
     * display task's oled_flush_max(FRAME_PAGES).  A frame that sends fewer
     * than FRAME_PAGES pages has left nothing dirty behind: the screen has
     * caught up with RAM.  `wipe` counts frames since a new scene until then. */
    uint32_t frames = 0, flying = 0, fly_bytes = 0, worst = 0, repaints = 0, still = 0, still_bytes = 0;
    uint32_t wipe = 0, wipe_max = 0;
    int behind = 0;
    uint8_t last_state = 0xFF;
    uint32_t last_terrain = 0;
    for (uint32_t t = 10; t <= 60000u; t += 10) {
        if (t % 20u == 0u) { app_step(APP_PERIOD_MS, &p); }
        if (t % 50u != 0u) { continue; }
        const app_state_t *s = app_state();
        if (s->state != last_state || s->terrain_id != last_terrain) {
            repaints++;
            behind = 1;
            wipe = 0;
        }
        last_state = s->state;
        last_terrain = s->terrain_id;
        i2c_bytes = 0;
        app_draw();
        oled_flush_max((int)FRAME_PAGES);
        frames++;
        if (i2c_bytes > worst) { worst = i2c_bytes; }
        if (behind) {
            wipe++;
            if (i2c_bytes < FRAME_PAGES * PAGE_BYTES) {
                behind = 0;
                if (wipe > wipe_max) { wipe_max = wipe; }
            }
        } else if (s->state == ST_FLY) {
            flying++;
            fly_bytes += i2c_bytes;
        } else if (s->state == ST_LANDED) {
            still++;
            still_bytes += i2c_bytes;
        }
    }
    uint32_t avg = flying ? fly_bytes / flying : 0;
    printf("        %lu frames: %lu in flight, %lu new scenes, %lu still on the pad\n",
           (unsigned long)frames, (unsigned long)flying, (unsigned long)repaints, (unsigned long)still);
    CHECK(flying > 0u && avg <= 450u, "in flight: mean %lu bytes = %lu us at 400 kHz (template: 1088 = 24480 us)",
          (unsigned long)avg, (unsigned long)(avg * 45u / 2u));
    CHECK(worst <= FRAME_PAGES * PAGE_BYTES, "any frame, new scenes too: worst %lu bytes (limit %u pages = %u)",
          (unsigned long)worst, FRAME_PAGES, FRAME_PAGES * PAGE_BYTES);
    CHECK(wipe_max <= 6u, "a new scene is on the screen after %lu frames = %lu ms (limit 6 = 300 ms)",
          (unsigned long)wipe_max, (unsigned long)(wipe_max * 50u));
    CHECK(still > 0u && still_bytes == 0u, "standing on the pad: %lu bytes over %lu frames",
          (unsigned long)still_bytes, (unsigned long)still);
}

static void test_draw(void)
{
    printf("\n[9] drawing: are the lander and the pad where the state says?\n");
    app_init(9);
    press(PAD_A);
    oled_clear();
    app_draw_reset();
    app_draw();
    const app_state_t *s = app_state();
    int px = (int)(s->x >> 8), py = (int)(s->y >> 8);
    CHECK(oled_get(px - 2, py - 5) == 1 && oled_get(px, py - 4) == 0,
          "cabin lit at (%d,%d), its window dark", px - 2, py - 5);
    CHECK(oled_get(s->pad_x, s->pad_y) == 1 && oled_get(s->pad_x, s->pad_y + 1) == 1,
          "pad drawn 2 px thick at row %u, columns %u..%u", (unsigned)s->pad_y,
          (unsigned)s->pad_x, (unsigned)(s->pad_x + s->pad_w - 1));
}

static void test_telemetry(void)
{
    printf("\n[10] telemetry: does the longest frame fit the 80-byte buffer?\n");
    char body[80], longest_body[80] = "";
    app_init(5);
    int longest = 0;
    rng = 99u;
    for (int i = 0; i < 50000; i++) {
        pad_t p = pad_random();
        app_step(APP_PERIOD_MS, &p);
        int n = app_telemetry(body, sizeof body);
        if (n > longest) { longest = n; strcpy(longest_body, body); }
    }
    CHECK(longest < (int)sizeof body, "longest $LDR body %d bytes: \"%s\"", longest, longest_body);
}

static void test_health(void)
{
    printf("\n[11] health: does the watchdog logic feed, starve and force at the right times?\n");
    health_t h;
    health_init(&h, 4, 1500, 0);
    uint32_t now = 0;
    int v = -1;
    /* 1 s, everyone beating every 10..100 ms; checked every 250 ms */
    for (now = 10; now <= 1000; now += 10) {
        health_beat(&h, 0);
        if (now % 20 == 0)  { health_beat(&h, 1); }
        if (now % 50 == 0)  { health_beat(&h, 2); }
        if (now % 100 == 0) { health_beat(&h, 3); }
        if (now % 250 == 0) { v = health_check(&h, now); }
    }
    CHECK(v == HEALTH_FEED && h.feeds == 4u, "all beating: verdict %d, %lu feeds in 1 s",
          v, (unsigned long)h.feeds);

    /* the display task (index 2) hangs at t = 1000 */
    uint32_t first_starve = 0, force_at = 0;
    for (; now <= 4000 && !force_at; now += 10) {
        health_beat(&h, 0);
        if (now % 20 == 0)  { health_beat(&h, 1); }
        if (now % 100 == 0) { health_beat(&h, 3); }
        if (now % 250 == 0) {
            v = health_check(&h, now);
            if (v == HEALTH_STARVE && !first_starve) { first_starve = now; }
            if (v == HEALTH_FORCE) { force_at = now; }
        }
    }
    CHECK(h.missing == (1u << 2), "missing bitmap 0x%02lX (expected 0x04: display)",
          (unsigned long)h.missing);
    CHECK(first_starve == 1250u, "first starved check at %lu ms (hang at 1000 ms)",
          (unsigned long)first_starve);
    CHECK(force_at == 2500u, "software reset forced at %lu ms = %lu ms after the last feed (limit 1500)",
          (unsigned long)force_at, (unsigned long)(force_at - 1000u));

    health_init(&h, 2, 1500, 0);
    health_beat(&h, 0); health_beat(&h, 1);
    CHECK(health_check(&h, 250) == HEALTH_FEED, "one beat each in a window is enough to feed");
}

int main(void)
{
    printf("host tests for app \"%s\" and the health monitor\n", APP_NAME);
    test_free_fall();
    test_hover();
    test_landing_rules();
    test_empty_tank();
    test_fuzz();
    test_determinism();
    test_autopilot();
    test_frame_cost();
    test_draw();
    test_telemetry();
    test_health();
    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
