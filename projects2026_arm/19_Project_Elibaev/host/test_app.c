/*
 * host/test_app.c - host tests for APPLE CATCH (the template's harness).
 *
 * It compiles the project's pure-C files - app.c, health.c, and _lib/oled.c's
 * drawing code - with the PC's gcc, drives them with scripted controls and a
 * fake clock, and checks numbers.  No board, no simulator, no RTOS: a test
 * run takes about a second, and plays several hours of game time.
 *
 * The pattern, kept from the template:
 *   1. a fake platform:  stubs for anything the app calls OUT to
 *                        (app_sound, i2c_write_read) that record calls -
 *                        here the I2C stub is also a pretend panel;
 *   2. scripted inputs:  a pad_t filled in per step, random controls, a
 *                        slow human, or the game's own robot (SEL);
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

/* oled.c's only hardware call.  It counts every byte, so a test can see what
 * a flush would cost on the real bus, and it plays the SSD1306: a window
 * command (00 21 c0 c1 22 p p) sets where data goes, and data (40 ...) lands
 * there column by column, as the panel's own address pointer walks.  So
 * `panel` is what the screen would show. */
static uint32_t i2c_bytes;
static uint8_t  panel[OLED_PAGES][OLED_W];
static int      win_c0, win_c1, at_col, at_page;

int i2c_write_read(uint8_t addr, const uint8_t *w, size_t wn, uint8_t *r, size_t rn)
{
    (void)addr; (void)r; (void)rn;
    i2c_bytes += (uint32_t)wn;
    if (wn == 7u && w[0] == 0x00 && w[1] == 0x21 && w[4] == 0x22) {
        win_c0 = w[2];  win_c1 = w[3];  at_col = w[2];  at_page = w[5];
    } else if (wn >= 1u && w[0] == 0x40) {
        for (size_t i = 1; i < wn; i++) {
            panel[at_page & 7][at_col & 127] = w[i];
            if (++at_col > win_c1) { at_col = win_c0; at_page++; }
        }
    }
    return I2C_OK;
}

/* Pages where the pretend panel and the framebuffer differ. */
static int panel_wrong(void)
{
    int bad = 0;
    for (int p = 0; p < OLED_PAGES; p++) { bad += memcmp(panel[p], oled_page(p), OLED_W) != 0; }
    return bad;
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
    p.knob = 500;                       /* mid-travel, and nobody turns it   */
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
    p.down = (uint8_t)(rnd() % 4u);                    /* A, B, both, none  */
    if (rnd() % 50u == 0u)   { p.pressed |= PAD_A; }
    if (rnd() % 50u == 0u)   { p.pressed |= PAD_B; }
    if (rnd() % 3000u == 0u) { p.pressed |= PAD_SEL; }
    return p;
}

/* A slow human.  Sees each apple `react_ms` after it appears, then holds A
 * or B towards it until the basket is within 3 px - or, with the knob,
 * turns it straight to the apple's column.  Plays `games` games from the
 * title and returns how many it won. */
static uint32_t human(uint32_t seed, uint32_t react_ms, int knob, uint32_t games,
                      uint32_t *misses_out)
{
    app_init(seed);
    pad_t p = pad_idle();
    uint32_t won = 0, seen_apple = 0, seen_at = 0, t = 0;
    for (uint32_t g = 0; g < games; g++) {
        press(PAD_A);
        while (app_state()->state == ST_PLAY) {
            const app_state_t *s = app_state();
            if (s->apple_on && s->apples != seen_apple) { seen_apple = s->apples; seen_at = t; }
            p.down = 0;
            if (s->apple_on && s->bomb && t - seen_at >= react_ms) {
                /* a bomb: to the nearer clear side of it that the walls allow */
                int32_t bx = s->basket >> 8, ax = s->ax >> 8;
                int32_t right = ax + BOMB_R + 4, left = ax - BOMB_R - 4;
                int32_t want = right > BASKET_MAX ? left : left < BASKET_MIN ? right
                             : right - bx <= bx - left ? right : left;
                int away = want > bx ? 1 : -1;
                if (bx - ax > BOMB_R + 3 || ax - bx > BOMB_R + 3) { away = 0; }
                if (knob) {
                    if (away) {
                        int32_t k = (((s->basket >> 8) + away * 30) - BASKET_MIN) * 1000 / (BASKET_MAX - BASKET_MIN);
                        p.knob = (int16_t)(k < 0 ? 0 : k > 1000 ? 1000 : k);
                    }
                } else if (away < 0) { p.down = PAD_A; }
                else if (away > 0)   { p.down = PAD_B; }
            } else if (s->apple_on && t - seen_at >= react_ms) {
                int32_t dx = (s->ax - s->basket) >> 8;
                if (knob) {
                    int32_t k = ((s->ax >> 8) - BASKET_MIN) * 1000 / (BASKET_MAX - BASKET_MIN);
                    p.knob = (int16_t)(k < 0 ? 0 : k > 1000 ? 1000 : k);
                } else if (dx < -3) { p.down = PAD_A; }
                else if (dx > 3)    { p.down = PAD_B; }
            }
            app_step(APP_PERIOD_MS, &p);
            t += APP_PERIOD_MS;
        }
        won += app_state()->state == ST_WIN;
        for (uint32_t i = 0; i < END_MS / APP_PERIOD_MS; i++) {
            pad_t q = pad_idle();
            q.knob = p.knob;
            app_step(APP_PERIOD_MS, &q);
        }
    }
    if (misses_out) { *misses_out = app_state()->misses + app_state()->bomb_hits; }
    return won;
}

