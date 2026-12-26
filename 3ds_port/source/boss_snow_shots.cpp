#include "boss_snow.h"
#include "boss_snow_internal.h"

#include <math.h>

#include "audio.h"
#include "camera.h"
#include "props.h"
#include "vfx.h"

namespace snow::boss {
namespace {

constexpr float BLAST_SPEED = 330.0f;
constexpr int BLAST_LIFE = 90;
constexpr float BOUNCE_RADIUS = 5.0f;
constexpr float BOUNCE_SPIN_PER_TICK = 25.0f / 60.0f; // angular_velocity = 25 rad/s
constexpr int BOUNCE_LIFE = 1200;                     // Timer wait_time = 20.0 s
constexpr float RAIN_SPEED = 300.0f;
constexpr int RAIN_LIFE = 105;                        // windup + 1.5 s freeTimer
constexpr float RAIN_ANGLE = -1.5707964f;             // -90 deg in snow_boss_shot3.tscn
constexpr float SPIKE_SPEED = 270.0f;
constexpr int SPIKE_HP = 2;
constexpr int SPIKE_LIFE = 120;
constexpr float MARGIN = 1200.0f;

constexpr int MAX_WALLS = 6;
constexpr int FIRST_WALL_SLOT = 4; // 0 arena, 1..3 doors; two solids per wall
constexpr float WALL_PIECE_CENTER[2] = { -103.0f, 103.5f };
constexpr float WALL_SPEED = 95.0f;
constexpr float WALL_MEET_OFFSET = 95.0f;
constexpr float WALL_STOP = 15.0f;
constexpr int WALL_BREAK_TICKS = 7;
constexpr float WALL_HALF_WIDTH = 15.0f;
constexpr float WALL_HALF_HEIGHT = 79.5f;

struct Wall
{
	bool active;
	int direction, breakTimer;
	float x, y;
};
Wall walls[MAX_WALLS];
collision::Rect rematchWallSolids[MAX_WALLS * 2];

bool solid(float x, float y, float hw, float hh)
{
	return worldBoxSolid(x - hw, y - hh, x + hw, y + hh);
}

bool windUp(Shot& s, int flyClip)
{
	if (s.anim.id == flyClip)
		return false;
	advance(s.anim);
	if (s.anim.frame < 3)
		return true;
	s.anim = { flyClip, 0, 0 };
	s.vx = s.targetVx;
	s.vy = s.targetVy;
	return false;
}

void breakBounce(const Shot& s)
{
	vfxSpawnDebris(SNB_PART3_RECT, s.x, s.y, 1, DEBRIS_SNOW_BOSS);
	vfxSpawnDebris(SNB_PART4_RECT, s.x, s.y, -1, DEBRIS_SNOW_BOSS);
	vfxSpawnDebris(SNB_PART5_RECT, s.x, s.y, -1, DEBRIS_SNOW_BOSS);
	vfxSpawnDebris(SNB_PART4_RECT, s.x, s.y, 1, DEBRIS_SNOW_BOSS);
}

void breakSpike(const Shot& s, float y)
{
	audioPlaySfx(SFX_ICE_BREAK2);
	vfxSpawnDebris(SNB_PART3_RECT, s.x, y, 1, DEBRIS_SNOW_BOSS);
	vfxSpawnDebris(SNB_PART4_RECT, s.x, y, -1, DEBRIS_SNOW_BOSS);
	vfxSpawnDebris(SNB_PART5_RECT, s.x, y, 1, DEBRIS_SNOW_BOSS);
}

void moveBlast(Shot& s, float dt)
{
	if (windUp(s, SNB_SHOT_FLY))
		return;
	// SnowBossShot has no world CollisionShape2D in Godot; it flies through walls until freeTimer expires.
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	advance(s.anim);
}

void touchBlast(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x, s.y, 4.0f, 17.0f }, *player))
		playerDamage(player, 3, s.x);
}

void drawBlast(const Shot& s, const C2D_Image*, float ox, float oy)
{
	const bool right = (s.anim.id == SNB_SHOT_FLY ? s.vx : s.targetVx) > 0.0f;
	const float angle = s.motionTicks ? (right ? -0.436332f : 0.436332f) : 0.0f; // 25 degrees
	drawSprite(s.anim, s.x + ox, s.y + oy, right, nullptr, angle);
}

