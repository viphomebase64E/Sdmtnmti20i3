/* SDL2 + OpenGL platform layer: the Mac build (desktop OpenGL) and the Android build (OpenGL ES 2 through gl4es, touch
 * controls in rt/plat_touch.c, the game's files under the app's external storage). */
#include <SDL.h>
#ifdef __ANDROID__
#include <SDL_system.h>
#include <jni.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "osdep.h"
#include "plat.h"
#include "runtime.h"
#ifdef __ANDROID__
#include "game_hooks.h"
#include "plat_touch.h"
#include "settings.h"
#endif

static SDL_Window *window;
static SDL_GLContext glctx;
static int win_w, win_h;
static int game_w, game_h;   /* the size the game asked for; Win32 reports this one */
static uint8_t dik[256];
static SDL_GameController *pad;

#ifdef __ANDROID__
/* The Android input machine (mirrors rt/plat_vita.c): touch controls and real gamepads feed the same buttons, Select +
 * Start opens the settings menu, Start is Enter on the title screen and Esc elsewhere, L + R together is game button 8. */
static pthread_mutex_t pause_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pause_cond = PTHREAD_COND_INITIALIZER;
static int app_paused;
static int input_blocked;   /* the settings menu is open (or was just closed): the game gets no input */
static uint32_t prev_buttons;
static SDL_AudioDeviceID audio_dev;

static uint32_t merged_buttons(void)
{
    uint32_t t = 0;
    int32_t ts[2];
    touch_state(&t, ts);
    uint32_t b = t & 0x7FU;   /* touch A B X Y L SEL R = game buttons 1..7 */
    if (pad) {
        static const SDL_GameControllerButton map[7] = { SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B,
            SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
            SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER };
        for (int i = 0; i < 7; i++)
            if (SDL_GameControllerGetButton(pad, map[i])) b |= 1U << i;
    }
    const uint32_t lr = (1U << TOUCH_BTN_L) | (1U << TOUCH_BTN_R);
    if ((b & lr) == lr) {
        b &= ~lr;
        b |= 1U << 7;   /* L + R is game button 8, the default special attack */
    }
    return b;
}

typedef struct { uint32_t game; int start, select, up, down, left, right; } merged_input;

static void merged_state(merged_input *s)
{
    uint32_t t = 0;
    int32_t ts[2] = { 0, 0 };
    touch_state(&t, ts);
    memset(s, 0, sizeof *s);
    s->game = t & 0x7FU;
    s->start = (t & (1U << TOUCH_BTN_START)) != 0;
    s->select = (t & (1U << TOUCH_BTN_SELECT)) != 0;
    if (t & (1U << TOUCH_BTN_MENU)) s->start = s->select = 1;   /* the MENU button sends Select + Start */
    /* The touch stick is also the d-pad in menus. */
    if (ts[0] < -450) s->left = 1;
    if (ts[0] > 450) s->right = 1;
    if (ts[1] < -450) s->up = 1;
    if (ts[1] > 450) s->down = 1;
    if (pad) {
        static const SDL_GameControllerButton map[7] = { SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B,
            SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
            SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER };
        for (int i = 0; i < 7; i++)
            if (SDL_GameControllerGetButton(pad, map[i])) s->game |= 1U << i;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START)) s->start = 1;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK)) s->select = 1;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP)) s->up = 1;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) s->down = 1;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) s->left = 1;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) s->right = 1;
    }
    const uint32_t lr = (1U << TOUCH_BTN_L) | (1U << TOUCH_BTN_R);
    if ((s->game & lr) == lr) {
        s->game &= ~lr;
        s->game |= 1U << 7;   /* L + R is game button 8, the default special attack */
    }
}

static void pause_set(int paused)
{
    pthread_mutex_lock(&pause_lock);
    if (paused != app_paused) {
        app_paused = paused;
        if (paused) touch_release_all();
        if (audio_dev) SDL_PauseAudioDevice(audio_dev, paused);
        pthread_cond_broadcast(&pause_cond);
    }
    pthread_mutex_unlock(&pause_lock);
}

