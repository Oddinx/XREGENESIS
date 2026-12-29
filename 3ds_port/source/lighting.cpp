/* Global 2D lighting: see lighting.h. */
#include <algorithm>
#include <cmath>
#include <citro2d.h>

#include "camera.h"
#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "lighting_data.h"
#include "stage.h"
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

namespace lighting {
namespace {

constexpr int MAP_WIDTH = 128;
constexpr int MAP_HEIGHT = 64;
constexpr float SCALE_X = float(MAP_WIDTH) / TOP_WIDTH;
constexpr float SCALE_Y = float(MAP_HEIGHT) / TOP_HEIGHT;

C3D_RenderTarget* s_target;
C3D_Tex s_lightmap;
C3D_Tex s_gradient;
bool s_mapLoaded;
bool s_gradientLoaded;
bool s_frameActive;
int s_drawn;
// C2D uses a top-left projection on the unlinked target. Its top edge
// lands at texture v=1, which maps back to screen y=0 on the composite.
constexpr Tex3DS_SubTexture MAP_UV = { MAP_WIDTH, MAP_HEIGHT, 0, 1, 1, 0 };
Tex3DS_SubTexture s_gradientUv;

void bilinear(C3D_Tex& texture)
{
	C3D_TexSetFilter(&texture, GPU_LINEAR, GPU_LINEAR);
	C3D_TexSetWrap(&texture, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
}

}

bool init()
{
	if (s_target)
		return true;
	s_mapLoaded = C3D_TexInitVRAM(&s_lightmap, MAP_WIDTH, MAP_HEIGHT, GPU_RGB565);
	if (s_mapLoaded)
		s_target = C3D_RenderTargetCreateFromTex(&s_lightmap, GPU_TEXFACE_2D, 0, -1);
	if (!s_target || !(s_gradientLoaded = texLoad("romfs:/light_round_gradient.t3x", s_gradient, TextureMemory::Ram)))
	{
		exit();
		return false;
	}
	bilinear(s_lightmap);
	bilinear(s_gradient);
	s_gradientUv = { s_gradient.width, s_gradient.height, 0, 1, 1, 0 };
	return true;
}

void exit()
{
	if (s_target)
		C3D_RenderTargetDelete(s_target);
	if (s_mapLoaded)
		C3D_TexDelete(&s_lightmap);
	if (s_gradientLoaded)
		C3D_TexDelete(&s_gradient);
	s_target = nullptr;
	s_mapLoaded = s_gradientLoaded = s_frameActive = false;
}

void beginFrame(u8 ambR, u8 ambG, u8 ambB)
{
	if (!s_target)
		return;
	s_drawn = 0;
	s_frameActive = true;
	C2D_SceneBegin(s_target);
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
	// Clear on the GPU command list so no synchronous memory fill is needed.
	C2D_DrawRectSolid(0, 0, 0, MAP_WIDTH, MAP_HEIGHT, C2D_Color32(ambR, ambG, ambB, 255));
	C2D_Flush();
	C2D_SetTintMode(C2D_TintMult);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
}

void shadeVertical(float left, float top, float right, float bottom, const u8* profile, int count)
{
	if (!s_frameActive || count < 2)
		return;
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
	const float step = (bottom - top) / (count - 1);
	for (int i = 0; i < count - 1; ++i)
	{
		const float y0 = top + i * step;
		const float y1 = top + (i + 1) * step;
		if (y1 <= 0 || y0 >= TOP_HEIGHT)
			continue;
		const u8 a = profile[i], b = profile[i + 1];
		const u32 upper = C2D_Color32(a, a, a, 255), lower = C2D_Color32(b, b, b, 255);
		C2D_DrawRectangle(left * SCALE_X, y0 * SCALE_Y, 0, (right - left) * SCALE_X,
		                  (y1 - y0) * SCALE_Y, upper, upper, lower, lower);
	}
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
}

void addLight(float x, float y, float radius, u8 r, u8 g, u8 b, u8 intensity)
{
	if (!s_frameActive || !intensity || radius <= 0 || s_drawn >= MAX_DRAWN)
		return;
	radius = radius > MAX_RADIUS ? MAX_RADIUS : radius;
	if (x + radius <= 0 || x - radius >= TOP_WIDTH || y + radius <= 0 || y - radius >= TOP_HEIGHT)
		return;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(r, g, b, intensity), 1.0f);
	const float centerX = x * SCALE_X, centerY = y * SCALE_Y;
	const float radiusX = radius * SCALE_X, radiusY = radius * SCALE_Y;
	C2D_DrawImageAt({ &s_gradient, &s_gradientUv }, centerX - radiusX, centerY - radiusY, 0, &tint,
	                2 * radiusX / s_gradientUv.width, 2 * radiusY / s_gradientUv.height);
	++s_drawn;
}

void applyToScreen()
{
	if (!s_frameActive)
		return;
	s_frameActive = false;
	C2D_SetTintMode(C2D_TintSolid);
	C2D_DrawImageAt({ &s_lightmap, &MAP_UV }, 0, 0, 0, nullptr, 1.0f / SCALE_X, 1.0f / SCALE_Y);

	// C2D chooses its image combiners when it queues the quad. Override them
	// for the flush and restore them for any subsequent C2D draw.
	C3D_TexEnv saved[6];
	for (int i = 0; i < 6; ++i)
	{
		C3D_TexEnv* env = C3D_GetTexEnv(i);
		saved[i] = *env;
		C3D_TexEnvInit(env);
	}
	C3D_TexEnv* source = C3D_GetTexEnv(0);
	C3D_TexEnvSrc(source, C3D_Both, GPU_TEXTURE0);
	C3D_TexEnvFunc(source, C3D_Both, GPU_REPLACE);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ZERO, GPU_ZERO, GPU_ONE);
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	for (int i = 0; i < 6; ++i)
		*C3D_GetTexEnv(i) = saved[i];
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
}

