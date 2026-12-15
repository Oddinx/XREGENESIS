/* Synthetic scene for the Nintendo 3DS frontend.
 *
 * The flow glue that drives the game screen lives in the decomp tree and is
 * not part of the shared core yet, so this module produces a small test
 * picture through the very same core entry points the game uses:
 * x4_video_begin, x4_video_tile, x4_video_quad and x4_video_order.
 *
 * It therefore validates the whole top screen path - the tile atlas upload,
 * the painter order, the Gouraud quads, the transparency and the fade -
 * without depending on any game content. The picture is interactive, so the
 * buttons and the D-pad can be checked without a debugger.
 */
#ifndef X4_3DS_SCENE_H
#define X4_3DS_SCENE_H

#include <stdint.h>

#include "x4_flow.h"
extern int x4_flow_draw(uint16_t* screen) __attribute__((weak));

/* The core button bits the scene reacts to. They follow the DS order the
 * shared core uses: A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L, X, Y. */
#define X4_3DS_BUTTON_A       0x0001u
#define X4_3DS_BUTTON_B       0x0002u
#define X4_3DS_BUTTON_RIGHT   0x0010u
#define X4_3DS_BUTTON_LEFT    0x0020u
#define X4_3DS_BUTTON_UP      0x0040u
#define X4_3DS_BUTTON_DOWN    0x0080u
#define X4_3DS_BUTTON_X       0x0400u
#define X4_3DS_BUTTON_Y       0x0800u

/* Build the tile patterns, the palettes and the flow buffers. */
void x4_3ds_scene_init(void);

/* Advance the scene. The button masks use the DS layout that the shared
 * core and the flow glue expect. */
void x4_3ds_scene_step(unsigned held, unsigned pressed);

/* Submit the picture for the given frame. */
void x4_3ds_scene_draw(unsigned frame);

/* True when the flow glue is linked in and drives the top screen. */
int x4_3ds_scene_has_flow(void);

#endif
