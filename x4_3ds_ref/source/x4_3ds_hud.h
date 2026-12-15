/* Bottom screen panel for the Nintendo 3DS backend.
 *
 * The shared core renders the lower panel into a DS style 4bpp indexed tile
 * buffer. This backend unpacks that buffer into an RGBA texture and shows it
 * on the bottom screen with citro2d, so the panel looks exactly like the DSi
 * build instead of re-implementing the layout.
 */
#ifndef X4_3DS_HUD_H
#define X4_3DS_HUD_H

#include <3ds.h>
#include <citro2d.h>

/* The panel is 256x192 and is centred on the 320x240 bottom screen. */
#define X4_3DS_HUD_WIDTH       256
#define X4_3DS_HUD_HEIGHT      192
#define X4_3DS_HUD_MARGIN_X    32
#define X4_3DS_HUD_MARGIN_Y    24

/* Allocate the panel texture and load the icon atlas. */
void x4_3ds_hud_init(void);
/* Rebuild the panel when the core state changed. */
void x4_3ds_hud_update(int muted);
/* Draw the panel on the bottom screen. */
void x4_3ds_hud_draw(void);
/* Map a bottom screen touch to panel coordinates and forward it to the core.
 * Returns the action the core reported, or -1 when the touch is outside
 * the panel or the panel does not consume it. */
int x4_3ds_hud_touch(int screen_x, int screen_y);
/* Number of panel rebuilds since the backend started. */
unsigned x4_3ds_hud_updates(void);

#endif
