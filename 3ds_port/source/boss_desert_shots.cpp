#include "boss_desert.h"
#include "boss_desert_internal.h"

#include <math.h>

#include "audio.h"
#include "camera.h"
#include "desert_stage.h"
#include "enemy_system.h"
#include "props.h"
#include "vfx.h"

namespace desert::boss {
namespace {

constexpr float TAIL_SPEED = 600.0f;
constexpr int TAIL_LIFE = 90; // 1.5 s
constexpr int TAIL_DAMAGE = 4;
constexpr float TAIL_VY_DIVISORS[6] = { 0.0f, 8.0f, 4.5f, 3.0f, 2.0f, 1.5f };

constexpr float BIG_SPEED = 120.0f;
constexpr int BIG_LIFE = 300; // 5.0 s
constexpr int BIG_HP = 4;
constexpr int BIG_DAMAGE = 6;
constexpr float BIG_RADIUS = 9.0f;
constexpr float MARGIN = 600.0f;

void emitShotMote(const Shot& s, bool big)
{
	// Use a bounded sample of the original particles in the shared VFX pool.
	const int interval = big ? 3 : 2;
	if (s.life % interval != 0 || !enemyNearView(s.x, s.y, 18.0f))
		return;
	const float phase = s.life * 2.3999632f;
	const float size = big ? 15.0f : 4.0f;
	const float x = cosf(phase), y = sinf(phase);
	const u32 start = big ? C2D_Color32(51, 255, 138, 220) : C2D_Color32(255, 42, 36, 185);
	const u32 end = big ? C2D_Color32(0, 231, 45, 0) : C2D_Color32(255, 0, 55, 0);
	vfxSpawnParticle(s.x + size * x, s.y + size * y, 7.11f * x, 7.11f * y, 0.0f,
	                 big ? 0.125f : 0.3f, start, end);
}

void moveTail(Shot& s, float dt)
{
	if (s.hit)
	{
		if (advance(s.anim) || s.anim.frame >= 5)
			s.active = false;
		return;
	}
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	if (worldBoxSolid(s.x - 6.0f, s.y - 3.0f, s.x + 6.0f, s.y + 3.0f))
	{
		s.hit = true;
		s.vx = s.vy = 0.0f;
		s.anim = { DSB_SHOT_HIT, 0, 0 };
		return;
	}
	advance(s.anim);
	emitShotMote(s, false);
}

void touchTail(Shot& s, Player* player)
{
	if (s.hit)
		return;
	if (enemyOverlapsPlayer({ s.x, s.y + 0.5f, 8.0f, 2.5f }, *player))
	{
		playerDamage(player, TAIL_DAMAGE, s.x);
		s.hit = true;
		s.vx = s.vy = 0.0f;
		s.anim = { DSB_SHOT_HIT, 0, 0 };
	}
}

void drawTail(const Shot& s, const C2D_Image*, float ox, float oy)
{
	const float angle = s.hit ? 0.0f : atan2f(s.vy, s.vx);
	drawSprite(s.anim, s.x + ox, s.y + oy, false, nullptr, angle);
}

void moveBig(Shot& s, float dt)
{
	if (s.hit)
	{
		if (advance(s.anim) || s.anim.frame >= 5)
			s.active = false;
		return;
	}
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	advance(s.anim);
	emitShotMote(s, true);
}

void touchBig(Shot& s, Player* player)
{
	if (s.hit)
		return;
	if (enemyOverlapsPlayer({ s.x, s.y, 7.0f, 7.0f }, *player))
	{
		playerDamage(player, BIG_DAMAGE, s.x);
		s.hit = true;
		s.vx = s.vy = 0.0f;
		s.anim = { DSB_SHOT_BIG_HIT, 0, 0 };
	}
}

void drawBig(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawSprite(s.anim, s.x + ox, s.y + oy);
}

constexpr ShotDef DESERT_BOSS_SHOTS[] = {
	{ MARGIN, moveTail, touchTail, drawTail, nullptr },
	{ MARGIN, moveBig, touchBig, drawBig, nullptr },
};

bool isDesertShot(EnemyShotKind kind)
{
	return kind == SHOT_DESERT_TAIL || kind == SHOT_DESERT_BIG;
}

} // namespace

void bindShots()
{
	const StageEnemySet* stage = enemySystemSet();
	enemyShotsBindExtra(SHOT_DESERT_TAIL, DESERT_BOSS_SHOTS,
	                    sizeof(DESERT_BOSS_SHOTS) / sizeof(DESERT_BOSS_SHOTS[0]),
	                    stage ? stage->shots : nullptr);
}

void clearShots(bool burst)
{
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		Shot& shot = enemyShotAt(i);
		if (!shot.active || !isDesertShot(shot.kind))
			continue;
		if (burst)
			sandPuff(shot.x, shot.y, 2);
		shot.active = false;
	}
}

void startFlash(float x, float y, bool big)
{
	subterra.flash = { DSB_FLASH, 0, 0 };
	subterra.flashX = x;
	subterra.flashY = y;
	subterra.flashActive = true;
	subterra.flashBig = big;
}

