#include <math.h>
#include <string.h>
#include <stdio.h>

#include "ctr_input.h"
#include "ctr_gfx.h"
#include "ctr_menu.h"
#include "ctr_rectmap.h"
#include "ctr_sys.h"
#include "ctr_touchpad.h"

#include "platform_compat.h"

#include "plib/gnw/gnw.h"
#include "plib/gnw/svga.h"
#include "plib/gnw/input.h"
#include "plib/gnw/mouse.h"
#include "plib/gnw/touch.h"
#include "plib/gnw/debug.h"

#include "game/gdialog.h"
#include "game/intface.h"
#include "game/map.h"
#include "game/scripts.h"

namespace fallout {

#define FLAG_NONE 0x00
#define FLAG_SELECT_DDOWN 0x01
#define FLAG_SELECT_DUP 0x02
#define FLAG_SELECT_DLEFT 0x04
#define FLAG_SELECT_DRIGHT 0x08
#define FLAG_START_DDOWN 0x10
#define FLAG_START_DUP 0x20
#define FLAG_START_DLEFT 0x40
#define FLAG_START_DRIGHT 0x80

#define KEY_PRESS(x) ((ctr_input.frame.kHeld & (x)) && !(oldpad & (x)))
#define KEY_HELD(x) (ctr_input.frame.kHeld & (x))
#define KEY_RELEASED(x) (!(ctr_input.frame.kHeld & (x)) && (oldpad & (x)))

#define ABOUT_INPUT_MAX_SIZE 128
#define MAX_DICT_WORDS 100

ctr_input_t ctr_input;

static u8 key_combi_flags = FLAG_NONE;
static u32 oldpad = 0;
static bool scaled_rect_top = false;

static SwkbdDictWord words[MAX_DICT_WORDS];
static int num_words;
static int dictId = -1;


void ctr_input_move_mouse(int x, int y)
{
    mouse_hide();
    mouse_set_position(x, y);
    mouse_show();
}

void ctr_input_center_mouse(void)
{
    ctr_input_move_mouse(offsetX_field + (rectMaps[DISPLAY_FIELD][0]->src_w / 2),
            offsetY_field + (rectMaps[DISPLAY_FIELD][0]->src_h / 2));
}

void ctr_input_get_touch(int *newX, int *newY)
{
    int x = ctr_input.frame.touchX;
    int y = ctr_input.frame.touchY;

    if (ctr_rectMap.active == DISPLAY_FIELD) {
        *newX = rectMaps[DISPLAY_FIELD][0]->src_x + x;
        *newY = rectMaps[DISPLAY_FIELD][0]->src_y + y;
    } else if (ctr_rectMap.active == DISPLAY_GUI) {
        ctr_bar_at(x, y, newX, newY);
    } else {
        *newX = ctr_view.bot_x + x;
        *newY = ctr_view.bot_y + y;
        if (*newY > 479)
            *newY = 479;
    }
}

void ctr_input_process(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if ((ctr_input.input == INPUT_TOUCH) &&
                (e.type == SDL_FINGERDOWN || e.type == SDL_FINGERUP || e.type == SDL_FINGERMOTION)) {
            float touchX = e.tfinger.x * 320;
            float touchY = e.tfinger.y * 240;

            ctr_input.frame.touchX = touchX;
            ctr_input.frame.touchY = touchY;
        }

        // The touchpad reads the screen itself.
        if (ctr_touchpad_active() && e.type != SDL_QUIT)
            continue;

        switch (e.type) {
        case SDL_FINGERDOWN:
            touch_handle_start(&(e.tfinger));
            break;
        case SDL_FINGERMOTION:
            touch_handle_move(&(e.tfinger));
            break;
        case SDL_FINGERUP:
            touch_handle_end(&(e.tfinger));
            break;

        case SDL_QUIT:
            exit(EXIT_SUCCESS);
            break;
        }
    }
    if (ctr_touchpad_active())
        touch_reset();
    else
        touch_process_gesture();

    ctr_input.frame.kHeld = hidKeysHeld();

