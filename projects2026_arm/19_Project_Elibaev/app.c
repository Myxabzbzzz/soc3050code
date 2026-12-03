/*
 * app.c - APPLE CATCH, built on the lesson 19 template's steer.
 *
 * Apples fall, one at a time, from the top of the screen.  Move the basket
 * under each one before it lands.  About one drop in four is a bomb instead:
 * keep the basket away from it.  Catch 15 apples and you win; three lives,
 * and a missed apple or a caught bomb costs one.  Made so that anyone can
 * win: the apple always drops where the basket can still reach it, it falls
 * slowly, a bomb hits only near the basket's centre, and after a lost life
 * the next drop falls slower still.
 *
 *   A (held)      basket left        - the left button, blue
 *   B (held)      basket right       - the right button, red
 *   stick l/r     basket left / right, as fast as it is pushed
 *   knob          turn it: the basket follows, left end to right end
 *   A or B        start / play again
 *   SEL           hand the basket to the robot, and back
 *
 * The shape is steer's, kept on purpose:
 *   state      one struct (app.h), printable and testable
 *   step       integer arithmetic on it, driven only by dt_ms and the pad
 *   draw       reads the state, writes pixels - and erases only what moved
 *   telemetry  one "CAT,..." line for the station
 *
 * Pure C: host/test_app.c compiles this exact file with the PC's gcc.
 */
#include <stdio.h>
#include <string.h>
#include "oled.h"
#include "app.h"

#define APPLE_MIN  4                   /* the apple is 7 px: centre 4..123  */
#define APPLE_MAX  (OLED_W - 5)
#define REACH_MAX  50                  /* furthest drop from the basket, px */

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
 *  Apples
 * ============================================================================ */

/* A new apple over the field - but never further from the basket than half
 * of what the basket can travel while the apple falls.  So a player who
 * starts moving even halfway through the fall still gets there.
 *
 * About one drop in BOMB_EVERY is a bomb - never the first of a game, never
 * two in a row - from the same place rule.  Dodging needs only BOMB_R + 1 px
 * of travel, less than catching an apple can need. */
static void drop_apple(void)
{
    s.bomb = s.caught > 0 && !s.bomb && rand32() % BOMB_EVERY == 0u;
    if (s.bomb) { s.bombs++; }

    int32_t steps = ((CATCH_Y - DROP_Y) << 8) / s.vy;          /* fall time */
    int32_t reach = clamp(steps * BASKET_V / 256 / 2, 8, REACH_MAX);
    int32_t bx = s.basket >> 8;
    int32_t x = bx - reach + (int32_t)(rand32() % (uint32_t)(2 * reach + 1));
    s.ax = clamp(x, APPLE_MIN, APPLE_MAX) << 8;
    s.ay = DROP_Y << 8;
    s.apple_on = 1;
    s.apples++;
}

static void set_state(uint8_t st)
{
    s.state = st;
    s.state_ms = 0;
    s.note = 0;
}

static void start_game(const pad_t *pad)
{
    s.caught = 0;
    s.bomb = 0;
    s.lives = LIVES;
    s.vy = V_START;
    s.basket = ((BASKET_MIN + BASKET_MAX) / 2) << 8;
    s.apple_on = 0;
    s.wait_ms = APPLE_GAP_MS;
    s.stale = pad->down & (PAD_A | PAD_B);
    s.games++;
    set_state(ST_PLAY);
    app_sound(660, 60);
}

void app_init(uint32_t seed)
{
    rng = seed ? seed : 0x1234567u;
    memset(&s, 0, sizeof s);
    s.basket = ((BASKET_MIN + BASKET_MAX) / 2) << 8;
    s.vy = V_START;
    set_state(ST_TITLE);
}

/* ============================================================================
 *  One step of play
 * ============================================================================ */

/* The robot (SEL): the stick that moves the basket exactly under the apple,
 * as fast as a held button would.  A bomb: go to the nearer side of it where
 * the basket is clear, and that the walls allow - the same side every step,
 * so the robot never dithers under it. */
static int32_t robot(void)
{
    if (!s.apple_on) { return 0; }
    if (s.bomb) {
        int32_t bx = s.basket >> 8, ax = s.ax >> 8;
        if (iabs(bx - ax) > BOMB_R + 3) { return 0; }
        int32_t right = ax + BOMB_R + 4, left = ax - BOMB_R - 4;
        int32_t want = right > BASKET_MAX ? left
                     : left < BASKET_MIN  ? right
                     : right - bx <= bx - left ? right : left;
        return want > bx ? 100 : -100;
    }
    return clamp((s.ax - s.basket) * 100 / BASKET_V, -100, 100);
}

