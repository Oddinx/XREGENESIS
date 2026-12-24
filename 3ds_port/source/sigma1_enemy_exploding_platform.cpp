/* Sigma 1 ExplodingPlatform (scenes/Objects/exploding_platform.tscn).
 * Publishes active platform solids into sigma1::gimmicks's stage solid array instead of
 * props_world extra slots so Sigma 1's vertical shaft can hold 6+ platforms simultaneously.
 */
#include <math.h>

#include "audio.h"
#include "camera.h"
#include "collision_rect.h"
#include "enemy_system.h"
#include "game_state.h"
#include "sigma1_enemies.h"
#include "sigma1_enemy_internal.h"

namespace sigma1::enemies {
namespace {

constexpr int EXPLOSION_DAMAGE = 4;
constexpr int DYING_TICKS = 6; // dyingTimer 0.1 s
constexpr SfxId COUNTDOWN_SOUNDS[] = {
	SFX_BEEP, SFX_SPACE_PLATFORM_BEEP_MID, SFX_SPACE_PLATFORM_BEEP_HIGH,
};

struct BlastSound
{
	SfxId id;
	float radius, attenuation;
};

constexpr BlastSound BLAST_SOUNDS[] = {
	{ SFX_ENEMY_EXPLOSION, 442.0f, 0.46651652f },
	{ SFX_SPACE_PLATFORM_EXPLOSION_2, 332.0f, 0.40612617f },
	{ SFX_SPACE_PLATFORM_EXPLOSION_3, 394.0f, 0.51763266f },
};
constexpr unsigned BLAST_SOUND_COUNT = sizeof(BLAST_SOUNDS) / sizeof(*BLAST_SOUNDS);
constexpr float SFX_BUS_GAIN = 0.79f;

enum Phase { PHASE_IDLE, PHASE_COUNTDOWN, PHASE_EXPLODED };

u32 s_blastRng = 0x51A1E97Fu;

unsigned rollBlastSound()
{
	s_blastRng = s_blastRng * 1664525u + 1013904223u;
	return (s_blastRng >> 16) % BLAST_SOUND_COUNT;
}

void playSound(SfxId id, float x, float y, float radius, float attenuation, float gain = 1.0f)
{
	const Camera* camera = cameraGet();
	const float dx = x - camera->x, dy = y - camera->y;
	const float distanceSquared = dx * dx + dy * dy;
	if (distanceSquared < radius * radius)
		audioPlaySfxAtVolume(id, gain * powf(1.0f - sqrtf(distanceSquared) / radius, attenuation));
}

void playCountdownBeep(const Enemy& e)
{
	playSound(COUNTDOWN_SOUNDS[e.anim.frame], e.x, e.y, 275.0f, 0.10153162f);
}

void startCountdown(Enemy& e)
{
	if (e.state != PHASE_IDLE)
		return;
	e.state = PHASE_COUNTDOWN;
	animPlay(e.anim, EXPLODING_PLATFORM_COUNTDOWN);
	playCountdownBeep(e);
}

void explode(Enemy& e)
{
	e.state = PHASE_EXPLODED;
	e.timer1 = DYING_TICKS;
	enemySpawnDebrisParts(e.x, e.y, explodingPlatformDebris, DEBRIS_SIGMA1_ENEMIES);
	vfxSpawnExplosion(e.x - 10.0f, e.y + 4.0f, false);
	vfxSpawnExplosion(e.x + 10.0f, e.y - 2.0f, false);
	const unsigned left = rollBlastSound(), right = rollBlastSound();
	if (left != right)
	{
		const auto& sound = BLAST_SOUNDS[left];
		playSound(sound.id, e.x - 10.0f, e.y - 26.0f, sound.radius, sound.attenuation, SFX_BUS_GAIN);
	}
	const auto& sound = BLAST_SOUNDS[right];
	playSound(sound.id, e.x + 10.0f, e.y - 32.0f, sound.radius, sound.attenuation, SFX_BUS_GAIN);
}

void init(Enemy& e, const Player&)
{
	e.state = PHASE_IDLE;
	e.timer1 = 0;
	animPlay(e.anim, EXPLODING_PLATFORM_DEFAULT);
	animPlay(e.anim2, EXPLODING_PLATFORM_JET);
}

void update(Enemy& e, const Player& player, float)
{
	if (e.state == PHASE_EXPLODED)
	{
		if (--e.timer1 <= 0)
			enemyRetire(e);
		return;
	}

	if (e.state == PHASE_IDLE)
	{
		// Area2D: size (35, 37) at (-0.5, 0.5).
		const collision::Rect trigger = { e.x - 18.0f, e.y - 18.0f, e.x + 17.0f, e.y + 19.0f };
		if (player.hp > 0 && collision::overlap(collision::playerRect(player), trigger))
			startCountdown(e);
	}
	else if (e.state == PHASE_COUNTDOWN)
	{
		const int previousFrame = e.anim.frame;
		advance(e.anim);
		if (e.anim.frame >= static_cast<int>(sizeof(COUNTDOWN_SOUNDS) / sizeof(*COUNTDOWN_SOUNDS)))
		{
			explode(e);
			return;
		}
		if (e.anim.frame != previousFrame)
			playCountdownBeep(e);
	}

	advance(e.anim2);
}

int extraContact(const Enemy& e, const Player& player, int)
{
	if (e.state != PHASE_EXPLODED)
		return 0;
	// Damage/CollisionShape2D: size (42, 40) at (0, -4).
	const collision::Rect blast = { e.x - 21.0f, e.y - 24.0f, e.x + 21.0f, e.y + 16.0f };
	return collision::overlap(collision::playerRect(player), blast) ? EXPLOSION_DAMAGE : 0;
}

void drawPlatform(const Enemy& e, const EnemyDrawCtx& ctx)
{
	if (e.state == PHASE_EXPLODED)
		return;
	drawClip(e.anim2, ctx.x, ctx.y + 25.0f, false, ctx.tint);
	if (gameState.lightsEnabled && !ctx.tint)
	{
		const int rect = e.anim.id == EXPLODING_PLATFORM_COUNTDOWN
			? explodingPlatformCountdownLitRects[e.anim.frame]
			: explodingPlatformDefaultLitRects[0];
		drawRect(rect, ctx.x, ctx.y, false, nullptr);
	}
	else
		drawClip(e.anim, ctx.x, ctx.y, false, ctx.tint);
}

} // namespace

void appendPlatformSolids(collision::Rect* out, int& count, int capacity, const collision::Rect& vicinity)
{
	if (!isBound())
		return;
	for (const Enemy& e : enemyPool)
	{
		if (!e.active || e.type != ENEMY_EXPLODING_PLATFORM || e.state == PHASE_EXPLODED)
			continue;
		// CollisionShape2D: size (31, 26) at (-0.5, 2).
		const collision::Rect box = { e.x - 16.0f, e.y - 11.0f, e.x + 15.0f, e.y + 15.0f };
		if (collision::overlap(box, vicinity) && count < capacity)
			out[count++] = box;
	}
}

const EnemyDef EXPLODING_PLATFORM_DEF = {
	.hp = 1,
	.contactDamage = 0,
	.init = init,
	.update = update,
	.hurtBox = hiddenBox,
	.extraContact = extraContact,
	.debris = [](const Enemy&) {},
	.draw = drawPlatform,
	.drawMargin = 48.0f,
	.fixedFacing = true,
	.noDrop = true,
};

} // namespace sigma1::enemies
