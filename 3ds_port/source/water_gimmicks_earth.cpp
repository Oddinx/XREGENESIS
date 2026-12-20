#include "water_gimmicks_internal.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "camera.h"
#include "lighting.h"
#include "stage.h"
#include "water_progression.h"
#include "water_stage.h"

namespace water { namespace gimmicks {
namespace {

struct EarthPlatform
{
	SpriteAnim anim;
	bool present;
};

EarthPlatform s_earth[EARTH_PLATFORMS];
constexpr float REARM_DISTANCE = 450.0f; // LevelBase's spawn radius.
constexpr int BREAK_FRAME = anims[EARTH_CRUMBLE].count - 1;
static_assert(BREAK_FRAME == 7 && EARTH_COMMIT_FRAME < BREAK_FRAME, "breaking_underwater_earth.gd frame sequence");

void crack(Point pos)
{
	audioPlaySfx(SFX_WATER_EARTH_CRACK);
	constexpr u32 DUST = C2D_Color32(94, 85, 88, 255);
	constexpr u32 FADED = C2D_Color32(125, 111, 103, 0);
	for (int i = 0; i < 5; ++i)
		vfxSpawnParticle(pos.x + randomBetween(-24, 24), pos.y + randomBetween(-10, 10),
		                 randomBetween(-66, 66), randomBetween(-66, -20), 120, 0.5f, DUST, FADED);
}

void shatter(Point pos)
{
	struct Part { int rect, offsetX, offsetY, direction; };
	constexpr Part parts[] = {
		{ earthDebris[0], -7, 0, -1 }, { earthDebris[2], -3, 0, -1 },
		{ earthDebris[0], 3, 0, 1 }, { earthDebris[1], 7, 0, 1 },
		{ earthDebris[2], -3, 5, -1 }, { earthDebris[2], 7, 7, 1 }, { earthDebris[1], -5, 5, -1 },
	};
	enemySpawnDebrisParts(pos.x, pos.y, parts, DEBRIS_WATER_GIMMICKS);
	audioPlaySfx(SFX_SWAMP_SMASH); // Godot's smashing1 sample.
	cameraShake(2.0f);
}

bool updatePlatform(EarthPlatform& platform, Point pos, const Player& player)
{
	if (!enabledInView(EARTH_ENABLER, pos.x, pos.y))
		return true;
	const int previous = platform.anim.frame;
	const auto trigger = translated(EARTH_TRIGGER, pos.x, pos.y);
	if (previous < EARTH_COMMIT_FRAME && !collision::playerBodyOverlaps(player, trigger))
		return true;
	animAdvance(platform.anim, anims, animSteps);
	if (platform.anim.frame == BREAK_FRAME)
	{
		shatter(pos);
		return false;
	}
	if (platform.anim.frame != previous)
		crack(pos);
	return true;
}

const C2D_ImageTint* platformTint(Point pos, C2D_ImageTint& tint)
{
	const int tx = std::floor(pos.x / STAGE_TILE_SIZE), ty = std::floor(pos.y / STAGE_TILE_SIZE);
	u32 vertices[4];
	if (!waterstage::terrainLightTile(WATER_MID_LAYER, tx, ty, vertices))
		return nullptr;
	const int corner = (pos.x - tx * STAGE_TILE_SIZE >= STAGE_TILE_SIZE / 2) +
	                   2 * (pos.y - ty * STAGE_TILE_SIZE >= STAGE_TILE_SIZE / 2);
	const u32 rgb = vertices[corner];
	const auto channel = [rgb](int shift) {
		return std::min<u32>(255, ((rgb >> shift) & 255u) * lighting::WATER_TERRAIN_TINT_SCALE);
	};
	C2D_PlainImageTint(&tint, C2D_Color32(channel(16), channel(8), channel(0), 255), 1.0f);
	return &tint;
}

} // namespace

void resetEarth(bool finalCheckpoint)
{
	for (auto& platform : s_earth)
		platform = { { EARTH_CRUMBLE, 0, 0, false }, !finalCheckpoint };
}

void updateEarth(const Player& player, bool finalCheckpoint)
{
	if (player.hp <= 0)
		return;
	for (int i = 0; i < EARTH_PLATFORMS; ++i)
	{
		auto& platform = s_earth[i];
		const Point pos = earthSpawns[i];
		if (platform.present)
			platform.present = updatePlatform(platform, pos, player);
		else if (!finalCheckpoint)
		{
			const float dx = pos.x - (player.x - WATER_PLAYER_ORIGIN_X), dy = pos.y - player.y;
			// Rearm offscreen so a fast return cannot skip Godot's narrow spawn band.
			if (dx * dx + dy * dy >= REARM_DISTANCE * REARM_DISTANCE)
				platform = { { EARTH_CRUMBLE, 0, 0, false }, true };
		}
	}
}

int bindEarthSolids(collision::Rect* solids, float left, float right)
{
	int count = 0;
	for (int i = 0; i < EARTH_PLATFORMS; ++i)
	{
		if (!s_earth[i].present)
			continue;
		const Point pos = earthSpawns[i];
		const auto rect = translated(EARTH_SOLID, pos.x, pos.y);
		if (rect.left <= right && rect.right >= left)
			solids[count++] = rect;
	}
	return count;
}

void drawEarth(float ox, float oy)
{
	const bool lights = waterstage::terrainLightsVisible();
	C2D_ImageTint shadow;
	C2D_PlainImageTint(&shadow, C2D_Color32(earthShadowRgba[0], earthShadowRgba[1], earthShadowRgba[2], earthShadowRgba[3]), 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	for (int i = 0; i < EARTH_PLATFORMS; ++i)
	{
		const auto& p = s_earth[i];
		const auto pos = earthSpawns[i];
		if (!p.present || !enemyNearView(pos.x, pos.y, 40))
			continue;
		const float x = pos.x + ox, y = pos.y + oy;
		C2D_ImageTint tint;
		drawAnim(p.anim, x + EARTH_SHADOW_OFFSET.x, y + EARTH_SHADOW_OFFSET.y, 0, 1, 1, 0, &shadow);
		drawAnim(p.anim, x, y, 0, 1, 1, 0, lights ? platformTint(pos, tint) : nullptr);
	}
	C2D_SetTintMode(C2D_TintSolid);
}

} }
