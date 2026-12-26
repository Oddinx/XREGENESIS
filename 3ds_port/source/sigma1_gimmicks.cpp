#include "sigma1_gimmicks.h"

#include <cmath>

#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "sigma1_gimmicks_internal.h"
#include "sigma1_internal.h"
#include "sigma1_lights.h"
#include "sigma1_progression.h"
#include "tex_loader.h"

namespace sigma1 { namespace gimmicks {
namespace {

constexpr int ART_COUNT = sizeof(artRects) / sizeof(*artRects);
constexpr float PI = 3.14159265f;
constexpr unsigned TERRAIN_RECEIVER_MASK =
	sigma1TerrainMasks[0] | sigma1TerrainMasks[1] | sigma1TerrainMasks[2] |
	sigma1TerrainMasks[3] | sigma1TerrainMasks[4] | sigma1TerrainMasks[5] |
	SIGMA1_PLAYER_SELF_LIGHT.mask;

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[ART_COUNT];
C3D_Tex s_searchLightTex;
Tex3DS_SubTexture s_searchLightSubtex;
bool s_loaded;

SpriteAnim s_largeBoxAnim;
SpriteAnim s_fallingBlockAnim;
SpriteAnim s_wallBigLight;
SpriteAnim s_wallSmallLight1;
SpriteAnim s_wallSmallLight2;
SpriteAnim s_platformFanAnim;
SpriteAnim s_thinPlatformAnim;
SpriteAnim s_warningAnim;

C2D_Image image(int rect)
{
	return rect >= 0 && rect < ART_COUNT ? C2D_Image{ &s_texture, &s_subtextures[rect] } : C2D_Image{};
}

int animRect(const SpriteAnim& anim)
{
	return animSteps[anims[anim.id].start + anim.frame].rect;
}

void drawCentered(int rect, float x, float y, const C2D_ImageTint* tint = nullptr)
{
	if (rect < 0)
		return;
	const C2D_Image sprite = image(rect);
	const float w = sprite.subtex->width, h = sprite.subtex->height;
	const float left = roundf(x - w * 0.5f), top = roundf(y - h * 0.5f);
	if (left < VIEW_RIGHT && left + w > VIEW_X && top < VIEW_BOTTOM && top + h > VIEW_Y)
		C2D_DrawImageAt(sprite, left, top, 0.0f, tint);
}

void drawRotated(int rect, float x, float y, float angle, const C2D_ImageTint* tint = nullptr)
{
	if (rect < 0)
		return;
	const C2D_Image sprite = image(rect);
	const float reach = (sprite.subtex->width + sprite.subtex->height) * 0.5f;
	if (x + reach > VIEW_X && x - reach < VIEW_RIGHT && y + reach > VIEW_Y && y - reach < VIEW_BOTTOM)
		C2D_DrawImageAtRotated(sprite, roundf(x), roundf(y), 0.0f, angle, tint);
}

C2D_ImageTint plainTint(const unsigned char (&rgba)[4])
{
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(rgba[0], rgba[1], rgba[2], rgba[3]), 1.0f);
	return tint;
}

void drawLitVerticalWall(float cx, float cy, bool rotated, float ox, float oy)
{
	const auto& uv = s_subtextures[MOVING_WALL_RECT];
	const float left = roundf(cx + ox) - uv.width * 0.5f;
	const float top = roundf(cy + oy) - uv.height * 0.5f;
	if (left >= VIEW_RIGHT || left + uv.width <= VIEW_X || top >= VIEW_BOTTOM || top + uv.height <= VIEW_Y)
		return;

	if (!lighting::waterLightsActive())
	{
		if (rotated)
			drawRotated(MOVING_WALL_RECT, cx + ox, cy + oy, PI);
		else
			C2D_DrawImageAt({ &s_texture, &uv }, left, top, 0.0f);
		return;
	}

	constexpr int COLS = 4, ROWS = 6;
	const float du = (uv.right - uv.left) / uv.width;
	const float dv = (uv.top - uv.bottom) / uv.height;
	int xs[COLS + 1], ys[ROWS + 1];
	u32 colors[ROWS + 1][COLS + 1];
	const float ambient = ambientGain();
	for (int i = 0; i <= COLS; ++i)
		xs[i] = i * uv.width / COLS;
	for (int j = 0; j <= ROWS; ++j)
	{
		ys[j] = j * uv.height / ROWS;
		for (int i = 0; i <= COLS; ++i)
		{
			const float wx = left + xs[i] - ox, wy = top + ys[j] - oy;
			const auto beam = lighting::waterBeamColor(wx, wy, MOVING_WALL_POINT_LIGHT_MASK);
			colors[j][i] = scaledLightTint(ambient + beam.rgb[0], ambient + beam.rgb[1], ambient + beam.rgb[2]);
		}
	}

	const float scale = rotated ? -1.0f : 1.0f;
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	for (int j = 0; j < ROWS; ++j)
	{
		for (int i = 0; i < COLS; ++i)
		{
			// Keep part.left < part.right and part.top > part.bottom; Citro2D treats inverted
			// subtexture bounds as a 90-degree-rotated Tex3DS sheet entry and swaps U/V.
			const int u0 = rotated ? uv.width - xs[i + 1] : xs[i];
			const int u1 = rotated ? uv.width - xs[i] : xs[i + 1];
			const int v0 = rotated ? uv.height - ys[j + 1] : ys[j];
			const int v1 = rotated ? uv.height - ys[j] : ys[j + 1];
			const Tex3DS_SubTexture part = {
				static_cast<u16>(xs[i + 1] - xs[i]), static_cast<u16>(ys[j + 1] - ys[j]),
				uv.left + u0 * du, uv.top - v0 * dv,
				uv.left + u1 * du, uv.top - v1 * dv,
			};
			C2D_ImageTint tint;
			C2D_SetImageTint(&tint, C2D_TopLeft, colors[j][i], 1.0f);
			C2D_SetImageTint(&tint, C2D_TopRight, colors[j][i + 1], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotLeft, colors[j + 1][i], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotRight, colors[j + 1][i + 1], 1.0f);
			C2D_DrawImageAt({ &s_texture, &part }, left + xs[i], top + ys[j], 0.0f, &tint, scale, scale);
		}
	}
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

void drawBoxes(float ox, float oy)
{
	const bool lit = gameState.lightsEnabled;
	const int largeFrame = lit ? largeBoxLitRects[s_largeBoxAnim.frame] : animRect(s_largeBoxAnim);
	const int largeHit = largeBoxHitRects[s_largeBoxAnim.frame];
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		const Box& box = boxes[i];
		if (box.gone || !enemyNearView(box.pos.x, box.pos.y, 36.0f))
			continue;
		const bool flash = box.flash > 0 || box.fuse > 0;
		const int rect = i < SMALL_BOX_COUNT
			? boxRects[flash ? 2 : (lit ? 1 : 0)]
			: (flash ? largeHit : largeFrame);
		drawCentered(rect, box.pos.x + ox, box.pos.y + oy);
	}
}

void drawCrushers(float ox, float oy)
{
	const bool lit = gameState.lightsEnabled;
	for (int i = 0; i < CRUSHER_COUNT; ++i)
	{
		const Crusher& c = crushers[i];
		const float x = crusherSpawns[i].x + CRUSHER_WALL_OFFSET.x;
		const float y = crusherSpawns[i].y + CRUSHER_WALL_OFFSET.y + c.offset;
		if (!enemyNearView(x, y, 72.0f))
			continue;
		const bool active = c.phase != CrusherPhase::Idle;
		const int rect = crusherRects[(active ? 2 : 0) + (lit ? 1 : 0)];
		drawCentered(rect, x + ox, y + oy);
	}
}

void drawFallingBlocks(float ox, float oy)
{
	const bool lit = gameState.lightsEnabled;
	const int idleRect = lit ? fallingBlockIdleLitRects[s_fallingBlockAnim.frame] : animRect(s_fallingBlockAnim);
	const int fallRect = lit ? fallingBlockFallLitRects[0] : animSteps[anims[FALLING_BLOCK_FALLING].start].rect;
	for (int i = 0; i < FALLING_BLOCK_COUNT; ++i)
	{
		const FallingBlock& b = fallingBlocks[i];
		if (b.phase == FallPhase::Fallen)
			continue;
		const float x = fallingBlockSpawns[i].x;
		const float y = fallingBlockSpawns[i].y + b.offset;
		if (!enemyNearView(x, y, 16.0f))
			continue;
		const bool falling = b.phase == FallPhase::Falling;
		drawCentered(falling ? fallRect : idleRect, x + ox, y + oy);
	}
}

void drawThinPlatforms(float ox, float oy)
{
	const bool lit = gameState.lightsEnabled;
	const int bodyRect = lit ? thinPlatformLitRects[s_thinPlatformAnim.frame] : animRect(s_thinPlatformAnim);
	for (int i = 0; i < THIN_PLATFORM_COUNT; ++i)
	{
		const float x = thinPlatformSpawns[i].pos.x;
		const float y = thinPlatforms[i].y;
		if (!enemyNearView(x, y + 12.0f, 80.0f))
			continue;
		drawCentered(bodyRect, x + ox, y + oy);
		const int jetRect = animRect(thinPlatforms[i].jet);
		if (jetRect >= 0)
			drawCentered(jetRect, x + THIN_PLATFORM_JET_OFFSET.x + ox, y + THIN_PLATFORM_JET_OFFSET.y + oy);
	}
}

} // namespace

bool loaded()
{
	return s_loaded;
}

bool load()
{
	if (!texLoad("romfs:/sigma1_gimmicks.t3x", s_texture, TextureMemory::Ram))
		return false;
	s_loaded = true;
	if (s_texture.width != ART_WIDTH || s_texture.height != ART_HEIGHT)
	{
		exit();
		return false;
	}
	if (!texLoad("romfs:/sigma1_searchlight.t3x", s_searchLightTex, TextureMemory::Ram) ||
	    s_searchLightTex.width != SEARCH_LIGHT_TEX_SIZE || s_searchLightTex.height != SEARCH_LIGHT_TEX_SIZE)
	{
		exit();
		return false;
	}
	C3D_TexSetFilter(&s_searchLightTex, GPU_LINEAR, GPU_LINEAR);
	const float uv0 = float(SEARCH_LIGHT_TEX_PAD) / SEARCH_LIGHT_TEX_SIZE;
	const float uv1 = float(SEARCH_LIGHT_TEX_SIZE - SEARCH_LIGHT_TEX_PAD) / SEARCH_LIGHT_TEX_SIZE;
	s_searchLightSubtex = {
		static_cast<u16>(SEARCH_LIGHT_TEX_SIZE - 2 * SEARCH_LIGHT_TEX_PAD),
		static_cast<u16>(SEARCH_LIGHT_TEX_SIZE - 2 * SEARCH_LIGHT_TEX_PAD),
		uv0, 1.0f - uv0, uv1, 1.0f - uv1,
	};
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const ArtRect& r = artRects[i];
		s_subtextures[i] = {
			static_cast<u16>(r.w), static_cast<u16>(r.h),
			float(r.x) / ART_WIDTH, 1.0f - float(r.y) / ART_HEIGHT,
			float(r.x + r.w) / ART_WIDTH, 1.0f - float(r.y + r.h) / ART_HEIGHT,
		};
	}
	return true;
}

