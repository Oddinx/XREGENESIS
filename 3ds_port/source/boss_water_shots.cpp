#include "boss_water_internal.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "camera.h"
#include "enemy_system.h"
#include "props.h"
#include "water_progression.h"

namespace water::boss {
namespace {

constexpr int ORB_LIFE = 300;
constexpr int BOLT_LIFE = 180;
constexpr int BUBBLE_LIFE = 240;
constexpr int ROCK_LIFE = 300;
constexpr int ROCK_COLLISION_DELAY = 42;
constexpr int ROCK_CRACK_TICKS = 13; // The 0.203 s sample rounded up at 60 Hz.
constexpr int FLASH_LIFE = 14;
constexpr float ORB_SPEED = 300.0f;
constexpr float BOLT_SPEED = 440.0f;
constexpr float MAX_AIM = 0.7853981634f;
constexpr u32 FLASH_COLOR = C2D_Color32(233, 143, 203, 255);

// SoundManager's -2 dB SFX bus and the average of Godot's two linear pan gains.
constexpr float GODOT_MONO_BUS_GAIN = 0.5f * 0.79432823f;
// The authored node volumes divided by the gains already assigned to the PCM.
constexpr float MINUS_5_DB_SCALE = GODOT_MONO_BUS_GAIN * (0.56234133f / 0.56f);
constexpr float MINUS_4_DB_SCALE = GODOT_MONO_BUS_GAIN * (0.63095734f / 0.63f);
constexpr float MINUS_7_DB_SCALE = GODOT_MONO_BUS_GAIN * (0.44668359f / 0.45f);
constexpr float BOSS_CUE_BOOST = 1.2589254f; // +2 dB on Hydrolotl's attacks and movement.
constexpr float STOMP_BOOST = 1.1220185f; // +1 dB on top of the shared boost.
struct PositionalSound { float scale, range, attenuation; };
constexpr PositionalSound DASH_SOUND = { MINUS_5_DB_SCALE * BOSS_CUE_BOOST, 300.0f, 0.25f };
constexpr PositionalSound SLAM_SOUND = { MINUS_4_DB_SCALE * BOSS_CUE_BOOST, 300.0f, 0.25f };
constexpr PositionalSound SHOT_SOUND = { MINUS_7_DB_SCALE * BOSS_CUE_BOOST, 300.0f, 0.36602142f };
constexpr PositionalSound STOMP_SOUND = { MINUS_5_DB_SCALE * BOSS_CUE_BOOST * STOMP_BOOST, 800.0f, 3.24901f };
constexpr PositionalSound ROCK_SOUND = { MINUS_4_DB_SCALE, 400.0f, 0.10153162f };

float s_rockImpactGain;
int s_rockCrackTicks;

// water_boss_shot.gd's 47 spawnTypes as fractions of SPEED, including the
// diagonal corners and the asymmetric upward angle at index 23.
struct Velocity { float x, y; };
constexpr float A = 1.0f / 6.0f, B = 1.0f / 3.0f, C = 1.0f / 2.0f;
constexpr float D = 1.0f / 1.5f, E = 1.0f / 1.2f;
constexpr Velocity ORB_DIRECTIONS[] = {
	{1, 0}, {1, A}, {1, B}, {1, C}, {1, D}, {1, E}, {1, 1},
	{E, 1}, {D, 1}, {C, 1}, {B, 1}, {A, 1}, {0, 1},
	{-A, 1}, {-B, 1}, {-C, 1}, {-D, 1}, {-E, 1}, {-1, 1},
	{-1, E}, {-1, D}, {-1, C}, {-1, B},
	{-1, -A}, {-1, -B}, {-1, -C}, {-1, -D}, {-1, -E}, {-1, -1},
	{-E, -1}, {-D, -1}, {-C, -1}, {-B, -1}, {-A, -1}, {0, -1},
	{A, -1}, {B, -1}, {C, -1}, {D, -1}, {E, -1}, {1, -1},
	{1, -E}, {1, -D}, {1, -C}, {1, -B}, {1, -A}, {1, 0},
};
static_assert(sizeof(ORB_DIRECTIONS) / sizeof(*ORB_DIRECTIONS) == VOLLEY_PAIRS, "Hydrolotl's sweep angles");

float soundGain(const PositionalSound& sound, float x, float y)
{
	const Camera& listener = *cameraGet();
	const float dx = x - listener.x, dy = y - listener.y;
	const float distanceSquared = dx * dx + dy * dy;
	if (distanceSquared >= sound.range * sound.range)
		return 0.0f;
	return sound.scale * std::pow(1.0f - std::sqrt(distanceSquared) / sound.range, sound.attenuation);
}

Shot projectile(EnemyShotKind kind, WaterBossClip clip, float x, float y, int life)
{
	Shot shot{};
	shot.kind = kind;
	shot.x = x;
	shot.y = y;
	shot.life = life;
	shot.anim = { clip, 0, 0 };
	return shot;
}

void impact(Shot& shot, WaterBossClip clip)
{
	shot.hit = true;
	shot.vx = shot.vy = 0.0f;
	animPlay(shot.anim, clip);
}

bool hitsWorld(const WaterBossBox& box, float x, float y)
{
	const auto r = bounds(box, x, y);
	return worldBoxSolid(r.left, r.top, r.right, r.bottom);
}

bool overlaps(const Shot& shot, const Player& player, const WaterBossBox& box)
{
	return !shot.hit && player.hp > 0 && collision::playerBodyOverlaps(player, bounds(box, shot.x, shot.y));
}

void updateOrb(Shot& shot, float dt)
{
	if (shot.hit)
	{
		advance(shot.anim);
		shot.active = shot.anim.frame < 2;
		return;
	}
	shot.vx += (shot.targetVx - shot.vx) * 0.8f;
	shot.vy += (shot.targetVy - shot.vy) * 0.8f;
	const float dx = shot.vx * dt, dy = shot.vy * dt;
	// Test intermediate positions so a fast diagonal orb cannot skip a thin surface.
	if (hitsWorld(WB_SHOT_BODY, shot.x + dx * 0.5f, shot.y + dy * 0.5f) ||
	    hitsWorld(WB_SHOT_BODY, shot.x + dx, shot.y + dy))
		impact(shot, WB_SHOT_HIT);
	else
	{
		shot.x += dx;
		shot.y += dy;
		advance(shot.anim);
	}
}

void touchOrb(Shot& shot, Player* player)
{
	if (overlaps(shot, *player, WB_SHOT_HURT))
	{
		playerDamage(player, 3, shot.x); // Damage._player_damage floors the raw 2 at 3.
		impact(shot, WB_SHOT_HIT);
	}
}

void drawOrb(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	drawFrame(shot.anim, shot.hit ? WB_SHOT_HIT_POSE : WB_SHOT_POSE, shot.x + ox, shot.y + oy);
}

void updateBolt(Shot& shot, float dt)
{
	if (shot.hit)
	{
		advance(shot.anim);
		shot.active = shot.anim.frame < 2;
		return;
	}
	shot.vx += (shot.targetVx - shot.vx) * dt * 1.5f;
	shot.vy += (shot.targetVy - shot.vy) * dt * 1.5f;
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
	if (hitsWorld(WB_BOLT_HURT, shot.x, shot.y))
		impact(shot, WB_BOLT_HIT);
	else
		advance(shot.anim);
}

void touchBolt(Shot& shot, Player* player)
{
	if (overlaps(shot, *player, WB_BOLT_HURT))
	{
		playerDamage(player, 6, shot.x);
		impact(shot, WB_BOLT_HIT);
	}
}

void drawBolt(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	drawFrame(shot.anim, shot.hit ? WB_BOLT_HIT_POSE : WB_BOLT_POSE, shot.x + ox, shot.y + oy);
}

void updateBubble(Shot& shot, float dt)
{
	shot.y += shot.vy * dt;
	advance(shot.anim);
}

void drawBubble(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, 197.0f / 255.0f); // big_bubbles.tscn's modulate.
	drawFrame(shot.anim, WB_BUBBLE_POSE, shot.x + ox, shot.y + oy, false, &tint);
}

void rockFragments(float x, float y)
{
	if (!enemyNearView(x, y, 110.0f))
		return;
	constexpr int directions[] = { -1, 1, -1, 1 };
	for (int direction : directions)
		vfxSpawnDebris(WB_ROCK_CHIP_RECT, x, y, direction, DEBRIS_WATER_BOSS);
}

void breakRock(Shot& shot)
{
	rockFragments(shot.x, shot.y);
	s_rockImpactGain = std::max(s_rockImpactGain, soundGain(ROCK_SOUND, shot.x, shot.y));
	shot.active = false;
}

void updateRock(Shot& shot, float dt)
{
	shot.y += shot.vy * dt;
	if (shot.life <= ROCK_LIFE - ROCK_COLLISION_DELAY && hitsWorld(WB_ROCK_HURT, shot.x, shot.y))
		breakRock(shot);
}

void touchRock(Shot& shot, Player* player)
{
	if (overlaps(shot, *player, WB_ROCK_HURT))
	{
		playerDamage(player, 3, shot.x);
		breakRock(shot);
	}
}

void drawRock(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	if (!enemyNearView(shot.x, shot.y, 16.0f))
		return;
	const C2D_Image sprite = image(shot.motionTicks);
	C2D_DrawImageAt(sprite, std::round(shot.x + ox - sprite.subtex->width * 0.5f),
	               std::round(shot.y + oy - sprite.subtex->height * 0.5f), 0.0f);
}

void updateFlash(Shot& shot, float)
{
	advance(shot.anim);
	shot.active = shot.anim.frame < 6;
}

void drawFlash(const Shot& shot, float ox, float oy)
{
	const bool slam = shot.anim.id == WB_SLAM_FLASH;
	C2D_ImageTint tint;
	if (slam)
		C2D_PlainImageTint(&tint, FLASH_COLOR, 0.65f);
	// The small muzzle flash saturates to white under Godot's SelfLight.
	drawFrame(shot.anim, slam ? WB_SLAM_FLASH_POSE : WB_SHOT_FLASH_POSE,
	          shot.x + ox, shot.y + oy, false, slam ? &tint : nullptr);
}

constexpr ShotDef SHOTS[] = {
	{ 400, updateOrb, touchOrb, drawOrb, nullptr },
	{ 400, updateBolt, touchBolt, drawBolt, nullptr },
	{ 950, updateBubble, nullptr, drawBubble, nullptr },
	{ 500, updateRock, touchRock, drawRock, nullptr },
	{ 100, updateFlash, nullptr, nullptr, nullptr },
};
static_assert(sizeof(SHOTS) / sizeof(*SHOTS) == SHOT_WATER_BOSS_FLASH - SHOT_WATER_BOSS_ORB + 1,
              "Water boss shot definitions must match the enum range");

void spawnOrb(float x, float y, int direction, int index)
{
	Shot shot = projectile(SHOT_WATER_BOSS_ORB, WB_SHOT, x, y, ORB_LIFE);
	const Velocity velocity = ORB_DIRECTIONS[index];
	shot.targetVx = direction * velocity.x * ORB_SPEED;
	shot.targetVy = velocity.y * ORB_SPEED;
	enemyShotSpawn(shot);
}

void spawnFlash(WaterBossClip clip, float x, float y)
{
	enemyShotSpawn(projectile(SHOT_WATER_BOSS_FLASH, clip, x, y, FLASH_LIFE));
}

void spawnBubble(float x, float y)
{
	Shot shot = projectile(SHOT_WATER_BOSS_BUBBLE, WB_BUBBLE, x, y, BUBBLE_LIFE);
	shot.vy = -150.0f - randomBelow(91);
	enemyShotSpawn(shot);
}

void spawnRock(float x, float y)
{
	constexpr int arts[] = { WB_ROCK1_RECT, WB_ROCK2_RECT, WB_ROCK3_RECT, WB_ROCK4_RECT };
	Shot shot = projectile(SHOT_WATER_BOSS_ROCK, WB_SHOT, x, y, ROCK_LIFE);
	shot.vy = 160.0f + randomBelow(46);
	shot.motionTicks = arts[randomBelow(4)];
	enemyShotSpawn(shot);
}

} // namespace