void moveBounce(Shot& s, float dt)
{
	// RigidBody2D with gravity_scale = 0.0, friction = 0.0, bounce = 1.0 in snow_boss_shot2.tscn.
	const float nx = s.x + s.targetVx * dt;
	if (solid(nx, s.y, BOUNCE_RADIUS, BOUNCE_RADIUS))
		s.targetVx = -s.targetVx;
	else
		s.x = nx;
	const float ny = s.y + s.vy * dt;
	if (solid(s.x, ny, BOUNCE_RADIUS, BOUNCE_RADIUS))
		s.vy = -s.vy;
	else
		s.y = ny;
	++s.motionTicks;
	advance(s.anim);
}

void touchBounce(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x, s.y, 4.0f, 4.0f }, *player))
	{
		playerDamage(player, 1, s.x);
		breakBounce(s);
		s.active = false;
	}
}

void expireBounce(Shot& s)
{
	breakBounce(s);
}

void drawBounce(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawSprite(s.anim, s.x + ox, s.y + oy, false, nullptr, s.motionTicks * BOUNCE_SPIN_PER_TICK);
}

void moveRain(Shot& s, float dt)
{
	if (windUp(s, SNB_SHOT3_FLY))
		return;
	// SnowBossShot3 spawns above the ceiling and has no world CollisionShape2D in Godot.
	s.y += s.vy * dt;
	advance(s.anim);
}

void touchRain(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x, s.y, 20.0f, 4.0f }, *player))
		playerDamage(player, 4, s.x);
}

void drawRain(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawSprite(s.anim, s.x + ox, s.y + oy, false, nullptr, RAIN_ANGLE);
}

void moveSpike(Shot& s, float dt)
{
	if (s.vy >= SPIKE_SPEED)
		s.vy += 8.0f * dt;
	else
		s.vy += (SPIKE_SPEED - s.vy) * 0.4f;
	s.y += s.vy * dt;
	if (solid(s.x, s.y + 13.0f, 3.0f, 2.0f))
	{
		breakSpike(s, s.y + 13.0f);
		s.active = false;
	}
}

void touchSpike(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x, s.y, 3.0f, 13.0f }, *player))
	{
		playerDamage(player, 1, s.x);
		breakSpike(s, s.y);
		s.active = false;
	}
}

void drawSpike(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawRect(SNB_SPIKE_RECT, s.x + ox, s.y + oy);
}

constexpr ShotDef BOSS_SHOTS[] = {
	{ MARGIN, moveBlast, touchBlast, drawBlast, nullptr },
	{ MARGIN, moveBounce, touchBounce, drawBounce, expireBounce },
	{ MARGIN, moveRain, touchRain, drawRain, nullptr },
	{ MARGIN, moveSpike, touchSpike, drawSpike, nullptr },
};
static_assert(SHOT_SNOW_BLAST + sizeof(BOSS_SHOTS) / sizeof(BOSS_SHOTS[0]) == SHOT_KIND_COUNT);

void syncSolids()
{
	if (tundrion.rematch)
	{
		bool anyActive = false;
		for (int i = 0; i < MAX_WALLS; ++i)
			for (int k = 0; k < 2; ++k)
			{
				const Wall& w = walls[i];
				if (w.active)
				{
					const float cy = w.y + WALL_PIECE_CENTER[k];
					rematchWallSolids[2 * i + k] = { w.x - WALL_HALF_WIDTH, cy - WALL_HALF_HEIGHT,
					                                 w.x + WALL_HALF_WIDTH, cy + WALL_HALF_HEIGHT };
					anyActive = true;
				}
				else
					rematchWallSolids[2 * i + k] = { 0.0f, 0.0f, 0.0f, 0.0f };
			}
		worldBindBossSolids(anyActive ? rematchWallSolids : nullptr, anyActive ? MAX_WALLS * 2 : 0);
		return;
	}
	for (int i = 0; i < MAX_WALLS; ++i)
		for (int k = 0; k < 2; ++k)
		{
			const Wall& w = walls[i];
			const float cy = w.y + WALL_PIECE_CENTER[k];
			propsSetExtraSolid(FIRST_WALL_SLOT + 2 * i + k, w.active, w.x - WALL_HALF_WIDTH,
			                   cy - WALL_HALF_HEIGHT, w.x + WALL_HALF_WIDTH, cy + WALL_HALF_HEIGHT);
		}
}

void breakWall(Wall& w, bool sound)
{
	if (sound)
	{
		audioPlaySfx(SFX_ICE_BREAK);
		cameraShake(1.0f);
	}
	for (int i = 0; i < 12; ++i)
		vfxSpawnDebris(SNB_PART1_RECT + i % 5, w.x, w.y + (i - 6) * 28.0f, i % 2 ? 1 : -1,
		               DEBRIS_SNOW_BOSS);
	w.active = false;
}

} // namespace

