/* Input mapping for the Nintendo 3DS backend.
 *
 * The shared core speaks the Nintendo DS keypad ABI: one bit per button,
 * in the order A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L, X, Y.
 * The libctru key codes use exactly the same layout for those twelve
 * buttons, so the mapping is a plain mask instead of a translation table.
 *
 * The circle pad has no counterpart in the DS ABI, so its four directions
 * are folded into the D-pad bits the core already understands. Both the
 * D-pad and the circle pad therefore drive the same commands.
 */
#include <3ds.h>

#include "x4_3ds_input.h"

/* The touch screen is reported in its own bit, outside the DS vocabulary. */
#define TOUCH_KEY   0x00100000u

static uint32_t held_keys, pressed_keys;
static int touch_x = -1, touch_y = -1;
static int touching;

/* Turn the raw libctru key mask into the DS keypad mask the core expects.
 *
 * libctru reports the circle pad in bits 28 to 31, while the core only
 * knows the D-pad in bits 4 to 7. The circle pad directions are folded
 * into the matching D-pad bits, so both controls drive the same commands
 * and a player can use either one. */
static uint32_t map_ds_keys(uint32_t raw)
{
	uint32_t out = raw & 0x0FFFu;
	if (raw & (KEY_ZL | KEY_ZR)) out |= X4_3DS_KEY_GIGA;
	if (raw & KEY_CPAD_RIGHT) out |= KEY_DRIGHT;
	if (raw & KEY_CPAD_LEFT)  out |= KEY_DLEFT;
	if (raw & KEY_CPAD_UP)    out |= KEY_DUP;
	if (raw & KEY_CPAD_DOWN)  out |= KEY_DDOWN;
	return out;
}

void x4_3ds_input_scan(void)
{
	hidScanInput();
	uint32_t held = map_ds_keys(hidKeysHeld());
	pressed_keys = held & ~held_keys;
	held_keys = held;

	touching = (hidKeysHeld() & TOUCH_KEY) != 0;
	if (touching)
	{
		touchPosition touch;
		hidTouchRead(&touch);
		touch_x = (int)touch.px;
		touch_y = (int)touch.py;
	}
	else
	{
		touch_x = -1;
		touch_y = -1;
	}
}

unsigned x4_3ds_input_held(void) { return held_keys; }
unsigned x4_3ds_input_pressed(void) { return pressed_keys; }
int x4_3ds_input_touch_x(void) { return touch_x; }
int x4_3ds_input_touch_y(void) { return touch_y; }
int x4_3ds_input_touching(void) { return touching; }