void exit()
{
	if (!s_loaded)
		return;
	unbindCollision();
	C3D_TexDelete(&s_texture);
	C3D_TexDelete(&s_searchLightTex);
	s_texture = {};
	s_searchLightTex = {};
	s_loaded = false;
}

C2D_Image debrisImage(int rect)
{
	return s_loaded && rect >= 0 && rect < ART_COUNT ? image(rect) : C2D_Image{};
}

void resetArt()
{
	s_largeBoxAnim = { LARGE_BOX_ANIM, 0, LARGE_BOX_START, false };
	s_fallingBlockAnim = { FALLING_BLOCK_IDLE, 0, 0, false };
	s_wallBigLight = { WALL_BIG_LIGHT, 0, WALL_BIG_LIGHT_START, false };
	s_wallSmallLight1 = { WALL_SMALL_LIGHT, 0, WALL_SMALL_LIGHT1_START, false };
	s_wallSmallLight2 = { WALL_SMALL_LIGHT, 0, WALL_SMALL_LIGHT2_START, false };
	s_platformFanAnim = { PLATFORM_FAN_ANIM, 0, 0, false };
	s_thinPlatformAnim = { THIN_PLATFORM_BODY_ANIM, 0, THIN_PLATFORM_START, false };
	s_warningAnim = { FALL_WARNING_ANIM, 0, 0, false };
}