/* ============================================================================
 *  The tests
 * ============================================================================ */
static void test_nobody_plays(void)
{
    printf("\n[1] nobody plays: started, then no hands - does it end, and when?\n");
    app_init(1);
    press(PAD_A);
    pad_t p = pad_idle();
    uint32_t steps = 0;
    while (app_state()->state == ST_PLAY && steps < 100000u) { app_step(APP_PERIOD_MS, &p); steps++; }
    const app_state_t *s = app_state();
    CHECK(s->state == ST_OVER && s->lives == 0u && s->misses + s->bomb_hits == LIVES,
          "GAME OVER after %lu ms: %lu apples missed, %lu bombs hit, %lu apples fell into the still basket",
          (unsigned long)(steps * APP_PERIOD_MS), (unsigned long)s->misses, (unsigned long)s->bomb_hits,
          (unsigned long)s->catches);
    CHECK(s->vy == V_START, "speed after only misses: %ld Q8 (never below V_START = %d)", (long)s->vy, V_START);
}

/* One apple (or bomb), put `dx` px from the basket's centre, one step above
 * the rim.  Returns apples caught, or for a bomb, lives lost. */
static uint8_t drop_at(int32_t dx, uint8_t bomb)
{
    app_init(2);
    press(PAD_A);
    W()->apple_on = 1;
    W()->bomb = bomb;
    uint8_t lives = app_state()->lives;
    W()->ax = W()->basket + (dx << 8);
    W()->ay = (CATCH_Y << 8) - 1;
    uint8_t before = app_state()->caught;
    pad_t p = pad_idle();
    app_step(APP_PERIOD_MS, &p);
    if (bomb) { return (uint8_t)(lives - app_state()->lives); }
    return (uint8_t)(app_state()->caught - before);
}

static void test_catch_rule(void)
{
    printf("\n[2] the catch and bomb rules: exactly at their limits, and one pixel past\n");
    CHECK(drop_at(0, 0) == 1u, "dead centre: caught");
    CHECK(drop_at(CATCH_R, 0) == 1u && drop_at(-CATCH_R, 0) == 1u, "%d px either side (the limit): caught", CATCH_R);
    CHECK(drop_at(CATCH_R + 1, 0) == 0u && drop_at(-CATCH_R - 1, 0) == 0u, "%d px either side: missed", CATCH_R + 1);
    CHECK(drop_at(BOMB_R, 1) == 1u && drop_at(-BOMB_R, 1) == 1u, "a bomb %d px either side (the limit): one life lost", BOMB_R);
    CHECK(drop_at(BOMB_R + 1, 1) == 0u && drop_at(-BOMB_R - 1, 1) == 0u, "a bomb %d px either side: dodged, no life lost", BOMB_R + 1);
}

