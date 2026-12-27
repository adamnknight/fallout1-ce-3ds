#ifndef FALLOUT_PLATFORM_CTR_MENU_H_
#define FALLOUT_PLATFORM_CTR_MENU_H_

#include <3ds.h>

namespace fallout {

// Menus with the D-pad and buttons.
//
// The D-pad moves the cursor to the next thing that can be pressed in that
// direction. Where the game wants something dragged with the button held down,
// one press picks it up, the next puts it down, and B puts it back.

// Handles the D-pad and the click buttons while a menu is open.
void ctr_menu_frame(u32 held, u32 pressed, int *delta_x, int *buttons);

// True from picking something up until it is let go of. Everything the buttons
// do belongs to the drag in that time.
bool ctr_drag_active(void);

typedef enum {
    CTR_DRAG_ITEM, // an inventory item, moved from slot to slot
    CTR_DRAG_ITEM_NESTED, // the same inside a container, which the body view leads out of
    CTR_DRAG_LIST, // the action menu of an item, worked up and down
    CTR_DRAG_SLIDER, // moved left and right
} ctr_drag_e;

// The game calls these around each loop that lasts while the button is down.
void ctr_drag_begin(ctr_drag_e type);
void ctr_drag_end(void);

// False if the drag was started by touch, and lasts as long as the touch does.
bool ctr_drag_by_buttons(void);
bool ctr_drag_cancelled(void);

// How far to move in the action menu since the last call: -1, 0 or 1.
int ctr_drag_list_step(void);

// Where the player is on the world map, in screen coordinates, and a bit for
// each town that can be travelled to.
void ctr_menu_set_world(int x, int y, int towns);

} // namespace fallout

#endif /* FALLOUT_PLATFORM_CTR_MENU_H_ */
