#ifndef FALLOUT_PLATFORM_CTR_TOUCHPAD_H_
#define FALLOUT_PLATFORM_CTR_TOUCHPAD_H_

namespace fallout {

// The bottom screen as a touchpad.
//
// - Dragging moves the cursor by the distance dragged, wherever the cursor is.
// - Tapping something on the bottom screen presses it. During the game, tapping
//   anywhere else clicks at the cursor on the top screen.
// - Holding still, then dragging, does the same with the button held down.

// Free strip above the interface bar, counted from the top of the screen.
#define TOUCHPAD_WIDTH 320
#define TOUCHPAD_HEIGHT 40

// False where touch goes straight to the picture: the map on the bottom
// screen, and movies, where a touch skips.
bool ctr_touchpad_active(void);

// True while the touchpad holds the cursor over something on the bottom screen.
bool ctr_touchpad_pressing(void);

void ctr_touchpad_frame(int *delta_x, int *delta_y, int *buttons);

} // namespace fallout

#endif /* FALLOUT_PLATFORM_CTR_TOUCHPAD_H_ */
