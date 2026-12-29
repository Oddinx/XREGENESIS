#include "enemy_exploding_platform.h"

#include <math.h>

#include "audio.h"
#include "camera.h"
#include "enemy_system.h"
#include "vfx.h"

namespace explodingPlatform {
namespace {

// Timings and shapes from exploding_platform.tscn.
constexpr int EXPLOSION_DAMAGE = 4;
constexpr int DYING_TICKS = 6; // dyingTimer 0.1 s
constexpr SfxId COUNTDOWN_SOUNDS[] = { SFX_BEEP, SFX_SPACE_PLATFORM_BEEP_MID, SFX_SPACE_PLATFORM_BEEP_HIGH };

struct BlastSound
{
	SfxId id;
	float radius, attenuation;
};

// The three players used by enemy_explosion.gd in sound_manager.tscn.
constexpr BlastSound BLAST_SOUNDS[] = {
	{ SFX_ENEMY_EXPLOSION, 442.0f, 0.46651652f },
	{ SFX_SPACE_PLATFORM_EXPLOSION_2, 332.0f, 0.40612617f },
	{ SFX_SPACE_PLATFORM_EXPLOSION_3, 394.0f, 0.51763266f },
};
constexpr unsigned BLAST_SOUND_COUNT = sizeof(BLAST_SOUNDS) / sizeof(*BLAST_SOUNDS);
constexpr float SFX_BUS_GAIN = 0.79f; // Original default SFX bus level of -2 dB.

enum Phase { PHASE_IDLE, PHASE_COUNTDOWN, PHASE_EXPLODED };

unsigned rollBlastSound(u32& blastRng)
{
	blastRng = blastRng * 1664525u + 1013904223u;
	return (blastRng >> 16) % BLAST_SOUND_COUNT;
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
	// beepSFX in sound_manager.tscn. The three pitches are baked into the clips.
	playSound(COUNTDOWN_SOUNDS[e.anim.frame], e.x, e.y, 275.0f, 0.10153162f);
}

void startCountdown(Enemy& e, const Art& art)
{
	if (e.state != PHASE_IDLE)
		return;
	e.state = PHASE_COUNTDOWN;
	animPlay(e.anim, art.countdownClip);
	playCountdownBeep(e);
}

void explode(Enemy& e, const Art& art, u32& blastRng)
{
	e.state = PHASE_EXPLODED;
	e.timer1 = DYING_TICKS;
	art.spawnDebris(e);
	vfxSpawnExplosion(e.x - 10.0f, e.y + 4.0f, false);
	vfxSpawnExplosion(e.x + 10.0f, e.y - 2.0f, false);
	// Godot starts one voice for each explosion instance. A repeated choice
	// restarts the same player at the second position instead of doubling it.
	const unsigned left = rollBlastSound(blastRng), right = rollBlastSound(blastRng);
	if (left != right)
	{
		const auto& sound = BLAST_SOUNDS[left];
		playSound(sound.id, e.x - 10.0f, e.y - 26.0f, sound.radius, sound.attenuation, SFX_BUS_GAIN);
	}
	const auto& sound = BLAST_SOUNDS[right];
	playSound(sound.id, e.x + 10.0f, e.y - 32.0f, sound.radius, sound.attenuation, SFX_BUS_GAIN);
}

} // namespace

void init(Enemy& e, const Art& art)
{
	e.state = PHASE_IDLE;
	e.timer1 = 0;
	animPlay(e.anim, art.idleClip);
	animPlay(e.anim2, art.jetClip);
}

void update(Enemy& e, const Player& player, const Art& art, u32& blastRng)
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
			startCountdown(e, art);
	}
	else if (e.state == PHASE_COUNTDOWN)
	{
		const int previousFrame = e.anim.frame;
		art.advance(e.anim);
		if (e.anim.frame >= static_cast<int>(sizeof(COUNTDOWN_SOUNDS) / sizeof(*COUNTDOWN_SOUNDS)))
		{
			explode(e, art, blastRng);
			return;
		}
		if (e.anim.frame != previousFrame)
			playCountdownBeep(e);
	}

	art.advance(e.anim2);
}

int extraContact(const Enemy& e, const Player& player, int)
{
	if (e.state != PHASE_EXPLODED)
		return 0;
	// Damage/CollisionShape2D: size (42, 40) at (0, -4).
	const collision::Rect blast = { e.x - 21.0f, e.y - 24.0f, e.x + 21.0f, e.y + 16.0f };
	return collision::overlap(collision::playerRect(player), blast) ? EXPLOSION_DAMAGE : 0;
}

bool exploded(const Enemy& e)
{
	return e.state == PHASE_EXPLODED;
}

bool isSolid(const Enemy& e)
{
	return e.active && e.type == ENEMY_EXPLODING_PLATFORM && !exploded(e);
}

collision::Rect solidBox(const Enemy& e)
{
	// CollisionShape2D: size (31, 26) at (-0.5, 2).
	return { e.x - 16.0f, e.y - 11.0f, e.x + 15.0f, e.y + 15.0f };
}

} // namespace explodingPlatform