static void test_controls(void)
{
    printf("\n[3] controls: each one moves the basket, at the speed app.h says\n");
    app_init(3);
    press(PAD_A);
    W()->wait_ms = 100000u;                            /* no apple for now  */
    pad_t p = pad_idle();
    int32_t b0 = app_state()->basket;
    p.down = PAD_B;
    for (int i = 0; i < 10; i++) { app_step(APP_PERIOD_MS, &p); }
    int32_t by_b = app_state()->basket - b0;
    p.down = PAD_A;
    for (int i = 0; i < 10; i++) { app_step(APP_PERIOD_MS, &p); }
    int32_t back = app_state()->basket - b0;
    CHECK(by_b == 10 * BASKET_V && back == 0, "B held 200 ms: +%ld px (%d px/s); A held as long: back to the start",
          (long)(by_b >> 8), BASKET_V * 50 / 256);
    p.down = 0;
    app_init(3);
    p.pressed = PAD_A;
    p.down = PAD_A;                                    /* start, and keep holding */
    for (int i = 0; i < 10; i++) { app_step(APP_PERIOD_MS, &p); p.pressed = 0; }
    int32_t held_start = app_state()->basket - b0;
    p.down = 0;
    app_step(APP_PERIOD_MS, &p);
    p.down = PAD_A;
    for (int i = 0; i < 10; i++) { app_step(APP_PERIOD_MS, &p); }
    CHECK(held_start == 0 && app_state()->basket - b0 == -10 * BASKET_V,
          "A held on from the start press: basket stays; let go and held again: -%ld px",
          (long)((b0 - app_state()->basket) >> 8));
    W()->wait_ms = 100000u;
    W()->basket = b0;
    p.down = 0;
    p.x = 50;
    for (int i = 0; i < 10; i++) { app_step(APP_PERIOD_MS, &p); }
    CHECK(app_state()->basket - b0 == 5 * BASKET_V, "stick half right 200 ms: +%ld px (half speed)",
          (long)((app_state()->basket - b0) >> 8));
    p.x = 0;
    p.knob = 1000;
    for (int i = 0; i < 100; i++) { app_step(APP_PERIOD_MS, &p); }
    int32_t at_right = app_state()->basket >> 8;
    p.knob = 0;
    for (int i = 0; i < 150; i++) { app_step(APP_PERIOD_MS, &p); }
    CHECK(at_right == BASKET_MAX && (app_state()->basket >> 8) == BASKET_MIN,
          "knob to 1000: basket at %ld px; knob to 0: at %ld px (ends %d and %d)",
          (long)at_right, (long)(app_state()->basket >> 8), BASKET_MIN, BASKET_MAX);
    p.knob = 0;
    p.down = PAD_B;
    app_step(APP_PERIOD_MS, &p);
    p.down = 0;
    for (int i = 0; i < 20; i++) { app_step(APP_PERIOD_MS, &p); }
    CHECK((app_state()->basket >> 8) == BASKET_MIN + 1,
          "a button after the knob: the knob lets go (basket stays at %ld px)", (long)(app_state()->basket >> 8));
}

static void test_robot(void)
{
    printf("\n[4] the robot: is every apple reachable and every bomb avoidable?  100 games, no life lost\n");
    app_init(4);
    pad_t p = pad_idle();
    p.pressed = PAD_SEL;
    app_step(APP_PERIOD_MS, &p);
    p.pressed = 0;
    uint32_t t = 0, longest = 0;
    while (app_state()->wins < 100u && app_state()->misses + app_state()->bomb_hits == 0u && t < 7200000u) {
        app_step(APP_PERIOD_MS, &p);
        t += APP_PERIOD_MS;
        if (app_state()->state == ST_PLAY && app_state()->state_ms > longest) { longest = app_state()->state_ms; }
    }
    CHECK(app_state()->wins == 100u && app_state()->misses == 0u && app_state()->bomb_hits == 0u,
          "%lu games won, %lu apples caught, %lu missed; %lu bombs dropped, %lu hit", (unsigned long)app_state()->wins,
          (unsigned long)app_state()->catches, (unsigned long)app_state()->misses,
          (unsigned long)app_state()->bombs, (unsigned long)app_state()->bomb_hits);
    CHECK(longest <= 60000u, "a game lasts %lu ms (limit 60 s)", (unsigned long)longest);
}

