/* Sigma 3 BreakingUnderwaterEarth platforms wired into enemy_system. */
#include <cmath>

#include "audio.h"
#include "camera.h"
#include "collision_rect.h"
#include "lighting.h"
#include "props.h"
#include "sigma3_enemy_internal.h"
#include "sigma3_internal.h"
#include "vfx.h"
#include "water_lit_sprite.h"

namespace sigma3 { namespace enemies {
namespace {

constexpr int MAX_EARTH_SOLIDS = 8;
constexpr float REARM_DISTANCE = 450.0f; // LevelBase's spawn/despawn radius.
constexpr int BREAK_FRAME = clips[EARTH_CRUMBLE].count - 1;
static_assert(BREAK_FRAME == 7 && EARTH_COMMIT_FRAME < BREAK_FRAME, "breaking_underwater_earth.gd frame sequence");

collision::Rect s_earthSolids[MAX_EARTH_SOLIDS];
unsigned s_random = 0x51A3EA7Au;

float randomBetween(float low, float high)
{
	s_random = s_random * 1664525u + 1013904223u;
	return low + static_cast<float>(s_random >> 16) * ((high - low) / 65535.0f);
}

collision::Rect translated(const collision::Rect& rect, float dx, float dy)
{
	return { rect.left + dx, rect.top + dy, rect.right + dx, rect.bottom + dy };
}

bool enabledInView(float x, float y)
{
	const collision::Rect view = {
		static_cast<float>(cameraLeft()), static_cast<float>(cameraTop()),
		static_cast<float>(cameraRight()), static_cast<float>(cameraBottom()),
	};
	return collision::overlap(view, translated(EARTH_ENABLER, x, y));
}

void crack(float x, float y)
{
	audioPlaySfx(SFX_WATER_EARTH_CRACK);
	constexpr u32 DUST = C2D_Color32(94, 85, 88, 255);
	constexpr u32 FADED = C2D_Color32(125, 111, 103, 0);
	for (int i = 0; i < 5; ++i)
		vfxSpawnParticle(x + randomBetween(-24.0f, 24.0f), y + randomBetween(-10.0f, 10.0f),
		                 randomBetween(-66.0f, 66.0f), randomBetween(-66.0f, -20.0f),
		                 120.0f, 0.5f, DUST, FADED);
}

void shatter(float x, float y)
{
	struct Part { int rect, offsetX, offsetY, direction; };
	constexpr Part parts[] = {
		{ earthDebris[0], -7, 0, -1 }, { earthDebris[2], -3, 0, -1 },
		{ earthDebris[0], 3, 0, 1 }, { earthDebris[1], 7, 0, 1 },
		{ earthDebris[2], -3, 5, -1 }, { earthDebris[2], 7, 7, 1 }, { earthDebris[1], -5, 5, -1 },
	};
	enemySpawnDebrisParts(x, y, parts, DEBRIS_SIGMA3_ENEMIES);
	audioPlaySfx(SFX_SWAMP_SMASH);
	cameraShake(2.0f);
}

void initEarth(Enemy& e, const Player&)
{
	animPlay(e.anim, EARTH_CRUMBLE);
	syncEarthSolids();
}

void updateEarth(Enemy& e, const Player& player, float)
{
	if (!enabledInView(e.x, e.y))
		return;
	const int previous = e.anim.frame;
	const collision::Rect trigger = translated(EARTH_TRIGGER, e.x, e.y);
	if (previous < EARTH_COMMIT_FRAME && !collision::playerBodyOverlaps(player, trigger))
		return;
	advance(e.anim);
	if (e.anim.frame == BREAK_FRAME)
	{
		shatter(e.x, e.y);
		enemyRetire(e);
		syncEarthSolids();
		return;
	}
	if (e.anim.frame != previous)
		crack(e.x, e.y);
}

void drawEarth(const Enemy& e, const EnemyDrawCtx& ctx)
{
	C2D_ImageTint shadow;
	C2D_PlainImageTint(&shadow, C2D_Color32(earthShadowRgba[0], earthShadowRgba[1],
	                                        earthShadowRgba[2], earthShadowRgba[3]), 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	drawClip(e.anim, ctx.x + EARTH_SHADOW_OFFSET_X, ctx.y + EARTH_SHADOW_OFFSET_Y, &shadow);

	if (lighting::waterLightsActive())
	{
		// breaking_underwater_earth.tscn: AnimatedSprite2D light_mask=16, SelfLight cull_mask=2 (does not light self).
		const ArtStep& step = steps[clips[e.anim.id].start + e.anim.frame];
		if (step.rect >= 0)
		{
			const C2D_Image sprite = image(step.rect);
			if (sprite.subtex)
			{
				const float w = sprite.subtex->width, h = sprite.subtex->height;
				const C2D_DrawParams params = {
					{ std::round(ctx.x + (step.centerX2 - w) * 0.5f),
					  std::round(ctx.y + (step.centerY2 - h) * 0.5f), w, h },
					{}, 0.0f, 0.0f
				};
				lighting::beginWaterScaledTint();
				C2D_SetTintMode(C2D_TintMult);
				waterstage::drawLitSprite<3>(sprite, params, [&](float sx, float sy) {
					const float wx = sx - ctx.ox, wy = sy - ctx.oy;
					const float base = sigma3::ambientGain() - sigma3::darknessAt(wx, wy, 16u);
					const auto beam = lighting::waterBeamColor(wx, wy, 16u);
					return sigma3::scaledLightTint(base + beam.rgb[0], base + beam.rgb[1], base + beam.rgb[2]);
				});
				lighting::endWaterScaledTint();
			}
		}
	}
	else
	{
		C2D_SetTintMode(C2D_TintSolid);
		drawClip(e.anim, ctx.x, ctx.y, nullptr);
	}
	C2D_SetTintMode(C2D_TintSolid);
}

} // namespace

void resetEarthState()
{
	s_random = 0x51A3EA7Au;
	clearEarthSolids();
}

void clearEarthSolids()
{
	worldBindPodSolids(nullptr, 0);
}

void syncEarthSolids()
{
	int count = 0;
	for (const Enemy& e : enemyPool)
	{
		if (!e.active || e.type != ENEMY_BREAKING_EARTH)
			continue;
		if (count >= MAX_EARTH_SOLIDS)
			break;
		s_earthSolids[count++] = translated(EARTH_SOLID, e.x, e.y);
	}
	worldBindPodSolids(count > 0 ? s_earthSolids : nullptr, count);
}

const EnemyDef BREAKING_EARTH_DEF = {
	.hp = 1,
	.contactDamage = 0,
	.init = initEarth,
	.update = updateEarth,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y - 0.5f, 24.0f, 11.5f }; },
	.debris = [](const Enemy&) {},
	.draw = drawEarth,
	.drawMargin = 40.0f,
	.fixedFacing = true,
	.despawnDistance = REARM_DISTANCE,
	.noDrop = true,
	.isExposed = [](const Enemy&) { return false; },
	.customDeathDebris = true,
};

} } // namespace sigma3::enemies