    if ((ctr_rectMap.active == DISPLAY_FIELD) || (ctr_rectMap.active == DISPLAY_GUI)) {
        bool isTop = (ctr_rectMap.active == DISPLAY_GUI);
        if (scaled_rect_top == isTop)
            return;

        scaled_rect_top = isTop;
        setRectMapField(isTop);
        ctr_input_center_mouse();
    }
}

// Turns a stick position into a speed in pixels per second. Gentle near the
// middle for aiming at small things, fast at the rim for crossing the screen.
static void stick_velocity(int dx, int dy, float *vx, float *vy)
{
    const float deadzone = 20.f;
    const float range = 125.f;

    float length = sqrtf((float)(dx * dx + dy * dy));
    if (length <= deadzone)
        return;

    float push = (length - deadzone) / range;
    if (push > 1.f)
        push = 1.f;

    float speed = 40.f + 160.f * push + 440.f * push * push * push;
    *vx += dx / length * speed;
    *vy -= dy / length * speed;
}

void input_frame_axis(int *delta_x, int *delta_y)
{
    static u64 last_time = 0;
    static float rest_x = 0.f;
    static float rest_y = 0.f;

    u64 now = osGetTime();
    u64 elapsed = now - last_time;
    last_time = now;
    if (elapsed > 50)
        elapsed = 50;

    if ((ctr_rectMap.active == DISPLAY_MOVIE) || (ctr_rectMap.active == DISPLAY_SPLASH))
        return;

    circlePosition circle;
    hidCircleRead(&circle);

    circlePosition cstick;
    hidCstickRead(&cstick);

    float vx = 0.f;
    float vy = 0.f;
    stick_velocity(circle.dx, circle.dy, &vx, &vy);
    stick_velocity(cstick.dx, cstick.dy, &vx, &vy);

    if (vx == 0.f && vy == 0.f) {
        rest_x = 0.f;
        rest_y = 0.f;
        return;
    }

    // Keep the fractions, so slow movement is smooth and the speed does not
    // depend on how often this runs.
    rest_x += vx * elapsed / 1000.f;
    rest_y += vy * elapsed / 1000.f;

    int move_x = (int)rest_x;
    int move_y = (int)rest_y;
    rest_x -= move_x;
    rest_y -= move_y;

    *delta_x += move_x;
    *delta_y += move_y;
}

// During the game the cursor belongs to the map. The interface bar is worked
// by touch, so the cursor stops at the edge of the map instead of entering it.
static void keep_cursor_on_map(int *delta_x, int *delta_y)
{
    if (!ctr_rectmap_is_game() || (*delta_x == 0 && *delta_y == 0))
        return;

    int x, y;
    mouse_get_position(&x, &y);
    if (y >= 380) {
        ctr_input_center_mouse();
        *delta_x = 0;
        *delta_y = 0;
    } else if (y + *delta_y >= 380) {
        *delta_y = 379 - y;
    }
}

