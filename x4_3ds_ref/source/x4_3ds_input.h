/* Input mapping for the Nintendo 3DS backend.
 *
 * The shared core speaks the Nintendo DS keypad ABI: one bit per button,
 * in the order A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L, X, Y.
 * The libctru key codes use exactly the same layout for those twelve
 * buttons, so the mapping is a plain mask instead of a translation table.
 */
#ifndef X4_3DS_INPUT_H
#define X4_3DS_INPUT_H

#include <3ds.h>

/* The DS button bits the core understands. */
#define X4_3DS_BUTTON_MASK  0x0fffu

/* Extra bit outside the DS keypad ABI: ZL or ZR on a New 3DS. */
#define X4_3DS_KEY_GIGA  0x1000u

/* Read the pad and the touch screen once per frame. */
void x4_3ds_input_scan(void);
/* Buttons held this frame, in the DS layout. */
unsigned x4_3ds_input_held(void);
/* Buttons pressed this frame, in the DS layout. */
unsigned x4_3ds_input_pressed(void);
/* Touch position in bottom screen pixels, or -1 when the screen is idle. */
int x4_3ds_input_touch_x(void);
int x4_3ds_input_touch_y(void);
/* True while the touch screen is being pressed. */
int x4_3ds_input_touching(void);

#endif
