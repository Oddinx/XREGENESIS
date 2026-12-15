/* Global 2D lighting: see lighting.h. */
#include <citro2d.h>

#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "lighting_data.h"
#include "tex_loader.h"

using namespace gameview;

namespace {

/* Black overlay alpha = ambient energy * AMBIENT_ALPHA (energy 0.45 -> ~0x1F).
 * The world atlases already bake the ambient palette, so this only adds a light touch. */
constexpr float AMBIENT_ALPHA = 0.0f;
constexpr float ENERGY_GAIN = 1.3f;
constexpr float CULL_MARGIN = 32.0f;
constexpr int MAX_DYNAMIC = 32;
/* Fill rate guard for Old 3DS: big additive quads are the expensive part. */
constexpr int MAX_DRAWN = 24;
constexpr float MAX_RADIUS = 110.0f;
constexpr int RADIAL_SIZE = 64;

struct DynamicLight
{
	float x, y, radius;
	u32 color;
};

C3D_Tex s_radialTex;
Tex3DS_SubTexture s_radialSub;
C2D_Image s_radial;
bool s_radialLoaded;

const lightdata::LightDef* s_lights;
int s_lightCount;
float s_ambient;
DynamicLight s_dynamic[MAX_DYNAMIC];
int s_dynamicCount;

u8 scaled(int channel, float strength)
{
	const float v = channel * strength;
	return (u8)(v > 255.0f ? 255.0f : v);
}

void drawLight(float worldX, float worldY, float radius, u32 color)
{
	const float x = VIEW_X + worldX - camPixelX;
	const float y = VIEW_Y + worldY - camPixelY;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color, 1.0f);
	C2D_DrawImageAt(s_radial, x - radius, y - radius, 0.0f, &tint,
	                2.0f * radius / RADIAL_SIZE, 2.0f * radius / RADIAL_SIZE);
}

}

bool lightingLoad(StageId id)
{
	lightingExit();
	switch (id)
	{
		case STAGE_INTRO:
			s_lights = lightdata::INTRO_LIGHTS;
			s_lightCount = lightdata::INTRO_LIGHT_COUNT;
			s_ambient = lightdata::INTRO_AMBIENT.energy;
			break;
		case STAGE_FIRE:
			s_lights = lightdata::FIRE_LIGHTS;
			s_lightCount = lightdata::FIRE_LIGHT_COUNT;
			s_ambient = lightdata::FIRE_AMBIENT.energy;
			break;
		case STAGE_SWAMP:
			s_lights = lightdata::SWAMP_LIGHTS;
			s_lightCount = lightdata::SWAMP_LIGHT_COUNT;
			s_ambient = lightdata::SWAMP_AMBIENT.energy;
			break;
		default:
			return true;
	}
	if (!texLoad("romfs:/light_radial.t3x", s_radialTex, TextureMemory::Vram))
		return false;
	s_radialLoaded = true;
	C3D_TexSetFilter(&s_radialTex, GPU_LINEAR, GPU_LINEAR);
	C3D_TexSetWrap(&s_radialTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
	s_radialSub = { RADIAL_SIZE, RADIAL_SIZE, 0.0f, 1.0f, 1.0f, 0.0f };
	s_radial = { &s_radialTex, &s_radialSub };
	return true;
}

void lightingExit()
{
	if (s_radialLoaded)
	{
		C3D_TexDelete(&s_radialTex);
		s_radialLoaded = false;
	}
	s_lights = nullptr;
	s_lightCount = 0;
	s_ambient = 0.0f;
	s_dynamicCount = 0;
}

void lightingPushDynamicLight(float x, float y, float radius, u32 color)
{
	if (s_dynamicCount < MAX_DYNAMIC)
		s_dynamic[s_dynamicCount++] = { x, y, radius, color };
}

void lightingComposite()
{
	const int dynamicCount = s_dynamicCount;
	s_dynamicCount = 0;
	if (!gameState.lightsEnabled || !s_radialLoaded || (s_lightCount == 0 && dynamicCount == 0))
		return;

	float alpha = s_ambient * AMBIENT_ALPHA;
	if (alpha > 255.0f)
		alpha = 255.0f;
	/* No depth test or write: the overlay and the lights must not hide what is drawn after them.
	 * The atlases already hold the ambient palette, so the overlay stays off unless AMBIENT_ALPHA > 0. */
	C2D_Flush();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	if (alpha >= 1.0f)
	{
		drawRect((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT,
		         C2D_Color32(0, 0, 0, (u8)alpha), 0.0f);
		C2D_Flush();
	}
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ONE, GPU_ZERO, GPU_ONE);
	/* dst * (1 + light): the light only brightens what is already drawn. */
	C2D_SetTintMode(C2D_TintMult);

	const float left = camPixelX - CULL_MARGIN, right = camPixelX + VIEW_WIDTH + CULL_MARGIN;
	const float top = camPixelY - CULL_MARGIN, bottom = camPixelY + VIEW_HEIGHT + CULL_MARGIN;
	int drawn = 0;
	for (int i = 0; i < s_lightCount && drawn < MAX_DRAWN; ++i)
	{
		const lightdata::LightDef& l = s_lights[i];
		if (l.x + l.radius < left || l.x - l.radius > right ||
		    l.y + l.radius < top || l.y - l.radius > bottom)
			continue;
		const float strength = l.energy * ENERGY_GAIN;
		++drawn;
		const float radius = l.radius > MAX_RADIUS ? MAX_RADIUS : (float)l.radius;
		drawLight(l.x, l.y, radius, C2D_Color32(scaled(l.r, strength), scaled(l.g, strength), scaled(l.b, strength), 255));
	}
	for (int i = 0; i < dynamicCount; ++i)
		drawLight(s_dynamic[i].x, s_dynamic[i].y, s_dynamic[i].radius, s_dynamic[i].color);

	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}
