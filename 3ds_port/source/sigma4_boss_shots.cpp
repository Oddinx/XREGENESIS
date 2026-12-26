#include "boss_velguarder.h"
#include "boss_sigma.h"
#include "sigma4_boss_shots.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "enemy_shot.h"
#include "collision_rect.h"
#include "game_view.h"
#include "lighting.h"
#include "props.h"
#include "sigma4_lights.h"
#include "sigma4_internal.h"
#include "sigma_boss_data.h"
#include "velguarder_boss_data.h"
#include "vfx.h"

namespace sigma4 {

u32 sigmaEffectRamp(const float* stops, const u32* colors, unsigned count, float t)
{
	unsigned next = 1;
	while (next + 1 < count && t > stops[next])
		++next;
	const float k = (t - stops[next - 1]) / (stops[next] - stops[next - 1]);
	u32 result = 0;
	for (unsigned shift = 0; shift < 32; shift += 8)
	{
		const int a = (colors[next - 1] >> shift) & 255, b = (colors[next] >> shift) & 255;
		result |= u32(std::round(a + k * (b - a))) << shift;
	}
	return result;
}

namespace {

constexpr int SHOT_BASE = SHOT_SIGMA4_FIRE;
constexpr float ICE_DURATION = 2.8f;
constexpr float FIRE_DURATION = 0.6f;
// The sword wave is a StaticBody2D in Godot. Keep it and visual effects out of
// the enemy-shot pool so the Space shield only deflects the three actual shots.
Shot s_effects[20];

void updateFire(Shot& shot, float dt)
{
	const float t = std::min(1.0f, ++shot.motionTicks * dt / FIRE_DURATION);
	const float dx = (1.0f - std::sqrt(t)) * shot.vx;
	const float scale = 300.0f * dt / std::hypot(dx, t);
	shot.x += dx * scale;
	shot.y -= t * scale;
	velguarderAtlas.advance(shot.anim);
}

void updateIce(Shot& shot, float dt)
{
	const float t = std::min(1.0f, ++shot.motionTicks * dt / ICE_DURATION);
	shot.x = shot.targetVx + shot.vx * 50.0f * t * ICE_DURATION;
	shot.y = shot.targetVy - 800.0f * t * (1.0f - t);
	velguarderAtlas.advance(shot.anim);
}

void updateSigmaShot(Shot& shot, float dt)
{
	if (shot.motionTicks < 0)
	{
		// Godot adds Sigma's attacks after his current physics step.
		shot.motionTicks = 0;
		++shot.life;
		return;
	}
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
	++shot.motionTicks;
	if (shot.kind != SHOT_SIGMA4_AIMED)
		return;
	sigmaAtlas.advance(shot.anim);

	// Shot/Damage monitors terrain as well as X. Resolve the round damage shape
	// against the solid pixels only after the broad test touches the map.
	const float r = sigmaAimedRadius;
	if (sigma::dying() || sigma::deathDone() ||
	    !worldBoxSolid(shot.x - r, shot.y - r, shot.x + r, shot.y + r))
		return;
	for (int y = int(std::floor(shot.y - r)); y < shot.y + r; ++y)
	{
		const float dy = std::max({ 0.0f, shot.y - (y + 1), y - shot.y });
		if (dy >= r)
			continue;
		const float reach = std::sqrt(r * r - dy * dy);
		if (worldBoxSolid(shot.x - reach, float(y), shot.x + reach, float(y + 1)))
		{
			shot.active = false;
			break;
		}
	}
}

void updateFlash(Shot& shot, float)
{
	if (shot.motionTicks < 0)
	{
		shot.motionTicks = 0;
		++shot.life;
		return;
	}
	const bool dog = shot.kind == SHOT_SIGMA4_DOG_FLASH || shot.kind == SHOT_SIGMA4_BOSS_SMOKE;
	const auto& atlas = dog ? velguarderAtlas : sigmaAtlas;
	if (atlas.advance(shot.anim) || (shot.kind == SHOT_SIGMA4_SIGMA_FLASH && shot.anim.frame >= sigmaFlashEndFrame))
		shot.active = false;
}

void updatePart(Shot& shot, float dt)
{
	if (shot.motionTicks < 0)
	{
		shot.motionTicks = 0;
		++shot.life;
		return;
	}
	shot.vy += 600.0f * dt;
	shot.vx += 55.0f * dt;
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
	++shot.motionTicks;
}

void touch(Shot& shot, Player* player)
{
	if (sigma::dying() || sigma::deathDone() ||
	    ((shot.kind == SHOT_SIGMA4_AIMED || shot.kind == SHOT_SIGMA4_SWING) && shot.motionTicks == 0))
		return;
	if (shot.kind == SHOT_SIGMA4_SWING)
	{
		const float x = shot.x + sigmaWaveBox[0], y = shot.y + sigmaWaveBox[1];
		if (collision::playerBodyOverlaps(*player, { x - sigmaWaveBox[2], y - sigmaWaveBox[3],
		                                            x + sigmaWaveBox[2], y + sigmaWaveBox[3] }))
			playerDamage(player, 12, 99999.0f); // damage.gd fallback for the ungrouped sword wave.
		return;
	}
	if (shot.kind == SHOT_SIGMA4_AIMED)
	{
		if (sigma::capsuleTouchesPlayer(*player, shot.x, shot.y, sigmaAimedRadius, 0.0f))
		{
			playerDamage(player, 8, sigma::damageSourceX());
			shot.active = false;
		}
	}
	else if (bossHurtPlayer(*player, shot.x, shot.y, 6.0f, 6.0f, 4))
		shot.active = false;
}

void drawShot(const Shot& shot, float ox, float oy)
{
	const bool dog = shot.kind == SHOT_SIGMA4_FIRE || shot.kind == SHOT_SIGMA4_ICE || shot.kind == SHOT_SIGMA4_DOG_FLASH;
	const auto& atlas = dog ? velguarderAtlas : sigmaAtlas;
	if (shot.kind == SHOT_SIGMA4_CAPE)
	{
		const C2D_Image cape = sigmaAtlas.image(sigmaCape);
		C2D_ImageTint tint;
		C2D_AlphaImageTint(&tint, sigmaCapeAlpha);
		C2D_DrawImageAt(cape, std::round(ox + shot.x - cape.subtex->width * 0.5f),
		                std::round(oy + shot.y - cape.subtex->height * 0.5f), 0.11f, &tint);
	}
	else if (shot.kind == SHOT_SIGMA4_SIGMA_FLASH)
	{
		C2D_ImageTint tint;
		const bool lit = lighting::waterLightsActive();
		u32 color = C2D_Color32f(sigmaFlashColor[0], sigmaFlashColor[1], sigmaFlashColor[2], sigmaFlashColor[3]);
		if (lit)
		{
			const auto beam = lighting::waterBeamColor(shot.x, shot.y, sigmaFlashSelf.mask);
			const float ambient = ambientGain();
			const u32 rgb = scaledTint((ambient + beam.rgb[0]) * sigmaFlashColor[0],
			                           (ambient + beam.rgb[1]) * sigmaFlashColor[1],
			                           (ambient + beam.rgb[2]) * sigmaFlashColor[2]);
			color = (color & 0xff000000u) | (rgb & 0xffffffu);
			lighting::beginWaterScaledTint();
		}
		C2D_PlainImageTint(&tint, color, 1.0f);
		C2D_SetTintMode(C2D_TintMult);
		atlas.draw(shot.anim, ox + shot.x, oy + shot.y, false, 0.0f, &tint, nullptr, 0.13f);
		if (lit)
			lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
	else
		atlas.draw(shot.anim, ox + shot.x, oy + shot.y);
}

void drawBossSmoke(float ox, float oy)
{
	const bool lit = lighting::waterLightsActive();
	bool drawing = false;
	for (const Shot& effect : s_effects)
	{
		if (!effect.active || effect.kind != SHOT_SIGMA4_BOSS_SMOKE || !enemyNearView(effect.x, effect.y, 32.0f))
			continue;
		if (!drawing)
		{
			C2D_Flush();
			C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_COLOR);
			if (lit)
			{
				lighting::beginWaterScaledTint();
				C2D_SetTintMode(C2D_TintMult);
			}
			drawing = true;
		}
		C2D_ImageTint tint;
		const bool flip = effect.vx != 0.0f;
		if (lit)
		{
			const auto& pose = velguarderPoses[effect.anim.id];
			const auto& cel = velguarderSteps[velguarderAtlas.step(effect.anim)];
			const float side = (flip != pose.flip) ? -1.0f : 1.0f;
			const float dx = pose.x + (pose.offsetX + side * 0.5f * cel.centerX2) * pose.scale;
			const float dy = pose.y + (pose.offsetY + 0.5f * cel.centerY2) * pose.scale;
			const float x = effect.x + dx, y = effect.y + dy;
			const auto beam = lighting::waterBeamColor(x, y, 2);
			const auto* profile = sigma4LightSamples[0];
			const float smoke = vfxRoundLightAt(dx - sigma4SmokeLightOffset[0], dy - sigma4SmokeLightOffset[1],
			                                    SIGMA4_SMOKE_LIGHT_RADIUS, profile, SIGMA4_LIGHT_SIZE);
			// The explosion's white SelfLight reaches smoke. Its warm BackLight targets scenery.
			const float blast = vfxExplosionLightAt(x, y, SIGMA4_BLAST_SELF_LIGHT_RADIUS, profile, SIGMA4_LIGHT_SIZE);
			const float gain = ambientGain() + (SIGMA4_ENTRY_AMBIENT + SIGMA4_SMOKE_LIGHT_BIAS) * smoke +
			                   (SIGMA4_ENTRY_AMBIENT + SIGMA4_BLAST_SELF_LIGHT_BIAS) * blast;
			C2D_PlainImageTint(&tint, scaledTint(gain + beam.rgb[0], gain + beam.rgb[1], gain + beam.rgb[2]), 1.0f);
		}
		velguarderAtlas.draw(effect.anim, ox + effect.x, oy + effect.y, flip, 0.0f, lit ? &tint : nullptr, nullptr, 0.115f);
	}
	if (drawing)
	{
		if (lit)
		{
			lighting::endWaterScaledTint();
			C2D_SetTintMode(C2D_TintSolid);
		}
		else
			C2D_Flush();
		C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
	}
}

constexpr ShotDef DEFINITIONS[] = {
	{ 420, updateFire, touch, nullptr, nullptr },
	{ 420, updateIce, touch, nullptr, nullptr },
	{ 420, updateSigmaShot, touch, nullptr, nullptr },
	{ 420, updateSigmaShot, touch, nullptr, nullptr },
	{ 90, updateFlash, nullptr, nullptr, nullptr },
	{ 90, updateFlash, nullptr, nullptr, nullptr },
	{ 420, updatePart, nullptr, nullptr, nullptr },
	{ 90, updateFlash, nullptr, nullptr, nullptr },
};

static_assert(SHOT_SIGMA4_BOSS_SMOKE - SHOT_BASE + 1 == sizeof(DEFINITIONS) / sizeof(*DEFINITIONS),
              "Sigma 4 shot kinds and definitions must stay in order");

const ShotDef* shotTable()
{
	static ShotDef defs[SHOT_KIND_COUNT];
	static bool initialized;
	if (!initialized)
	{
		std::copy(std::begin(DEFINITIONS), std::end(DEFINITIONS), defs + SHOT_BASE);
		initialized = true;
	}
	return defs;
}

template <unsigned N>
void drawSwingGradient(const float (&sprite)[5], const float (&stops)[N], const u32 (&colors)[N],
                       float x, float y, float t, float depth)
{
	using namespace gameview;
	const float width = std::floor(sprite[3] + (sprite[4] - sprite[3]) * t);
	const float left = x + sprite[0] - width * 0.5f, top = y + sprite[1] - sprite[2] * 0.5f;
	if (left + width <= VIEW_X || left >= VIEW_RIGHT || top + sprite[2] <= VIEW_Y || top >= VIEW_BOTTOM)
		return;
	const bool lit = lighting::waterLightsActive();
	const float ambient = ambientGain();
	const auto shade = [&](u32 color, float px, float py) {
		if (!lit)
			return color;
		const float dx = px - x - sigmaWaveLight.x;
		const float dy = (py - y - sigmaWaveLight.y) * sigmaWaveLight.rx / sigmaWaveLight.ry;
		const float light = vfxRoundLightAt(dx, dy, sigmaWaveLight.rx, sigma4LightSamples[1], SIGMA4_LIGHT_SIZE);
		const float gain = std::max(0.0f, ambient + sigmaWaveLight.energy * light);
		return C2D_Color32(u8(std::min(255.0f, (color & 255u) * gain)),
		                   u8(std::min(255.0f, ((color >> 8) & 255u) * gain)),
		                   u8(std::min(255.0f, ((color >> 16) & 255u) * gain)), color >> 24);
	};
	constexpr float slice = 48.0f;
	const float visibleTop = std::max(top, float(VIEW_Y));
	const float visibleBottom = std::min(top + sprite[2], float(VIEW_BOTTOM));
	for (float py = visibleTop; py < visibleBottom; py += slice)
	{
		const float bottom = std::min(py + slice, visibleBottom);
		for (unsigned i = 1; i < N; ++i)
		{
			const float a = left + width * stops[i - 1], b = left + width * stops[i];
			if (b <= VIEW_X || a >= VIEW_RIGHT)
				continue;
			C2D_DrawRectangle(a, py, depth, b - a, bottom - py,
			                  shade(colors[i - 1], a, py), shade(colors[i], b, py),
			                  shade(colors[i - 1], a, bottom), shade(colors[i], b, bottom));
		}
	}
}

void drawSwingDust(const Shot& shot, float x, float y)
{
	using namespace gameview;
	const float elapsed = shot.motionTicks * (sigmaWaveDust[3] / 60.0f);
	const float time = sigmaWaveDust[4] + elapsed;
	const VfxStream stream = { time, time };
	// Keep a bounded subset of Godot's 200 preprocessed particles on Old 3DS.
	constexpr int count = sigmaWaveDustCount < 64 ? sigmaWaveDustCount : 64;
	const u32 seed = u32(int(shot.targetVx)) * 73856093u + u32(int(shot.targetVy)) * 19349663u;
	for (int i = 0; i < count; ++i)
	{
		VfxStreamParticle particle;
		if (!vfxSampleStream(stream, sigmaWaveDust[2], count, i, seed, particle))
			continue;
		const float age = particle.age;
		const float offset = shot.vx * std::min(age, elapsed) / sigmaWaveDust[3];
		const float px = std::round(x + sigmaWaveDust[0] + particle.offsetX * sigmaWaveDustMotion[0] - offset);
		const float py = std::round(y + sigmaWaveDust[1] + particle.offsetY * sigmaWaveDustMotion[1] +
		                            0.5f * sigmaWaveDustMotion[2] * age * age);
		if (px < VIEW_X || px >= VIEW_RIGHT || py < VIEW_Y || py >= VIEW_BOTTOM)
			continue;
		const u32 color = sigmaEffectRamp(sigmaWaveDustStops, sigmaWaveDustColors, 3, age / sigmaWaveDust[2]);
		C2D_DrawRectSolid(px, py, 0.141f, 1.0f, 1.0f, color);
	}
}

void drawSwing(const Shot& shot, float ox, float oy)
{
	const int tick = shot.motionTicks % sigmaWaveCycle;
	const float t = tick <= sigmaWaveNarrow ? float(tick) / sigmaWaveNarrow :
	                float(sigmaWaveCycle - tick) / (sigmaWaveCycle - sigmaWaveNarrow);
	const float x = ox + shot.x, y = oy + shot.y;
	drawSwingGradient(sigmaWaveGreen, sigmaWaveGreenStops, sigmaWaveGreenColors, x, y, t, 0.13f);
	drawSwingGradient(sigmaWaveWhite, sigmaWaveWhiteStops, sigmaWaveWhiteColors, x, y, t, 0.14f);
	drawSwingDust(shot, x, y);
}

} // namespace

void spawnBossShot(BossShot kind, float x, float y, float vx, float vy)
{
	constexpr int lives[] = { 90, 180, 180, 90, 45, 45, 360, 70 };
	constexpr int clips[] = {
		VG_FIRE_SHOOT, VG_ICE_SHOOT, SG_AIMED_SHOT, 0, VG_FLASH_DEFAULT, SG_FLASH_DEFAULT, 0, VG_SMOKE_DEFAULT,
	};
	const int index = int(kind);
	Shot shot = {};
	shot.kind = EnemyShotKind(SHOT_BASE + index);
	shot.x = x;
	shot.y = y;
	shot.vx = vx;
	shot.vy = vy;
	shot.targetVx = x;
	shot.targetVy = y;
	shot.life = lives[index];
	shot.anim = { clips[index], 0, 0, false };
	if (kind == BossShot::Aimed || kind == BossShot::Swing || kind == BossShot::SigmaFlash || kind == BossShot::Cape)
		shot.motionTicks = -1;
	if (kind == BossShot::Aimed)
	{
		shot.anim.frame = sigmaAimedStartFrame;
		shot.anim.ticks = int(sigmaSteps[sigmaAtlas.step(shot.anim)].ticks * sigmaAimedStartProgress[0]);
	}
	else if (kind == BossShot::SigmaFlash)
		shot.anim.ticks = int(sigmaSteps[sigmaAtlas.step(shot.anim)].ticks * sigmaFlashStart);
	if (kind < BossShot::Swing)
	{
		enemyShotSpawn(shot);
		return;
	}
	for (Shot& effect : s_effects)
		if (!effect.active)
		{
			effect = shot;
			effect.active = true;
			return;
		}
}

void resetBossShots()
{
	shotTable();
	enemyShotsReset();
	for (Shot& effect : s_effects)
		effect = {};
}

void updateBossShots(float dt)
{
	enemyShotsUpdate(shotTable(), dt);
	for (Shot& effect : s_effects)
		if (effect.active)
		{
			if (--effect.life <= 0 || !enemyNearView(effect.x, effect.y, DEFINITIONS[effect.kind - SHOT_BASE].margin))
				effect.active = false;
			else
				DEFINITIONS[effect.kind - SHOT_BASE].update(effect, dt);
		}
}

void touchBossShots(Player& player)
{
	enemyShotsTouch(shotTable(), &player);
	for (Shot& effect : s_effects)
		if (effect.active && effect.kind == SHOT_SIGMA4_SWING)
			touch(effect, &player);
}

void drawBossShots(float ox, float oy, bool foreground)
{
	if (foreground)
	{
		// Godot draws medium smoke (z=9) over EnemyExplosion (z=8) and below the sword wave (z=10).
		drawBossSmoke(ox, oy);
		bool drawing = false;
		for (const Shot& effect : s_effects)
			if (effect.active && (effect.kind == SHOT_SIGMA4_SWING || effect.kind == SHOT_SIGMA4_SIGMA_FLASH))
			{
				if (!drawing)
				{
					C2D_Flush();
					C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_COLOR);
					drawing = true;
				}
				if (effect.kind == SHOT_SIGMA4_SWING)
					drawSwing(effect, ox, oy);
				else
					drawShot(effect, ox, oy);
			}
		if (drawing)
		{
			C2D_Flush();
			C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
		}
		return;
	}
	const bool lit = lighting::waterLightsActive();
	bool tintActive = false;
	for (int i = 0; i < enemyShotsCapacity(); ++i)
	{
		const Shot& shot = enemyShotAt(i);
		if (!shot.active || shot.kind < SHOT_SIGMA4_FIRE || shot.kind > SHOT_SIGMA4_AIMED ||
		    !enemyNearView(shot.x, shot.y, 12.0f))
			continue;
		const bool aimed = shot.kind == SHOT_SIGMA4_AIMED;
		C2D_ImageTint tint;
		if (lit)
		{
			if (!tintActive)
			{
				lighting::beginWaterScaledTint();
				C2D_SetTintMode(C2D_TintMult);
				tintActive = true;
			}
			const auto beam = lighting::waterBeamColor(shot.x, shot.y - (aimed ? 0.0f : 2.0f), aimed ? 32768 : 2);
			const float gain = ambientGain() + SIGMA4_ENTRY_AMBIENT + (aimed ? sigmaAimedSelf.energy : 0.01f);
			C2D_PlainImageTint(&tint, scaledTint(gain + beam.rgb[0], gain + beam.rgb[1], gain + beam.rgb[2]), 1.0f);
		}
		const auto& atlas = aimed ? sigmaAtlas : velguarderAtlas;
		atlas.draw(shot.anim, ox + shot.x, oy + shot.y, false, 0.0f, lit ? &tint : nullptr);
	}
	if (tintActive)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
	for (const Shot& effect : s_effects)
	{
		if (effect.active && effect.kind != SHOT_SIGMA4_SWING && effect.kind != SHOT_SIGMA4_BOSS_SMOKE &&
		    effect.kind != SHOT_SIGMA4_SIGMA_FLASH)
			drawShot(effect, ox, oy);
	}
}

