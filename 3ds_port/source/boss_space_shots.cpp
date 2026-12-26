#include "boss_space_internal.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "camera.h"
#include "enemy_system.h"
#include "props.h"

namespace space::boss {
namespace {

constexpr float PI_F = 3.14159265f;
constexpr float DEG_TO_RAD = PI_F / 180.0f;

constexpr int LASER_LIFE = 150;       // 2.5 s
constexpr int BALL_LIFE = 138;        // 2.3 s
constexpr int FLASH_LIFE = 16;        // 7 frames @ 42 fps
constexpr int SPAWN_ELECT_LIFE = 40;  // 24 frames @ 42 fps
constexpr int ELECT_FREE_TICKS = 90;  // freeTimer: 1.5 s
constexpr int ELECT_HIT_TICKS = 2;    // damageTimer: 0.03 s
constexpr int ELECT_HP = 4;
constexpr int ELECT_CORE_DAMAGE = 5;
constexpr int ELECT_BEAM_DAMAGE = 6;

constexpr float LASER_SPEED = 360.0f;
constexpr float BALL_SPEED = 300.0f;
constexpr float AIR_BALL_Y_SPEED = 290.0f;
constexpr float ELECT_MAX_SPIN = 5.0f;
constexpr float ELECT_SPIN_ACCEL = 2.0f;

constexpr u32 FLASH_TINT_COLOR = C2D_Color32(0, 152, 80, 188); // #009850bc
constexpr u32 LASER_PARTICLE_START = C2D_Color32(69, 188, 0, 220);
constexpr u32 LASER_PARTICLE_END = C2D_Color32(0, 122, 26, 0);
constexpr u32 BALL_PARTICLE_START = C2D_Color32(187, 120, 255, 220);
constexpr u32 BALL_PARTICLE_END = C2D_Color32(0, 122, 26, 0);

constexpr SfxId LASER_SOUNDS[] = {
	SFX_SPACE_BOSS_SHOT_1, SFX_SPACE_BOSS_SHOT_2, SFX_SPACE_BOSS_SHOT_3,
	SFX_SPACE_BOSS_SHOT_4, SFX_SPACE_BOSS_SHOT_5, SFX_SPACE_BOSS_SHOT_6,
	SFX_SPACE_BOSS_SHOT_7,
};

Shot makeShot(EnemyShotKind kind, SpaceBossClip clip, float x, float y, int life)
{
	Shot s{};
	s.kind = kind;
	s.x = x;
	s.y = y;
	s.life = life;
	s.anim = { clip, 0, 0 };
	return s;
}

void triggerHit(Shot& shot, SpaceBossClip hitClip)
{
	shot.hit = true;
	shot.vx = shot.vy = 0.0f;
	animPlay(shot.anim, hitClip);
}

void spawnShotFlash(float x, float y)
{
	enemyShotSpawn(makeShot(SHOT_SPACE_BOSS_FLASH, SB_SHOT_FLASH, x, y, FLASH_LIFE));
}

bool pointSolid(float x, float y)
{
	return x <= boss.arena.wallLeft || x >= boss.arena.wallRight ||
	       y >= boss.arena.floorY || y <= boss.arena.ceilingY ||
	       worldSolidPixel((int)std::floor(x), (int)std::floor(y));
}

bool raySolid(float x0, float y0, float x1, float y1)
{
	constexpr int STEPS = 3;
	for (int i = 1; i <= STEPS; ++i)
	{
		const float t = float(i) / float(STEPS);
		if (pointSolid(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t))
			return true;
	}
	return false;
}

void updateLaser(Shot& shot, float dt)
{
	if (shot.hit)
	{
		advance(shot.anim);
		shot.active = shot.anim.frame < 5;
		return;
	}
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
	const float len = std::sqrt(shot.vx * shot.vx + shot.vy * shot.vy);
	const float nx = len > 0.1f ? shot.vx / len : 1.0f;
	const float ny = len > 0.1f ? shot.vy / len : 0.0f;
	// space_boss_shot.tscn: RayCastLeft (-20, 1) forward and RayCastRight (21, 0) backward under angle + PI.
	if (raySolid(shot.x, shot.y, shot.x + nx * 20.0f - ny, shot.y + ny * 20.0f + nx) ||
	    raySolid(shot.x, shot.y, shot.x - nx * 21.0f, shot.y - ny * 21.0f))
	{
		triggerHit(shot, SB_SHOT_HIT);
		return;
	}
	if (++shot.motionTicks % 3 == 0 && enemyNearView(shot.x, shot.y, 24.0f))
		vfxSpawnParticle(shot.x - nx * 6.0f, shot.y + float(int(randomBelow(9)) - 4),
		                 -nx * 24.0f, 0.0f, 0.0f, 0.2f,
		                 LASER_PARTICLE_START, LASER_PARTICLE_END);
	advance(shot.anim);
}

void touchLaser(Shot& shot, Player* player)
{
	if (shot.hit || player->hp <= 0)
		return;
	// Oriented capsule (radius 4, length 40) centered at local (-3, 1) under rotation = velAngle + PI.
	const float angle = shot.targetVx - PI_F;
	const float dx = std::cos(angle), dy = std::sin(angle);
	const float cx = shot.x + dx * 3.0f - dy;
	const float cy = shot.y + dy * 3.0f + dx;
	for (float t = -16.0f; t <= 16.0f; t += 8.0f)
	{
		const float px = cx + dx * t;
		const float py = cy + dy * t;
		if (collision::playerBodyOverlaps(*player, { px - 4.0f, py - 4.0f, px + 4.0f, py + 4.0f }))
		{
			playerDamage(player, 4, shot.x);
			triggerHit(shot, SB_SHOT_HIT);
			return;
		}
	}
}

void drawLaser(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	drawFrameRotated(shot.anim, shot.hit ? SB_SHOT_HIT_POSE : SB_SHOT_POSE,
	                 shot.x + ox, shot.y + oy, shot.targetVx);
}

void spawnBallParticles(Shot& shot)
{
	if (++shot.motionTicks % 3 != 0 || !enemyNearView(shot.x, shot.y, 20.0f))
		return;
	const float a = float(randomBelow(360)) * DEG_TO_RAD;
	const float spd = 64.0f + float(randomBelow(32));
	vfxSpawnParticle(shot.x, shot.y - 1.0f, std::cos(a) * spd, std::sin(a) * spd, 0.0f, 0.25f,
	                 BALL_PARTICLE_START, BALL_PARTICLE_END);
}

void updateBall(Shot& shot, float dt)
{
	if (shot.hit)
	{
		advance(shot.anim);
		shot.active = shot.anim.frame < 5;
		return;
	}
	if (raySolid(shot.x, shot.y, shot.x - 12.0f, shot.y) ||
	    raySolid(shot.x, shot.y, shot.x + 13.0f, shot.y))
	{
		shot.vx = 0.0f;
		shot.vy = -BALL_SPEED;
	}
	if (raySolid(shot.x, shot.y, shot.x, shot.y - 12.0f))
	{
		triggerHit(shot, SB_BALL_HIT);
		return;
	}
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
	spawnBallParticles(shot);
	advance(shot.anim);
}

void updateAirBall(Shot& shot, float dt)
{
	if (shot.hit)
	{
		advance(shot.anim);
		shot.active = shot.anim.frame < 5;
		return;
	}
	if (raySolid(shot.x, shot.y, shot.x - 8.0f, shot.y) ||
	    raySolid(shot.x, shot.y, shot.x + 8.0f, shot.y) ||
	    raySolid(shot.x, shot.y, shot.x, shot.y + 5.0f))
	{
		triggerHit(shot, SB_BALL_HIT);
		return;
	}
	shot.vy += (AIR_BALL_Y_SPEED - shot.vy) * 0.2f;
	shot.vx = shot.targetVx;
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
	spawnBallParticles(shot);
	advance(shot.anim);
}

void touchBall(Shot& shot, Player* player)
{
	if (shot.hit || player->hp <= 0)
		return;
	if (collision::playerBodyOverlaps(*player, bounds(SB_BALL_HURT, shot.x, shot.y)))
	{
		playerDamage(player, 4, shot.x);
		triggerHit(shot, SB_BALL_HIT);
	}
}

void drawBall(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	drawFrame(shot.anim, shot.hit ? SB_BALL_HIT_POSE : SB_BALL_POSE, shot.x + ox, shot.y + oy);
}

void updateFlash(Shot& shot, float)
{
	advance(shot.anim);
	shot.active = shot.anim.frame < 6;
}

void updateSpawnElectFx(Shot& shot, float)
{
	advance(shot.anim);
	shot.active = shot.anim.frame < 23;
}

void drawSpawnElectFx(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	C2D_Flush();
	C2D_SetTintMode(C2D_TintMult);
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, FLASH_TINT_COLOR, 1.0f);
	drawFrameRotated(shot.anim, SB_SPAWN_ELECT_FX_POSE, shot.x + ox, shot.y + oy,
	                 shot.targetVx, false, &tint);
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
}

constexpr ShotDef SHOTS[] = {
	{ 400, updateLaser, touchLaser, drawLaser, nullptr },
	{ 400, updateBall, touchBall, drawBall, nullptr },
	{ 400, updateAirBall, touchBall, drawBall, nullptr },
	{ 120, updateFlash, nullptr, nullptr, nullptr },
	{ 120, updateSpawnElectFx, nullptr, drawSpawnElectFx, nullptr },
};
static_assert(sizeof(SHOTS) / sizeof(*SHOTS) == SHOT_SPACE_BOSS_SPAWN_ELECT - SHOT_SPACE_BOSS_LASER + 1,
              "Space boss shot definitions must match the enum range");

} // namespace