void stepArt()
{
	animAdvance(s_largeBoxAnim, anims, animSteps);
	animAdvance(s_fallingBlockAnim, anims, animSteps);
	animAdvance(s_wallBigLight, anims, animSteps);
	animAdvance(s_wallSmallLight1, anims, animSteps);
	animAdvance(s_wallSmallLight2, anims, animSteps);
	animAdvance(s_platformFanAnim, anims, animSteps);
	animAdvance(s_thinPlatformAnim, anims, animSteps);
	animAdvance(s_warningAnim, anims, animSteps);
}

void submitLights()
{
	if (!s_loaded || !lighting::waterLightsActive())
		return;
	constexpr int gradSize = SIGMA1_LIGHT_GRADIENT_SIZE;

	for (int i = 0; i < CRUSHER_COUNT; ++i)
	{
		const float x = crusherSpawns[i].x + CRUSHER_LIGHT_OFFSET.x;
		const float y = crusherSpawns[i].y + CRUSHER_LIGHT_OFFSET.y + crushers[i].offset;
		const float reach = CRUSHER_LIGHT_RADIUS.x + CRUSHER_LIGHT_RADIUS.y;
		if (!enemyNearView(x, y, reach))
			continue;
		const int active = crushers[i].phase != CrusherPhase::Idle ? 1 : 0;
		lighting::addWaterLight(x, y, CRUSHER_LIGHT_RADIUS.x, CRUSHER_LIGHT_RADIUS.y, 0.0f,
		                        crusherLightRgb[active], CRUSHER_LIGHT_MASK & TERRAIN_RECEIVER_MASK,
		                        sigma1LightSamples[0], gradSize, gradSize);
	}

	for (int i = 0; i < MOVING_WALL_COUNT; ++i)
	{
		const MovingWallSpawn& s = movingWallSpawns[i];
		const float sign = s.rotated ? -1.0f : 1.0f;
		const float x = s.pos.x + MOVING_WALL_POINT_LIGHT_OFFSET.x * sign;
		const float y = movingWalls[i].y + MOVING_WALL_POINT_LIGHT_OFFSET.y * sign;
		const float reach = MOVING_WALL_POINT_LIGHT_RADIUS.x + MOVING_WALL_POINT_LIGHT_RADIUS.y;
		if (!enemyNearView(x, y, reach))
			continue;
		lighting::addWaterLight(x, y, MOVING_WALL_POINT_LIGHT_RADIUS.x, MOVING_WALL_POINT_LIGHT_RADIUS.y, 0.0f,
		                        movingWallPointLightRgb, MOVING_WALL_POINT_LIGHT_MASK & TERRAIN_RECEIVER_MASK,
		                        sigma1LightSamples[1], gradSize, gradSize);
	}

	for (int i = 0; i < THIN_PLATFORM_COUNT; ++i)
	{
		const float px = thinPlatformSpawns[i].pos.x;
		const float py = thinPlatforms[i].y;
		for (const MovingLight& light : thinPlatformLights)
		{
			const unsigned mask = light.mask & TERRAIN_RECEIVER_MASK;
			if (!mask)
				continue;
			const float x = px + light.offset.x, y = py + light.offset.y;
			const float reach = light.radius.x + light.radius.y;
			if (!enemyNearView(x, y, reach))
				continue;
			lighting::addWaterLight(x, y, light.radius.x, light.radius.y, 0.0f,
			                        light.rgb, mask, sigma1LightSamples[0], gradSize, gradSize);
		}
	}
}