static void submitEffectLight(const Shot& shot, const SigmaEffectLight& light)
{
	const float energy = SIGMA4_ENTRY_AMBIENT + light.energy;
	const float rgb[] = { light.r * energy, light.g * energy, light.b * energy };
	lighting::addWaterLight(shot.x + light.x, shot.y + light.y, light.rx, light.ry, 0.0f, rgb,
	                        light.mask, sigma4LightSamples[0], SIGMA4_LIGHT_SIZE, SIGMA4_LIGHT_SIZE);
}

void submitBossShots()
{
	if (!lighting::waterLightsActive())
		return;
	for (int i = 0; i < enemyShotsCapacity(); ++i)
	{
		const Shot& shot = enemyShotAt(i);
		if (!shot.active || shot.kind > SHOT_SIGMA4_AIMED || shot.kind < SHOT_SIGMA4_FIRE ||
		    !enemyNearView(shot.x, shot.y, 45.0f))
			continue;
		if (shot.kind == SHOT_SIGMA4_AIMED)
			submitEffectLight(shot, sigmaAimedWorld);
		else
		{
			constexpr float gain = 0.02f + SIGMA4_ENTRY_AMBIENT;
			submitBossLight(shot.x, shot.y, 1.9f, gain, gain, gain, 4);
		}
	}
	for (const Shot& effect : s_effects)
		if (effect.active && effect.kind == SHOT_SIGMA4_SIGMA_FLASH)
		{
			submitEffectLight(effect, sigmaFlashSelf);
			submitEffectLight(effect, sigmaFlashWorld);
		}
}

} // namespace sigma4