static void test_slow_human(void)
{
    printf("\n[5] a slow human: sees each drop late, then holds a button (towards an apple,\n"
           "    away from a bomb) - 100 games each\n");
    const uint32_t reacts[4] = {500, 1000, 1200, 1500};
    uint32_t won_at_1000 = 0, misses;
    for (int i = 0; i < 4; i++) {
        uint32_t won = human(50u + (uint32_t)i, reacts[i], 0, 100, &misses);
        printf("        reacts after %4lu ms: won %3lu of 100, lost %lu lives\n",
               (unsigned long)reacts[i], (unsigned long)won, (unsigned long)misses);
        if (reacts[i] == 1000u) { won_at_1000 = won; }
    }
    CHECK(won_at_1000 >= 95u, "a 1 s reaction wins %lu of 100 (limit >= 95)", (unsigned long)won_at_1000);
    uint32_t won = human(60u, 1000, 1, 100, &misses);
    CHECK(won >= 95u, "the same, steering with the knob: won %lu of 100, lost %lu lives",
          (unsigned long)won, (unsigned long)misses);
}

static void test_fuzz(void)
{
    printf("\n[6] fuzz: one hour of random controls - does anything leave its range?\n");
    app_init(7);
    const uint32_t n = 3600u * 1000u / APP_PERIOD_MS;    /* 180 000 steps */
    uint32_t bad = 0, first_bad = 0;
    for (uint32_t i = 0; i < n; i++) {
        pad_t p = pad_random();
        app_step(APP_PERIOD_MS, &p);
        const app_state_t *s = app_state();
        int bx = (int)(s->basket >> 8), ax = (int)(s->ax >> 8), ay = (int)(s->ay >> 8);
        int ok = s->state <= ST_OVER && bx >= BASKET_MIN && bx <= BASKET_MAX
              && s->caught <= APPLES_TO_WIN && s->lives <= LIVES
              && s->vy >= V_START && s->vy <= V_START + V_CATCH * APPLES_TO_WIN
              && (!s->apple_on || (ax >= 4 && ax <= OLED_W - 5 && ay >= DROP_Y && ay < CATCH_Y + 3));
        if (!ok) { if (!bad) { first_bad = i; } bad++; }
    }
    CHECK(bad == 0u, "%lu steps (%lu s of play), %lu games, %lu won, out of range on %lu (first at %lu)",
          (unsigned long)n, (unsigned long)(n * APP_PERIOD_MS / 1000u), (unsigned long)app_state()->games,
          (unsigned long)app_state()->wins, (unsigned long)bad, (unsigned long)first_bad);
}

static void test_determinism(void)
{
    printf("\n[7] determinism: same seed + same inputs = same game?\n");
    char a[80], b[80];
    for (int run = 0; run < 2; run++) {
        app_init(99);
        rng = 2024u;
        for (int i = 0; i < 20000; i++) { pad_t p = pad_random(); app_step(APP_PERIOD_MS, &p); }
        app_telemetry(run ? b : a, sizeof a);
    }
    CHECK(strcmp(a, b) == 0, "run 1 \"%s\"  run 2 \"%s\"", a, b);
}

#define FRAME_BUDGET 272u               /* Main.c: bytes a frame may put on I2C */

/* What a frame shows, to tell a frame where nothing moved. */
static void snapshot(int32_t *v)
{
    const app_state_t *s = app_state();
    v[0] = s->state;  v[1] = s->apple_on;  v[2] = s->ax >> 8;  v[3] = s->ay >> 8;
    v[4] = s->basket >> 8;  v[5] = s->caught;  v[6] = s->lives;  v[7] = s->autopilot;  v[8] = s->bomb;
}

