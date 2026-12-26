#include "sigma2_gimmicks.h"

#include <cmath>

#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "sigma2_gimmicks_internal.h"
#include "sigma2_internal.h"
#include "sigma2_lights.h"
#include "sigma2_progression.h"
#include "sigma2_stage.h"
#include "stage.h"
#include "tex_loader.h"

namespace sigma2 { namespace gimmicks {
namespace {

constexpr int ART_COUNT = sizeof(artRects) / sizeof(*artRects);
constexpr unsigned TERRAIN_RECEIVER_MASK =
	sigma2TerrainMasks[0] | sigma2TerrainMasks[1] | sigma2TerrainMasks[2] |
	sigma2TerrainMasks[3] | sigma2TerrainMasks[4] | sigma2TerrainMasks[5] |
	sigma2TerrainMasks[6] | sigma2TerrainMasks[7] | SIGMA2_PLAYER_SELF_LIGHT.mask;

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[ART_COUNT];
bool s_loaded;
SpriteAnim s_largeBoxAnim;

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

void drawFloor(int clip, Point pos, Point artOffset, float ox, float oy)
{
	const auto& step = animSteps[anims[clip].start];
	if (step.rect < 0)
		return;
	const auto& uv = s_subtextures[step.rect];
	const float x = pos.x + artOffset.x + step.offsetX2 * 0.5f;
	const float y = pos.y + artOffset.y + step.offsetY2 * 0.5f;
	const int left = int(roundf(x)) - uv.width / 2;
	const int top = int(roundf(y)) - uv.height / 2;
	using namespace gameview;
	const int viewRight = camPixelX + VIEW_WIDTH;
	if (left >= viewRight || left + uv.width <= camPixelX ||
	    top >= camPixelY + VIEW_HEIGHT || top + uv.height <= camPixelY)
		return;
	if (!lighting::waterLightsActive())
	{
		drawCentered(step.rect, x + ox, y + oy);
		return;
	}

	// Floor occupies four 16x16 tiles of the Mid layer's lighting grid.
	constexpr C2D_Corner corners[] = { C2D_TopLeft, C2D_TopRight, C2D_BotLeft, C2D_BotRight };
	const float du = (uv.right - uv.left) / uv.width;
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	for (int offset = 0; offset < uv.width; offset += STAGE_TILE_SIZE)
	{
		const int tileLeft = left + offset;
		if (tileLeft >= viewRight || tileLeft + STAGE_TILE_SIZE <= camPixelX)
			continue;
		const int tileX = int(floorf(float(tileLeft) / STAGE_TILE_SIZE));
		const int tileY = int(floorf(float(top) / STAGE_TILE_SIZE));
		u32 light[4];
		sigma2::terrainLightTile(SIGMA2_MID_LAYER, tileX, tileY, light);
		C2D_ImageTint tint;
		for (int i = 0; i < 4; ++i)
			C2D_SetImageTint(&tint, corners[i], C2D_Color32(light[i] >> 16, (light[i] >> 8) & 255,
			                                                light[i] & 255, 255), 1.0f);
		const Tex3DS_SubTexture tile = {
			STAGE_TILE_SIZE, uv.height,
			uv.left + offset * du, uv.top,
			uv.left + (offset + STAGE_TILE_SIZE) * du, uv.bottom,
		};
		C2D_DrawImageAt({ &s_texture, &tile }, tileLeft + ox, top + oy, 0.0f, &tint);
	}
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

void drawWalls(float ox, float oy)
{
	const bool lit = lighting::waterLightsActive();
	if (lit)
	{
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
	}
	const float ambient = ambientGain();
	for (int i = 0; i < WALL_COUNT; ++i)
	{
		if (wallHp[i] <= 0)
			continue;
		const Point pos = wallSpawns[i];
		if (!enemyNearView(pos.x, pos.y, 32.0f))
			continue;
		if (lit)
		{
			const auto beam = lighting::waterBeamColor(pos.x, pos.y, 1u);
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, scaledLightTint(ambient + beam.rgb[0], ambient + beam.rgb[1],
			                                          ambient + beam.rgb[2]), 1.0f);
			drawCentered(WALL_RECT, pos.x + ox, pos.y + oy, &tint);
		}
		else
			drawCentered(WALL_RECT, pos.x + ox, pos.y + oy);
	}
	if (lit)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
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

void drawLavaSparks(float ox, float oy)
{
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, LAVA_SPARK_ALPHA);
	for (const LavaSpark& spark : lavaSparks)
	{
		if (!spark.active || !enemyNearView(spark.x, spark.y, 16.0f))
			continue;
		drawCentered(animRect(spark.anim), spark.x + ox, spark.y + oy, &tint);
	}
}

} // namespace

bool loaded()
{
	return s_loaded;
}

bool load()
{
	if (!texLoad("romfs:/sigma2_gimmicks.t3x", s_texture, TextureMemory::Ram))
		return false;
	s_loaded = true;
	if (s_texture.width != ART_WIDTH || s_texture.height != ART_HEIGHT)
	{
		exit();
		return false;
	}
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
	s_texture = {};
	s_loaded = false;
}

C2D_Image debrisImage(int rect)
{
	return s_loaded && rect >= 0 && rect < ART_COUNT ? image(rect) : C2D_Image{};
}

void resetArt()
{
	s_largeBoxAnim = { LARGE_BOX_ANIM, 0, LARGE_BOX_START, false };
}

void stepArt()
{
	animAdvance(s_largeBoxAnim, anims, animSteps);
	for (int i = 0; i < ELEVATOR_COUNT; ++i)
	{
		Elevator& elev = elevators[i];
		if (enemyNearView(elevatorSpawns[i].pos.x, elev.y, 200.0f))
			animAdvance(elev.anim, anims, animSteps);
	}
}

void submitLights()
{
	if (!s_loaded || !lighting::waterLightsActive())
		return;

	for (int i = 0; i < ELEVATOR_COUNT; ++i)
	{
		const MovingLight& bl = elevatorSpawns[i].backLight;
		const unsigned mask = bl.mask & TERRAIN_RECEIVER_MASK;
		if (!mask)
			continue;
		const float x = elevatorSpawns[i].pos.x + bl.offset.x;
		const float y = elevators[i].y + bl.offset.y;
		if (enemyNearView(x, y, bl.radius.x + bl.radius.y))
			lighting::addWaterLight(x, y, bl.radius.x, bl.radius.y, 0.0f, bl.rgb, mask,
			                        sigma2LightSamples[0], SIGMA2_LIGHT_GRADIENT_SIZE,
			                        SIGMA2_LIGHT_GRADIENT_SIZE);
	}

	const unsigned lavaMask = LAVA_LIGHT_MASK & TERRAIN_RECEIVER_MASK;
	if (!lavaMask)
		return;
	for (int i = 0; i < LAVA_COUNT; ++i)
	{
		const LavaSpawn& s = lavaSpawns[i];
		const float rx = LAVA_LIGHT_HALF.x * s.scaleX * float(s.width);
		const float ry = LAVA_LIGHT_HALF.y;
		if (!enemyNearView(s.pos.x, s.pos.y, rx + ry))
			continue;
		const float e = lavaEmitters[i].energy;
		const float rgb[3] = { LAVA_LIGHT_COLOR[0] * e, LAVA_LIGHT_COLOR[1] * e, LAVA_LIGHT_COLOR[2] * e };
		lighting::addWaterLight(s.pos.x, s.pos.y, rx, ry, 0.0f, rgb, lavaMask,
		                        lavaLightProfile, LAVA_PROFILE_SIZE, LAVA_PROFILE_SIZE);
	}
}

void drawBack(float ox, float oy)
{
	if (!s_loaded)
		return;
	const bool lit = gameState.lightsEnabled;
	for (int i = 0; i < ELEVATOR_COUNT; ++i)
	{
		const ElevatorSpawn& s = elevatorSpawns[i];
		const Elevator& elev = elevators[i];
		const float cx = s.pos.x + s.artOffset.x;
		const float cy = elev.y + s.artOffset.y;
		if (!enemyNearView(cx, cy, 200.0f))
			continue;
		const int rect = lit
			? (elev.anim.id == ELEVATOR_MOVING ? elevatorMovingLitRects[elev.anim.frame]
			                                   : elevatorIdleLitRects[elev.anim.frame])
			: animRect(elev.anim);
		drawCentered(rect, cx + ox, cy + oy);
	}
}

void draw(float ox, float oy)
{
	if (!s_loaded)
		return;
	drawWalls(ox, oy);
	for (int i = 0; i < FLOOR_COUNT; ++i)
		drawFloor(brokenFloors[i] ? FLOOR_BROKEN : FLOOR_DEFAULT, floorSpawns[i].pos,
		          floorSpawns[i].artOffset, ox, oy);
	drawBoxes(ox, oy);
	drawLavaSparks(ox, oy);
}

} } // namespace sigma2::gimmicks
