#include <iostream>
#include <stdlib.h>

#include "ctr_rectmap.h"
#include "ctr_input.h"
#include "ctr_gfx.h"

#include "plib/gnw/gnw.h"
#include "game/loadsave.h"

namespace fallout {

#define GAME_WIDTH 640
#define FIELD_HEIGHT 380

#define TOP_WIDTH 400
#define BOTTOM_WIDTH 320
#define SCREEN_HEIGHT 240
#define MAIN_PANEL_Y 20


rectMap_t ***rectMaps = { NULL };
int *numRectsInMap = { NULL };

int indicatorSlotNum = 0;

int saveSlotCursor = 4;
float saveSlotOffset = 0.f;

float offsetX_field = 160.f;
float offsetY_field = 40.f;

float offsetX_field_scaled_max;
float offsetY_field_scaled_max;

bool isAgeWindow = false;
bool isSexWindow = false;

int offsetY_char = 0;

ctr_popup_t ctr_popup = { false, 0, 0, 0, 0, 0, 0 };

ctr_view_t ctr_view = { 40, 0, 80, SCREEN_HEIGHT };

static int clamp_int(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}

// The top screen stays centred over the bottom one except near the edges,
// where the bottom one carries on so that every pixel can be reached.
static void view_set_x(int bot_x)
{
    ctr_view.bot_x = clamp_int(bot_x, 0, GAME_WIDTH - BOTTOM_WIDTH);
    ctr_view.top_x = clamp_int(ctr_view.bot_x - (TOP_WIDTH - BOTTOM_WIDTH) / 2, 0, GAME_WIDTH - TOP_WIDTH);
}

void ctr_view_follow(int mouse_x)
{
    // The main menu's button panel fits on the bottom screen whole.
    if (ctr_rectMap.active == DISPLAY_MAIN) {
        ctr_view = { 0, 0, GAME_WIDTH - BOTTOM_WIDTH, MAIN_PANEL_Y };
        return;
    }

    int bot_x = ctr_view.bot_x;

    if (mouse_x < bot_x)
        bot_x = mouse_x;
    else if (mouse_x > bot_x + BOTTOM_WIDTH - 1)
        bot_x = mouse_x - (BOTTOM_WIDTH - 1);

    view_set_x(bot_x);

    // The character's details are drawn in the top left to fit the top screen.
    if (ctr_rectMap.active == DISPLAY_CHAR_SELECT)
        ctr_view.top_x = 0;

    ctr_view.top_y = 0;
    ctr_view.bot_y = SCREEN_HEIGHT;
}

rectMap_t ctr_movie_rect;

void ctr_view_set_movie(int x, int y, int width, int height)
{
    float scale = 1.f;
    if (width > TOP_WIDTH)
        scale = (float)TOP_WIDTH / width;
    if (height * scale > SCREEN_HEIGHT)
        scale = (float)SCREEN_HEIGHT / height;

    int dst_w = (int)(width * scale + 0.5f);
    int dst_h = (int)(height * scale + 0.5f);

    ctr_movie_rect.src_x = x;
    ctr_movie_rect.src_y = y;
    ctr_movie_rect.src_w = width;
    ctr_movie_rect.src_h = height;
    ctr_movie_rect.dst_x = (TOP_WIDTH - dst_w) / 2;
    ctr_movie_rect.dst_y = (SCREEN_HEIGHT - dst_h) / 2;
    ctr_movie_rect.dst_w = dst_w;
    ctr_movie_rect.dst_h = dst_h;
}

void setSaveSlotOffset(int count)
{
    if ((!((saveSlotCursor-count) < 0 )) && (!((saveSlotCursor-count) > 4 )))
        return;

    if ((saveSlotCursor-count) < 0 ) {
        saveSlotCursor -= (saveSlotCursor-count);
    } else {
        saveSlotCursor-=1;
    }

    saveSlotOffset = 34.f * ((saveSlotCursor) - 4);

    if (saveSlotOffset < 0)
        saveSlotOffset = 0.f;
}

float getSaveSlotOffset()
{
    return saveSlotOffset;
}

void setIndicatorSlotNum(int count)
{
    indicatorSlotNum = count;
}

int getIndicatorSlotNum()
{
    return indicatorSlotNum;
}

bool ctr_rectmap_is_game()
{
    return ctr_rectMap.active == DISPLAY_FIELD || ctr_rectMap.active == DISPLAY_GUI;
}

void ctr_popup_update()
{
    Rect rect;

    ctr_popup.visible = false;

    if (ctr_rectMap.active != DISPLAY_DYNAMIC && ctr_rectMap.active != DISPLAY_PAUSE)
        return;

    if (!win_get_top_rect(&rect))
        return;

    int width = rect.lrx - rect.ulx + 1;
    int height = rect.lry - rect.uly + 1;
    if (width > BOTTOM_WIDTH || height > SCREEN_HEIGHT)
        return;

    ctr_popup.visible = true;
    ctr_popup.src_x = rect.ulx;
    ctr_popup.src_y = rect.uly;
    ctr_popup.width = width;
    ctr_popup.height = height;
    ctr_popup.dst_x = (BOTTOM_WIDTH - width) / 2;
    ctr_popup.dst_y = (SCREEN_HEIGHT - height) / 2;
}

void ctr_popup_clamp(int *x, int *y)
{
    *x = clamp_int(*x, ctr_popup.src_x, ctr_popup.src_x + ctr_popup.width - 1);
    *y = clamp_int(*y, ctr_popup.src_y, ctr_popup.src_y + ctr_popup.height - 1);
}

bool ctr_bar_at(int x, int y, int *game_x, int *game_y)
{
    // Screen coordinates of the rects count upwards from the bottom.
    for (int i = 0; i < numRectsInMap[DISPLAY_GUI]; ++i) {
        rectMap_t *rect = rectMaps[DISPLAY_GUI][i];
        int top = SCREEN_HEIGHT - (rect->dst_y + rect->dst_h);

        if (x >= rect->dst_x && x < rect->dst_x + rect->dst_w &&
                y >= top && y < top + rect->dst_h) {
            *game_x = rect->src_x + (x - rect->dst_x);
            *game_y = rect->src_y + (y - top);
            return true;
        }
    }

    return false;
}

void setActiveRectMap(rectMap_e rectmap)
{
    rectMap_e previous = ctr_rectMap.active;

    if (rectmap != DISPLAY_LAST) {
        ctr_rectMap.main = rectmap;
    }

    if (ctr_input.mode != DISPLAY_MODE_ADAPT)
        ctr_rectMap.active = DISPLAY_FULL;
    else
        ctr_rectMap.active = ctr_rectMap.main;

    // Windows opened from another small window leave the top screen as it is.
    if (ctr_rectMap.active == DISPLAY_PAUSE)
        ctr_gfx_keep_top(true);
    else if (ctr_rectMap.active == DISPLAY_DYNAMIC && previous != DISPLAY_DYNAMIC && previous != DISPLAY_PAUSE)
        ctr_gfx_keep_top(previous == DISPLAY_GUI || previous == DISPLAY_FIELD);

    if (ctr_rectMap.main == DISPLAY_GUI)
        ctr_input_center_mouse();
}

void setPreviousRectMap(int index)
{
    if (index >= 0 && index <= 2) {
        ctr_rectMap.prev[index] = ctr_rectMap.active;
    }
}

rectMap_e getPreviousRectMap(int index)
{
    if (index >= 0 && index <= 2) {
        return ctr_rectMap.prev[index];
    }
    GNWSystemError("getPreviousRectMap failed\n");
    return DISPLAY_FULL;
}

void setRectMapField(bool isTop)
{
    rectMap_t *field = rectMaps[DISPLAY_FIELD][0];
    int width = isTop ? TOP_WIDTH : BOTTOM_WIDTH;

    offsetX_field_scaled_max = GAME_WIDTH - width;
    offsetY_field_scaled_max = FIELD_HEIGHT - SCREEN_HEIGHT;

    offsetX_field = clamp_int(offsetX_field, 0, offsetX_field_scaled_max);
    offsetY_field = clamp_int(offsetY_field, 0, offsetY_field_scaled_max);

    field->src_x = offsetX_field;
    field->src_y = offsetY_field;
    field->src_w = width;
    field->src_h = SCREEN_HEIGHT;
    field->dst_x = 0;
    field->dst_y = 0;
    field->dst_w = width;
    field->dst_h = SCREEN_HEIGHT;
}

void addRectMap(rectMap_e rectmap, int map_index, float src_x, float src_y, float src_w, float src_h,
        float dst_x, float dst_y, float dst_w, float dst_h)
{
    if (rectMaps[rectmap] == NULL) {
        rectMaps[rectmap] = (rectMap_t **)malloc(sizeof(rectMap_t *));
    } else {
        rectMaps[rectmap] = (rectMap_t **)realloc(rectMaps[rectmap], 
                (numRectsInMap[rectmap] + 1) * sizeof(rectMap_t *));
    }

    rectMaps[rectmap][numRectsInMap[rectmap]] = (rectMap_t *)malloc(sizeof(rectMap_t));
    if (rectMaps[rectmap][numRectsInMap[rectmap]] == NULL) {
        GNWSystemError("addRectMap failed\n");
        exit(EXIT_FAILURE);
    }

    rectMaps[rectmap][numRectsInMap[rectmap]]->src_x = src_x;
    rectMaps[rectmap][numRectsInMap[rectmap]]->src_y = src_y;
    rectMaps[rectmap][numRectsInMap[rectmap]]->src_w = src_w;
    rectMaps[rectmap][numRectsInMap[rectmap]]->src_h = src_h;

    rectMaps[rectmap][numRectsInMap[rectmap]]->dst_x = dst_x;
    rectMaps[rectmap][numRectsInMap[rectmap]]->dst_y = dst_y;
    rectMaps[rectmap][numRectsInMap[rectmap]]->dst_w = dst_w;
    rectMaps[rectmap][numRectsInMap[rectmap]]->dst_h = dst_h;

    numRectsInMap[rectmap]++;
}

void rectmap_init()
{
    if (rectMaps == NULL) {
        rectMaps = (rectMap_t ***)calloc(DISPLAY_LAST, sizeof(rectMap_t **));
        numRectsInMap = (int *)calloc(DISPLAY_LAST, sizeof(int));
        if (rectMaps == NULL || numRectsInMap == NULL) {
            GNWSystemError("rectmap_init failed\n");
            exit(EXIT_FAILURE);
        }
    }
}

void ctr_rectmap_exit()
{
    if (rectMaps != NULL) {
        for (int i = 0; i < DISPLAY_LAST; ++i) {
            if (rectMaps[i] != NULL) {
                for (int j = 0; j < numRectsInMap[i]; ++j) {
                    free(rectMaps[i][j]);
                }
                free(rectMaps[i]);
            }
        }
        free(numRectsInMap);
        free(rectMaps);

        rectMaps = NULL;
        numRectsInMap = NULL;
    }
}

void ctr_rectmap_init()
{
    rectmap_init();

    // Source and destination sizes must always match: nothing is scaled.
    addRectMap(DISPLAY_FIELD,             0,   0,   0, 400, 240,   0,   0, 400, 240);

    addRectMap(DISPLAY_GUI,               0,   5, 380, 200, 100,   0, 100, 200, 100); // monitor
    addRectMap(DISPLAY_GUI,               1, 520, 380, 120, 100, 200, 100, 120, 100); // skill pip
    addRectMap(DISPLAY_GUI,               2, 200, 380, 320, 100,   0,   0, 320, 100); // weapon

    // Two rows of 21 need 42 lines and 40 are free, so the second row
    // covers the top 2 lines of the bar while 3 or 4 indicators are showing.
    addRectMap(DISPLAY_GUI_INDICATOR,     0,   0, 359, 130,  21,   0, 219, 130,  21); // stat indicator
    addRectMap(DISPLAY_GUI_INDICATOR,     1, 130, 359, 130,  21, 190, 219, 130,  21); // stat indicator
    addRectMap(DISPLAY_GUI_INDICATOR,     2, 260, 359, 130,  21,   0, 198, 130,  21); // stat indicator
    addRectMap(DISPLAY_GUI_INDICATOR,     3, 390, 359, 130,  21, 190, 198, 130,  21); // stat indicator
}

} //namespace fallout