static void test_frame_cost(void)
{
    printf("\n[8] frame cost: I2C bytes per frame over 60 s - 2 s on the title, then the robot plays\n");
    app_init(8);
    oled_clear();
    app_draw_reset();

    /* The board's rates: app every 20 ms, display every 50 ms, and the
     * display task's oled_flush_budget(FRAME_BUDGET).  A frame that sent
     * less than a full page's worth has left nothing dirty behind: the screen
     * has caught up with RAM.  `wipe` counts frames since a new scene until
     * then. */
    uint32_t frames = 0, playing = 0, play_bytes = 0, worst = 0, scenes = 0, still = 0, still_bytes = 0;
    uint32_t wipe = 0, wipe_max = 0;
    int behind = 0;
    int32_t was[9] = {-1}, now[9];
    pad_t p = pad_idle();
    for (uint32_t t = 10; t <= 60000u; t += 10) {
        if (t == 2000u) { p.pressed = PAD_SEL; }
        if (t % 20u == 0u) { app_step(APP_PERIOD_MS, &p); p.pressed = 0; }
        if (t % 50u != 0u) { continue; }
        snapshot(now);
        if (now[0] != was[0]) { scenes++; behind = 1; wipe = 0; }
        int moved = memcmp(now, was, sizeof now) != 0;
        memcpy(was, now, sizeof now);
        i2c_bytes = 0;
        app_draw();
        oled_flush_budget(FRAME_BUDGET);
        frames++;
        if (i2c_bytes > worst) { worst = i2c_bytes; }
        if (behind) {
            wipe++;
            if (i2c_bytes < 136u) { behind = 0; if (wipe > wipe_max) { wipe_max = wipe; } }
        } else if (!moved) {
            still++;
            still_bytes += i2c_bytes;
        } else if (now[0] == ST_PLAY) {
            playing++;
            play_bytes += i2c_bytes;
        }
    }
    uint32_t avg = playing ? play_bytes / playing : 0;
    printf("        %lu frames: %lu with something moving in play, %lu new scenes, %lu with nothing moving\n",
           (unsigned long)frames, (unsigned long)playing, (unsigned long)scenes, (unsigned long)still);
    CHECK(playing > 0u && avg <= 100u, "in play: mean %lu bytes = %lu us at 400 kHz (template: 1088 = 24480 us)",
          (unsigned long)avg, (unsigned long)(avg * 45u / 2u));
    CHECK(worst <= FRAME_BUDGET, "any frame, new scenes too: worst %lu bytes (budget %u)",
          (unsigned long)worst, FRAME_BUDGET);
    CHECK(wipe_max <= 6u, "a new scene is on the screen after %lu frames = %lu ms (limit 6 = 300 ms)",
          (unsigned long)wipe_max, (unsigned long)(wipe_max * 50u));
    CHECK(still > 0u && still_bytes == 0u, "nothing moving: %lu bytes over %lu frames",
          (unsigned long)still_bytes, (unsigned long)still);
}

static void test_panel(void)
{
    printf("\n[9] the panel: with only changed columns sent, does the screen match RAM?\n");
    app_init(9);
    oled_init();                       /* as the board boots: panel = RAM   */
    app_draw_reset();
    rng = 77u;
    uint32_t checked = 0, wrong = 0, frames = 0;
    pad_t p = pad_idle();
    p.pressed = PAD_SEL;
    for (uint32_t t = 20; t <= 120000u; t += 20) {
        if (t > 60000u) { p = pad_random(); }          /* then a human, badly */
        app_step(APP_PERIOD_MS, &p);
        p.pressed = 0;
        if (t % 60u != 0u) { continue; }
        app_draw();
        oled_flush_budget(FRAME_BUDGET);
        frames++;
        if (frames % 7u == 0u) {                       /* drain, then compare */
            oled_flush_budget(100000u);
            checked++;
            wrong += panel_wrong() != 0;
        }
    }
    CHECK(checked > 0u && wrong == 0u, "%lu frames, compared %lu times: the panel differed %lu times",
          (unsigned long)frames, (unsigned long)checked, (unsigned long)wrong);
}

static void test_draw(void)
{
    printf("\n[10] drawing: are the apple and the basket where the state says?\n");
    app_init(10);
    press(PAD_A);
    W()->apple_on = 1;
    W()->ax = 40 << 8;
    W()->ay = 30 << 8;
    oled_clear();
    app_draw_reset();
    app_draw();
    int bx = (int)(app_state()->basket >> 8);
    CHECK(oled_get(40, 30) == 1 && oled_get(40, 26) == 0 && oled_get(37, 33) == 0,
          "apple lit at its centre (40,30), stem gap and corner dark");
    CHECK(oled_get(bx - 10, BASKET_Y) == 1 && oled_get(bx + 10, BASKET_Y) == 1 && oled_get(bx - 10, BASKET_Y + 6) == 0,
          "basket rim spans %d..%d at row %d, corner below it dark", bx - 10, bx + 10, BASKET_Y);
    W()->ay = (CATCH_Y - 1) << 8;
    W()->ax = W()->basket;
    app_draw();
    W()->basket += 4 << 8;                             /* basket moves under it */
    app_draw();
    CHECK(oled_get(bx, CATCH_Y + 2) == 1, "apple just above the rim, basket moves: apple still whole");

    /* the same spot, now a bomb: hollow (centre dark), a dot below it */
    W()->ay = 30 << 8;
    W()->ax = 40 << 8;
    W()->bomb = 1;
    app_draw();
    CHECK(oled_get(40, 30) == 0 && oled_get(40, 31) == 1 && oled_get(38, 30) == 1,
          "a bomb at (40,30): hollow ring, a dot in it - not the solid apple");
    W()->bomb = 0;

    /* oled_text2x() against the small font, pixel by pixel, at a row that
     * is not a page boundary: every lit pixel must become a lit 2 x 2. */
    int bad = 0;
    const char *word = "WIN!@g";
    oled_clear();
    for (int i = 0; word[i]; i++) {
        char one[2] = {word[i], 0};
        oled_text(0, 48, one, OLED_ON);
        oled_text2x(i * 12, 13, one, OLED_ON);
        for (int c = 0; c < 6; c++) {
            for (int r = 0; r < 8; r++) {
                int want = oled_get(c, 48 + r);
                for (int d = 0; d < 4; d++) { bad += oled_get(i * 12 + 2 * c + (d & 1), 13 + 2 * r + (d >> 1)) != want; }
            }
        }
        oled_fill_rect(0, 48, 6, 8, OLED_OFF);
    }
    CHECK(bad == 0, "big text \"%s\" at row 13: %d pixels differ from the small font doubled", word, bad);
}