void bindShots()
{
	const StageEnemySet* stage = enemySystemSet();
	enemyShotsBindExtra(SHOT_SPACE_BOSS_LASER, SHOTS, sizeof(SHOTS) / sizeof(*SHOTS),
	                    stage ? stage->shots : nullptr);
}

void clearShots()
{
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		Shot& shot = enemyShotAt(i);
		if (shot.kind >= SHOT_SPACE_BOSS_LASER && shot.kind <= SHOT_SPACE_BOSS_SPAWN_ELECT)
			shot.active = false;
	}
	for (ElectDrone& drone : boss.elect)
		drone = {};
}

void spawnLaserShot(int shotCount, int direction, int shootType, float x, float y)
{
	float angleDeg;
	if (shootType == 0)
		angleDeg = 10.0f + (-15.0f - 10.0f) * (float(shotCount) / 7.0f);
	else
		angleDeg = -40.0f + (-8.0f - -40.0f) * (float(shotCount) / 7.0f);
	const float rad = angleDeg * DEG_TO_RAD;

	Shot shot = makeShot(SHOT_SPACE_BOSS_LASER, SB_SHOT, x, y, LASER_LIFE);
	shot.vx = std::cos(rad) * LASER_SPEED * direction;
	shot.vy = std::sin(rad) * LASER_SPEED;
	shot.targetVx = std::atan2(shot.vy, shot.vx) + PI_F;
	enemyShotSpawn(shot);
	spawnShotFlash(x, y);

	const int soundIdx = std::max(0, std::min(6, shotCount - 1));
	audioPlaySfx(LASER_SOUNDS[soundIdx]);
	cameraShake(1.0f);
}