void bindShots()
{
	enemyShotsBindExtra(SHOT_SNOW_BLAST, BOSS_SHOTS, sizeof(BOSS_SHOTS) / sizeof(BOSS_SHOTS[0]));
}

void clearShots(bool burst)
{
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		Shot& shot = enemyShotAt(i);
		if (!shot.active || shot.kind < SHOT_SNOW_BLAST)
			continue;
		if (burst)
			snowPuff(shot.x, shot.y);
		shot.active = false;
	}
}

void startFlash(float x, float y)
{
	tundrion.flash = { SNB_FLASH, 0, 0 };
	tundrion.flashX = x;
	tundrion.flashY = y;
	tundrion.flashActive = true;
}

void fireStraight(bool up)
{
	Shot shot = {};
	shot.kind = SHOT_SNOW_BLAST;
	shot.x = tundrion.x + 59.0f * tundrion.direction;
	shot.y = tundrion.y + (up ? -63.0f : -43.0f);
	shot.targetVx = BLAST_SPEED * tundrion.direction;
	shot.targetVy = up ? -165.0f : 0.0f;
	shot.life = BLAST_LIFE + 30;
	shot.anim.id = SNB_SHOT_START;
	shot.motionTicks = up ? 1 : 0;
	if (!enemyShotSpawn(shot))
		return;
	startFlash(shot.x, shot.y);
	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
	audioPlaySfx(SFX_ENEMY_SOUND2);
}

void fireShot2()
{
	Shot shot = {};
	shot.kind = SHOT_SNOW_BOUNCE;
	shot.x = tundrion.x + 49.0f * tundrion.direction;
	shot.y = tundrion.y - 65.0f;
	shot.targetVx = 150.0f * tundrion.direction;
	shot.vy = -100.0f;
	shot.life = BOUNCE_LIFE;
	shot.anim.id = SNB_SHOT2;
	if (!enemyShotSpawn(shot))
		return;
	startFlash(shot.x, shot.y);
	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
}

void fireShot3(float playerX, float playerY)
{
	startFlash(tundrion.x + 13.0f * tundrion.direction, tundrion.y - 99.0f);
	for (int k = -3; k <= 3; ++k)
	{
		Shot shot = {};
		shot.kind = SHOT_SNOW_RAIN;
		shot.x = playerX + PLAYER_GODOT_X_OFFSET + k * 80.0f;
		shot.y = playerY - 300.0f;
		shot.targetVy = RAIN_SPEED;
		shot.life = RAIN_LIFE;
		shot.anim.id = SNB_SHOT3_START;
		enemyShotSpawn(shot);
	}
	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
}

void spawnSpike()
{
	Shot shot = {};
	shot.kind = SHOT_SNOW_SPIKE;
	shot.x = arenaSpawnX() + randomFloat(-270.0f, 75.0f);
	shot.y = arenaSpawnY() - 170.0f;
	shot.vy = 0.0f;
	shot.life = SPIKE_LIFE;
	shot.motionTicks = SPIKE_HP;
	if (!enemyShotSpawn(shot))
		return;
	startFlash(shot.x, shot.y);
}

void traceShots(BusterSweep& sweep)
{
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		const Shot& s = enemyShotAt(i);
		if (!s.active)
			continue;
		if (s.kind == SHOT_SNOW_BOUNCE)
			sweep.test(s.x - BOUNCE_RADIUS, s.y - BOUNCE_RADIUS, s.x + BOUNCE_RADIUS, s.y + BOUNCE_RADIUS,
			           BUSTER_SNOW_BOSS, i + 1, false);
		else if (s.kind == SHOT_SNOW_SPIKE)
			sweep.test(s.x - 4.0f, s.y - 13.0f, s.x + 4.0f, s.y + 13.0f, BUSTER_SNOW_BOSS, i + 1, false);
	}
}

int shotHp(int slot)
{
	if (slot < 0 || slot >= MAX_ENEMY_SHOTS)
		return 0;
	const Shot& s = enemyShotAt(slot);
	if (!s.active)
		return 0;
	if (s.kind == SHOT_SNOW_SPIKE)
		return s.motionTicks;
	return s.kind == SHOT_SNOW_BOUNCE ? 1 : 0;
}

