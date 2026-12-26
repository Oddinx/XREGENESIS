#include "sigma4_boss_sprite.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "boss_hit_fx.h"
#include "camera.h"
#include "game_state.h"
#include "lighting.h"
#include "sigma4_internal.h"
#include "sigma4_lights.h"
#include "stage.h"
#include "tex_loader.h"
#include "props.h"

namespace sigma4 {

bool BossAtlas::load(const char* path, const BossRect* rects, unsigned count)
{
	if (!texLoad(path, tex, TextureMemory::Ram))
		return false;
	for (unsigned i = 0; i < count; ++i)
	{
		const BossRect& r = rects[i];
		sub[i] = { u16(r.w), u16(r.h), float(r.x) / tex.width, 1.0f - float(r.y) / tex.height,
		           float(r.x + r.w) / tex.width, 1.0f - float(r.y + r.h) / tex.height };
	}
	return true;
}

void BossAtlas::release()
{
	if (tex.data)
		C3D_TexDelete(&tex);
	tex = {};
}

void BossAtlas::draw(const SpriteAnim& anim, float x, float y, bool flip, float angle,
                     const C2D_ImageTint* tint, const int* alt, float depth) const
{
	const int index = step(anim);
	const BossStep& frame = steps[index];
	const int rect = alt ? alt[index] : frame.rect;
	if (rect < 0)
		return;
	const BossPose& pose = poses[anim.id];
	const float sign = (flip != pose.flip) ? -1.0f : 1.0f;
	const float dx = pose.x + (pose.offsetX + sign * frame.centerX2 * 0.5f) * pose.scale;
	const float dy = pose.y + (pose.offsetY + frame.centerY2 * 0.5f) * pose.scale;
	const float cs = std::cos(angle), sn = std::sin(angle);
	const C2D_Image sprite = image(rect);
	const float w = sprite.subtex->width * pose.scale, h = sprite.subtex->height * pose.scale;
	// Citro2D mirrors the UVs for a negative width, but the pivot is measured
	// against the positive quad width. A signed pivot shifts a mirrored cel by w.
	const C2D_DrawParams params = {
		{ std::round(x) + dx * cs - dy * sn, std::round(y) + dx * sn + dy * cs, sign * w, h },
		{ w * 0.5f, h * 0.5f },
		depth, angle,
	};
	C2D_DrawImage(sprite, &params, tint);
}

bool bossMove(BossBody& body, float dt, float halfW, float top, float feet)
{
	const float dx = body.vx * dt, dy = body.vy * dt;
	const auto blocked = [&](float x, float y) {
		return worldBoxSolid(x - halfW, y + top, x + halfW, y + feet - 0.01f);
	};
	const bool hitWall = dx != 0.0f && blocked(body.x + dx, body.y);
	if (!hitWall)
		body.x += dx;
	else
	{
		const float step = dx > 0.0f ? 1.0f : -1.0f;
		for (float distance = 1.0f; distance < std::fabs(dx); distance += 1.0f)
		{
			if (blocked(body.x + step, body.y))
				break;
			body.x += step;
		}
	}
	body.grounded = false;
	if (dy != 0.0f && blocked(body.x, body.y + dy))
	{
		const float step = dy > 0.0f ? 1.0f : -1.0f;
		for (float distance = 1.0f; distance < std::fabs(dy); distance += 1.0f)
		{
			if (blocked(body.x, body.y + step))
				break;
			body.y += step;
		}
		body.grounded = dy > 0.0f;
		body.vy = 0.0f;
	}
	else
		body.y += dy;
	if (body.vy == 0.0f && !body.grounded)
		body.grounded = worldBoxSolid(body.x - halfW, body.y + feet, body.x + halfW, body.y + feet + 1.0f);
	return hitWall;
}

bool bossWall(const BossBody& body, int dir, int distance, int offsetY)
{
	const int x = int(std::floor(body.x));
	const int y = int(std::floor(body.y)) + offsetY;
	const int end = x + dir * distance;
	// A Godot RayCast2D samples one row. A fractional-height box also hit the next row.
	return worldBoxSolid(std::min(x, end), y, std::max(x, end) + 1, y + 1);
}

bool bossAttachWall(BossBody& body, int dir, int reach, float halfW, float top, float feet)
{
	if (!bossWall(body, dir, reach))
		return false;
	const int origin = int(std::floor(body.x));
	const int y = int(std::floor(body.y));
	for (int distance = 1; distance <= reach; ++distance)
	{
		const int pixel = origin + dir * distance;
		if (!worldSolidPixel(pixel, y))
			continue;
		const float face = float(pixel + (dir < 0));
		const float x = face - dir * halfW;
		if (std::abs(x - body.x) > reach - halfW + 1.0f ||
		    worldBoxSolid(x - halfW, body.y + top, x + halfW, body.y + feet - 0.01f))
			return false;
		body.x = x;
		return true;
	}
	return false;
}

void submitBossLight(float x, float y, float scale, float red, float green, float blue, unsigned mask)
{
	// Godot's roundGradient.png is 64x64. Sigma 4 already exports its sampled profile.
	const float radius = 32.0f * scale;
	const float rgb[] = { red, green, blue };
	lighting::addWaterLight(x, y, radius, radius, 0.0f, rgb, mask,
	                        sigma4LightSamples[0], SIGMA4_LIGHT_SIZE, SIGMA4_LIGHT_SIZE);
}

int bossPick(int count)
{
	static uint32_t rng = 0x7974ac1bu;
	rng ^= rng << 13;
	rng ^= rng >> 17;
	rng ^= rng << 5;
	return rng % count;
}

float bossRandom(float low, float high)
{
	return low + (high - low) * (bossPick(65536) / 65535.0f);
}

float sigmaExplosionGain(int variant, float distance)
{
	// EnemyExplosion uses the three AudioStreamPlayer2D nodes in sound_manager.tscn.
	constexpr float range[] = { 442.0f, 332.0f, 394.0f };
	constexpr float falloff[] = { 0.46651652f, 0.40612617f, 0.51763266f };
	const float rangeFraction = distance / range[variant];
	constexpr float sfxBusGain = 0.79432823f; // GameManager defaults to -2 dB.
	return rangeFraction < 1.0f ? sfxBusGain * std::pow(1.0f - rangeFraction, falloff[variant]) : 0.0f;
}

float sigmaExplosionGain(int variant, float x, float y)
{
	const Camera& listener = *cameraGet();
	return sigmaExplosionGain(variant, std::hypot(x - listener.x, y - listener.y));
}

void playSigmaExplosionSound(int variant, float gain)
{
	constexpr SfxId sounds[] = { SFX_SIGMA_DEATH_EXPLOSION, SFX_SPACE_PLATFORM_EXPLOSION_2, SFX_SPACE_PLATFORM_EXPLOSION_3 };
	audioRestartExplosionSfx(sounds[variant], gain);
}

bool bossHurtPlayer(Player& player, float x, float y, float halfW, float halfH, int damage)
{
	if (!enemyOverlapsPlayer({ x, y, halfW, halfH }, player))
		return false;
	playerDamage(&player, damage, x);
	return true;
}

int bossShotDamage(const PlayerShot& shot, WeaponId weakness)
{
	if (shot.kind == SHOT_NONE)
		return shot.damage;
	if (shot.kind == SHOT_HADOUKEN)
		return 64;
	if (shot.weapon == WEAPON_BUSTER)
	{
		switch (shot.kind)
		{
			case SHOT_CHARGE1: return 3;
			case SHOT_CHARGE2: return gameState.upgradesUnlocked & UPGRADE_BUSTER ? 5 : 4;
			case SHOT_CHARGE_BEAM: return 5;
			default: return shot.damage > 2 ? 3 : 2;
		}
	}
	bool charged = shot.pierces;
	switch (shot.kind)
	{
		case SHOT_FIRE_CHARGED: case SHOT_SNOW_CHARGED: case SHOT_AIR_CHARGED:
		case SHOT_SWAMP_SHIELD: case SHOT_TRAIN_CHARGED: case SHOT_DESERT_CHARGED:
		case SHOT_WATER_CHARGED: case SHOT_SPACE_SHIELD:
			charged = true;
			break;
		default: break;
	}
	return shot.weapon == weakness ? (charged ? 8 : 6) : (charged ? 3 : 2);
}

void drawBossBody(const BossAtlas& atlas, const SpriteAnim& anim, const BossBody& body, float ox, float oy,
                  bool flip, float angle, float selfEnergy, int invuln, int duration, bool weak, const int* alt, float depth)
{
	if (!enemyNearView(body.x, body.y, 85.0f))
		return;
	C2D_ImageTint tint;
	constexpr u32 HIT_COLOR = 0xffff7d78;
	const C2D_ImageTint* shade = bossHitTint(tint, invuln, duration, HIT_COLOR, weak);
	const bool flash = shade && tint.corners[0].blend > 0.0f;
	const bool lit = gameState.lightsEnabled && !flash;
	if (lit)
	{
		const auto color = lighting::waterBeamColor(body.x, body.y, 2);
		const float gain = ambientGain() + selfEnergy;
		const u32 rgb = scaledTint(gain + color.rgb[0], gain + color.rgb[1], gain + color.rgb[2]);
		const u32 opacity = shade ? tint.corners[0].color & 0xff000000u : 0xff000000u;
		C2D_PlainImageTint(&tint, (rgb & 0x00ffffffu) | opacity, 1.0f);
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
		shade = &tint;
	}
	atlas.draw(anim, ox + body.x, oy + body.y, flip, angle, shade, alt, depth);
	if (lit)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

void drawBossPart(const BossAtlas& atlas, int rect, float x, float y, float depth)
{
	const C2D_Image image = atlas.image(rect);
	C2D_DrawImageAt(image, std::round(x - image.subtex->width * 0.5f),
	                std::round(y - image.subtex->height * 0.5f), depth);
}

} // namespace sigma4