void spawnBallShot(int direction, float x, float y)
{
	Shot shot = makeShot(SHOT_SPACE_BOSS_BALL, SB_BALL, x, y, BALL_LIFE);
	shot.vx = BALL_SPEED * direction;
	enemyShotSpawn(shot);
	spawnShotFlash(x, y);
	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
	cameraShake(2.0f);
}

void spawnInAirBalls(float x, float y)
{
	constexpr float xSpeeds[] = { -180.0f, 0.0f, 180.0f };
	for (float vx : xSpeeds)
	{
		Shot shot = makeShot(SHOT_SPACE_BOSS_AIR_BALL, SB_BALL, x, y, BALL_LIFE);
		shot.targetVx = vx;
		enemyShotSpawn(shot);
	}
	spawnShotFlash(x, y);
	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
	cameraShake(2.0f);
}

void spawnElectricity(int slot)
{
	const bool left = slot == 0;
	ElectDrone& drone = boss.elect[slot];
	drone = {};
	drone.alive = true;
	drone.hp = ELECT_HP;
	drone.x = boss.arena.spawnX + (left ? -190.0f : -35.0f);
	drone.y = boss.arena.spawnY - 35.0f;
	drone.body = { SB_ELECT_TURN_ON, 0, 0 };
	drone.beam = { SB_BEAM_BLANK, 0, 0 };

	Shot fx = makeShot(SHOT_SPACE_BOSS_SPAWN_ELECT, SB_SPAWN_ELECT_FX,
	                   boss.x + (left ? -16.0f : 16.0f), boss.y - 42.0f, SPAWN_ELECT_LIFE);
	fx.targetVx = left ? -0.785398f : 0.785398f;
	enemyShotSpawn(fx);

	audioPlaySfx(SFX_UPGRADE_BOLT);
	audioPlaySfx(SFX_SPACE_ELECTRICAL);
}