/* Which way the player wants the basket, -100..100: buttons first, then the
 * stick.  The knob is different - it is a POSITION, not a push - so it
 * steers only once it has been turned, and the moment anything else steers
 * it lets go again. */
static void move_basket(const pad_t *pad)
{
    /* The press that started the game does not also move the basket: a
     * button counts once it has been let go and pressed again. */
    s.stale &= pad->down;
    uint8_t held = pad->down & (uint8_t)~s.stale;
    int32_t push = 0;
    if (held & PAD_A) { push -= 100; }
    if (held & PAD_B) { push += 100; }
    if (push == 0) { push = pad->x; }
    if (s.autopilot) { push = robot(); }

    if (push != 0) {
        s.knob_on = 0;
        s.knob_ref = pad->knob;
    } else if (iabs(pad->knob - s.knob_ref) > KNOB_SLACK) {
        s.knob_on = 1;
    }

    if (s.knob_on) {
        int32_t want = (BASKET_MIN + (int32_t)pad->knob * (BASKET_MAX - BASKET_MIN) / 1000) << 8;
        s.basket += clamp(want - s.basket, -BASKET_V, BASKET_V);
    } else {
        s.basket += push * BASKET_V / 100;
    }
    s.basket = clamp(s.basket, BASKET_MIN << 8, BASKET_MAX << 8);
}

static void fall(uint32_t dt_ms)
{
    if (!s.apple_on) {
        if (s.wait_ms > dt_ms) { s.wait_ms -= dt_ms; return; }
        drop_apple();
        return;
    }
    s.ay += s.vy;
    if (s.ay < (CATCH_Y << 8)) { return; }

    /* The apple's bottom is at the rim: in the basket, or past it. */
    s.apple_on = 0;
    s.wait_ms = APPLE_GAP_MS;
    int32_t dx = iabs((s.ax - s.basket) >> 8);
    if (s.bomb) {
        if (dx > BOMB_R) { app_sound(330, 40); return; }   /* dodged: nothing lost */
        s.lives--;
        s.bomb_hits++;
        s.vy -= V_MISS;
        if (s.vy < V_START) { s.vy = V_START; }
        app_sound(80, 500);                                /* boom */
        if (s.lives == 0u) { set_state(ST_OVER); }
        return;
    }
    if (dx <= CATCH_R) {
        s.caught++;
        s.catches++;
        s.vy += V_CATCH;
        app_sound(1320, 60);
        if (s.caught >= APPLES_TO_WIN) { s.wins++; set_state(ST_WIN); }
    } else {
        s.lives--;
        s.misses++;
        s.vy -= V_MISS;
        if (s.vy < V_START) { s.vy = V_START; }
        app_sound(196, 250);
        if (s.lives == 0u) { set_state(ST_OVER); }
    }
}

/* The end screens play a short tune, one note every 160 ms. */
static const uint16_t WIN_TUNE[]  = {523, 659, 784, 1047, 0};
static const uint16_t OVER_TUNE[] = {392, 330, 262, 0};

static void tune(const uint16_t *notes)
{
    if (notes[s.note] != 0u && s.state_ms >= 160u * s.note) {
        app_sound(notes[s.note], 140);
        s.note++;
    }
}

void app_step(uint32_t dt_ms, const pad_t *pad)
{
    s.time_ms  += dt_ms;
    s.state_ms += dt_ms;

    if (pad->pressed & PAD_SEL) {
        s.autopilot ^= 1u;
        app_sound(s.autopilot ? 1760u : 880u, 40);
    }
    uint8_t go = pad->pressed & (PAD_A | PAD_B);

    switch (s.state) {
    case ST_TITLE:
        s.knob_ref = pad->knob;             /* where the knob is now = still */
        if (go || s.autopilot) { start_game(pad); }
        break;
    case ST_PLAY:
        move_basket(pad);
        fall(dt_ms);
        break;
    case ST_WIN:
    case ST_OVER:
        tune(s.state == ST_WIN ? WIN_TUNE : OVER_TUNE);
        if (s.state_ms >= END_MS && (go || (s.autopilot && s.state_ms >= 2u * END_MS))) {
            start_game(pad);
        }
        break;
    default:
        set_state(ST_TITLE);
        break;
    }
}

