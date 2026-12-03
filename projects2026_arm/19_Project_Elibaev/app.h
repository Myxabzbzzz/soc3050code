/*
 * app.h - THE PLUG-IN INTERFACE.  Project: APPLE CATCH.
 *
 * The template (Main.c) owns the hardware, the tasks, the locks and the
 * watchdog.  The game owns its own state and nothing else.  It is called
 * from exactly three places, always under the template's app_lock, so none
 * of these functions ever runs at the same time as another:
 *
 *   app_init()        once, before the scheduler starts
 *   app_step()        from the APP task, every APP_PERIOD_MS, with the latest
 *                     controls: the basket, the falling apple or bomb,
 *                     the score.
 *   app_draw()        from the DISPLAY task, ~20 times a second.  Unlike the
 *                     template's steer, it does NOT start from a cleared
 *                     screen: it erases only what moved, so a frame costs
 *                     only the columns that changed (README, "Frame cost").
 *   app_telemetry()   from the TELEMETRY task, 10 times a second: one
 *                     "CAT,..." frame body for the station and host.py.
 *
 * RULES kept from the template (the host test harness depends on them):
 *   - no "stm32c031xx.h", no register, no os_*() call;
 *   - no floats: positions and speeds are Q8 fixed point (1/256 px);
 *   - all state in static variables in app.c - no malloc;
 *   - time comes ONLY from dt_ms, so the same inputs give the same game.
 */
#ifndef APP_H
#define APP_H

#include <stddef.h>
#include <stdint.h>
#include "pad.h"

#define APP_NAME       "apples"    /* printed in the banner                  */
#define APP_PERIOD_MS  20u         /* app_step() rate: 50 Hz                 */

void app_init(uint32_t seed);
void app_step(uint32_t dt_ms, const pad_t *pad);
void app_draw(void);
int  app_telemetry(char *body, size_t n);

/* ---- provided BY THE PLATFORM, called by the app ------------------------ */
void app_sound(uint32_t hz, uint32_t ms);     /* a tone; returns at once     */

/* ---- the game's rules, in numbers (the requirements test these) --------- */
#define APPLES_TO_WIN  15          /* catch this many and you win            */
#define LIVES          3           /* a missed apple or a caught bomb: -1    */
#define BASKET_V       256         /* Q8 px/step at a held button: 50 px/s   */
#define CATCH_R        13          /* caught if |apple - basket| <= 13 px    */
#define BOMB_R         10          /* a bomb hits only if <= 10 px: kinder   */
#define BOMB_EVERY     4           /* about 1 drop in 4 is a bomb            */
#define V_START        80          /* first apple: Q8 px/step = 15.6 px/s    */
#define V_CATCH        4           /* every catch: a little faster           */
#define V_MISS         16          /* every miss: slower, never < V_START    */
#define APPLE_GAP_MS   500u        /* between one apple and the next         */
#define END_MS         1500u       /* end screens ignore buttons this long   */
#define KNOB_SLACK     30          /* knob turned more than this: it steers  */

/* The field, in px.  The apple drops from DROP_Y and is decided when its
 * bottom reaches the basket's rim: its centre at CATCH_Y. */
#define DROP_Y         13
#define CATCH_Y        54
#define BASKET_Y       57          /* the rim; the basket fills rows 57..63  */
#define BASKET_MIN     10          /* the basket is 21 px: centre 10..117    */
#define BASKET_MAX     117

enum { ST_TITLE, ST_PLAY, ST_WIN, ST_OVER };

/* ---- read-only view for tests and the shell ----------------------------- */
typedef struct {
    int32_t  basket;        /* basket centre, Q8 px                          */
    int32_t  ax, ay;        /* apple centre, Q8 px                           */
    int32_t  vy;            /* apple falling speed, Q8 px per step           */
    uint8_t  state;         /* ST_*                                          */
    uint8_t  autopilot;     /* 1 = SEL handed the basket to the robot        */
    uint8_t  caught;        /* this game: 0..APPLES_TO_WIN                   */
    uint8_t  lives;         /* this game: LIVES..0                           */
    uint8_t  apple_on;      /* 0 while the next apple waits to drop          */
    uint8_t  bomb;          /* 1 = what is falling is a bomb, not an apple   */
    uint8_t  knob_on;       /* 1 = the knob steers: it moved last            */
    uint8_t  note;          /* next note of the end screen's tune            */
    uint8_t  stale;         /* buttons still held from the start press       */
    int16_t  knob_ref;      /* the knob when something else last steered     */
    uint32_t wait_ms;       /* time left before the next apple drops         */
    uint32_t apples;        /* things dropped (apples and bombs), all games  */
    uint32_t catches, misses, wins, games;  /* misses: apples that landed    */
    uint32_t bombs, bomb_hits;              /* bombs dropped, bombs caught   */
    uint32_t time_ms, state_ms;         /* total, and since the last state  */
} app_state_t;

const app_state_t *app_state(void);
void app_draw_reset(void);     /* tests: forget the screen, repaint it all  */

#endif
