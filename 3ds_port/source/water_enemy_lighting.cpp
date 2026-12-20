#include <algorithm>

#include "enemy_system.h"
#include "lighting.h"
#include "water_enemies.h"
#include "water_enemy_internal.h"
#include "water_enemy_lights.h"
#include "water_internal.h"
#include "water_lit_sprite.h"

namespace water::enemies {
namespace {

const float* utuboritaGlowPosition(const SpriteAnim& anim)
{
	if (anim.id == UTUBORITA_IDLE)
		return utuboritaIdleGlow[anim.frame];
	if (anim.id == UTUBORITA_ATTACK)
		return utuboritaAttackGlow[anim.frame];
	return nullptr;
}

void addLocalLight(lighting::BeamColor& tint, const EnemyLight& light, float dx, float dy)
{
	constexpr int size = ENEMY_LIGHT_GRADIENT_SIZE;
	const float scale = size * 0.5f / light.radius;
	const float u = size * 0.5f + dx * scale, v = size * 0.5f + dy * scale;
	if (u < 0.0f || u >= size || v < 0.0f || v >= size)
		return;
	const float strength = light.gradient[int(v) * size + int(u)] / 255.0f;
	for (int c = 0; c < 3; ++c)
		tint.rgb[c] += light.rgb[c] * strength;
}

void submit(const EnemyLight& light, float x, float y, unsigned mask)
{
	lighting::addWaterLight(x, y, light.radius, light.radius, 0.0f, light.rgb, mask,
	                        light.gradient, ENEMY_LIGHT_GRADIENT_SIZE, ENEMY_LIGHT_GRADIENT_SIZE);
}

}

void submitLights()
{
	if (!lighting::waterLightsActive())
		return;
	for (const auto& e : enemyPool)
	{
		if (!e.active || e.hp <= 0)
			continue;
		if (e.type == ENEMY_JELLY_FISH)
		{
			submit(jellyBackLight, e.x + jellyBackLight.x, e.y + jellyBackLight.y, jellyBackLight.mask);
			submit(jellyWorldLight, e.x + jellyWorldLight.x, e.y + jellyWorldLight.y, jellyWorldLight.mask);
		}
		else if (e.type == ENEMY_UTUBORITA)
		{
			// The tight glow is sampled directly on the head. Only submit its backdrop contribution here.
			if (const float* glow = utuboritaGlowPosition(e.anim))
				submit(utuboritaGlowLight, e.x + glow[0] * e.dir, e.y + glow[1],
				       utuboritaGlowLight.mask & ~utuboritaSpriteMask);
		}
	}
}

void drawLitEnemyClip(const Enemy& e, float x, float y, bool flip, const EnemyDrawCtx& ctx)
{
	if (!lighting::waterLightsActive() || ctx.tint)
	{
		drawClip(e.anim, x, y, flip, ctx.tint);
		return;
	}
	C2D_DrawParams params;
	const C2D_Image sprite = clipFrame(e.anim, x, y, flip, params);
	if (!sprite.subtex)
		return;

	const bool jelly = e.type == ENEMY_JELLY_FISH;
	const auto& self = jelly ? jellySelfLight : utuboritaSelfLight;
	const auto& glow = jelly ? jellyGlowLight : utuboritaGlowLight;
	const unsigned mask = jelly ? jellySpriteMask : utuboritaSpriteMask;
	const float* pose = jelly ? nullptr : utuboritaGlowPosition(e.anim);
	const float glowX = pose ? pose[0] * e.dir : glow.x, glowY = pose ? pose[1] : glow.y;
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	waterstage::drawLitSprite<4>(sprite, params, [&](float sx, float sy) {
		const float wx = sx - ctx.ox, wy = sy - ctx.oy;
		const float dx = wx - e.x, dy = wy - e.y;
		auto tint = lighting::waterBeamColor(wx, wy, mask);
		addLocalLight(tint, self, dx - self.x, dy - self.y);
		if (jelly || pose)
			addLocalLight(tint, glow, dx - glowX, dy - glowY);
		const float ambient = waterstage::enemyAmbientLight(wx, wy);
		u8 rgb[3];
		for (int c = 0; c < 3; ++c)
		{
			const float value = (ambient + tint.rgb[c]) / lighting::WATER_TERRAIN_TINT_SCALE;
			rgb[c] = static_cast<u8>(std::max(0.0f, std::min(value, 1.0f)) * 255.0f + 0.5f);
		}
		return C2D_Color32(rgb[0], rgb[1], rgb[2], 255);
	});
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

}
