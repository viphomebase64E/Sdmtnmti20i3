/* On-screen touch controls: layout, multi-touch tracking and the current state (rt/plat_touch.h). Plain coordinates and
 * a small mutex, so the game thread can read the state while the event pump runs on another thread. */
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "plat_touch.h"

#define MAX_FINGERS 16
#define BTN_COUNT 10   /* A B X Y L SEL R, then Start and Menu */

enum { TGT_NONE = -1, TGT_STICK = -2 };

typedef struct {
    int64_t id;
    int target;   /* button index or TGT_STICK / TGT_NONE */
    float x, y;
} finger;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int enabled, w, h;
static touch_btn_view btn[BTN_COUNT];
static finger fingers[MAX_FINGERS];
static int64_t stick_owner = -1;
static float stick_base_x, stick_base_y, stick_dx, stick_dy, stick_r;
static uint32_t pressed_mask;

void touch_init(int screen_w, int screen_h)
{
    const char *e = getenv("TMNT_TOUCH");
    enabled = !e || *e != '0';
    w = screen_w;
    h = screen_h;
    float rf = (float)h * 0.085f;      /* face button radius */
    float rs = rf * 0.78f;             /* small buttons (L, R, SEL, START, MENU) */
    float cx = (float)w - 2.7f * rf, cy = (float)h - 2.9f * rf;
    btn[TOUCH_BTN_A] = (touch_btn_view){ cx, cy + 1.55f * rf, rf, "A", 0 };
    btn[TOUCH_BTN_B] = (touch_btn_view){ cx + 1.55f * rf, cy, rf, "B", 0 };
    btn[TOUCH_BTN_X] = (touch_btn_view){ cx - 1.55f * rf, cy, rf, "X", 0 };
    btn[TOUCH_BTN_Y] = (touch_btn_view){ cx, cy - 1.55f * rf, rf, "Y", 0 };
    btn[TOUCH_BTN_L] = (touch_btn_view){ rf * 0.9f + rs, rs * 1.5f, rs, "L", 0 };
    btn[TOUCH_BTN_R] = (touch_btn_view){ (float)w - rf * 0.9f - rs, rs * 1.5f, rs, "R", 0 };
    btn[TOUCH_BTN_SELECT] = (touch_btn_view){ (float)w * 0.5f - 2.7f * rs, rs * 1.5f, rs, "SEL", 0 };
    btn[TOUCH_BTN_START] = (touch_btn_view){ (float)w * 0.5f, rs * 1.5f, rs, "START", 0 };
    btn[TOUCH_BTN_MENU] = (touch_btn_view){ (float)w * 0.5f + 2.7f * rs, rs * 1.5f, rs, "MENU", 0 };
    btn[TOUCH_BTN_GAME] = (touch_btn_view){ 0, 0, 0, "", 0 };   /* the L + R chord has no button of its own */
    stick_r = (float)h * 0.155f;
    stick_base_x = rf * 2.2f + stick_r * 0.4f;
    stick_base_y = (float)h - 2.4f * rf;
    stick_dx = stick_dy = 0;
}

void touch_release_all(void)
{
    pthread_mutex_lock(&lock);
    memset(fingers, 0, sizeof fingers);
    for (int i = 0; i < MAX_FINGERS; i++) fingers[i].target = TGT_NONE;
    stick_owner = -1;
    stick_dx = stick_dy = 0;
    pressed_mask = 0;
    for (int i = 0; i < BTN_COUNT; i++) btn[i].pressed = 0;
    pthread_mutex_unlock(&lock);
}

static int hit_button(float x, float y)
{
    for (int i = 0; i < BTN_COUNT; i++) {
        if (btn[i].r <= 0) continue;
        float dx = x - btn[i].x, dy = y - btn[i].y, r = btn[i].r * 1.25f;
        if (dx * dx + dy * dy <= r * r) return i;
    }
    return TGT_NONE;
}

static void recompute(void)
{
    pressed_mask = 0;
    for (int i = 0; i < BTN_COUNT; i++) {
        btn[i].pressed = 0;
        for (int f = 0; f < MAX_FINGERS; f++)
            if (fingers[f].target == i) { btn[i].pressed = 1; break; }
        if (btn[i].pressed) pressed_mask |= 1U << i;
    }
    if (btn[TOUCH_BTN_MENU].pressed) pressed_mask |= 1U << TOUCH_BTN_MENU;
}