/* ============================================================================
 *  Drawing - only what changed
 *
 *  Steer's display task cleared the whole screen and redrew it every frame,
 *  so every frame sent all 8 pages, 1088 bytes, even when nothing moved.  In
 *  Wokwi's I2C that is ~106 ms - longer than the 50 ms frame.
 *
 *  Here the screen is cleared only when the scene changes (title, play, win,
 *  game over).  Otherwise draw erases the apple and the basket where they
 *  WERE and draws them where they ARE, and rewrites the HUD only when it
 *  changes.  oled.c remembers which columns of which page really changed,
 *  and the display task sends only those: a falling apple costs about 8 bytes
 *  a page, not 129 - and a still frame sends nothing.
 *
 *  `drawn` remembers what is on the screen.  It is the display's memory, not
 *  game state: app_step() never reads it.
 * ============================================================================ */
#define HUD_CHARS  14                  /* 84 px of text; hearts from x 89   */

static struct {
    uint8_t valid, state, apple_on, basket_on, bomb;
    int8_t  lives;                     /* hearts drawn; -1 = none yet       */
    int     ax, ay, bx;
    char    hud[HUD_CHARS + 1];
} drawn;

/* 7 x 7, one byte per column, top row = bit 0: a round apple and its stem. */
static const uint8_t APPLE[7] = {0x1C, 0x3E, 0x7E, 0x7D, 0x7E, 0x3E, 0x1C};
/* 7 x 6 hearts: a life left, and a life lost. */
static const uint8_t HEART[7] = {0x06, 0x0F, 0x1F, 0x3E, 0x1F, 0x0F, 0x06};
static const uint8_t HOLLOW[7] = {0x06, 0x09, 0x11, 0x22, 0x11, 0x09, 0x06};

/* 7 x 7: a bomb - a ring with a dot, its fuse up and to the right.  Hollow,
 * so it does not look like the solid apple. */
static const uint8_t BOMB[7] = {0x00, 0x38, 0x44, 0x54, 0x46, 0x39, 0x00};

static void draw_apple(int x, int y, int bomb)
{
    oled_sprite(x - 3, y - 3, 7, 7, bomb ? BOMB : APPLE, OLED_ON);
}

/* 21 x 7: a rim, sloping sides, a bottom, a woven band and three slats. */
static void draw_basket(int x)
{
    oled_hline(x - 10, BASKET_Y, 21, OLED_ON);
    oled_line(x - 10, BASKET_Y, x - 7, BASKET_Y + 6, OLED_ON);
    oled_line(x + 10, BASKET_Y, x + 7, BASKET_Y + 6, OLED_ON);
    oled_hline(x - 7, BASKET_Y + 6, 15, OLED_ON);
    oled_hline(x - 8, BASKET_Y + 3, 17, OLED_ON);
    for (int d = -4; d <= 4; d += 4) { oled_vline(x + d, BASKET_Y + 1, 5, OLED_ON); }
}

/* Text twice the size, for the words that matter: oled_text2x() writes
 * whole column bytes, so a big word costs about as much as a small one. */
static void big_text(int y, const char *t)
{
    oled_text2x((OLED_W - 12 * (int)strlen(t)) / 2, y, t, OLED_ON);
}

static void text_centred(int y, const char *t)
{
    oled_text((OLED_W - 6 * (int)strlen(t)) / 2, y, t, OLED_ON);
}

static void draw_scene(void)
{
    char line[24];
    oled_clear();
    switch (s.state) {
    case ST_TITLE:
        big_text(12, "APPLE");
        big_text(30, "CATCH");
        text_centred(47, "15 apples. no bombs!");
        text_centred(56, "press A or B");
        break;
    case ST_WIN:
        big_text(14, "YOU WIN!");
        snprintf(line, sizeof line, "%u apples caught", (unsigned)APPLES_TO_WIN);
        text_centred(36, line);
        text_centred(52, "A or B: again");
        break;
    case ST_OVER:
        big_text(14, "GOOD TRY");
        snprintf(line, sizeof line, "%u apples caught", (unsigned)s.caught);
        text_centred(36, line);
        text_centred(52, "A or B: again");
        break;
    default:
        break;
    }
}

/* The HUD: text on the left, the lives as hearts on the right.  Only the
 * letters and hearts that changed are redrawn - erasing the whole line and
 * writing it again would make all 128 columns of page 0 travel the bus for
 * one changed digit. */
