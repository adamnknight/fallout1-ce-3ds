#include "ctr_stereo.h"

#include <string.h>

namespace fallout {

// Distance between the two eyes' pictures of a pixel, at full slider. The top
// of the view is furthest behind the screen and SCREEN_ROW is level with it.
#define DISPARITY_PER_ROW (14.f / 240.f)
#define SCREEN_ROW 200
#define MAX_DISPARITY 6
#define FLAT_DISPARITY 8

#define MAX_HEIGHT 255
#define MARGIN 16

#define EMPTY (-128)
#define CURSOR_NEARNESS 127

static unsigned char heights[STEREO_MAP_HEIGHT][STEREO_MAP_WIDTH];

static inline int clamp(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}

static inline unsigned char height_above(int ground_row, int row)
{
    return (unsigned char)clamp(ground_row - row, 0, MAX_HEIGHT);
}

void ctr_stereo_clear(int x, int y, int width, int height)
{
    int left = clamp(x, 0, STEREO_MAP_WIDTH);
    int right = clamp(x + width, 0, STEREO_MAP_WIDTH);
    int bottom = clamp(y + height, 0, STEREO_MAP_HEIGHT);

    for (int row = clamp(y, 0, STEREO_MAP_HEIGHT); row < bottom; row++)
        memset(&heights[row][left], 0, right - left);
}

void ctr_stereo_scroll(int dx, int dy)
{
    int width = STEREO_MAP_WIDTH - (dx < 0 ? -dx : dx);
    int height = STEREO_MAP_HEIGHT - (dy < 0 ? -dy : dy);
    if (width <= 0 || height <= 0)
        return;

    for (int i = 0; i < height; i++) {
        int row = dy < 0 ? STEREO_MAP_HEIGHT - 1 - i : i;
        memmove(&heights[row][dx < 0 ? -dx : 0], &heights[row + dy][dx > 0 ? dx : 0], width);
    }
}

static bool clip(int* x, int* y, int* width, int* height, int* skip_x, int* skip_y)
{
    int left = clamp(*x, 0, STEREO_MAP_WIDTH);
    int top = clamp(*y, 0, STEREO_MAP_HEIGHT);
    int right = clamp(*x + *width, 0, STEREO_MAP_WIDTH);
    int bottom = clamp(*y + *height, 0, STEREO_MAP_HEIGHT);

    *skip_x = left - *x;
    *skip_y = top - *y;
    *x = left;
    *y = top;
    *width = right - left;
    *height = bottom - top;
    return *width > 0 && *height > 0;
}

void ctr_stereo_mark_height(const unsigned char* src, int width, int height, int pitch, int x, int y, int value)
{
    int skip_x, skip_y;
    if (!clip(&x, &y, &width, &height, &skip_x, &skip_y))
        return;
    src += skip_y * pitch + skip_x;

    for (int row = 0; row < height; row++, src += pitch) {
        unsigned char* dest = &heights[y + row][x];
        for (int i = 0; i < width; i++) {
            if (src[i] != 0)
                dest[i] = value;
        }
    }
}

void ctr_stereo_mark(const unsigned char* src, int width, int height, int pitch, int x, int y, int ground_row)
{
    ctr_stereo_mark_masked(src, width, height, pitch, x, y, ground_row, NULL, 0);
}

void ctr_stereo_mark_masked(const unsigned char* src, int width, int height, int pitch, int x, int y, int ground_row,
    const unsigned char* mask, int mask_pitch)
{
    int skip_x, skip_y;
    if (!clip(&x, &y, &width, &height, &skip_x, &skip_y))
        return;
    src += skip_y * pitch + skip_x;
    if (mask != NULL)
        mask += skip_y * mask_pitch + skip_x;

    for (int row = 0; row < height; row++, src += pitch) {
        unsigned char* dest = &heights[y + row][x];
        unsigned char value = height_above(ground_row, y + row);
        for (int i = 0; i < width; i++) {
            // In the mask 0 is solid, otherwise 128 is solid and 1 clear.
            if (src[i] != 0 && (mask == NULL || mask[i] == 0 || mask[i] >= 64))
                dest[i] = value;
        }
        if (mask != NULL)
            mask += mask_pitch;
    }
}

void ctr_stereo_mark_outline(const unsigned char* src, int width, int height, int x, int y, int ground_row, bool flat)
{
    static const int dx[4] = { -1, 1, 0, 0 };
    static const int dy[4] = { 0, 0, -1, 1 };

    for (int row = 0; row < height; row++) {
        for (int column = 0; column < width; column++) {
            if (src[row * width + column] == 0)
                continue;

            for (int side = 0; side < 4; side++) {
                int nx = column + dx[side];
                int ny = row + dy[side];
                if (nx >= 0 && nx < width && ny >= 0 && ny < height && src[ny * width + nx] != 0)
                    continue;

                int map_x = x + nx;
                int map_y = y + ny;
                if (map_x >= 0 && map_x < STEREO_MAP_WIDTH && map_y >= 0 && map_y < STEREO_MAP_HEIGHT)
                    heights[map_y][map_x] = flat ? 0 : height_above(ground_row, map_y);
            }
        }
    }
}

static int round_to_int(float value)
{
    return (int)(value < 0.f ? value - 0.5f : value + 0.5f);
}

static int row_disparity(int view_row, float strength)
{
    float disparity = (view_row - SCREEN_ROW) * DISPARITY_PER_ROW;
    if (disparity > MAX_DISPARITY)
        disparity = MAX_DISPARITY;
    return round_to_int(disparity * strength);
}

// Nearer (positive) pixels move right for the left eye and left for the right
// eye. The two moves add up to the disparity.
static inline int eye_shift(int disparity, bool right)
{
    int left_shift = disparity >> 1;
    return right ? left_shift - disparity : left_shift;
}

int ctr_stereo_flat_shift(bool right, float strength)
{
    return eye_shift(round_to_int(-FLAT_DISPARITY * strength), right);
}

// Fills gaps that open up beside a nearer object by continuing the farther
// side, mirrored so that the texture carries on.
static void fill_gaps(unsigned char* out, signed char* nearness)
{
    int x = 0;
    while (x < STEREO_VIEW_WIDTH) {
        if (nearness[x] != EMPTY) {
            x++;
            continue;
        }

        int start = x;
        while (x < STEREO_VIEW_WIDTH && nearness[x] == EMPTY)
            x++;

        bool has_left = start > 0;
        bool has_right = x < STEREO_VIEW_WIDTH;
        if (!has_left && !has_right) {
            memset(out, 0, STEREO_VIEW_WIDTH);
            return;
        }

        if (has_left && (!has_right || nearness[start - 1] <= nearness[x])) {
            for (int i = start; i < x; i++)
                out[i] = out[clamp(2 * start - 1 - i, 0, start - 1)];
        } else {
            for (int i = x - 1; i >= start; i--) {
                int from = clamp(2 * x - 1 - i, x, STEREO_VIEW_WIDTH - 1);
                // Do not copy from the next gap.
                while (nearness[from] == EMPTY)
                    from--;
                out[i] = out[from];
            }
        }
    }
}

static inline bool same_word(const unsigned char* a, const unsigned char* b)
{
    unsigned int left, right;
    memcpy(&left, a, sizeof(left));
    memcpy(&right, b, sizeof(right));
    return left == right;
}

// Length of the stretch from x on that moves as one piece.
static int find_run_end(const unsigned char* screen, const unsigned char* map, const unsigned char* height, int x, int last)
{
    unsigned char value = height[x];
    bool is_cursor = screen[x] != map[x];
    unsigned char pattern[4] = { value, value, value, value };

    x++;
    if (!is_cursor) {
        while (x + 4 <= last && same_word(height + x, pattern) && same_word(screen + x, map + x))
            x += 4;
    }
    while (x < last && height[x] == value && (screen[x] != map[x]) == is_cursor)
        x++;
    return x;
}

struct EyeRow {
    unsigned char* out;
    signed char nearness[STEREO_VIEW_WIDTH];
    // Nothing has been drawn from this column on.
    int drawn_to;
};

static void draw_run(EyeRow* eye, const unsigned char* src, int target, int length, int near)
{
    if (target < 0) {
        src -= target;
        length += target;
        target = 0;
    }
    if (target + length > STEREO_VIEW_WIDTH)
        length = STEREO_VIEW_WIDTH - target;
    if (length <= 0)
        return;

    int i = 0;
    for (; i < length && target + i < eye->drawn_to; i++) {
        if (near > eye->nearness[target + i]) {
            eye->nearness[target + i] = near;
            eye->out[target + i] = src[i];
        }
    }
    if (i < length) {
        memcpy(eye->out + target + i, src + i, length - i);
        memset(eye->nearness + target + i, near, length - i);
        eye->drawn_to = target + length;
    }
}

void ctr_stereo_render_eyes(unsigned char* left, unsigned char* right, float strength,
    const unsigned char* screen, int screen_pitch, const unsigned char* map, int map_pitch,
    int view_x, int view_y, int cursor_x, int cursor_y)
{
    signed char disparities[STEREO_VIEW_HEIGHT + MAX_HEIGHT + 1];
    for (int row = 0; row < STEREO_VIEW_HEIGHT + MAX_HEIGHT + 1; row++)
        disparities[row] = row_disparity(row, strength);

    int cursor_row = clamp(cursor_y - view_y, 0, STEREO_VIEW_HEIGHT - 1);
    if (cursor_x >= 0 && cursor_x < STEREO_MAP_WIDTH && cursor_y >= 0 && cursor_y < STEREO_MAP_HEIGHT)
        cursor_row += heights[cursor_y][cursor_x];

    int first = clamp(view_x - MARGIN, 0, STEREO_MAP_WIDTH);
    int last = clamp(view_x + STEREO_VIEW_WIDTH + MARGIN, 0, STEREO_MAP_WIDTH);

    EyeRow eyes[2];
    for (int row = 0; row < STEREO_VIEW_HEIGHT; row++) {
        eyes[0].out = left + row * STEREO_VIEW_WIDTH;
        eyes[1].out = right + row * STEREO_VIEW_WIDTH;
        for (int eye = 0; eye < 2; eye++) {
            memset(eyes[eye].nearness, EMPTY, STEREO_VIEW_WIDTH);
            eyes[eye].drawn_to = 0;
        }

        int map_row = view_y + row;
        const unsigned char* screen_row = screen + map_row * screen_pitch;
        const unsigned char* map_pixels = map + map_row * map_pitch;
        const unsigned char* height_row = heights[map_row];

        int x = first;
        while (x < last) {
            int end = find_run_end(screen_row, map_pixels, height_row, x, last);
            bool is_cursor = screen_row[x] != map_pixels[x];
            int disparity = disparities[is_cursor ? cursor_row : row + height_row[x]];
            int near = is_cursor ? CURSOR_NEARNESS : disparity;

            draw_run(&eyes[0], screen_row + x, x - view_x + eye_shift(disparity, false), end - x, near);
            draw_run(&eyes[1], screen_row + x, x - view_x + eye_shift(disparity, true), end - x, near);
            x = end;
        }

        fill_gaps(eyes[0].out, eyes[0].nearness);
        fill_gaps(eyes[1].out, eyes[1].nearness);
    }
}

} // namespace fallout