namespace {

constexpr int BEAM_TILE = STAGE_TILE_SIZE;
constexpr int BEAM_COLUMNS = (VIEW_WIDTH + BEAM_TILE - 1) / BEAM_TILE + 2;
constexpr int BEAM_ROWS = (VIEW_HEIGHT + BEAM_TILE - 1) / BEAM_TILE + 2;
constexpr int BEAM_MASKS = 7; // Stage lights plus the enemy backdrop and world masks.
struct BeamGrid { unsigned mask; BeamColor samples[BEAM_ROWS * BEAM_COLUMNS]; };
BeamGrid s_beams[BEAM_MASKS];
BeamGrid s_staticBeams[BEAM_MASKS];
BeamGrid* s_beamTarget = s_beams;
void (*s_staticSubmit)();
int s_staticLeft, s_staticTop, s_staticCount;
int s_beamLeft, s_beamTop, s_beamMinX, s_beamMinY, s_beamMaxX, s_beamMaxY, s_beamCount;
bool s_beamsActive;

int beamTile(float value)
{
	return std::floor(value / BEAM_TILE);
}

} // namespace

void beginWaterLights()
{
	s_beamCount = 0;
	for (auto& grid : s_beams)
		grid.mask = 0;
	s_beamsActive = gameState.lightsEnabled;
	if (!s_beamsActive)
		return;
	s_beamLeft = beamTile(camPixelX);
	s_beamTop = beamTile(camPixelY);
	s_beamMinX = s_beamLeft;
	s_beamMinY = s_beamTop;
	s_beamMaxX = s_beamLeft + BEAM_COLUMNS - 1;
	s_beamMaxY = s_beamTop + BEAM_ROWS - 1;
}

bool waterLightsActive()
{
	return s_beamsActive;
}

bool hasWaterLight(unsigned mask)
{
	for (const auto& grid : s_beams)
	{
		if (!grid.mask)
			break;
		if (grid.mask & mask)
			return true;
	}
	return false;
}

void addWaterLight(float x, float y, float rx, float ry, float angle, const float (&rgb)[3],
                  unsigned mask, const unsigned char* gradient, int width, int height)
{
	const float reach = std::max(rx, ry);
	if (!s_beamsActive || s_beamCount >= MAX_DRAWN || rx <= 0 || ry <= 0 ||
	    x + reach * 1.42f < s_beamMinX * BEAM_TILE || x - reach * 1.42f > s_beamMaxX * BEAM_TILE ||
	    y + reach * 1.42f < s_beamMinY * BEAM_TILE || y - reach * 1.42f > s_beamMaxY * BEAM_TILE)
		return;
	const float c = std::cos(angle), s = std::sin(angle);
	const float extentX = std::abs(c * rx) + std::abs(s * ry);
	const float extentY = std::abs(s * rx) + std::abs(c * ry);
	const int left = std::max(s_beamMinX, beamTile(x - extentX));
	const int right = std::min(s_beamMaxX, beamTile(x + extentX));
	const int top = std::max(s_beamMinY, beamTile(y - extentY));
	const int bottom = std::min(s_beamMaxY, beamTile(y + extentY));
	if (left > right || top > bottom)
		return;
	BeamGrid* grid = s_beamTarget;
	while (grid != s_beamTarget + BEAM_MASKS && grid->mask && grid->mask != mask)
		++grid;
	if (grid == s_beamTarget + BEAM_MASKS || mask == 0)
		return;
	if (!grid->mask)
	{
		grid->mask = mask;
		std::fill_n(grid->samples, BEAM_ROWS * BEAM_COLUMNS, BeamColor{});
	}
	++s_beamCount;
	const float uScale = 0.5f * width / rx, vScale = 0.5f * height / ry;
	for (int ty = top; ty <= bottom; ++ty)
		for (int tx = left; tx <= right; ++tx)
		{
			const float dx = tx * BEAM_TILE - x, dy = ty * BEAM_TILE - y;
			const float u = width * 0.5f + (c * dx + s * dy) * uScale;
			const float v = height * 0.5f + (c * dy - s * dx) * vScale;
			if (u < 0 || v < 0 || u >= width || v >= height)
				continue;
			const float strength = gradient[int(v) * width + int(u)] / 255.0f;
			auto& sample = grid->samples[(ty - s_beamTop) * BEAM_COLUMNS + tx - s_beamLeft];
			for (int channel = 0; channel < 3; ++channel)
				sample.rgb[channel] += rgb[channel] * strength;
		}
}