void playDashSound()
{
	audioPlaySfxAtVolume(SFX_WATER_BOSS_DASH, soundGain(DASH_SOUND, boss.x, boss.y));
}

void playRockImpact()
{
	if (s_rockCrackTicks)
		--s_rockCrackTicks;
	// Godot shares one crackingSFX playback. Keep one impact voice and favor the nearest rock.
	if (s_rockImpactGain > 0.0f && !s_rockCrackTicks)
	{
		audioPlaySfxAtVolume(SFX_WATER_EARTH_CRACK, s_rockImpactGain);
		s_rockCrackTicks = ROCK_CRACK_TICKS;
	}
	s_rockImpactGain = 0.0f;
}

void traceRocks(BusterSweep& sweep)
{
	if (boss.phase != Phase::Fight)
		return;
	for (int i = 0; i < MAX_WATER_ENEMY_SHOTS; ++i)
	{
		const Shot& shot = enemyShotAt(i);
		if (shot.active && shot.kind == SHOT_WATER_BOSS_ROCK)
		{
			const auto r = bounds(WB_ROCK_HURT, shot.x, shot.y);
			sweep.test(r.left, r.top, r.right, r.bottom, BUSTER_WATER_BOSS_ROCK, i, false);
		}
	}
}

void hitRock(int index)
{
	Shot& shot = enemyShotAt(index);
	if (shot.active && shot.kind == SHOT_WATER_BOSS_ROCK)
		breakRock(shot);
}