static void pause_wait(void)
{
    pthread_mutex_lock(&pause_lock);
    while (app_paused) pthread_cond_wait(&pause_cond, &pause_lock);
    pthread_mutex_unlock(&pause_lock);
}
#endif

/* SDL scancode -> DirectInput DIK code (US layout, the keys a game uses). */
static uint8_t dik_of(SDL_Scancode s)
{
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) {
        static const uint8_t letters[26] = { 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
                                             0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C };
        return letters[s - SDL_SCANCODE_A];
    }
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return (uint8_t)(0x02 + (s - SDL_SCANCODE_1));
    switch (s) {
    case SDL_SCANCODE_0: return 0x0B;
    case SDL_SCANCODE_RETURN: return 0x1C;
    case SDL_SCANCODE_ESCAPE: return 0x01;
    case SDL_SCANCODE_BACKSPACE: return 0x0E;
    case SDL_SCANCODE_TAB: return 0x0F;
    case SDL_SCANCODE_SPACE: return 0x39;
    case SDL_SCANCODE_LCTRL: return 0x1D;
    case SDL_SCANCODE_RCTRL: return 0x9D;
    case SDL_SCANCODE_LSHIFT: return 0x2A;
    case SDL_SCANCODE_RSHIFT: return 0x36;
    case SDL_SCANCODE_LALT: return 0x38;
    case SDL_SCANCODE_RALT: return 0xB8;
    case SDL_SCANCODE_UP: return 0xC8;
    case SDL_SCANCODE_DOWN: return 0xD0;
    case SDL_SCANCODE_LEFT: return 0xCB;
    case SDL_SCANCODE_RIGHT: return 0xCD;
    case SDL_SCANCODE_F1: return 0x3B;
    case SDL_SCANCODE_F2: return 0x3C;
    case SDL_SCANCODE_F3: return 0x3D;
    case SDL_SCANCODE_F4: return 0x3E;
    case SDL_SCANCODE_F5: return 0x3F;
    case SDL_SCANCODE_COMMA: return 0x33;
    case SDL_SCANCODE_PERIOD: return 0x34;
    case SDL_SCANCODE_SLASH: return 0x35;
    case SDL_SCANCODE_SEMICOLON: return 0x27;
    case SDL_SCANCODE_MINUS: return 0x0C;
    case SDL_SCANCODE_EQUALS: return 0x0D;
    default: return 0;
    }
}

int plat_video_init(int width, int height)
{
    if (window)
        return 1;
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        rt_log("[plat] SDL_Init: %s\n", SDL_GetError());
        return 0;
    }
#ifdef __ANDROID__
    /* gl4es turns the fixed-function OpenGL the renderer uses into GLES 2 calls. */
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#endif
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    game_w = win_w = width;
    game_h = win_h = height;
#ifdef __ANDROID__
    SDL_DisplayMode mode;
    if (SDL_GetDesktopDisplayMode(0, &mode) == 0) { win_w = mode.w; win_h = mode.h; }
    /* TMNT_WINDOW=WxH is ignored on Android: the game always runs full screen. */
    Uint32 wflags = SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP;
    window = SDL_CreateWindow("TMNT (2003)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, win_w, win_h, wflags);
#else
    /* TMNT_WINDOW=WxH: a window of another size, e.g. 960x544 to preview the Vita screen. */
    const char *ws = getenv("TMNT_WINDOW");
    if (ws && sscanf(ws, "%dx%d", &win_w, &win_h) != 2) { win_w = width; win_h = height; }
    /* TMNT_HIDDEN=1: no visible window (automated test runs); rendering and screenshots still work. */
    Uint32 wflags = SDL_WINDOW_OPENGL | (getenv("TMNT_HIDDEN") && atoi(getenv("TMNT_HIDDEN")) ? SDL_WINDOW_HIDDEN : 0);
    window = SDL_CreateWindow("TMNT (translated)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, win_w, win_h, wflags);
#endif
    if (!window) {
        rt_log("[plat] SDL_CreateWindow: %s\n", SDL_GetError());
        return 0;
    }
    glctx = SDL_GL_CreateContext(window);
    if (!glctx) {
        rt_log("[plat] SDL_GL_CreateContext: %s\n", SDL_GetError());
        return 0;
    }
    SDL_GL_SetSwapInterval(getenv("TMNT_VSYNC") ? 1 : 0);
#ifdef __ANDROID__
    SDL_GL_GetDrawableSize(window, &win_w, &win_h);
    touch_init(win_w, win_h);
#endif
    rt_log("[plat] GL %s / %s, window %dx%d\n", glGetString(GL_VERSION), glGetString(GL_RENDERER), win_w, win_h);
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i) && (pad = SDL_GameControllerOpen(i)) != NULL)
            break;
    return 1;
}