bool searchLightsActive()
{
	return s_loaded && searchLights[0].active;
}

static void drawSearchLightSprites(float centerX, float centerY, float repeatX,
                                   const unsigned char (&rgb)[3], u8 alpha, C2D_TintMode mode)
{
	const float w = SEARCH_LIGHT_SIZE.x, h = SEARCH_LIGHT_SIZE.y;
	const float reach = hypotf(w * 0.5f + fabsf(SEARCH_LIGHT_OFFSET.x), h * 0.5f + fabsf(SEARCH_LIGHT_OFFSET.y));
	const float pivotY = centerY + searchLightSpawns[0].pos.y;
	if (pivotY + reach <= 0.0f || pivotY - reach >= VIEW_HEIGHT)
		return;

	const float snappedPivotY = roundf(pivotY);
	const float originX = centerX + searchLightSpawns[0].pos.x;
	const float firstX = repeatX > 0.0f ? originX - floorf((originX + reach) / repeatX) * repeatX : originX;
	const float stepX = repeatX > 0.0f ? repeatX : VIEW_WIDTH + reach * 2.0f;
	const C2D_Image sprite = { &s_searchLightTex, &s_searchLightSubtex };

	C2D_ImageTint tint;
	C2D_SetTintMode(mode);
	C2D_PlainImageTint(&tint, C2D_Color32(rgb[0], rgb[1], rgb[2], alpha), 1.0f);
	for (float px = firstX; px - reach < VIEW_WIDTH; px += stepX)
	{
		if (px + reach > 0.0f)
		{
			const C2D_DrawParams params = {
				{ VIEW_X + roundf(px), VIEW_Y + snappedPivotY, w, h },
				{ w * 0.5f - SEARCH_LIGHT_OFFSET.x, h * 0.5f - SEARCH_LIGHT_OFFSET.y },
				0.0f, searchLights[0].angle,
			};
			C2D_DrawImage(sprite, &params, &tint);
		}
		if (repeatX <= 0.0f)
			break;
	}
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
}