void drawFlashes(float ox, float oy)
{
	if (boss.phase != Phase::Fight)
		return;
	for (int i = 0; i < MAX_WATER_ENEMY_SHOTS; ++i)
	{
		const Shot& shot = enemyShotAt(i);
		if (shot.active && shot.kind == SHOT_WATER_BOSS_FLASH)
			drawFlash(shot, ox, oy);
	}
}

void bindShots()
{
	const StageEnemySet* stage = enemySystemSet();
	enemyShotsBindExtra(SHOT_WATER_BOSS_ORB, SHOTS, sizeof(SHOTS) / sizeof(*SHOTS), stage ? stage->shots : nullptr);
}

void clearShots(bool shatterRocks)
{
	for (int i = 0; i < MAX_WATER_ENEMY_SHOTS; ++i)
	{
		Shot& shot = enemyShotAt(i);
		if (shatterRocks && shot.active && shot.kind == SHOT_WATER_BOSS_ROCK)
			breakRock(shot);
		else if (shot.kind >= SHOT_WATER_BOSS_ORB && shot.kind <= SHOT_WATER_BOSS_FLASH)
			shot.active = false;
	}
	if (!shatterRocks)
	{
		s_rockImpactGain = 0.0f;
		s_rockCrackTicks = 0;
	}
}