void plat_screen_size(int *w, int *h)
{
    *w = win_w;
    *h = win_h;
}

void plat_game_size(int *w, int *h)
{
    *w = game_w;
    *h = game_h;
}

void plat_swap(void)
{
#ifdef __ANDROID__
    pause_wait();
#endif
    SDL_GL_SwapWindow(window);
}

/* TMNT_KEYS="ms:dik:hold_ms,...": scripted key presses for headless runs (DIK codes in hex, times from start). TMNT_KEYS_AREA, same
 * form, counts from the start of the last area instead (game_tmnt.c), for dialogs and fights after a checkpoint resume. */
typedef struct { uint32_t at, dik, hold; } scripted_key;

static int parse_keys(const char *s, scripted_key *keys, int max)
{
    int count = 0;
    while (s && *s && count < max) {
        char *e;
        keys[count].at = (uint32_t)strtoul(s, &e, 10);
        if (*e != ':') break;
        keys[count].dik = (uint32_t)strtoul(e + 1, &e, 16);
        keys[count].hold = 150;
        if (*e == ':') keys[count].hold = (uint32_t)strtoul(e + 1, &e, 10);
        count++;
        s = *e == ',' ? e + 1 : e;
    }
    return count;
}

static void play_keys(const scripted_key *keys, int count, uint32_t now)
{
    for (int i = 0; i < count; i++) {
        if (now >= keys[i].at && now < keys[i].at + keys[i].hold) dik[keys[i].dik & 0xFF] = 0x80;
        else if (now >= keys[i].at + keys[i].hold && now < keys[i].at + keys[i].hold + 100) dik[keys[i].dik & 0xFF] = 0;
    }
}

extern uint64_t tmnt_area_started_us;

static void scripted_keys(void)
{
    static scripted_key keys[64], area_keys[256];
    static int count = -1, area_count;
    static uint64_t t0;
    if (count < 0) {
        t0 = plat_ticks_us();
        count = parse_keys(getenv("TMNT_KEYS"), keys, 64);
        area_count = parse_keys(getenv("TMNT_KEYS_AREA"), area_keys, 256);
    }
    play_keys(keys, count, (uint32_t)((plat_ticks_us() - t0) / 1000U));
    if (area_count && tmnt_area_started_us)   /* game_tmnt.c stamps the area with rt_now_us(), another clock than SDL's */
        play_keys(area_keys, area_count, (uint32_t)((rt_now_us() - tmnt_area_started_us) / 1000U));
}