void startBlast(float x, float y, int dir)
{
	subterra.blastFlash = { DSB_BLAST_FLASH, 0, 0 };
	subterra.blastX = x;
	subterra.blastY = y;
	subterra.blastDir = dir;
	subterra.blastSeed = 0x8393168du + (u32)subterra.ticks;
	// Godot starts the emitters before the deferred flash is added to the scene.
	constexpr float firstParticleStep = 1.0f / 60.0f;
	subterra.blastSand = { firstParticleStep, firstParticleStep };
	subterra.blastFlashActive = true;
}

void updateBlastVisuals(float dt)
{
	Encounter& b = subterra;
	if (b.blastDir == 0)
		return;
	if (b.blastFlashActive)
	{
		advance(b.blastFlash);
		b.blastFlashActive = b.blastFlash.frame < 5; // Godot frees the flash on frame 5.
	}
	b.blastSand.time += dt;
	if (b.blastOn)
		b.blastSand.lastEmission = b.blastSand.time;
	else if (!b.blastFlashActive && b.blastSand.time - b.blastSand.lastEmission >= DSB_BLAST_TAIL_TIME)
		b.blastDir = 0;
}

void clearBlast()
{
	subterra.blastOn = false;
	subterra.blastFlashActive = false;
	subterra.blastDir = 0;
}

void fireTailShot(int shotType, int direction)
{
	Shot s = {};
	s.active = true;
	s.kind = SHOT_DESERT_TAIL;
	s.x = subterra.x + 5.0f * (float)(-direction);
	s.y = subterra.y - 56.0f;
	s.vx = TAIL_SPEED * (float)direction;
	const float div = (shotType >= 0 && shotType < 6) ? TAIL_VY_DIVISORS[shotType] : 0.0f;
	s.vy = div > 0.0f ? (TAIL_SPEED / div) : 0.0f;
	s.life = TAIL_LIFE;
	s.anim = { DSB_SHOT_SHOOT, 0, 0 };
	enemyShotSpawn(s);
	startFlash(s.x, s.y, false);
	audioPlaySfx(SFX_ENEMY_SOUND2);
	cameraShake(1.0f);
}

void fireBigShot(const Player& player, int direction)
{
	Shot s = {};
	s.active = true;
	s.kind = SHOT_DESERT_BIG;
	s.x = subterra.x + 5.0f * (float)(-direction);
	s.y = subterra.y - 56.0f;
	const float tx = player.x - PLAYER_GODOT_X_OFFSET;
	const float ty = player.y;
	const float dx = tx - s.x;
	const float dy = ty - s.y;
	const float len = sqrtf(dx * dx + dy * dy);
	if (len > 0.001f)
	{
		s.vx = dx / len * BIG_SPEED;
		s.vy = dy / len * BIG_SPEED;
	}
	else
	{
		s.vx = BIG_SPEED * (float)direction;
		s.vy = 0.0f;
	}
	s.life = BIG_LIFE;
	s.motionTicks = BIG_HP;
	s.anim = { DSB_SHOT_BIG_SHOOT, 0, 0 };
	enemyShotSpawn(s);
	startFlash(s.x, s.y, true);
	audioPlaySfx(SFX_ENEMY_SOUND2);
	cameraShake(1.0f);
}

void traceShots(BusterSweep& sweep)
{
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		const Shot& s = enemyShotAt(i);
		if (!s.active || s.kind != SHOT_DESERT_BIG || s.hit)
			continue;
		sweep.test(s.x - BIG_RADIUS, s.y - BIG_RADIUS, s.x + BIG_RADIUS, s.y + BIG_RADIUS,
		           BUSTER_DESERT_BOSS, INDEX_SHOT_BASE + i, false);
	}
}

int shotHp(int slot)
{
	if (slot < 0 || slot >= MAX_ENEMY_SHOTS)
		return 0;
	const Shot& s = enemyShotAt(slot);
	return (s.active && s.kind == SHOT_DESERT_BIG && !s.hit) ? s.motionTicks : 0;
}

void hitShot(int slot, int damage)
{
	if (slot < 0 || slot >= MAX_ENEMY_SHOTS)
		return;
	Shot& s = enemyShotAt(slot);
	if (!s.active || s.kind != SHOT_DESERT_BIG || s.hit)
		return;
	s.motionTicks -= damage;
	audioPlaySfx(SFX_ENEMY_HIT);
	if (s.motionTicks <= 0)
	{
		s.hit = true;
		s.vx = s.vy = 0.0f;
		s.anim = { DSB_SHOT_BIG_HIT, 0, 0 };
	}
}

void drawShotLights(float ox, float oy)
{
	if (subterra.phase != Phase::Fight)
		return;
	if (subterra.blastFlashActive)
		desert::drawBackWallGlow(subterra.blastX + DSB_BLAST_FLASH_X + ox,
		                         subterra.blastY + DSB_BLAST_FLASH_Y + oy,
		                         64.0f, 64.0f, C2D_Color32(128, 128, 128, 255));
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		const Shot& shot = enemyShotAt(i);
		if (shot.active && !shot.hit && shot.kind == SHOT_DESERT_BIG)
		{
			// desert_boss_shot_big.tscn WorldLight uses roundGradient at 2x scale.
			desert::drawBackWallGlow(shot.x + ox, shot.y + oy, 64.0f, 64.0f,
			                         C2D_Color32(112, 255, 158, 255));
		}
	}
}

} // namespace desert::boss
