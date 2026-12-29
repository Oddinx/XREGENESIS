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

struct WorldRect;

/* Loads the light table of the stage and the shared 64x64 radial texture (8 KiB VRAM). */
bool lightingLoad(StageId id);

/* Frees the radial texture.  Safe to call when nothing is loaded. */
void lightingExit();

/* Queues a light for this frame only, in world pixels.  color is C2D_Color32 (alpha = strength).
 * The queue has a fixed size and is emptied by lightingComposite. */
void lightingPushDynamicLight(float x, float y, float radius, u32 color);

/* Darkens the viewport and adds the lights.  Call after the world, before the HUD. */
void lightingComposite();

// Offscreen multiplicative lighting for stages that opt in.
namespace lighting {

bool init();
void exit();
void beginFrame(u8 ambR, u8 ambG, u8 ambB);
// Replace the ambient multiplier inside a screen-space rectangle with a vertical gradient.
void shadeVertical(float left, float top, float right, float bottom, const u8* profile, int count);
void addLight(float screenX, float screenY, float radius, u8 r, u8 g, u8 b, u8 intensity);
// The caller rebinds its scene target before compositing.
void applyToScreen();

// Directional lights sampled on the existing Water terrain lightmap's tile grid.
struct BeamColor
{
	float rgb[3];
	bool visible() const { return rgb[0] > 0 || rgb[1] > 0 || rgb[2] > 0; }
};
constexpr int WATER_TERRAIN_TINT_SCALE = 4;
void beginWaterLights();
bool waterLightsActive();
bool hasWaterLight(unsigned mask);
void addWaterLight(float x, float y, float rx, float ry, float angle, const float (&rgb)[3],
                  unsigned mask, const unsigned char* gradient, int width, int height);
// Submit a fixed set of lights. The callback must depend only on the grid bounds.
void addCachedWaterLights(void (*submit)());
BeamColor waterBeamVertex(int tileX, int tileY, unsigned mask);
BeamColor waterBeamColor(float x, float y, unsigned mask);
void beginWaterScaledTint();
void endWaterScaledTint();

}