void drawSearchLightsBack(float centerX, float centerY, float repeatX, bool depthMasked)
{
	if (!s_loaded || !searchLights[0].active)
		return;
	if (depthMasked)
	{
		// On Background4/3 (depth == SEARCH_LIGHT_DEPTH), draw at ambient so Pass 1 lights
		// tower + SearchLight2/3 together without double-lighting.
		C3D_DepthTest(true, GPU_EQUAL, GPU_WRITE_COLOR);
		drawSearchLightSprites(centerX, centerY, repeatX, SEARCH_LIGHT_AMBIENT_RGB,
		                       SEARCH_LIGHT_BACK_ALPHA, C2D_TintSolid);
		// On starry sky around the spire (depth != SEARCH_LIGHT_DEPTH), draw pre-lit.
		C3D_DepthTest(true, GPU_NOTEQUAL, GPU_WRITE_COLOR);
		drawSearchLightSprites(centerX, centerY, repeatX, SEARCH_LIGHT_LIT_RGB,
		                       SEARCH_LIGHT_BACK_ALPHA, C2D_TintMult);
	}
	else if (gameState.lightsEnabled)
	{
		drawSearchLightSprites(centerX, centerY, repeatX, SEARCH_LIGHT_LIT_RGB,
		                       SEARCH_LIGHT_BACK_ALPHA, C2D_TintMult);
	}
	else
	{
		drawSearchLightSprites(centerX, centerY, repeatX, SEARCH_LIGHT_UNLIT_RGB,
		                       SEARCH_LIGHT_BACK_ALPHA, C2D_TintSolid);
	}
}

void drawSearchLightsFront(float centerX, float centerY, float repeatX)
{
	if (!s_loaded || !searchLights[0].active)
		return;
	const float angle = searchLights[0].angle;
	const float pivotY = centerY + searchLightSpawns[0].pos.y;
	const float snappedPivotY = roundf(pivotY);
	const float originX = centerX + searchLightSpawns[0].pos.x;

	// Pass 1: 3 PointLight2D cones (range_item_cull_mask 2048) masked to Background4..0 via depth.
	const C2D_Image mask = gameview::spotlight;
	if (gameState.lightsEnabled && mask.subtex)
	{
		float coneReach = 0.0f;
		for (const SearchLightCone& cone : searchLightCones)
		{
			const float r = hypotf(cone.x, cone.y) + hypotf(cone.w, cone.h) * 0.5f;
			if (r > coneReach)
				coneReach = r;
		}
		if (pivotY + coneReach > 0.0f && pivotY - coneReach < VIEW_HEIGHT)
		{
			const float c = cosf(angle), s = sinf(angle);
			const float firstX = repeatX > 0.0f
				? originX - floorf((originX + coneReach) / repeatX) * repeatX
				: originX;
			const float stepX = repeatX > 0.0f ? repeatX : VIEW_WIDTH + coneReach * 2.0f;

			lighting::beginWaterScaledTint();
			C2D_SetTintMode(C2D_TintMult);
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ONE, GPU_ZERO, GPU_ONE);
			C3D_DepthMap(true, 0.0f, SEARCH_LIGHT_DEPTH);
			C3D_DepthTest(true, GPU_EQUAL, GPU_WRITE_COLOR);

			for (const SearchLightCone& cone : searchLightCones)
			{
				const float dx = cone.x * c - cone.y * s;
				const float dy = cone.x * s + cone.y * c;
				const float extent = hypotf(cone.w, cone.h) * 0.5f;
				const float sx = cone.w / mask.subtex->width;
				const float sy = cone.h / mask.subtex->height;
				const float cy = VIEW_Y + snappedPivotY + dy;
				if (cy + extent <= VIEW_Y || cy - extent >= VIEW_BOTTOM)
					continue;
				C2D_ImageTint coneTint;
				C2D_PlainImageTint(&coneTint, C2D_Color32(cone.tint, cone.tint, cone.tint, 255), 1.0f);
				for (float px = firstX; px - coneReach < VIEW_WIDTH; px += stepX)
				{
					const float cx = VIEW_X + roundf(px) + dx;
					if (cx + extent > VIEW_X && cx - extent < VIEW_RIGHT)
						C2D_DrawImageAtRotated(mask, cx, cy, 0.0f, angle, &coneTint, sx, sy);
					if (repeatX <= 0.0f)
						break;
				}
			}

			lighting::endWaterScaledTint();
			C2D_SetTintMode(C2D_TintSolid);
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
			               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
			C3D_DepthMap(true, -1.0f, 0.0f);
			C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
		}
	}

	// Pass 2: SearchLight Sprite2D (z_index = -3, in front of Background4..0 and sky).
	if (gameState.lightsEnabled)
		drawSearchLightSprites(centerX, centerY, repeatX, SEARCH_LIGHT_LIT_RGB,
		                       SEARCH_LIGHT_FRONT_ALPHA, C2D_TintMult);
	else
		drawSearchLightSprites(centerX, centerY, repeatX, SEARCH_LIGHT_UNLIT_RGB,
		                       SEARCH_LIGHT_FRONT_ALPHA, C2D_TintSolid);
}