void updateElectDrones(float dt)
{
	for (ElectDrone& drone : boss.elect)
	{
		if (!drone.alive)
			continue;
		if (drone.dying)
		{
			if (drone.freeTicks && --drone.freeTicks == 0)
				drone = {};
			continue;
		}
		if (drone.hitTicks)
			--drone.hitTicks;

		if (drone.beam.id == SB_BEAM_IDLE)
		{
			drone.spinSpeed = std::min(drone.spinSpeed + ELECT_SPIN_ACCEL * dt, ELECT_MAX_SPIN);
			drone.angle += drone.spinSpeed * dt;
		}
		else if (drone.body.id == SB_ELECT_TURN_ON && drone.body.frame == 5)
		{
			animPlay(drone.body, SB_ELECT_IDLE);
		}
		else if (drone.body.id == SB_ELECT_IDLE && drone.beam.id == SB_BEAM_BLANK)
		{
			animPlay(drone.beam, SB_BEAM_TURN_ON);
			audioPlaySfx(SFX_ENEMY_SOUND2);
		}
		else if (drone.body.id == SB_ELECT_IDLE && drone.beam.id == SB_BEAM_TURN_ON && drone.beam.frame == 3)
		{
			animPlay(drone.beam, SB_BEAM_IDLE);
			drone.beamActive = true;
		}

		advance(drone.body);
		advance(drone.beam);
	}
}

void damagePlayerFromElect(Player& player)
{
	for (const ElectDrone& drone : boss.elect)
	{
		if (!drone.alive || drone.dying)
			continue;
		if (collision::playerBodyOverlaps(player, bounds(SB_ELECT_HURT, drone.x, drone.y)))
		{
			playerDamage(&player, ELECT_CORE_DAMAGE, drone.x);
			return;
		}
		if (!drone.beamActive)
			continue;
		const float dx = -std::sin(drone.angle);
		const float dy = std::cos(drone.angle);
		const float r = SB_BEAM_HURT.halfW; // radius 5
		const float seg = SB_BEAM_HURT.halfH - r; // 42
		for (float t = -seg; t <= seg + 0.5f; t += 10.5f)
		{
			const float px = drone.x + dx * t;
			const float py = drone.y + dy * t;
			if (collision::playerBodyOverlaps(player, { px - r, py - r, px + r, py + r }))
			{
				playerDamage(&player, ELECT_BEAM_DAMAGE, drone.x);
				return;
			}
		}
	}
}

void traceElectDrones(BusterSweep& sweep)
{
	for (int i = 0; i < ELECT_COUNT; ++i)
	{
		const ElectDrone& drone = boss.elect[i];
		if (!drone.alive || drone.dying || (sweep.spaceBossHits & (1u << (i + 1))))
			continue;
		const auto r = bounds(SB_ELECT_HURT, drone.x, drone.y);
		sweep.test(r.left, r.top, r.right, r.bottom, BUSTER_SPACE_BOSS, i + 1, false);
	}
}

void hitElectDrone(int slot, int damage)
{
	if (slot < 0 || slot >= ELECT_COUNT)
		return;
	ElectDrone& drone = boss.elect[slot];
	if (!drone.alive || drone.dying || drone.hitTicks)
		return;

	drone.hp -= damage;
	drone.hitTicks = ELECT_HIT_TICKS;
	if (drone.hp > 0)
	{
		audioPlaySfx(SFX_ENEMY_HIT);
		return;
	}

	drone.hp = 0;
	drone.dying = true;
	drone.beamActive = false;
	drone.freeTicks = ELECT_FREE_TICKS;
	vfxSpawnExplosion(drone.x, drone.y);
	struct BrokenPart { int rect, offsetX, offsetY, direction; };
	constexpr BrokenPart parts[] = {
		{ SB_BROKEN1_RECT, 0, 0, -1 },
		{ SB_BROKEN2_RECT, 0, 0, 1 },
		{ SB_BROKEN3_RECT, 0, 0, -1 },
	};
	enemySpawnDebrisParts(drone.x, drone.y, parts, DEBRIS_SPACE_BOSS);
}

void drawFlashes(float ox, float oy)
{
	if (boss.phase != Phase::Fight)
		return;
	bool began = false;
	C2D_ImageTint tint;
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		const Shot& shot = enemyShotAt(i);
		if (!shot.active || shot.kind != SHOT_SPACE_BOSS_FLASH)
			continue;
		if (!began)
		{
			C2D_Flush();
			C2D_SetTintMode(C2D_TintMult);
			C2D_PlainImageTint(&tint, FLASH_TINT_COLOR, 1.0f);
			began = true;
		}
		drawFrame(shot.anim, SB_SHOT_FLASH_POSE, shot.x + ox, shot.y + oy, false, &tint);
	}
	if (began)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

} // namespace space::boss
