/* Global 2D lighting, drawn straight on the top screen target (no extra render target).
 *
 * lightingComposite() darkens the viewport with the ambient energy of the level, then
 * adds the visible PointLight2D of the level and the dynamic lights with additive
 * blending.  It runs before the HUD, the dialogue and the pause menu, so those are
 * never tinted.  Without lights, or with GameState::lightsEnabled off, it returns at once. */
#pragma once

#include <3ds.h>
#include <citro3d.h>

#include "stage_manager.h"

/* Loads the light table of the stage and the shared 64x64 radial texture (8 KiB VRAM). */
bool lightingLoad(StageId id);

/* Frees the radial texture.  Safe to call when nothing is loaded. */
void lightingExit();

/* Queues a light for this frame only, in world pixels.  color is C2D_Color32 (alpha = strength).
 * The queue has a fixed size and is emptied by lightingComposite. */
void lightingPushDynamicLight(float x, float y, float radius, u32 color);

/* Darkens the viewport and adds the lights.  Call after the world, before the HUD. */
void lightingComposite();