void drawArenaSand(float ox, float oy)
{
	if (!s_loaded || arenaSandStream.lastEmission < 0.0f ||
	    arenaSandStream.time - arenaSandStream.lastEmission >= arenaSand.lifetime)
		return;
	const C2D_Image sprite = image(arenaSand.rect);
	const float halfW = sprite.subtex->width * 0.5f, halfH = sprite.subtex->height * 0.5f;
	const float width = arenaSand.extents.x + halfW, height = arenaSand.extents.y + halfH;
	const float fall = 0.5f * arenaSand.gravity * arenaSand.lifetime * arenaSand.lifetime;
	const Point origin = arenaSand.origin;
	if (origin.x + ox + width <= VIEW_X || origin.x + ox - width >= VIEW_RIGHT ||
	    origin.y + oy + fall + height <= VIEW_Y || origin.y + oy - height >= VIEW_BOTTOM)
		return;

	const u8 brightness = static_cast<u8>(roundf(ambientGain() * 255.0f));
	const float rampSpeed = (arenaSand.rampCount - 1) / arenaSand.lifetime;
	C2D_Flush();
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_COLOR);
	C2D_SetTintMode(C2D_TintMult);
	for (int i = 0; i < arenaSand.count; ++i)
	{
		VfxStreamParticle particle;
		if (!vfxSampleStream(arenaSandStream, arenaSand.lifetime, arenaSand.count, i, 0xDA5948B1u, particle))
			continue;
		const float x = origin.x + particle.offsetX * arenaSand.extents.x;
		const float y = origin.y + particle.offsetY * arenaSand.extents.y +
		                0.5f * arenaSand.gravity * particle.age * particle.age;
		const float left = roundf(x - halfW + ox), top = roundf(y - halfH + oy);
		if (left >= VIEW_RIGHT || left + sprite.subtex->width <= VIEW_X ||
		    top >= VIEW_BOTTOM || top + sprite.subtex->height <= VIEW_Y)
			continue;
		const u8* rgba = arenaSand.ramp[static_cast<int>(particle.age * rampSpeed + 0.5f)];
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(rgba[0] * brightness / 255, rgba[1] * brightness / 255,
		                                      rgba[2] * brightness / 255, rgba[3]), 1.0f);
		C2D_DrawImageAt(sprite, left, top, 0.0f, &tint);
	}
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
}

