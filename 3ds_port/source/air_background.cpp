#include "air_stage.h"

#include <math.h>
#include <utility>

#include "air_art.h"
#include "air_ambient.h"
#include "air_gimmicks.h"
#include "air_internal.h"
#include "enemy_common.h"
#include "game_view.h"
#include "game_state.h"

namespace air {
namespace {

constexpr int TEXTURE_COUNT = sizeof(airTextures) / sizeof(*airTextures);
constexpr int ART_COUNT = sizeof(airArtRects) / sizeof(*airArtRects);
constexpr int LAYER_COUNT = sizeof(airParallaxLayers) / sizeof(*airParallaxLayers);
constexpr int PLATFORM_SPRITE_COUNT = sizeof(airPlatformSprites) / sizeof(*airPlatformSprites);
constexpr int STANDING_CLOUD_COUNT = sizeof(airStandingClouds) / sizeof(*airStandingClouds);
constexpr float TURN = 6.2831853f;

struct ParallaxState
{
	float x, y, speedX;
};

C3D_Tex* s_textures;
Tex3DS_SubTexture s_artRects[ART_COUNT];
Tex3DS_SubTexture s_fullRects[TEXTURE_COUNT];
Tex3DS_SubTexture s_standingCloudRects[STANDING_CLOUD_COUNT];
ParallaxState s_layers[LAYER_COUNT];
SpriteAnim s_platformAnims[PLATFORM_SPRITE_COUNT];
SpriteAnim s_wallPanelAnim;
bool s_platformStarted;

Tex3DS_SubTexture subtexture(const C3D_Tex& tex, int x, int y, int w, int h)
{
	return { (u16)w, (u16)h, (float)x / tex.width, 1.0f - (float)y / tex.height,
	         (float)(x + w) / tex.width, 1.0f - (float)(y + h) / tex.height };
}

float firstRepeat(float origin, float size, float period)
{
	return period > 0.0f ? origin - floorf((origin + size) / period) * period : origin;
}

float pixelPosition(float position)
{
	return floorf(position + 0.5f);
}

float firstSpriteRepeat(float origin, float size, float period)
{
	const float first = firstRepeat(origin, size, period);
	// With a whole-pixel repeat, align the grid once so adjacent copies share an edge.
	// A fractional Godot period keeps its spacing and snaps each visible copy.
	return period == floorf(period) ? pixelPosition(first) : first;
}

C2D_Image artImage(int rect)
{
	return { &s_textures[0], &s_artRects[rect] };
}

u32 parallaxTint(const unsigned char* rgba, unsigned brightness)
{
	return C2D_Color32(rgba[0] * brightness / 255, rgba[1] * brightness / 255,
	                   rgba[2] * brightness / 255, rgba[3]);
}

void drawHorizonHaze(float y, unsigned brightness)
{
	for (const AirHazeStrip& strip : airHorizonHaze)
	{
		const float py = roundf(y + strip.y);
		if (py + strip.height > 0.0f && py < VIEW_HEIGHT)
			gameview::drawRect(VIEW_X, VIEW_Y + py, VIEW_WIDTH, strip.height,
			                   parallaxTint(strip.rgba, brightness));
	}
}

void drawStandingClouds()
{
	if (!s_textures)
		return;
	const float ox = VIEW_X - gameview::camPixelX;
	const float oy = VIEW_Y - gameview::camPixelY;
	for (int i = 0; i < STANDING_CLOUD_COUNT; ++i)
	{
		const AirStandingCloud& cloud = airStandingClouds[i];
		const C2D_Image image = { &s_textures[0], &s_standingCloudRects[i] };
		// These sprites are quarter turns, so their width is the vertical extent.
		const float x = cloud.x + ox, y = cloud.y + oy;
		const float halfW = image.subtex->height * 0.5f, halfH = image.subtex->width * 0.5f;
		if (x + halfW <= VIEW_X || x - halfW >= VIEW_RIGHT || y + halfH <= VIEW_Y || y - halfH >= VIEW_BOTTOM)
			continue;
		C2D_ImageTint tint;
		C2D_AlphaImageTint(&tint, cloud.alpha / 255.0f);
		const float angle = cloud.angle + (cloud.flipY ? TURN * 0.5f : 0.0f);
		C2D_DrawImageAtRotated(image, roundf(x), roundf(y), 0.0f, angle, &tint);
	}
}

void drawSprite(const AirParallaxLayer& layer, const AirParallaxSprite& sprite, float x, float y, unsigned brightness)
{
	const C2D_Image image = { &s_textures[sprite.texture],
	                          sprite.rect >= 0 ? &s_artRects[sprite.rect] : &s_fullRects[sprite.texture] };
	const float w = image.subtex->width, h = image.subtex->height;
	const float firstX = firstSpriteRepeat(x + sprite.x, w, layer.repeat[0]);
	const float firstY = firstSpriteRepeat(y + sprite.y, h, layer.repeat[1]);
	const float stepX = layer.repeat[0] > 0.0f ? layer.repeat[0] : VIEW_WIDTH + w;
	const float stepY = layer.repeat[1] > 0.0f ? layer.repeat[1] : VIEW_HEIGHT + h;
	const u32 color = parallaxTint(sprite.rgba, brightness);
	const bool tinted = color != 0xFFFFFFFF;
	C2D_ImageTint tint;
	if (tinted)
		C2D_PlainImageTint(&tint, color, 1.0f);
	for (float py = firstY; py < VIEW_HEIGHT; py += stepY)
	{
		const float pixelY = pixelPosition(py);
		if (pixelY + h > 0.0f && pixelY < VIEW_HEIGHT)
		{
			for (float px = firstX; px < VIEW_WIDTH; px += stepX)
			{
				const float pixelX = pixelPosition(px);
				if (pixelX + w > 0.0f && pixelX < VIEW_WIDTH)
					C2D_DrawImageAt(image, VIEW_X + pixelX, VIEW_Y + pixelY, 0.0f, tinted ? &tint : nullptr);
				if (layer.repeat[0] <= 0.0f)
					break;
			}
		}
		if (layer.repeat[1] <= 0.0f)
			break;
	}
}

float scroll(float offset, float velocity, float dt, float repeat)
{
	offset += velocity * dt;
	if (repeat > 0.0f && (offset <= -repeat || offset >= repeat))
		offset = fmodf(offset, repeat);
	return offset;
}

} // namespace

bool load(C3D_Tex* textures)
{
	if (!textures)
		return false;
	for (int i = 0; i < TEXTURE_COUNT; ++i)
	{
		const AirTexture& desc = airTextures[i];
		if (!textures[i].data || desc.w > textures[i].width || desc.h > textures[i].height)
			return false;
		s_fullRects[i] = subtexture(textures[i], 0, 0, desc.w, desc.h);
	}
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const AirArtRect& r = airArtRects[i];
		s_artRects[i] = subtexture(textures[0], r.x, r.y, r.w, r.h);
	}
	for (int i = 0; i < STANDING_CLOUD_COUNT; ++i)
	{
		const AirStandingCloud& cloud = airStandingClouds[i];
		Tex3DS_SubTexture& rect = s_standingCloudRects[i];
		rect = s_artRects[cloud.rect];
		// Tex3DS reserves inverted V coordinates for atlas rotation. A half turn and
		// a horizontal UV flip give Godot's vertical mirror around the same pivot.
		if (cloud.flipX != cloud.flipY)
			std::swap(rect.left, rect.right);
	}
	s_textures = textures;
	resetBackground();
	return true;
}

