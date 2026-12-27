#include "ctr_touchpad.h"

#include <math.h>
#include <stdlib.h>

#include <3ds.h>

#include "ctr_input.h"
#include "ctr_rectmap.h"

#include "plib/gnw/gnw.h"
#include "plib/gnw/mouse.h"

namespace fallout {

// How far the stylus may wander and still count as a tap, in pixels.
#define TAP_SLOP 5
#define HOLD_TIME 350
#define CLICK_TIME 70

#define MAIN_BUTTON_X 437

// Frames between moving the cursor somewhere and pressing. A button only takes
// a press once the cursor is known to be over it, and leaving the button and
// the window it was over before takes a frame each.
#define SETTLE_FRAMES 3

typedef enum {
    PAD_IDLE = 0,
    PAD_TOUCHED, // down, not yet known if it is a tap, a drag or a hold
    PAD_MOVE,
    PAD_HOLD, // moving with the button down
    PAD_PRESS, // holding down something on the bottom screen
    PAD_WAIT, // ignore the stylus until it is lifted
} pad_state_e;

static pad_state_e state = PAD_IDLE;
static rectMap_e state_map = DISPLAY_LAST;
static u64 touch_time;
static int start_x, start_y;
static int last_x, last_y;
static float rest_x, rest_y;

// A click goes on for a moment after the stylus is lifted, because buttons have
// to be seen down and then up again.
static bool clicking = false;
static u64 click_time;
static int settle = 0;

// Where to put the cursor back after pressing something on the bar.
static bool restore = false;
static int restore_x, restore_y;

bool ctr_touchpad_active(void)
{
    return ctr_rectMap.active != DISPLAY_FIELD
        && ctr_rectMap.active != DISPLAY_MOVIE
        && ctr_rectMap.active != DISPLAY_SPLASH;
}

bool ctr_touchpad_pressing(void)
{
    return state == PAD_PRESS || clicking || restore;
}

// Finds what the bottom screen shows at a position. Returns false if there is
// nothing to press there, and a click belongs to the cursor instead.
static bool find_target(int x, int y, int *game_x, int *game_y)
{
    if (ctr_rectMap.active == DISPLAY_GUI)
        return ctr_bar_at(x, y, game_x, game_y) && win_button_at(*game_x, *game_y);

    if (ctr_popup.visible) {
        *game_x = ctr_popup.src_x + x - ctr_popup.dst_x;
        *game_y = ctr_popup.src_y + y - ctr_popup.dst_y;

        int inside_x = *game_x;
        int inside_y = *game_y;
        ctr_popup_clamp(&inside_x, &inside_y);
        return inside_x == *game_x && inside_y == *game_y;
    }

    *game_x = ctr_view.bot_x + x;
    *game_y = ctr_view.bot_y + y;

    // On the main menu only the red lights are buttons. Let the words beside
    // them work as well.
    if (ctr_rectMap.active == DISPLAY_MAIN && !win_button_at(*game_x, *game_y)
        && *game_x > MAIN_BUTTON_X && win_button_at(MAIN_BUTTON_X, *game_y))
        *game_x = MAIN_BUTTON_X;

    return true;
}

static void move_to_target(int x, int y)
{
    if (ctr_rectMap.active == DISPLAY_GUI && !restore) {
        mouse_get_position(&restore_x, &restore_y);
        restore = restore_y < 380;
    }

    ctr_input_move_mouse(x, y);
    settle = SETTLE_FRAMES;
}

// Moves the cursor by the stylus movement, further when the stylus is fast.
static void drag(int x, int y, int *delta_x, int *delta_y)
{
    int dx = x - last_x;
    int dy = y - last_y;
    last_x = x;
    last_y = y;

    float gain = 1.f + sqrtf((float)(dx * dx + dy * dy)) * 0.08f;
    if (gain > 2.5f)
        gain = 2.5f;

    rest_x += dx * gain;
    rest_y += dy * gain;

    int move_x = (int)rest_x;
    int move_y = (int)rest_y;
    rest_x -= move_x;
    rest_y -= move_y;

    *delta_x += move_x;
    *delta_y += move_y;
}

void ctr_touchpad_frame(int *delta_x, int *delta_y, int *buttons)
{
    u64 now = osGetTime();
    bool touching = (ctr_input.frame.kHeld & KEY_TOUCH) != 0;

    // A menu opened or closed: whatever was going on belonged to the old one.
    if (state_map != ctr_rectMap.active) {
        state_map = ctr_rectMap.active;
        state = touching ? PAD_WAIT : PAD_IDLE;
        clicking = false;
        restore = false;
    }

    if (!ctr_touchpad_active())
        return;

    if (clicking) {
        if (settle > 0) {
            settle--;
            return;
        }

        if (click_time == 0)
            click_time = now;

        if (now - click_time < CLICK_TIME) {
            *buttons |= MOUSE_STATE_LEFT_BUTTON_DOWN;
            return;
        }

        // Let go this time, and move away the next.
        clicking = false;
        return;
    }

    touchPosition touch;
    hidTouchRead(&touch);
    int x = touch.px;
    int y = touch.py;
    int game_x, game_y;

    if (!touching) {
        if (state == PAD_TOUCHED) {
            if (find_target(start_x, start_y, &game_x, &game_y))
                move_to_target(game_x, game_y);
            else if (ctr_rectMap.active != DISPLAY_GUI) {
                state = PAD_IDLE;
                return;
            }

            state = PAD_IDLE;
            clicking = true;
            click_time = 0;
            return;
        }

        if (state == PAD_PRESS) {
            state = PAD_IDLE;
            // Lifted before it was pressed at all.
            clicking = settle > 0;
            click_time = 0;
            return;
        }

        state = PAD_IDLE;
    }

    if (restore && state != PAD_PRESS) {
        restore = false;
        ctr_input_move_mouse(restore_x, restore_y);
    }

    if (!touching)
        return;

    switch (state) {
    case PAD_IDLE:
        settle = 0;
        state = PAD_TOUCHED;
        touch_time = now;
        start_x = last_x = x;
        start_y = last_y = y;
        rest_x = 0.f;
        rest_y = 0.f;
        break;
    case PAD_TOUCHED:
        if (abs(x - start_x) > TAP_SLOP || abs(y - start_y) > TAP_SLOP) {
            state = PAD_MOVE;
            last_x = x;
            last_y = y;
        } else if (now - touch_time >= HOLD_TIME) {
            if (find_target(start_x, start_y, &game_x, &game_y)) {
                move_to_target(game_x, game_y);
                state = PAD_PRESS;
            } else {
                state = PAD_HOLD;
            }
            last_x = x;
            last_y = y;
        }
        break;
    case PAD_MOVE:
        drag(x, y, delta_x, delta_y);
        break;
    case PAD_HOLD:
        drag(x, y, delta_x, delta_y);
        *buttons |= MOUSE_STATE_LEFT_BUTTON_DOWN;
        break;
    case PAD_PRESS:
        // On a menu, what is held follows the stylus.
        if (ctr_rectMap.active != DISPLAY_GUI) {
            *delta_x += x - last_x;
            *delta_y += y - last_y;
        }
        last_x = x;
        last_y = y;
        if (settle > 0)
            settle--;
        else
            *buttons |= MOUSE_STATE_LEFT_BUTTON_DOWN;
        break;
    case PAD_WAIT:
        break;
    }
}

} // namespace fallout