void drawBack(float ox, float oy)
{
	if (!s_loaded)
		return;
	drawCrushers(ox, oy);
	drawFallingBlocks(ox, oy);
	const int fanRect = animRect(s_platformFanAnim);
	for (const Point& pos : platformFanSpawns)
		if (enemyNearView(pos.x, pos.y, 24.0f))
			drawCentered(fanRect, pos.x + ox, pos.y + oy);
	drawThinPlatforms(ox, oy);
	for (int i = 0; i < EXPLODING_SPIKE_COUNT; ++i)
	{
		if (explodingSpikes[i].mode == SpikeMode::Gone)
			continue;
		const Point& pos = explodingSpikeSpawns[i];
		if (enemyNearView(pos.x, pos.y, 16.0f))
			drawCentered(SPIKE_RECT, pos.x + ox, pos.y + oy);
	}
}

void draw(float ox, float oy)
{
	if (!s_loaded)
		return;
	const bool lit = gameState.lightsEnabled;
	for (int i = 0; i < DESTROYABLE_PLATFORM_COUNT; ++i)
	{
		if (destroyablePlatformGone[i])
			continue;
		const Point& pos = destroyablePlatformSpawns[i];
		if (enemyNearView(pos.x, pos.y, 144.0f))
			drawCentered(destroyablePlatformRects[lit ? 1 : 0], pos.x + ox, pos.y + oy);
	}
	drawBoxes(ox, oy);
}

void drawOverPlayer(float ox, float oy)
{
	if (!s_loaded)
		return;
	const int bigRect = animRect(s_wallBigLight);
	const int small1Rect = animRect(s_wallSmallLight1);
	const int small2Rect = animRect(s_wallSmallLight2);
	for (int i = 0; i < MOVING_WALL_COUNT; ++i)
	{
		const MovingWallSpawn& s = movingWallSpawns[i];
		const float sign = s.rotated ? -1.0f : 1.0f;
		const float cx = s.pos.x + MOVING_WALL_OFFSET.x * sign;
		const float cy = movingWalls[i].y + MOVING_WALL_OFFSET.y * sign;
		if (!enemyNearView(cx, cy, 160.0f))
			continue;
		drawLitVerticalWall(cx, cy, s.rotated, ox, oy);
		const float rot = s.rotated ? PI : 0.0f;
		const float rotFlip = s.rotated ? 0.0f : PI;
		drawRotated(bigRect, s.pos.x + MOVING_WALL_BIG_LIGHT_OFFSET.x * sign + ox,
		            movingWalls[i].y + MOVING_WALL_BIG_LIGHT_OFFSET.y * sign + oy, rot);
		drawRotated(small1Rect, s.pos.x + MOVING_WALL_SMALL_LIGHT1_OFFSET.x * sign + ox,
		            movingWalls[i].y + MOVING_WALL_SMALL_LIGHT1_OFFSET.y * sign + oy, rot);
		drawRotated(small2Rect, s.pos.x + MOVING_WALL_SMALL_LIGHT2_OFFSET.x * sign + ox,
		            movingWalls[i].y + MOVING_WALL_SMALL_LIGHT2_OFFSET.y * sign + oy, rotFlip);
	}
}

void drawPipeSmoke(float ox, float oy)
{
	if (!s_loaded)
		return;
	for (int i = 0; i < PIPE_SMOKE_COUNT; ++i)
	{
		const PipeSmoke& puff = pipeSmokes[i];
		if (!puff.playing)
			continue;
		const int rect = animRect(puff.anim);
		if (rect < 0)
			continue;
		const Point& pos = pipeSmokeSpawns[i];
		if (enemyNearView(pos.x, pos.y + PIPE_SMOKE_OFFSET_Y, 24.0f))
			drawCentered(rect, pos.x + ox, pos.y + PIPE_SMOKE_OFFSET_Y + oy);
	}
}

void drawWarnings(float ox, float oy)
{
	if (!s_loaded)
		return;
	const int rect = animRect(s_warningAnim);
	if (rect < 0)
		return;
	const C2D_ImageTint warnTint = plainTint(WARNING_RGBA);
	const C2D_ImageTint shadowTint = plainTint(WARNING_SHADOW_RGBA);
	C2D_SetTintMode(C2D_TintMult);
	for (const Point& pos : fallWarningSpawns)
	{
		if (!enemyNearView(pos.x, pos.y, 24.0f))
			continue;
		drawCentered(rect, pos.x + WARNING_SHADOW_OFFSET.x + ox, pos.y + WARNING_SHADOW_OFFSET.y + oy, &shadowTint);
		drawCentered(rect, pos.x + ox, pos.y + oy, &warnTint);
	}
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
}

} } // namespace sigma1::gimmicks