void input_frame_buttons(int *delta_x, int *delta_y, int *buttons)
{
#ifdef _DEBUG_OVERLAY
    if (KEY_HELD(KEY_START) && KEY_PRESS(KEY_DUP)) {
        ctr_gfx.overlayEnable = !ctr_gfx.overlayEnable;
        key_combi_flags |= FLAG_START_DUP;
    }

    if (KEY_HELD(KEY_START) && KEY_PRESS(KEY_DDOWN)) {
        ctr_gfx.overlayEnableExtra = !ctr_gfx.overlayEnableExtra;
        key_combi_flags |= FLAG_START_DDOWN;
    }

    if (KEY_HELD(KEY_START) && KEY_PRESS(KEY_DRIGHT)) {
        linearHeapAvailable = ctr_sys_check_linear_heap();
        heapAvailable = ctr_sys_check_heap();
        key_combi_flags |= FLAG_START_DRIGHT;
    }

    if (KEY_HELD(KEY_START) && KEY_PRESS(KEY_DLEFT)) {
        ctr_gfx.isWide = !ctr_gfx.isWide;
        gfxSetWide(ctr_gfx.isWide);
        ctr_gfx_reinit();
        key_combi_flags |= FLAG_SELECT_DLEFT;
    }
#endif
    // Carrying an item or choosing from its menu: nothing else applies.
    if (ctr_drag_active()) {
        ctr_menu_frame(ctr_input.frame.kHeld, ctr_input.frame.kHeld & ~oldpad, delta_x, buttons);
        oldpad = ctr_input.frame.kHeld;
        return;
    }

    if (KEY_RELEASED(KEY_START)) {
        if (key_combi_flags) {
            key_combi_flags = FLAG_NONE;
        } else {
            if ((ctr_rectMap.active != DISPLAY_MOVIE) &&
                    (ctr_rectMap.active != DISPLAY_MAIN) &&
                    (ctr_rectMap.active != DISPLAY_FULL)) {
                GNW_add_input_buffer(KEY_ESCAPE);
            }
        }
    }

    if (KEY_RELEASED(KEY_SELECT)) {
        if (key_combi_flags) {
            key_combi_flags = FLAG_NONE;
        } else {
            ctr_input.mode = ((ctr_input.mode + 1) % DISPLAY_MODE_FULL_TOP); // DISPLAY_MODE_LAST
            setActiveRectMap(DISPLAY_LAST);
        }
    }

    if (key_combi_flags == FLAG_NONE) {
        bool game = ctr_rectmap_is_game();
        bool pointer = (ctr_rectMap.active != DISPLAY_MOVIE) && (ctr_rectMap.active != DISPLAY_SPLASH);

        // The full view can be showing either the game or a menu.
        bool menu = pointer && (ctr_rectMap.main != DISPLAY_FIELD) && (ctr_rectMap.main != DISPLAY_GUI);

        // Left click, held for as long as the button is.
        if (menu) {
            ctr_menu_frame(ctr_input.frame.kHeld, ctr_input.frame.kHeld & ~oldpad, delta_x, buttons);
        } else if (pointer && KEY_HELD(KEY_A | KEY_R | KEY_ZL)) {
            *buttons |= MOUSE_STATE_LEFT_BUTTON_DOWN;
        }

        // Right click.
        if ((KEY_PRESS(KEY_L)) || (KEY_PRESS(KEY_ZR)) || (game && (KEY_PRESS(KEY_B)))) {
            *buttons |= MOUSE_STATE_RIGHT_BUTTON_DOWN;
        }

        // Back. Left out where it would end a conversation or quit.
        if (KEY_PRESS(KEY_B)) {
            if (pointer && !game &&
                    (ctr_rectMap.active != DISPLAY_MAIN) &&
                    (ctr_rectMap.active != DISPLAY_FULL) &&
                    (ctr_rectMap.active != DISPLAY_DIALOG)) {
                GNW_add_input_buffer(KEY_ESCAPE);
            }
        }

        if (KEY_PRESS(KEY_X)) {
            if (game && intface_is_enabled())
                GNW_add_input_buffer(KEY_LOWERCASE_I);
        }

        // Swap the map and the interface bar between the screens.
        if (KEY_PRESS(KEY_Y)) {
            if (ctr_rectMap.active == DISPLAY_FIELD)
                setActiveRectMap(DISPLAY_GUI);
            else if (ctr_rectMap.active == DISPLAY_GUI)
                setActiveRectMap(DISPLAY_FIELD);
        }

        if ((ctr_rectMap.active == DISPLAY_FIELD) || (ctr_rectMap.active == DISPLAY_GUI)) {
            offsetX_field = rectMaps[DISPLAY_FIELD][0]->src_x;
            offsetY_field = rectMaps[DISPLAY_FIELD][0]->src_y;

            if (KEY_HELD(KEY_DUP)) {
                if (offsetY_field > 0) {
                    int deltaY = (offsetY_field >= 20) ? 20 : offsetY_field;
                    offsetY_field -= deltaY;
                    if (ctr_rectMap.active != DISPLAY_GUI) {
                        *delta_y -= deltaY;
                    } else {
                        int x, y;
                        mouse_get_position(&x, &y);
                        if (y < 380) {
                            *delta_y -= deltaY;
                        }
                    }
                } else {
                    map_scroll(0, -1);
                }
            }
            if (KEY_HELD(KEY_DDOWN)) {
                if (offsetY_field < offsetY_field_scaled_max) {
                    int deltaY = (offsetY_field_scaled_max - offsetY_field >= 20) ?
                                 20 : offsetY_field_scaled_max - offsetY_field;
                    offsetY_field += deltaY;
                    if (ctr_rectMap.active != DISPLAY_GUI) {
                        *delta_y += deltaY;
                    } else {
                        int x, y;
                        mouse_get_position(&x, &y);
                        if (y < 380) {
                            *delta_y += deltaY;
                        }
                    }
                } else {
                    map_scroll(0, 1);
                }
            }
            if (KEY_HELD(KEY_DLEFT)) {
                if (offsetX_field > 0) {
                    int deltaX = (offsetX_field >= 20) ? 20 : offsetX_field;
                    offsetX_field -= deltaX;
                    if (ctr_rectMap.active != DISPLAY_GUI) {
                        *delta_x -= deltaX;
                    } else {
                        int x, y;
                        mouse_get_position(&x, &y);
                        if (y < 380) {
                            *delta_x -= deltaX;
                        }
                    }
                } else {
                    map_scroll(-1, 0);
                }
            }
            if (KEY_HELD(KEY_DRIGHT)) {
                if (offsetX_field < offsetX_field_scaled_max) {
                    int deltaX = (offsetX_field_scaled_max - offsetX_field >= 20) ?
                                 20 : offsetX_field_scaled_max - offsetX_field;
                    offsetX_field += deltaX;
                    if (ctr_rectMap.active != DISPLAY_GUI) {
                        *delta_x += deltaX;
                    } else {
                        int x, y;
                        mouse_get_position(&x, &y);
                        if (y < 380) {
                            *delta_x += deltaX;
                        }
                    }
                } else {
                    map_scroll(1, 0);
                }
            }
            rectMaps[DISPLAY_FIELD][0]->src_x = offsetX_field;
            rectMaps[DISPLAY_FIELD][0]->src_y = offsetY_field;
        } else if (!menu) {
            if (KEY_HELD(KEY_DUP)) {
                map_scroll(0, -1);
            }
            if (KEY_HELD(KEY_DDOWN)) {
                map_scroll(0, 1);
            }
            if (KEY_HELD(KEY_DLEFT)) {
                map_scroll(-1, 0);
            }
            if (KEY_HELD(KEY_DRIGHT)) {
                map_scroll(1, 0);
            }
        }
    }
    oldpad = ctr_input.frame.kHeld;
}