void exit()
{
	s_textures = nullptr;
}

void resetBackground()
{
	for (int i = 0; i < LAYER_COUNT; ++i)
		s_layers[i] = { 0.0f, 0.0f, airParallaxLayers[i].velocity[0] };
	for (int i = 0; i < PLATFORM_SPRITE_COUNT; ++i)
		s_platformAnims[i] = { airPlatformSprites[i].idle, 0, 0 };
	s_wallPanelAnim = { AIR_WALL_PANEL, 0, 0 };
	s_platformStarted = false;
}

void startBossPlatform()
{
	if (s_platformStarted)
		return;
	s_platformStarted = true;
	for (int i = 0; i < PLATFORM_SPRITE_COUNT; ++i)
	{
		const AirPlatformSprite& sprite = airPlatformSprites[i];
		s_platformAnims[i] = { sprite.started, sprite.startFrame, 0 };
	}
}

void updateAmbient(const Player&, float dt)
{
	gimmicks::advanceAmbientRotors(dt);
	for (int i = 0; i < LAYER_COUNT; ++i)
	{
		const AirParallaxLayer& layer = airParallaxLayers[i];
		ParallaxState& state = s_layers[i];
		if (s_platformStarted && layer.bossBlend > 0.0f)
			state.speedX += (layer.bossSpeed - state.speedX) * layer.bossBlend * dt;
		state.x = scroll(state.x, state.speedX, dt, layer.repeat[0]);
		state.y = scroll(state.y, layer.velocity[1], dt, layer.repeat[1]);
	}
	for (SpriteAnim& anim : s_platformAnims)
		animAdvance(anim, airAnims, airAnimSteps);
	animAdvance(s_wallPanelAnim, airAnims, airAnimSteps);
}

