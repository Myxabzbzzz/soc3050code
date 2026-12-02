/*
 * app.h - THE PLUG-IN INTERFACE.  Project: LUNAR LANDER.
 *
 * The template (Main.c) owns the hardware, the tasks, the locks and the
 * watchdog.  The game owns its own state and nothing else.  It is called
 * from exactly three places, always under the template's app_lock, so none
 * of these functions ever runs at the same time as another:
 *
 *   app_init()        once, before the scheduler starts
 *   app_step()        from the APP task, every APP_PERIOD_MS, with the latest
 *                     controls: physics, landing rules, levels, autopilot.
 *   app_draw()        from the DISPLAY task, ~20 times a second.  Unlike the
 *                     template's steer, it does NOT start from a cleared
 *                     screen: it erases only what moved, so a frame costs
 *                     only the pages that changed (README, "Frame cost").
 *   app_telemetry()   from the TELEMETRY task, 10 times a second: one
 *                     "LDR,..." frame body for the station and host.py.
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

#define APP_NAME       "lander"    /* printed in the banner                  */
#define APP_PERIOD_MS  20u         /* app_step() rate: 50 Hz                 */

void app_init(uint32_t seed);
void app_step(uint32_t dt_ms, const pad_t *pad);
void app_draw(void);
int  app_telemetry(char *body, size_t n);

/* ---- provided BY THE PLATFORM, called by the app ------------------------ */
void app_sound(uint32_t hz, uint32_t ms);     /* a tone; returns at once     */

/* ---- the game's rules, in numbers (the requirements test these) --------- */
#define FUEL_MAX     100000        /* a full tank; the HUD shows it in %     */
#define THRUST_MAX   10            /* main engine, Q8 px/step^2 at stick 100 */
#define SIDE_MAX     4             /* side jets,   Q8 px/step^2 at stick 100 */
#define V_MAX        512           /* speed cap: 2 px/step = 100 px/s        */
#define LAND_VY      64            /* safe touchdown: falling <= 12.5 px/s   */
#define LAND_VX      48            /* and drifting <= 9.4 px/s               */
#define LANDED_MS    2000u         /* the "LANDED" screen, then next level   */

enum { ST_TITLE, ST_FLY, ST_LANDED, ST_CRASHED };

/* ---- read-only view for tests and the shell ----------------------------- */
typedef struct {
    int32_t  x, y;          /* lander: centre of its FEET, Q8 px            */
    int32_t  vx, vy;        /* velocity, Q8 px per step; vy > 0 = falling   */
    int32_t  g;             /* gravity, Q8 px/step^2 - set by the knob      */
    int32_t  fuel;          /* 0..FUEL_MAX                                  */
    int32_t  thrust;        /* main engine this step, 0..100 (the flame)    */
    uint8_t  state;         /* ST_*                                         */
    uint8_t  autopilot;     /* 1 = SEL handed the stick to the autopilot    */
    uint8_t  level;         /* 1.. ; the pad narrows as it grows            */
    uint8_t  pad_x, pad_w, pad_y;       /* landing pad: columns, surface row */
    uint8_t  ground[128];   /* surface row of the terrain, per column       */
    uint32_t terrain_id;    /* +1 per new terrain: tells draw to repaint    */
    uint32_t score, best;   /* best survives every restart                  */
    uint32_t last_points;   /* what the last landing paid                   */
    uint32_t landings, crashes;
    uint32_t time_ms, state_ms;         /* total, and since the last state  */
} app_state_t;

const app_state_t *app_state(void);
void app_draw_reset(void);     /* tests: forget the screen, repaint it all  */

#endif