#ifdef __ANDROID__
/* The settings menu and the Start key, once per pump, on the thread that pumps (rt/plat_vita.c does the same on the Vita). */
static void android_machine(void)
{
    merged_input s;
    static merged_input prev;
    merged_state(&s);
    uint32_t pressed = 0;
    if (s.up && !prev.up) pressed |= SETTINGS_BTN_UP;
    if (s.down && !prev.down) pressed |= SETTINGS_BTN_DOWN;
    if (s.left && !prev.left) pressed |= SETTINGS_BTN_LEFT;
    if (s.right && !prev.right) pressed |= SETTINGS_BTN_RIGHT;
    if ((s.game & (1U << TOUCH_BTN_B)) && !(prev.game & (1U << TOUCH_BTN_B))) pressed |= SETTINGS_BTN_CLOSE;
    if (s.start && !prev.start) pressed |= SETTINGS_BTN_START;
    prev = s;
    int was_open = settings_open;
    if (settings_input(pressed, s.select ? SETTINGS_BTN_SELECT : 0)) input_blocked = 1;
    else if (input_blocked && !s.game && !s.start && !s.select && !s.up && !s.down && !s.left && !s.right) input_blocked = 0;
    /* Start: Enter on the title screen ("PRESS START" takes Enter), elsewhere Esc, the game's pause key. */
    int start = s.start, title = start && tmnt_title_active();
    if (input_blocked && (was_open || title)) start = title = 0;
    dik[0x1C] = title ? 0x80 : 0;
    dik[0x01] = start && !title ? 0x80 : 0;
    /* L + R + SEL: ask the renderer for a screenshot and a draw dump of the next frame (it polls for dump.req). */
    uint32_t tb;
    int32_t ts[2];
    touch_state(&tb, ts);
    int l = (tb & (1U << TOUCH_BTN_L)) != 0, r = (tb & (1U << TOUCH_BTN_R)) != 0;
    int sel = (tb & ((1U << TOUCH_BTN_SELECT) | (1U << TOUCH_BTN_MENU))) != 0;
    if (pad) {
        l |= SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
        r |= SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        sel |= SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK);
    }
    static int combo_held;
    int held = l && r && sel;
    if (held && !combo_held) {
        FILE *f = fopen("dump.req", "w");
        if (f) fclose(f);
        rt_log("[plat] dump requested\n");
    }
    combo_held = held;
}
#endif

int plat_pump(void)
{
    SDL_Event e;
    int alive = 1;
    scripted_keys();
#ifdef __ANDROID__
    for (;;) {
        int got = app_paused ? SDL_WaitEventTimeout(&e, 250) : SDL_PollEvent(&e);
        if (!got) {
            if (app_paused) continue;
            break;
        }
        if (e.type == SDL_QUIT) {
            alive = 0;
            break;
        } else if (e.type == SDL_APP_WILLENTERBACKGROUND || e.type == SDL_APP_DIDENTERBACKGROUND) {
            pause_set(1);
        } else if (e.type == SDL_APP_WILLENTERFOREGROUND || e.type == SDL_APP_DIDENTERFOREGROUND) {
            pause_set(0);
        } else if (e.type == SDL_FINGERDOWN) {
            touch_finger(e.tfinger.fingerId, 1, e.tfinger.x * win_w, e.tfinger.y * win_h);
        } else if (e.type == SDL_FINGERUP) {
            touch_finger(e.tfinger.fingerId, 0, e.tfinger.x * win_w, e.tfinger.y * win_h);
        } else if (e.type == SDL_FINGERMOTION) {
            touch_finger_move(e.tfinger.fingerId, e.tfinger.x * win_w, e.tfinger.y * win_h);
        } else if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) {
            uint8_t k = dik_of(e.key.keysym.scancode);
            if (k)
                dik[k] = e.type == SDL_KEYDOWN ? 0x80 : 0;
        } else if (e.type == SDL_CONTROLLERDEVICEADDED && !pad) {
            pad = SDL_GameControllerOpen(e.cdevice.which);
        } else if (e.type == SDL_CONTROLLERDEVICEREMOVED && pad) {
            if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == e.cdevice.which) {
                SDL_GameControllerClose(pad);
                pad = NULL;
            }
        }
    }
    if (!app_paused)
        android_machine();
    return alive;
#else
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT)
            alive = 0;
        else if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) {
            uint8_t k = dik_of(e.key.keysym.scancode);
            if (k)
                dik[k] = e.type == SDL_KEYDOWN ? 0x80 : 0;
            if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F12)
                plat_screenshot("shot.png");
        } else if (e.type == SDL_CONTROLLERDEVICEADDED && !pad)
            pad = SDL_GameControllerOpen(e.cdevice.which);
    }
    return alive;
#endif
}

const uint8_t *plat_dik_state(void)
{
    return dik;
}