C2D_Image animImage(const SpriteAnim& anim)
{
	const int rect = airAnimSteps[airAnims[anim.id].start + anim.frame].rect;
	return s_textures && rect >= 0 ? artImage(rect) : C2D_Image{};
}

void drawParallax()
{
	if (!s_textures)
		return;
	const unsigned brightness = gameState.lightsEnabled ? AIR_AMBIENT_BRIGHTNESS : 255;
	C2D_SetTintMode(C2D_TintMult);
	for (int i = 0; i < LAYER_COUNT; ++i)
	{
		const AirParallaxLayer& layer = airParallaxLayers[i];
		const ParallaxState& state = s_layers[i];
		const float x = layer.offset[0] + state.x - layer.factor[0] * gameview::camPixelX;
		const float y = layer.offset[1] + state.y - layer.factor[1] * gameview::camPixelY;
		if (i == AIR_TURBINE_LAYER)
		{
			gimmicks::drawWindTurbines(x, y, layer.repeat[0]);
			drawHorizonHaze(y, brightness);
		}
		for (int j = 0; j < layer.spriteCount; ++j)
			drawSprite(layer, layer.sprites[j], x, y, brightness);
	}
	C2D_SetTintMode(C2D_TintSolid);
}

void drawForeground()
{
	drawStandingClouds();
	gimmicks::drawWarnings(VIEW_X - gameview::camPixelX, VIEW_Y - gameview::camPixelY);
}

void drawWallPanels(float offsetX, float offsetY)
{
	const C2D_Image image = animImage(s_wallPanelAnim);
	if (!image.subtex)
		return;
	const float halfW = image.subtex->width * 0.5f;
	const float halfH = image.subtex->height * 0.5f;
	const unsigned char* rgb = AIR_WALL_PANEL_RGB;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(rgb[0], rgb[1], rgb[2], 255), 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	for (const AirDecorationPoint& panel : airWallPanels)
	{
		if (enemyNearView(panel.x, panel.y, halfW))
			C2D_DrawImageAt(image, roundf(panel.x + offsetX - halfW),
			                roundf(panel.y + offsetY - halfH), 0.0f, &tint);
	}
	C2D_SetTintMode(C2D_TintSolid);
}

void drawPlatform(float offsetX, float offsetY)
{
	for (int i = 0; i < PLATFORM_SPRITE_COUNT; ++i)
	{
		const AirPlatformSprite& sprite = airPlatformSprites[i];
		if (!enemyNearView(sprite.x, sprite.y, 64.0f))
			continue;
		const C2D_Image image = animImage(s_platformAnims[i]);
		if (!image.subtex)
			continue;
		const float x = sprite.x + offsetX, y = sprite.y + offsetY;
		if (sprite.angle == 0.0f)
		{
			// Snap the bounds of the odd-height flags to whole pixels.
			C2D_DrawImageAt(image, pixelPosition(x - image.subtex->width * 0.5f),
			                pixelPosition(y - image.subtex->height * 0.5f), 0.0f, nullptr);
		}
		else
			C2D_DrawImageAtRotated(image, roundf(x), roundf(y), 0.0f, sprite.angle);
	}
}

} // namespace air
