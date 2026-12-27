#ifndef FALLOUT_PLATFORM_CTR_RECTMAP_H
#define FALLOUT_PLATFORM_CTR_RECTMAP_H

namespace fallout {

typedef struct {
    float src_x, src_y, src_w, src_h;
    float dst_x, dst_y, dst_w, dst_h;
} rectMap_t;

extern rectMap_t ***rectMaps;
extern int *numRectsInMap;

enum active_display_mode_e {
    DISPLAY_MODE_ADAPT = 0,
    DISPLAY_MODE_FULL_BOT,
    DISPLAY_MODE_FULL_TOP,
    DISPLAY_MODE_LAST
};

typedef enum {
    DISPLAY_SPLASH = 0,
    DISPLAY_FULL,
    DISPLAY_FIELD,
    DISPLAY_GUI,
    DISPLAY_GUI_INDICATOR,
    DISPLAY_MOVIE,
    DISPLAY_MOVIE_SUB,
    DISPLAY_SKILLDEX,
    DISPLAY_WORLDMAP,
    DISPLAY_PIPBOY,
    DISPLAY_MAIN,
    DISPLAY_PAUSE,
    DISPLAY_DIALOG,
    DISPLAY_DIALOG_TOP,
    DISPLAY_DIALOG_BACK,
    DISPLAY_INVENTORY,
    DISPLAY_INVENTORY_USE,
    DISPLAY_INVENTORY_LOOT,
    DISPLAY_INVENTORY_TRADE,
    DISPLAY_CHAR_SELECT_TOP,
    DISPLAY_CHAR_SELECT,
    DISPLAY_CHAR,
    DISPLAY_CHAR_EDIT_AGE,
    DISPLAY_CHAR_EDIT_SEX,
    DISPLAY_CHAR_TOP,
    DISPLAY_CHAR_PERK_TOP,
    DISPLAY_CHAR_PERK,
    DISPLAY_LOADSAVE_TOP,
    DISPLAY_LOADSAVE,
    DISPLAY_LOADSAVE_SLOT,
    DISPLAY_LOADSAVE_BACK,
    DISPLAY_ELEVATOR,
    DISPLAY_OPTIONS,
    DISPLAY_ENDGAME,
    DISPLAY_DYNAMIC,
    DISPLAY_DEAD,
    DISPLAY_LAST
} rectMap_e;

struct ctr_rectMap_t {
    rectMap_e main;
    rectMap_e active;
    rectMap_e prev[3];
};
extern ctr_rectMap_t ctr_rectMap;

extern bool isAgeWindow;
extern bool isSexWindow;
extern int offsetY_char;

float getSaveSlotOffset();
void setSaveSlotOffset(int count);

int getIndicatorSlotNum();
void setIndicatorSlotNum(int count);

// 1:1 view of the 640x480 game screen, used for everything except gameplay.
// The top screen shows 400x240 starting at (top_x, top_y), the bottom screen
// 320x240 starting at (bot_x, bot_y). Movies only use the top part.
struct ctr_view_t {
    int top_x, top_y;
    int bot_x, bot_y;
};
extern ctr_view_t ctr_view;

// Pans the view so that the cursor stays visible. The main menu has a fixed view.
void ctr_view_follow(int mouse_x);

// Movies come in several sizes, so the whole frame is shrunk evenly to fit the
// top screen. The strip below the picture, where the subtitles are, goes on
// the bottom screen unscaled.
#define MOVIE_SUBTITLE_X 160
#define MOVIE_SUBTITLE_Y 400
#define MOVIE_SUBTITLE_WIDTH 320
#define MOVIE_SUBTITLE_HEIGHT 80

// Where the current movie frame is on the game screen.
extern rectMap_t ctr_movie_rect;
void ctr_view_set_movie(int x, int y, int width, int height);

// A window small enough for the bottom screen is shown there whole, and the top
// screen keeps the picture it had when the window opened.
struct ctr_popup_t {
    bool visible;
    int src_x, src_y;
    int width, height;
    int dst_x, dst_y; // counted from the top left of the bottom screen
};
extern ctr_popup_t ctr_popup;

void ctr_popup_update();
void ctr_popup_clamp(int *x, int *y);

// Finds the interface bar pixel shown at a bottom screen position.
bool ctr_bar_at(int x, int y, int *game_x, int *game_y);

bool ctr_rectmap_is_game();

// Sizes the gameplay view for the screen it is on, without scaling.
void setRectMapField(bool isTop);

void setActiveRectMap(rectMap_e rectmap);
void setPreviousRectMap(int index);
rectMap_e getPreviousRectMap(int index);

void ctr_rectmap_init();
void ctr_rectmap_exit();

} // namespace fallout

#endif /* FALLOUT_PLATFORM_CTR_RECTMAP_H */
