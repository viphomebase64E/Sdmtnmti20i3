/* On-screen touch controls for phones: a floating virtual stick, the game's buttons and Start. The layout and the finger
 * tracking live here (plain coordinates, no SDL); rt/plat_sdl.c feeds it events and merges its state with real gamepads,
 * and rt/d3d9_gl.c draws it with the overlay toolkit. */
#ifndef TMNT_PLAT_TOUCH_H
#define TMNT_PLAT_TOUCH_H

#include <stdint.h>

/* Game buttons as the game numbers them (ReadMe, from 1): 1 weak attack/decide, 2 strong attack/cancel, 3 jump,
 * 4 shuriken, 5 dash, 6 shuriken change, 7 air juggling, and 8 special attack = L + R together (made by the caller). */
enum {
    TOUCH_BTN_A = 0,        /* game button 1 */
    TOUCH_BTN_B = 1,        /* game button 2 */
    TOUCH_BTN_X = 2,        /* game button 3 */
    TOUCH_BTN_Y = 3,        /* game button 4 */
    TOUCH_BTN_L = 4,        /* game button 5 */
    TOUCH_BTN_SELECT = 5,   /* game button 6 */
    TOUCH_BTN_R = 6,        /* game button 7 */
    TOUCH_BTN_GAME = 7      /* game buttons 1..7 in bits 0..6 */
};
#define TOUCH_BTN_START 8   /* Start: pause / Enter; Select + Start opens the settings menu */
#define TOUCH_BTN_MENU 9    /* convenience button that sends Select + Start together */

/* What d3d9_gl.c draws: one entry per on-screen button. */
typedef struct {
    float x, y, r;          /* centre and radius in screen pixels */
    const char *label;
    int pressed;
} touch_btn_view;

void touch_init(int screen_w, int screen_h);
void touch_release_all(void);
/* Finger events in screen pixels; id is the platform's finger id (any integer, stable while the finger is down). */
void touch_finger(int64_t id, int down, float x, float y);
void touch_finger_move(int64_t id, float x, float y);
/* Current state: game buttons in bits 0..6, Start and the menu chord in bits 8 and 9, stick in -1000..1000. */
void touch_state(uint32_t *buttons, int32_t stick[2]);
/* The overlay to draw this frame; returns 0 when the touch controls are off (TMNT_TOUCH=0). */
int touch_overlay(const touch_btn_view **btns, int *count, float *stick_cx, float *stick_cy, float *stick_dx,
                  float *stick_dy, float *stick_r, int *stick_active);

#endif