static void stick_move(float x, float y)
{
    float dx = x - stick_base_x, dy = y - stick_base_y;
    float d = sqrtf(dx * dx + dy * dy);
    if (d > stick_r) { dx *= stick_r / d; dy *= stick_r / d; }
    stick_dx = dx;
    stick_dy = dy;
}

void touch_finger(int64_t id, int down, float x, float y)
{
    if (!enabled) return;
    pthread_mutex_lock(&lock);
    int slot = -1;
    for (int f = 0; f < MAX_FINGERS; f++)
        if (fingers[f].id == (int64_t)id && fingers[f].target != TGT_NONE) { slot = f; break; }
    if (!down) {
        if (slot >= 0) {
            if (fingers[slot].target == TGT_STICK) {
                stick_owner = -1;
                stick_dx = stick_dy = 0;
            }
            fingers[slot].target = TGT_NONE;
            recompute();
        }
        pthread_mutex_unlock(&lock);
        return;
    }
    if (slot >= 0) {   /* a second down for the same finger: treat as a move */
        pthread_mutex_unlock(&lock);
        touch_finger_move(id, x, y);
        return;
    }
    for (int f = 0; f < MAX_FINGERS; f++)
        if (fingers[f].target == TGT_NONE) { slot = f; break; }
    if (slot < 0) { pthread_mutex_unlock(&lock); return; }
    fingers[slot].id = (int64_t)id;
    fingers[slot].x = x;
    fingers[slot].y = y;
    int b = hit_button(x, y);
    if (b >= 0) {
        fingers[slot].target = b;
    } else if (x < (float)w * 0.48f && y > (float)h * 0.12f && stick_owner < 0) {
        fingers[slot].target = TGT_STICK;
        stick_owner = (int64_t)id;
        stick_base_x = x;
        stick_base_y = y;
        stick_move(x, y);
    } else {
        fingers[slot].target = TGT_NONE;
    }
    recompute();
    pthread_mutex_unlock(&lock);
}

void touch_finger_move(int64_t id, float x, float y)
{
    if (!enabled) return;
    pthread_mutex_lock(&lock);
    for (int f = 0; f < MAX_FINGERS; f++) {
        if (fingers[f].target == TGT_NONE || fingers[f].id != (int64_t)id) continue;
        fingers[f].x = x;
        fingers[f].y = y;
        if (fingers[f].target == TGT_STICK && stick_owner == (int64_t)id) stick_move(x, y);
        break;
    }
    pthread_mutex_unlock(&lock);
}

void touch_state(uint32_t *buttons, int32_t stick[2])
{
    *buttons = 0;
    stick[0] = stick[1] = 0;
    if (!enabled) return;
    pthread_mutex_lock(&lock);
    *buttons = pressed_mask;
    float dx = stick_dx, dy = stick_dy;
    pthread_mutex_unlock(&lock);
    /* Stick -1000..1000 with a small dead zone, as plat_pad reports it. */
    float dead = stick_r * 0.08f;
    if (fabsf(dx) > dead || fabsf(dy) > dead) {
        stick[0] = (int32_t)(dx / stick_r * 1000.0f);
        stick[1] = (int32_t)(dy / stick_r * 1000.0f);
        if (stick[0] > 1000) stick[0] = 1000;
        if (stick[0] < -1000) stick[0] = -1000;
        if (stick[1] > 1000) stick[1] = 1000;
        if (stick[1] < -1000) stick[1] = -1000;
    }
}

int touch_overlay(const touch_btn_view **btns, int *count, float *stick_cx, float *stick_cy, float *stick_dx_out,
                  float *stick_dy_out, float *stick_r_out, int *stick_active)
{
    if (!enabled) return 0;
    pthread_mutex_lock(&lock);
    *btns = btn;
    *count = BTN_COUNT;
    *stick_cx = stick_base_x;
    *stick_cy = stick_base_y;
    *stick_dx_out = stick_dx;
    *stick_dy_out = stick_dy;
    *stick_r_out = stick_r;
    *stick_active = stick_owner >= 0;
    pthread_mutex_unlock(&lock);
    return 1;
}