/* The reference: the same shapes, one pixel at a time, into `ref`. */
static uint8_t ref[OLED_H][OLED_W];

static void ref_pixel(int x, int y, int colour)
{
    if ((unsigned)x >= OLED_W || (unsigned)y >= OLED_H) { return; }
    ref[y][x] = colour == OLED_ON ? 1 : colour == OLED_XOR ? (uint8_t)!ref[y][x] : 0;
}

static void test_blit(void)
{
    printf("\n[11] oled.c: are sprites, rectangles and lines written a byte at a time\n"
           "     exactly what the old pixel-at-a-time code drew?\n");
    rng = 4242u;
    oled_clear();
    memset(ref, 0, sizeof ref);
    int ops = 0, wrong = 0;
    for (; ops < 2000; ops++) {
        int x = (int)(rnd() % 170u) - 20, y = (int)(rnd() % 110u) - 25;
        int w = 1 + (int)(rnd() % 14u), h = 1 + (int)(rnd() % 22u), colour = (int)(rnd() % 3u);
        uint8_t bits[3 * 14];
        for (int i = 0; i < 3 * 14; i++) { bits[i] = (uint8_t)rnd(); }
        switch (rnd() % 4u) {
        case 0:
            oled_sprite(x, y, w, h, bits, colour);
            for (int c = 0; c < w; c++) {
                for (int r = 0; r < h; r++) {
                    if (bits[(r >> 3) * w + c] & (1u << (r & 7))) { ref_pixel(x + c, y + r, colour); }
                }
            }
            break;
        case 1:
            oled_fill_rect(x, y, w, h, colour);
            for (int c = 0; c < w; c++) { for (int r = 0; r < h; r++) { ref_pixel(x + c, y + r, colour); } }
            break;
        case 2:
            oled_hline(x, y, w * 9, colour);
            for (int c = 0; c < w * 9; c++) { ref_pixel(x + c, y, colour); }
            break;
        default:
            oled_vline(x, y, h * 3, colour);
            for (int r = 0; r < h * 3; r++) { ref_pixel(x, y + r, colour); }
            break;
        }
        for (int yy = 0; yy < OLED_H; yy++) {
            for (int xx = 0; xx < OLED_W; xx++) { wrong += oled_get(xx, yy) != ref[yy][xx]; }
        }
    }
    CHECK(wrong == 0, "%d random shapes, ON/OFF/XOR, partly off the screen: %d pixels differ", ops, wrong);
}

static void test_telemetry(void)
{
    printf("\n[12] telemetry: does the longest frame fit the 80-byte buffer?\n");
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
    CHECK(longest < (int)sizeof body, "longest $CAT body %d bytes: \"%s\"", longest, longest_body);
}

static void test_health(void)
{
    printf("\n[13] health: does the watchdog logic feed, starve and force at the right times?\n");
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
    test_nobody_plays();
    test_catch_rule();
    test_controls();
    test_robot();
    test_slow_human();
    test_fuzz();
    test_determinism();
    test_frame_cost();
    test_panel();
    test_draw();
    test_blit();
    test_telemetry();
    test_health();
    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