void spawnVolley(int index)
{
	const float x = boss.x + 8.0f * boss.direction;
	const float y = boss.y - 20.0f;
	spawnOrb(x + 3.0f, y, boss.direction, index);
	spawnOrb(x, y, -boss.direction, VOLLEY_PAIRS - 1 - index);
	spawnFlash(WB_SHOT_FLASH, x + 3.0f, y);
	// Godot restarts waterSound1 on each pair. Only the last pair plays the whole sample.
	const SfxId sound = index == VOLLEY_PAIRS - 1 ? SFX_WATER_BOSS_SHOT : SFX_WATER_BOSS_VOLLEY;
	audioPlaySfxAtVolume(sound, soundGain(SHOT_SOUND, x, y));
	if (enemyNearView(x, y, 20.0f))
		cameraShake(1.0f);
}

void spawnStandingShot(const Player& player)
{
	const float x = boss.x + 8.0f * boss.direction, y = boss.y - 21.0f;
	const float dx = player.x - WATER_PLAYER_ORIGIN_X + 15.0f - x;
	const float dy = player.y - 20.0f - y;
	const float angle = std::max(-MAX_AIM, std::min(MAX_AIM, std::atan2(dy, std::fabs(dx))));
	Shot shot = projectile(SHOT_WATER_BOSS_BOLT, WB_BOLT, x, y, BOLT_LIFE);
	shot.targetVx = std::cos(angle) * BOLT_SPEED * boss.direction;
	shot.targetVy = std::sin(angle) * BOLT_SPEED;
	shot.anim.frame = 1;
	enemyShotSpawn(shot);
	spawnFlash(WB_SHOT_FLASH, x, y);
	audioPlaySfxAtVolume(SFX_WATER_BOSS_SHOT, soundGain(SHOT_SOUND, x, y));
}