int ctr_input_frame(void)
{
    int delta_x = 0;
    int delta_y = 0;
    int buttons = 0;

    // Some loops wait for a button to be let go without processing events, so
    // read the hardware here as well.
    hidScanInput();
    ctr_input.frame.kHeld = hidKeysHeld();

    if (ctr_popup.visible) {
        int x, y;
        mouse_get_position(&x, &y);
        int inside_x = x;
        int inside_y = y;
        ctr_popup_clamp(&inside_x, &inside_y);
        if (inside_x != x || inside_y != y)
            ctr_input_move_mouse(ctr_popup.src_x + ctr_popup.width / 2,
                    ctr_popup.src_y + ctr_popup.height / 2);
    }

    ctr_touchpad_frame(&delta_x, &delta_y, &buttons);
    input_frame_axis(&delta_x, &delta_y);
    if (!ctr_touchpad_pressing())
        keep_cursor_on_map(&delta_x, &delta_y);
    input_frame_buttons(&delta_x, &delta_y, &buttons);

    if ((delta_x != 0) || (delta_y != 0) || (buttons != 0)) {
        mouse_simulate_input(delta_x, delta_y, buttons);
        return 1;
    }

    return 0;
}

bool ctr_input_key_pressed(void)
{
    // Brushing a stick must not skip a movie.
    const u32 sticks = KEY_CPAD_UP | KEY_CPAD_DOWN | KEY_CPAD_LEFT | KEY_CPAD_RIGHT
            | KEY_CSTICK_UP | KEY_CSTICK_DOWN | KEY_CSTICK_LEFT | KEY_CSTICK_RIGHT;
    bool pressed = (ctr_input.frame.kHeld & ~sticks) && !(oldpad & ~sticks);
    oldpad = ctr_input.frame.kHeld;

    return pressed;
}

