#include "ctr_menu.h"

#include <stdlib.h>

#include "ctr_input.h"
#include "ctr_rectmap.h"
#include "ctr_touchpad.h"

#include "plib/gnw/gnw.h"
#include "plib/gnw/input.h"
#include "plib/gnw/kb.h"
#include "plib/gnw/mouse.h"

namespace fallout {

#define CLICK_KEYS (KEY_A | KEY_R | KEY_ZL)
#define DPAD_KEYS (KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT)

#define REPEAT_DELAY 350
#define REPEAT_TIME 110
#define SLIDER_REPEAT_TIME 30
#define SLIDER_STEP 4

// A button only takes a press once the cursor is known to be over it, which
// takes a few frames. Presses that come sooner are kept until then.
#define SETTLE_FRAMES 3
#define CLICK_TIME 70

// The game has to see that a drag was cancelled before the button goes up.
#define CANCEL_FRAMES 2

// The pictures of the people whose items are shown.
#define BODY_CODE 2500
#define TARGET_BODY_CODE 2501

#define MAX_BUTTONS 128
#define MAX_TARGETS 256

typedef struct {
    Rect rect;
    int x, y; // where the cursor goes
    bool plain; // no picture of its own: an item slot or a line of text
} target_t;

// Lists that are one big button. The game works out the line from the height
// of the cursor, so each line is a target of its own.
typedef struct {
    int code;
    int width, height; // 0 matches any size
    float first; // middle of the first line, from the top of the button
    float step;
    int rows, columns;
} list_t;

static const list_t lists[] = {
    { 525, 125, 227, 10.f, 33.f, 7, 1 }, // character: primary stats
    { 526, 124, 32, 5.f, 10.f, 3, 1 }, // character: level
    { 527, 283, 105, 6.f, 11.f, 9, 1 }, // character: perks, karma, kills
    { 528, 122, 110, 6.f, 13.f, 8, 1 }, // character: condition
    { 529, 122, 135, 6.f, 13.f, 10, 1 }, // character: derived stats
    { 531, 223, 195, 5.4f, 10.833f, 18, 1 }, // character: skills
    { 534, 245, 100, 4.f, 13.56f, 8, 2 }, // character: traits
    { 535, 0, 0, 0.f, 0.f, 1, 3 }, // character: folder tabs
    { 501, 192, 129, 6.f, 12.f, 11, 1 }, // new perk
    { 502, 230, 353, 9.f, 34.f, 10, 1 }, // save slots
    { 502, 190, 124, 5.f, 10.f, 12, 1 }, // files
};

static target_t targets[MAX_TARGETS];
static int num_targets;

static int settle = 0;
static bool early_press = false;
static u64 early_time = 0;

// A press that was used up must be let go before it counts as a click again.
static bool wait_release = false;
static bool clicked_by_buttons = false;

static u32 repeat_key = 0;
static u64 repeat_time;

static bool drag = false;
static bool drag_by_buttons = false;
static bool drag_was_cancelled = false;
static ctr_drag_e drag_type;
static int cancel_frames;
static int list_step;
static int origin_x, origin_y;
static bool return_to_origin = false;

static int world_x, world_y, world_towns;
static u64 world_time = 0;

static bool drag_is_item(void)
{
    return drag_type == CTR_DRAG_ITEM || drag_type == CTR_DRAG_ITEM_NESTED;
}

static void add_target(int ulx, int uly, int lrx, int lry, int x, int y, bool plain)
{
    if (num_targets == MAX_TARGETS)
        return;

    target_t *target = &(targets[num_targets++]);
    target->rect.ulx = ulx;
    target->rect.uly = uly;
    target->rect.lrx = lrx;
    target->rect.lry = lry;
    target->x = x;
    target->y = y;
    target->plain = plain;
}

static bool add_list(const WinButton *button, int code)
{
    const Rect *rect = &(button->rect);
    int width = rect->lrx - rect->ulx + 1;
    int height = rect->lry - rect->uly + 1;

    for (size_t i = 0; i < sizeof(lists) / sizeof(lists[0]); i++) {
        const list_t *list = &(lists[i]);
        if (list->code != code)
            continue;
        if (list->width != 0 && (list->width != width || list->height != height))
            continue;

        int column_width = width / list->columns;
        for (int row = 0; row < list->rows; row++) {
            float middle = list->step != 0.f ? list->first + row * list->step : height / 2.f;
            float half = list->step != 0.f ? list->step / 2.f : height / 2.f;
            int y = rect->uly + (int)middle;

            for (int column = 0; column < list->columns; column++) {
                int ulx = rect->ulx + column * column_width;
                add_target(ulx, (int)(y - half), ulx + column_width - 1, (int)(y + half) - 1,
                        ulx + column_width / 2, y, true);
            }
        }
        return true;
    }

    return false;
}

static void find_targets(bool slots_only, bool body)
{
    static WinButton buttons[MAX_BUTTONS];
    int count = win_get_buttons(buttons, MAX_BUTTONS);
    bool world = ctr_rectMap.main == DISPLAY_WORLDMAP && osGetTime() - world_time < 250;

    num_targets = 0;

    for (int i = 0; i < count; i++) {
        const WinButton *button = &(buttons[i]);
        const Rect *rect = &(button->rect);
        int code = button->downCode != -1 ? button->downCode : button->upCode;
        int height = rect->lry - rect->uly + 1;
        int x = (rect->ulx + rect->lrx) / 2;
        int y = (rect->uly + rect->lry) / 2;

        if (slots_only) {
            if (button->plain && (body || (code != BODY_CODE && code != TARGET_BODY_CODE)))
                add_target(rect->ulx, rect->uly, rect->lrx, rect->lry, x, y, true);
            continue;
        }

        if (button->plain) {
            // The two halves of what someone says in a conversation. Going up
            // or down past the answers turns the page.
            if (code == KEY_ARROW_UP || code == KEY_ARROW_DOWN)
                continue;

            if (add_list(button, code))
                continue;

            // Preferences: the knob, not the space around it.
            if (code >= 505 && code <= 509 && height == 48) {
                x = 99;
                y = rect->uly + 25;
            } else if (code >= 510 && code <= 515 && height == 28) {
                x = 310;
                y = rect->uly + 17;
            }
        }

        if (world && code >= 500 && code < 512 && (world_towns & (1 << (code - 500))) == 0)
            continue;

        add_target(rect->ulx, rect->uly, rect->lrx, rect->lry, x, y, button->plain);
    }

    if (world && !slots_only && world_x > 22 && world_x < 472 && world_y > 21 && world_y < 463)
        add_target(world_x - 8, world_y - 8, world_x + 8, world_y + 8, world_x, world_y, true);
}

static int gap(int low, int high, int other_low, int other_high)
{
    if (other_low > high)
        return other_low - high;
    if (low > other_high)
        return low - other_high;
    return 0;
}

// Finds the nearest target in a direction, preferring what is straight ahead.
static const target_t *find_next(int x, int y, const target_t *from, u32 key)
{
    Rect here = { x, y, x, y };
    if (from != NULL)
        here = from->rect;

    bool vertical = key == KEY_DUP || key == KEY_DDOWN;
    bool forward = key == KEY_DDOWN || key == KEY_DRIGHT;

    const target_t *best = NULL;
    int best_cost = 0;

    for (int i = 0; i < num_targets; i++) {
        const target_t *target = &(targets[i]);
        const Rect *rect = &(target->rect);
        if (target == from)
            continue;

        int position = vertical ? y : x;
        int near_edge;
        if (vertical)
            near_edge = forward ? rect->uly : rect->lry;
        else
            near_edge = forward ? rect->ulx : rect->lrx;

        if (forward ? near_edge < position : near_edge > position)
            continue;

        int along = vertical ? gap(here.uly, here.lry, rect->uly, rect->lry)
                             : gap(here.ulx, here.lrx, rect->ulx, rect->lrx);
        int aside = vertical ? gap(here.ulx, here.lrx, rect->ulx, rect->lrx)
                             : gap(here.uly, here.lry, rect->uly, rect->lry);

        if (aside > along * 2 + 24)
            continue;

        int offset = vertical ? abs(target->x - x) : abs(target->y - y);
        int cost = along * 4 + aside * 12 + offset;
        if (best == NULL || cost < best_cost) {
            best = target;
            best_cost = cost;
        }
    }

    return best;
}

static const target_t *target_at(int x, int y)
{
    const target_t *found = NULL;
    int found_size = 0;

    for (int i = 0; i < num_targets; i++) {
        const Rect *rect = &(targets[i].rect);
        if (x < rect->ulx || x > rect->lrx || y < rect->uly || y > rect->lry)
            continue;

        int size = (rect->lrx - rect->ulx + 1) * (rect->lry - rect->uly + 1);
        if (found == NULL || size < found_size) {
            found = &(targets[i]);
            found_size = size;
        }
    }

    return found;
}

// There is nothing further that way, so scroll the list instead.
static void scroll(int x, const target_t *from, u32 key)
{
    bool up = key == KEY_DUP;

    if (key == KEY_DLEFT || key == KEY_DRIGHT) {
        if (ctr_rectMap.main == DISPLAY_WORLDMAP || ctr_rectMap.main == DISPLAY_CHAR_SELECT)
            GNW_add_input_buffer(key == KEY_DLEFT ? KEY_ARROW_LEFT : KEY_ARROW_RIGHT);
        return;
    }

    // Not from a button beside the list.
    if (from != NULL && !from->plain)
        return;

    int code = up ? KEY_ARROW_UP : KEY_ARROW_DOWN;
    if (ctr_rectMap.main == DISPLAY_INVENTORY_LOOT) {
        if (x >= 320)
            code = up ? KEY_CTRL_ARROW_UP : KEY_CTRL_ARROW_DOWN;
    } else if (ctr_rectMap.main == DISPLAY_INVENTORY_TRADE) {
        // Four lists side by side: yours, your offer, their offer, theirs.
        if (x >= 400)
            code = up ? KEY_CTRL_ARROW_UP : KEY_CTRL_ARROW_DOWN;
        else if (x >= 320)
            code = up ? KEY_CTRL_PAGE_UP : KEY_CTRL_PAGE_DOWN;
        else if (x >= 240)
            code = up ? KEY_PAGE_UP : KEY_PAGE_DOWN;
    }
    GNW_add_input_buffer(code);
}

static const target_t *find_nearest(int x, int y)
{
    const target_t *best = NULL;
    int best_distance = 0;

    for (int i = 0; i < num_targets; i++) {
        int dx = targets[i].x - x;
        int dy = targets[i].y - y;
        int distance = dx * dx + dy * dy;
        if (best == NULL || distance < best_distance) {
            best = &(targets[i]);
            best_distance = distance;
        }
    }

    return best;
}

static void move(u32 key, bool slots_only)
{
    int x, y;
    mouse_get_position(&x, &y);

    find_targets(slots_only, drag_type == CTR_DRAG_ITEM_NESTED);

    const target_t *from = target_at(x, y);
    const target_t *next = find_next(x, y, from, key);

    // Not on anything yet, so any direction has to lead somewhere. On the world
    // map it scrolls instead.
    if (next == NULL && from == NULL && ctr_rectMap.main != DISPLAY_WORLDMAP)
        next = find_nearest(x, y);

    if (next != NULL) {
        ctr_input_move_mouse(next->x, next->y);
        settle = SETTLE_FRAMES;
    } else if (!slots_only) {
        scroll(x, from, key);
    }
}

// Returns the direction to move in now, or 0. Holding a direction repeats it.
static u32 dpad_step(u32 held, u32 pressed, int interval)
{
    static const u32 keys[] = { KEY_DUP, KEY_DDOWN, KEY_DLEFT, KEY_DRIGHT };
    u64 now = osGetTime();

    for (int i = 0; i < 4; i++) {
        if (pressed & keys[i]) {
            repeat_key = keys[i];
            repeat_time = now + REPEAT_DELAY;
            return repeat_key;
        }
    }

    if (repeat_key == 0 || !(held & repeat_key)) {
        repeat_key = 0;
        return 0;
    }

    if (now < repeat_time)
        return 0;

    repeat_time = now + interval;
    return repeat_key;
}

static void drag_frame(u32 held, u32 pressed, int *delta_x, int *buttons)
{
    if (drag_was_cancelled) {
        if (cancel_frames > 0) {
            cancel_frames--;
            *buttons |= MOUSE_STATE_LEFT_BUTTON_DOWN;
            return;
        }

        // The corner of the window takes no items, so the item goes back.
        Rect rect;
        if (drag_is_item() && win_get_top_rect(&rect))
            ctr_input_move_mouse(rect.ulx, rect.uly);
        return;
    }

    if (pressed & KEY_B) {
        drag_was_cancelled = true;
        cancel_frames = CANCEL_FRAMES;
    } else if (pressed & CLICK_KEYS) {
        return;
    } else {
        u32 key = dpad_step(held, pressed, drag_type == CTR_DRAG_SLIDER ? SLIDER_REPEAT_TIME : REPEAT_TIME);
        if (key != 0) {
            if (drag_is_item())
                move(key, true);
            else if (drag_type == CTR_DRAG_LIST && (key == KEY_DUP || key == KEY_DDOWN))
                list_step = key == KEY_DUP ? -1 : 1;
            else if (drag_type == CTR_DRAG_SLIDER && (key == KEY_DLEFT || key == KEY_DRIGHT))
                *delta_x += key == KEY_DLEFT ? -SLIDER_STEP : SLIDER_STEP;
        }
    }

    *buttons |= MOUSE_STATE_LEFT_BUTTON_DOWN;
}

void ctr_menu_frame(u32 held, u32 pressed, int *delta_x, int *buttons)
{
    if (ctr_drag_active()) {
        drag_frame(held, pressed, delta_x, buttons);
        return;
    }

    if (return_to_origin) {
        return_to_origin = false;
        ctr_input_move_mouse(origin_x, origin_y);
    }

    if (!(held & CLICK_KEYS))
        wait_release = false;

    // The stylus has the cursor.
    if (ctr_touchpad_pressing()) {
        clicked_by_buttons = false;
        return;
    }

    if (!(held & CLICK_KEYS)) {
        u32 key = dpad_step(held, pressed, REPEAT_TIME);
        if (key != 0)
            move(key, false);
    }

    bool down = (held & CLICK_KEYS) && !wait_release;

    if (settle > 0) {
        settle--;
        if (down)
            early_press = true;
        early_time = osGetTime();
        down = false;
    } else if (early_press) {
        if (osGetTime() - early_time < CLICK_TIME)
            down = true;
        else
            early_press = false;
    }

    clicked_by_buttons = down;
    if (down)
        *buttons |= MOUSE_STATE_LEFT_BUTTON_DOWN;
}

bool ctr_drag_active(void)
{
    return drag && drag_by_buttons;
}

void ctr_drag_begin(ctr_drag_e type)
{
    drag = true;
    drag_type = type;
    drag_by_buttons = clicked_by_buttons;
    drag_was_cancelled = false;
    list_step = 0;
    early_press = false;
    repeat_key = 0;
    mouse_get_position(&origin_x, &origin_y);
}

void ctr_drag_end(void)
{
    if (ctr_drag_active()) {
        // Still down from putting the item down.
        wait_release = true;
        return_to_origin = drag_was_cancelled;
    }
    drag = false;
}

bool ctr_drag_by_buttons(void)
{
    return drag_by_buttons;
}

bool ctr_drag_cancelled(void)
{
    return ctr_drag_active() && drag_was_cancelled;
}

int ctr_drag_list_step(void)
{
    int step = list_step;
    list_step = 0;
    return step;
}

void ctr_menu_set_world(int x, int y, int towns)
{
    world_x = x;
    world_y = y;
    world_towns = towns;
    world_time = osGetTime();
}

} // namespace fallout