void spawnStomp(bool rocks, bool lastBeat)
{
	cameraShake(6.0f);
	// Godot restarts the same voice at frames 8 and 13. The first two clips end at the next beat.
	const SfxId sound = lastBeat ? SFX_HEAVY_MACHINE : SFX_WATER_BOSS_STOMP_SHORT;
	audioPlaySfxAtVolume(sound, soundGain(STOMP_SOUND, boss.x, boss.y));
	spawnBubble(boss.x, boss.y);
	constexpr Velocity bubbles[] = {{250, 180}, {-50, 200}, {75, 150}, {180, 50}, {20, 25}};
	for (const auto& offset : bubbles)
		spawnBubble(boss.arena.spawnX + offset.x, boss.arena.spawnY + offset.y);

	constexpr Velocity smallBubbles[] = {{15, 0}, {19, -5}, {11, 3}};
	for (const auto& offset : smallBubbles)
		vfxSpawnParticle(boss.x + boss.direction * offset.x, boss.y + offset.y, 0.0f, -60.0f, 0.0f,
		                 1.0f, 0, 0, VfxParticleStyle::WaterBubble, { 0.55f, 1.0f });
	if (rocks)
		for (int i = 0; i < 6; ++i)
		{
			const float y = boss.arena.spawnY - 290.0f - i * 14.0f;
			spawnRock(boss.arena.spawnX - 115.0f + randomBelow(93), y);
			spawnRock(boss.arena.spawnX + 215.0f + randomBelow(82), y);
			spawnRock(boss.arena.spawnX + 28.0f + randomBelow(123), y);
		}
}

void spawnSlam()
{
	audioPlaySfxAtVolume(SFX_WATER_BOSS_SLAM, soundGain(SLAM_SOUND, boss.x, boss.y));
	const float x = boss.x + WB_SLAM_FX_POSE.x * boss.direction;
	const float y = boss.y + WB_SLAM_POSE.y + WB_SLAM_FX_POSE.y;
	spawnFlash(WB_SLAM_FLASH, x, y);
	// Authored fragments from _create_rock_debris(), using the shared BrokenPart motion.
	struct RockPart { int rect, offsetX, offsetY, direction; };
	constexpr RockPart parts[] = {
		{ WB_ROCK1_RECT, 0, 0, -1 }, { WB_ROCK2_RECT, 0, 0, 1 }, { WB_ROCK3_RECT, 0, 0, -1 },
		{ WB_ROCK4_RECT, 0, 0, 1 }, { WB_ROCK4_RECT, 0, 0, 1 },
		{ WB_ROCK4_RECT, 0, 0, -1 }, { WB_ROCK4_RECT, 0, 0, -1 },
	};
	enemySpawnDebrisParts(x, y, parts, DEBRIS_WATER_BOSS);
}

} // namespace water::boss