void plat_pad(uint32_t *buttons, int32_t axes[4], int *pov)
{
    *buttons = 0;
    axes[0] = axes[1] = axes[2] = axes[3] = 0;
    *pov = -1;
#ifdef __ANDROID__
    if (input_blocked)
        return;
    merged_input s;
    merged_state(&s);
    *buttons = s.game;   /* game buttons 1..8: the L + R chord is already game button 8 */
    uint32_t tb;
    int32_t ts[2];
    touch_state(&tb, ts);
    axes[0] = ts[0];
    axes[1] = ts[1];
    int up = 0, dn = 0, lf = 0, rt = 0;
    if (pad) {
        if (!axes[0] && !axes[1]) {
            axes[0] = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) * 1000 / 32767;
            axes[1] = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) * 1000 / 32767;
        }
        axes[2] = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX) * 1000 / 32767;
        axes[3] = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY) * 1000 / 32767;
        up = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP);
        dn = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
        lf = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
        rt = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    }
    if (up || dn || lf || rt) {
        static const int dirs[3][3] = { { 31500, 0, 4500 }, { 27000, -1, 9000 }, { 22500, 18000, 13500 } };
        *pov = dirs[dn ? 2 : up ? 0 : 1][lf ? 0 : rt ? 2 : 1];
    }
#else
    if (!pad)
        return;
    static const SDL_GameControllerButton map[] = { SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X,
        SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
        SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_START };
    for (int i = 0; i < 8; i++)
        if (SDL_GameControllerGetButton(pad, map[i]))
            *buttons |= 1U << i;
    axes[0] = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) * 1000 / 32767;
    axes[1] = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) * 1000 / 32767;
    axes[2] = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX) * 1000 / 32767;
    axes[3] = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY) * 1000 / 32767;
    int up = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP), dn = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    int lf = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT), rt = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    if (up || dn || lf || rt) {
        static const int dirs[3][3] = { { 31500, 0, 4500 }, { 27000, -1, 9000 }, { 22500, 18000, 13500 } };
        *pov = dirs[dn ? 2 : up ? 0 : 1][lf ? 0 : rt ? 2 : 1];
    }
#endif
}

uint64_t plat_ticks_us(void)
{
    return SDL_GetPerformanceCounter() * 1000000ULL / SDL_GetPerformanceFrequency();
}

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

static void png_chunk(FILE *f, const char *type, const uint8_t *data, uint32_t n)
{
    uint8_t hdr[8];
    put32(hdr, n);
    memcpy(hdr + 4, type, 4);
    fwrite(hdr, 1, 8, f);
    if (n) fwrite(data, 1, n, f);
    uLong crc = crc32(0, (const Bytef *)type, 4);
    if (n) crc = crc32(crc, data, n);
    uint8_t c[4];
    put32(c, (uint32_t)crc);
    fwrite(c, 1, 4, f);
}

static void write_png(const char *path, const uint8_t *rgb_top_down, int w, int h)
{
    uint8_t *raw = malloc((size_t)(w * 3 + 1) * h);
    for (int y = 0; y < h; y++) {
        raw[(size_t)y * (w * 3 + 1)] = 0;
        memcpy(raw + (size_t)y * (w * 3 + 1) + 1, rgb_top_down + (size_t)y * w * 3, (size_t)w * 3);
    }
    uLongf zn = compressBound((uLong)(w * 3 + 1) * h);
    uint8_t *z = malloc(zn);
    compress(z, &zn, raw, (uLong)(w * 3 + 1) * h);
    FILE *f = fopen(path, "wb");
    if (f) {
        static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
        uint8_t ihdr[13];
        fwrite(sig, 1, 8, f);
        put32(ihdr, (uint32_t)w);
        put32(ihdr + 4, (uint32_t)h);
        ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
        png_chunk(f, "IHDR", ihdr, 13);
        png_chunk(f, "IDAT", z, (uint32_t)zn);
        png_chunk(f, "IEND", NULL, 0);
        fclose(f);
    }
    free(raw);
    free(z);
}

void plat_write_rgba_png(const char *path, const uint8_t *rgba, int w, int h)
{
    uint8_t *rgb = malloc((size_t)w * h * 3);
    for (int i = 0; i < w * h; i++) memcpy(rgb + i * 3, rgba + i * 4, 3);
    write_png(path, rgb, w, h);
    free(rgb);
}