void hitShot(int slot, int damage)
{
	if (slot < 0 || slot >= MAX_ENEMY_SHOTS)
		return;
	Shot& s = enemyShotAt(slot);
	if (!s.active)
		return;
	if (s.kind == SHOT_SNOW_BOUNCE)
	{
		breakBounce(s);
		s.active = false;
	}
	else if (s.kind == SHOT_SNOW_SPIKE)
	{
		s.motionTicks -= damage;
		if (s.motionTicks <= 0)
		{
			breakSpike(s, s.y);
			s.active = false;
		}
	}
}

void resetWalls()
{
	for (Wall& w : walls)
		w = {};
	syncSolids();
}

bool wallsActive()
{
	for (const Wall& w : walls)
		if (w.active)
			return true;
	return false;
}

void spawnWallPair()
{
	const float y = arenaSpawnY() + (float)randomInt(-160, -40);
	int placed = 0;
	for (Wall& w : walls)
	{
		if (w.active)
			continue;
		w = { true, placed ? -1 : 1, 0, placed ? arenaSpawnX() + 130.0f : arenaSpawnX() - 320.0f, y };
		if (++placed == 2)
			break;
	}
	audioPlaySfx(SFX_ENEMY_SOUND2);
}

void updateWalls(float dt)
{
	for (Wall& w : walls)
	{
		if (!w.active)
			continue;
		if (w.breakTimer > 0)
		{
			if (--w.breakTimer == 0)
				breakWall(w, true);
			continue;
		}
		w.x += w.direction * WALL_SPEED * dt;
		const float stop = (arenaSpawnX() - WALL_MEET_OFFSET) - w.direction * WALL_STOP;
		if ((w.direction > 0 && w.x >= stop) || (w.direction < 0 && w.x <= stop))
		{
			w.x = stop;
			w.breakTimer = WALL_BREAK_TICKS;
		}
	}
	syncSolids();
}

void breakWalls(bool sound)
{
	for (Wall& w : walls)
		if (w.active)
			breakWall(w, sound);
	syncSolids();
}

// The walls are solid and climbable; they only hurt when two of them close on the player.
void wallsDamage(Player& player)
{
	const collision::Rect r = collision::playerRect(player);
	const float width = r.right - r.left;
	for (const Wall& a : walls)
	{
		if (!a.active || a.direction < 0)
			continue;
		for (const Wall& b : walls)
		{
			if (!b.active || b.direction > 0)
				continue;
			const float gapLeft = a.x + WALL_HALF_WIDTH, gapRight = b.x - WALL_HALF_WIDTH;
			if (gapRight - gapLeft >= width - 1.0f || r.left >= gapRight + 1.0f || r.right <= gapLeft - 1.0f)
				continue;
			for (float ca : WALL_PIECE_CENTER)
			{
				const float top = a.y + ca - WALL_HALF_HEIGHT, bottom = a.y + ca + WALL_HALF_HEIGHT;
				if (r.top < bottom && r.bottom > top)
				{
					playerKill(&player, a.x);
					return;
				}
			}
		}
	}
	// A wall that closes in on X carries him along instead of swallowing him.
	for (const Wall& w : walls)
	{
		if (!w.active || w.breakTimer > 0)
			continue;
		for (float c : WALL_PIECE_CENTER)
		{
			const float top = w.y + c - WALL_HALF_HEIGHT, bottom = w.y + c + WALL_HALF_HEIGHT;
			if (r.top < bottom && r.bottom > top && r.left < w.x + WALL_HALF_WIDTH &&
			    r.right > w.x - WALL_HALF_WIDTH && player.y - 4.0f < bottom && player.y > top + 4.0f)
				player.x = w.x + w.direction * (WALL_HALF_WIDTH + width * 0.5f);
		}
	}
}

void drawWalls(float ox, float oy)
{
	// The walls stand behind the floor in the original: cut them at the arena floor.
	for (const Wall& w : walls)
	{
		if (!w.active)
			continue;
		const C2D_Image full = bossImage(SNB_WALL_RECT);
		const float height = full.subtex->height;
		const float top = roundf(w.y + oy - height * 0.5f + 0.5f);
		const float visible = fminf(height, arenaSpawnY() + oy - top);
		if (visible <= 0.0f)
			continue;
		Tex3DS_SubTexture sub = *full.subtex;
		sub.height = (u16)visible;
		sub.bottom = sub.top - (sub.top - sub.bottom) * visible / height;
		const float left = roundf(w.x + ox - full.subtex->width * 0.5f);
		if (left + 40.0f < 0.0f || left > 400.0f)
			continue;
		C2D_DrawImageAt({ full.tex, &sub }, left, top, 0.0f);
	}
}

} // namespace snow::boss