static void draw_hud(void)
{
    char hud[HUD_CHARS + 1];
    if (s.state == ST_TITLE) {
        snprintf(hud, sizeof hud, "WINS %lu%s", (unsigned long)s.wins, s.autopilot ? " ROBOT" : "");
    } else {
        snprintf(hud, sizeof hud, "%s %u/%u", s.autopilot ? "ROBOT" : "APPLES",
                 (unsigned)s.caught, (unsigned)APPLES_TO_WIN);
    }
    for (size_t i = strlen(hud); i < HUD_CHARS; i++) { hud[i] = ' '; }
    hud[HUD_CHARS] = '\0';
    for (int i = 0; i < HUD_CHARS; i++) {
        if (hud[i] == drawn.hud[i]) { continue; }
        oled_fill_rect(6 * i, 0, 6, 8, OLED_OFF);
        oled_char(6 * i, 0, hud[i], OLED_ON);
        drawn.hud[i] = hud[i];
    }

    int lives = s.state == ST_TITLE ? 0 : s.lives;
    if (s.state == ST_TITLE || lives == drawn.lives) { return; }
    for (int i = 0; i < LIVES; i++) {
        if (drawn.lives >= 0 && (i < lives) == (i < drawn.lives)) { continue; }
        int x = OLED_W - 8 * (LIVES - i) + 1;
        oled_fill_rect(x, 1, 7, 6, OLED_OFF);
        oled_sprite(x, 1, 7, 6, i < lives ? HEART : HOLLOW, OLED_ON);
    }
    drawn.lives = (int8_t)lives;
}

void app_draw(void)
{
    if (!drawn.valid || drawn.state != s.state) {
        draw_scene();                                  /* the one full repaint */
        drawn.valid = 1;
        drawn.state = s.state;
        drawn.apple_on = drawn.basket_on = 0;
        drawn.lives = -1;
        memset(drawn.hud, 0, sizeof drawn.hud);    /* every letter differs */
    }

    if (s.state == ST_PLAY) {
        int ax = (int)(s.ax >> 8), ay = (int)(s.ay >> 8), bx = (int)(s.basket >> 8);
        if (drawn.apple_on && (!s.apple_on || ax != drawn.ax || ay != drawn.ay || s.bomb != drawn.bomb)) {
            oled_fill_rect(drawn.ax - 3, drawn.ay - 3, 7, 7, OLED_OFF);
            drawn.apple_on = 0;
            if (drawn.ay + 3 >= BASKET_Y) { drawn.basket_on = 0; }   /* it cut the rim */
        }
        if (drawn.basket_on && bx != drawn.bx) {
            oled_fill_rect(drawn.bx - 10, BASKET_Y, 21, 7, OLED_OFF);
            drawn.basket_on = 0;
        }
        if (!drawn.basket_on) {
            draw_basket(bx);
            drawn.basket_on = 1;
            drawn.bx = bx;
            if (drawn.apple_on && drawn.ay + 3 >= BASKET_Y) { draw_apple(drawn.ax, drawn.ay, drawn.bomb); }
        }
        if (s.apple_on && !drawn.apple_on) {
            draw_apple(ax, ay, s.bomb);
            drawn.apple_on = 1;
            drawn.bomb = s.bomb;
            drawn.ax = ax;  drawn.ay = ay;
        }
    }
    draw_hud();
}

/* Tests call this after their own oled_clear(), as steer's display task did:
 * it forgets what was on the screen so the next app_draw() repaints all. */
void app_draw_reset(void) { drawn.valid = 0; }

int app_telemetry(char *body, size_t n)
{
    /* CAT,<ms>,<basket px>,<apple x>,<apple y>,<vy Q8>,<caught>,<lives>,<state>,<wins>,<auto>,<bomb>
     * apple x and y are -1 while nothing is falling; bomb = 1: it is a bomb. */
    return snprintf(body, n, "CAT,%lu,%ld,%ld,%ld,%ld,%u,%u,%u,%lu,%u,%u",
                    (unsigned long)s.time_ms, (long)(s.basket >> 8),
                    (long)(s.apple_on ? s.ax >> 8 : -1), (long)(s.apple_on ? s.ay >> 8 : -1),
                    (long)s.vy, (unsigned)s.caught, (unsigned)s.lives, (unsigned)s.state,
                    (unsigned long)s.wins, (unsigned)s.autopilot, (unsigned)(s.apple_on && s.bomb));
}