void addCachedWaterLights(void (*submit)())
{
	if (!s_beamsActive)
		return;
	if (s_staticSubmit != submit || s_staticLeft != s_beamLeft || s_staticTop != s_beamTop)
	{
		const int dynamicCount = s_beamCount;
		for (auto& grid : s_staticBeams)
			grid.mask = 0;
		s_beamTarget = s_staticBeams;
		s_beamCount = 0;
		submit();
		s_staticCount = s_beamCount;
		s_beamCount = dynamicCount;
		s_beamTarget = s_beams;
		s_staticSubmit = submit;
		s_staticLeft = s_beamLeft;
		s_staticTop = s_beamTop;
	}
	if (s_beamCount + s_staticCount > MAX_DRAWN)
	{
		submit();
		return;
	}
	for (const auto& source : s_staticBeams)
	{
		if (!source.mask)
			break;
		BeamGrid* target = s_beams;
		while (target != s_beams + BEAM_MASKS && target->mask && target->mask != source.mask)
			++target;
		if (target == s_beams + BEAM_MASKS)
			continue;
		if (!target->mask)
		{
			*target = source;
			continue;
		}
		for (int i = 0; i < BEAM_ROWS * BEAM_COLUMNS; ++i)
			for (int c = 0; c < 3; ++c)
				target->samples[i].rgb[c] += source.samples[i].rgb[c];
	}
	s_beamCount += s_staticCount;
}

BeamColor waterBeamVertex(int tileX, int tileY, unsigned mask)
{
	const int x = tileX - s_beamLeft, y = tileY - s_beamTop;
	BeamColor result{};
	if (x < 0 || y < 0 || x >= BEAM_COLUMNS || y >= BEAM_ROWS)
		return result;
	const int index = y * BEAM_COLUMNS + x;
	for (const auto& grid : s_beams)
	{
		if (!grid.mask)
			break;
		if (!(grid.mask & mask))
			continue;
		for (int c = 0; c < 3; ++c)
			result.rgb[c] += grid.samples[index].rgb[c];
	}
	return result;
}

BeamColor waterBeamColor(float x, float y, unsigned mask)
{
	const int tx = beamTile(x), ty = beamTile(y);
	BeamColor result{};
	if (s_beamCount)
	{
		const BeamColor sample[] = { waterBeamVertex(tx, ty, mask), waterBeamVertex(tx + 1, ty, mask),
		                             waterBeamVertex(tx, ty + 1, mask), waterBeamVertex(tx + 1, ty + 1, mask) };
		const float dx = (x - tx * BEAM_TILE) / BEAM_TILE, dy = (y - ty * BEAM_TILE) / BEAM_TILE;
		for (int c = 0; c < 3; ++c)
		{
			const float top = sample[0].rgb[c] + dx * (sample[1].rgb[c] - sample[0].rgb[c]);
			const float bottom = sample[2].rgb[c] + dx * (sample[3].rgb[c] - sample[2].rgb[c]);
			result.rgb[c] = top + dy * (bottom - top);
		}
	}
	return result;
}

void beginWaterScaledTint()
{
	// Citro2D leaves stage 4 as a pass-through. Multiply and scale RGB in
	// the same stage to avoid amplifying a quantized dark texel from stage 0.
	// Keep Citro2D's texture alpha and tint opacity in the alpha path.
	C2D_Flush();
	C3D_TexEnv* env = C3D_GetTexEnv(4);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
	C3D_TexEnvScale(env, C3D_RGB, GPU_TEVSCALE_4);
}

void endWaterScaledTint()
{
	C2D_Flush();
	C3D_TexEnvInit(C3D_GetTexEnv(4));
}

}
