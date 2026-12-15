/* The shared Fire and Swamp reward screen. */
#pragma once

#include <3ds.h>
#include <citro3d.h>

#include "game_state.h"

namespace weaponobtain {

/* Loads the selected reward atlas into VRAM. */
bool load(WeaponId weapon = WEAPON_FIRE);

/* Frees the texture; safe to call when nothing is loaded. */
void unload();

/* Starts the sequence from the top, with its music. */
void start();

bool active();

/* True once the sequence is over and the game has to go back to the Stage Select. */
bool finished();

/* One 60 Hz step.  A or START skips the rest once the demonstration is over. */
void update(u32 down);

/* One whole top-screen frame of the sequence. */
void draw(C3D_RenderTarget* top);

} // namespace weaponobtain
