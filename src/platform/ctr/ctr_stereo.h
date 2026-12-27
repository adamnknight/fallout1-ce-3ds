#ifndef FALLOUT_PLATFORM_CTR_STEREO_H
#define FALLOUT_PLATFORM_CTR_STEREO_H

namespace fallout {

// Stereoscopic view of the map.
//
// The game keeps drawing one flat picture. Alongside it, this keeps how far
// each pixel stands above the ground, in screen rows: 0 for the floor, and for
// an upright sprite the distance down to the row it stands on. Row plus height
// is the ground row a pixel belongs to, and lower ground rows are nearer. Each
// eye's picture is the flat one with pixels moved sideways by whole pixels.

#define STEREO_MAP_WIDTH 640
#define STEREO_MAP_HEIGHT 380
#define STEREO_VIEW_WIDTH 400
#define STEREO_VIEW_HEIGHT 240

// Roofs are drawn 96 rows above the floor they cover. The rest brings them
// closer than walls.
#define STEREO_ROOF_HEIGHT 128

// The area is ground until something is drawn on it.
void ctr_stereo_clear(int x, int y, int width, int height);
void ctr_stereo_scroll(int dx, int dy);

// Marks the solid pixels of a sprite standing on ground row `ground_row`.
void ctr_stereo_mark(const unsigned char* src, int width, int height, int pitch, int x, int y, int ground_row);
// Same, leaving out pixels that are see-through in `mask` (the "egg").
void ctr_stereo_mark_masked(const unsigned char* src, int width, int height, int pitch, int x, int y, int ground_row,
    const unsigned char* mask, int mask_pitch);
// Marks solid pixels at a fixed height. Used for flat things and roofs.
void ctr_stereo_mark_height(const unsigned char* src, int width, int height, int pitch, int x, int y, int value);
// Marks the one pixel wide outline around a whole sprite.
void ctr_stereo_mark_outline(const unsigned char* src, int width, int height, int x, int y, int ground_row, bool flat);

// Builds both eyes' pictures of the map as palette indexes. `screen` is the
// composed game screen and `map` the map window; pixels that differ are the
// cursor, which gets the depth of whatever is at (cursor_x, cursor_y).
void ctr_stereo_render_eyes(unsigned char* left, unsigned char* right, float strength,
    const unsigned char* screen, int screen_pitch, const unsigned char* map, int map_pitch,
    int view_x, int view_y, int cursor_x, int cursor_y);

// Sideways offset for a flat picture, such as a movie, set behind the screen.
int ctr_stereo_flat_shift(bool right, float strength);

} // namespace fallout

#endif /* FALLOUT_PLATFORM_CTR_STEREO_H */