void to_lowercase(char* str) {
    for (int i = 0; str[i]; i++) {
        str[i] = tolower((unsigned char)str[i]);
    }
}

void swkbd_about_lookup_word(void)
{
    Script* scr;

    int message_list_id;
    int message_id;
    char* str;

    num_words = 0;

    while (num_words < MAX_DICT_WORDS) {
        if (scr_ptr(dialog_target->sid, &scr) != -1) {
            message_list_id = scr->scr_script_idx + 1;
            for (message_id = 1000; message_id < 1100; message_id++) {
                str = scr_get_msg_str(message_list_id, message_id);

                if (str != NULL && compat_stricmp(str, "Error") != 0) {
                    to_lowercase(str);
#ifdef _DEBUG
                    debug_printf("about_lookup_word: %s\n", str);
#endif
                    swkbdSetDictWord(&words[num_words], str, str);
                    num_words++;
                }
            }
        }
        message_list_id = 1;
        for (message_id = 600 * map_data.field_34 + 1000; message_id < 600 * map_data.field_34 + 1100; message_id++) {
            str = scr_get_msg_str(message_list_id, message_id);

            if (str != NULL && compat_stricmp(str, "Error") != 0) {
                to_lowercase(str);
#ifdef _DEBUG
                debug_printf("about_lookup_word: %s\n", str);
#endif
                swkbdSetDictWord(&words[num_words], str, str);
                num_words++;
            }
        }
        break;
    }
}

void ctr_input_swkdb_init(void)
{
    if (dictId == dialog_target->sid)
        return;

    dictId = dialog_target->sid;
    swkbd_about_lookup_word();
}

int ctr_input_swkbd(const char *hintText, const char *inText, char *outText)
{
    SwkbdState swkbd;
    static SwkbdStatusData swkbdStatus;
    static SwkbdLearningData swkbdLearning;
    char mybuf[ABOUT_INPUT_MAX_SIZE];

    swkbdInit(&swkbd, SWKBD_TYPE_NORMAL, 2, -1);
    swkbdSetValidation(&swkbd, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    swkbdSetInitialText(&swkbd, inText);
    swkbdSetHintText(&swkbd, hintText);
    swkbdSetButton(&swkbd, SWKBD_BUTTON_LEFT, "Done", true);
    swkbdSetButton(&swkbd, SWKBD_BUTTON_RIGHT, "Close", false);
    swkbdSetFeatures(&swkbd,
            SWKBD_PREDICTIVE_INPUT | SWKBD_ALLOW_HOME | SWKBD_ALLOW_RESET | SWKBD_ALLOW_POWER);
    swkbdSetDictionary(&swkbd, words, sizeof(words)/sizeof(SwkbdDictWord));

    static bool reload = false;
    swkbdSetStatusData(&swkbd, &swkbdStatus, reload, true);
    swkbdSetLearningData(&swkbd, &swkbdLearning, reload, true);
    reload = true;

    SwkbdButton button = swkbdInputText(&swkbd, mybuf, sizeof(mybuf));

    if (button == SWKBD_BUTTON_LEFT) {
    strncpy(outText, mybuf, ABOUT_INPUT_MAX_SIZE - 1);

    outText[ABOUT_INPUT_MAX_SIZE - 1] = '\0';
        return 1;
    } else if (button == SWKBD_BUTTON_RIGHT) {
        outText[0] = '\0';
        return -1;
    }

    outText[0] = '\0';
#ifdef _DEBUG
    debug_printf("swkbd event: %i, %d\n", button, swkbdGetResult(&swkbd));
#endif
    return -2;
}

void ctr_input_init(void)
{
    ctr_input.input = INPUT_TOUCH;

    scaled_rect_top = true;
    setRectMapField(true);
    ctr_input_center_mouse();
}

void ctr_input_exit(void)
{
    return;
}

} // namespace fallout