void plat_screenshot(const char *path)
{
    int w = win_w, h = win_h;
    uint8_t *px = malloc((size_t)w * h * 3), *raw = malloc((size_t)(w * 3 + 1) * h);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
    for (int y = 0; y < h; y++) {
        raw[(size_t)y * (w * 3 + 1)] = 0;
        memcpy(raw + (size_t)y * (w * 3 + 1) + 1, px + (size_t)(h - 1 - y) * w * 3, (size_t)w * 3);
    }
    uLongf zn = compressBound((uLong)(w * 3 + 1) * h);
    uint8_t *z = malloc(zn);
    compress(z, &zn, raw, (uLong)(w * 3 + 1) * h);
    FILE *f = fopen(path, "wb");
    if (f) {
        static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
        uint8_t ihdr[13];
        fwrite(sig, 1, 8, f);
        put32(ihdr, (uint32_t)w);
        put32(ihdr + 4, (uint32_t)h);
        ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
        png_chunk(f, "IHDR", ihdr, 13);
        png_chunk(f, "IDAT", z, (uint32_t)zn);
        png_chunk(f, "IEND", NULL, 0);
        fclose(f);
        rt_log("[plat] screenshot %s\n", path);
    }
    free(px);
    free(raw);
    free(z);
}

static void (*audio_mix)(int16_t *out, int frames);

static void audio_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    audio_mix((int16_t *)stream, len / 4);
}

int plat_audio_start(void (*mix)(int16_t *out, int frames))
{
    audio_mix = mix;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        rt_log("[plat] SDL audio: %s\n", SDL_GetError());
        return 44100;
    }
    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof want);
    want.freq = 44100;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = audio_cb;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!dev) {
        rt_log("[plat] SDL_OpenAudioDevice: %s\n", SDL_GetError());
        return 44100;
    }
#ifdef __ANDROID__
    audio_dev = dev;   /* paused with the app in the background */
#endif
    SDL_PauseAudioDevice(dev, 0);
    rt_log("[plat] audio %d Hz, %d ch, %d samples\n", have.freq, have.channels, have.samples);
    return have.freq;
}

void plat_power_info(int *arm, int *gpu, int *battery) { *arm = *gpu = *battery = 0; }

/* The [cpu] line is Vita only. */
void plat_thread_label(const char *name) { (void)name; }
void plat_cpu_report(void) {}

void plat_gl_thread(int take)
{
    if (SDL_GL_MakeCurrent(window, take ? glctx : NULL) != 0) rt_log("[plat] SDL_GL_MakeCurrent(%d): %s\n", take, SDL_GetError());
}

void plat_fatal(const char *msg)
{
    rt_log("[fatal] %s\n", msg);
#ifdef __ANDROID__
    /* TMNTActivity.showFatalMessage runs a message box on the UI thread; its OK button ends the app. */
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject act = env ? (jobject)SDL_AndroidGetActivity() : NULL;
    if (env && act) {
        jclass cls = (*env)->GetObjectClass(env, act);
        jmethodID mid = (*env)->GetMethodID(env, cls, "showFatalMessage", "(Ljava/lang/String;)V");
        if (mid) {
            jstring j = (*env)->NewStringUTF(env, msg);
            (*env)->CallVoidMethod(env, act, mid, j);
            (*env)->DeleteLocalRef(env, j);
        }
        (*env)->DeleteLocalRef(env, cls);
        (*env)->DeleteLocalRef(env, act);
    }
    for (;;) sleep(3600);
#else
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "TMNT (2003)", msg, window);
    exit(1);
#endif
}

#ifdef __ANDROID__
/* The game folder: <app files>/gamedir.txt names the folder the user picked in the launcher (SetupActivity), or the
 * app files dir itself when nothing was picked (README's adb way). */
const char *plat_data_dir(void)
{
    static char dir[1024];
    const char *p = SDL_AndroidGetExternalStoragePath();
    if (!p) p = SDL_AndroidGetInternalStoragePath();
    if (!p) return NULL;
    snprintf(dir, sizeof dir, "%s/gamedir.txt", p);
    FILE *f = fopen(dir, "r");
    if (f) {
        if (fgets(dir, sizeof dir, f)) {
            dir[strcspn(dir, "\r\n")] = 0;
            if (dir[0] && access(dir, F_OK) == 0) {
                fclose(f);
                return dir;
            }
        }
        fclose(f);
    }
    snprintf(dir, sizeof dir, "%s", p);
    return dir;
}
#endif
