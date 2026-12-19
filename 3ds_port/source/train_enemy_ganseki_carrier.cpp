#include <math.h>

#include "audio.h"
#include "enemy_system.h"
#include "gameplay_anims.h"
#include "props.h"
#include "stage.h"
#include "train_enemies.h"
#include "train_enemy_internal.h"
#include "weapons.h"

namespace train::enemies {
namespace {

constexpr int CARGO_HP = 6;
constexpr float HELD_CARGO_RADIUS = 18.0278f; // Damage2 in ganseki_carrier.tscn.
constexpr float RIDE_PUNCH_RADIUS = 8.0f * 1.75f; // PunchCollision in ride_armor.tscn.
constexpr int CARRIER_DAMAGE = 4;
constexpr float FLIGHT_SPEED = 80.0f;
constexpr float RELEASE_RANGE = 60.0f;
constexpr int FALL_DELAY_TICKS = 90;
constexpr int MISSILE_INTERVAL_TICKS = 60;
constexpr float MISSILE_SPEED = 180.0f;
constexpr int MISSILE_LIFE_TICKS = 90;
constexpr int MISSILE_SMOKE_TICKS = 6;
constexpr int CARGO_LIFE_TICKS = 240;
constexpr int CARGO_LANDING_TICKS = 9;
constexpr WalkerBody CARRIER_BODY = { 19.4175f, 30, 1.0f, 0.0f };
constexpr WalkerBody CARGO_BODY = { 25.0f, 21, 18.0f, 0.0f };

enum Phase { HOLDING, RELEASING, RELEASED, FALLING };
enum HitPart { BODY_PART = 1, CARGO_PART };

EnemyHurtBox bodyBox(const Enemy& e)
{
	return { e.x + 1.0f, e.y - 14.0f, 19.4175f * 1.03f, 15.0f };
}

EnemyHurtBox heldCargoBox(const Enemy& e)
{
	return { e.x - 1.0f, e.y + 22.0f, HELD_CARGO_RADIUS, HELD_CARGO_RADIUS };
}

bool hasHeldCargo(const Enemy& e)
{
	return e.state < RELEASED && e.timer1 > 0;
}

void traceParts(const Enemy& e, BusterSweep& sweep, int index)
{
	const EnemyHurtBox body = bodyBox(e);
	sweep.test(body.x - body.halfW, body.y - body.halfH, body.x + body.halfW,
	           body.y + body.halfH, BUSTER_ENEMY, index, false, BODY_PART);
	if (hasHeldCargo(e))
	{
		const EnemyHurtBox cargo = heldCargoBox(e);
		sweep.test(cargo.x - cargo.halfW, cargo.y - cargo.halfH, cargo.x + cargo.halfW,
		           cargo.y + cargo.halfH, BUSTER_ENEMY, index, false, CARGO_PART);
	}
}

void release(Enemy& e, bool intact)
{
	e.state = RELEASED;
	e.timer2 = FALL_DELAY_TICKS;
	animPlay(e.anim, CARRIER_DROPPED);
	if (!intact)
	{
		vfxSpawnExplosion(e.x, e.y);
		return;
	}
	Shot shot = {};
	shot.kind = SHOT_TRAIN_CARRIER_CARGO;
	shot.x = e.x - 2.0f;
	shot.y = e.y + 28.0f;
	shot.life = CARGO_LIFE_TICKS;
	enemyShotSpawn(shot);
}

void damagePart(Enemy& e, int part, int damage)
{
	if (part != CARGO_PART)
		e.hp -= damage;
	else if (hasHeldCargo(e) && (e.timer1 -= damage) <= 0)
		release(e, false);
}

void fireMissile(const Enemy& e)
{
	Shot shot = {};
	shot.kind = SHOT_TRAIN_CARRIER_MISSILE;
	shot.x = e.x - 9.0f;
	shot.y = e.y - 15.0f;
	shot.targetVx = MISSILE_SPEED * e.dir;
	shot.life = MISSILE_LIFE_TICKS;
	if (enemyShotSpawn(shot))
		audioPlaySfx(SFX_SWAMP_SHOT); // enemySound4
}

void update(Enemy& e, const Player& player, float dt)
{
	advance(e.anim);
	advance(e.anim2);
	switch (e.state)
	{
		case HOLDING:
			if (fabsf(player.x - 19.0f - e.x) < RELEASE_RANGE)
			{
				e.state = RELEASING;
				animPlay(e.anim, CARRIER_DROPPING);
			}
			else
			{
				const float x = e.x + e.dir * FLIGHT_SPEED * dt;
				if (!enemyWalkerSolid(x, e.y + CARRIER_BODY.feetOffset, CARRIER_BODY))
					e.x = x;
			}
			break;
		case RELEASING:
			if (e.anim.frame > 3)
				release(e, true);
			break;
		case RELEASED:
			if (--e.timer2 <= 0)
				e.state = FALLING;
			break;
		case FALLING:
			if (!e.grounded)
				e.scratch.origin.y -= e.vy / 8.0f;
			enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt, CARRIER_BODY, false);
			if (e.grounded && e.timer3-- <= 0)
			{
				fireMissile(e);
				e.timer3 = MISSILE_INTERVAL_TICKS - 1;
			}
			break;
	}
}

void explodeCargo(Shot& s)
{
	vfxSpawnExplosion(s.x - 5.0f, s.y + 5.0f);
	debris(s.x, s.y, cargoDebris);
	s.active = false;
}

void updateCargo(Shot& s, float dt)
{
	enemyMoveWalker(s.x, s.y, s.vy, s.hit, -1, 0.0f, dt, CARGO_BODY, false);
	if (s.hit && s.motionTicks == 0)
		s.motionTicks = CARGO_LANDING_TICKS;
	if (s.motionTicks > 0 && --s.motionTicks == 0)
		explodeCargo(s);
}

void touchCargo(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x + 1.0f, s.y + 2.0f, 25.0f, 15.0f }, *player))
		playerDamage(player, 3, s.x);
}

void drawCargo(const Shot& s, const C2D_Image*, float ox, float oy)
{
	const C2D_Image sprite = image(CARGO_RECT);
	C2D_ImageTint tint;
	if (s.hit)
		C2D_PlainImageTint(&tint, C2D_Color32(85, 85, 255, 255), 0.6f);
	C2D_DrawImageAt(sprite, roundf(s.x + ox - sprite.subtex->width * 0.5f),
	                roundf(s.y + oy - sprite.subtex->height * 0.5f), 0.0f, s.hit ? &tint : nullptr);
}

void explodeMissile(Shot& s)
{
	vfxSpawnExplosion(s.x, s.y + 17.0f);
	s.active = false;
}

void updateMissile(Shot& s, float dt)
{
	s.vx += (s.targetVx - s.vx) * 0.8f;
	s.x += s.vx * dt;
	if (worldBoxSolid(s.x - 8.0f, s.y - 1.0f, s.x + 10.0f, s.y + 3.0f))
		explodeMissile(s);
	else if (++s.motionTicks % MISSILE_SMOKE_TICKS == 0)
		smallSmoke(s.x + 8.0f, s.y + 20.0f);
}

void touchMissile(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x + 1.0f, s.y + 1.0f, 9.0f, 2.0f }, *player))
	{
		playerDamage(player, 3, s.x);
		explodeMissile(s);
	}
}

void drawMissile(const Shot& s, const C2D_Image* images, float ox, float oy)
{
	const auto& step = gameplaySteps[gameplayAnims[CITY_STORMER_MISSILE].start];
	const C2D_Image sprite = images[step.rect];
	C2D_DrawImageAt(sprite, roundf(s.x + ox + (step.centerX2 - sprite.subtex->width) * 0.5f),
	                roundf(s.y + oy + (step.centerY2 - sprite.subtex->height) * 0.5f),
	                0.0f, nullptr, s.targetVx > 0.0f ? -1.0f : 1.0f);
}

}

void punchCarrierCargo(float x, float y, int damage)
{
	constexpr float reach = RIDE_PUNCH_RADIUS + HELD_CARGO_RADIUS;
	for (Enemy& e : enemyPool)
	{
		if (e.type != ENEMY_GANSEKI_CARRIER || !enemyCanBeHit(e) || !hasHeldCargo(e))
			continue;
		const EnemyHurtBox cargo = heldCargoBox(e);
		const float dx = cargo.x - x, dy = cargo.y - y;
		if (dx * dx + dy * dy <= reach * reach)
			enemyHit(e, damage, CARGO_PART);
	}
}

const EnemyDef CARRIER_DEF = {
	.hp = 12, .contactDamage = CARRIER_DAMAGE,
	.init = [](Enemy& e, const Player&) {
		e.timer1 = CARGO_HP;
		animPlay(e.anim, CARRIER_HOLDING);
		animPlay(e.anim2, CARRIER_PROPELLER);
	},
	.update = update, .hurtBox = bodyBox,
	.extraContact = [](const Enemy& e, const Player& player, int damage) {
		return damage == 0 && hasHeldCargo(e) && enemyOverlapsPlayer(heldCargoBox(e), player) ? 3 : damage;
	},
	.debris = [](const Enemy& e) { debris(e.x, e.y, ganseki_carrierDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& ctx) {
		drawClip(e.anim, ctx.x + 1.0f, ctx.y + 17.0f, false, ctx.tint);
		if (!e.grounded)
			drawClip(e.anim2, ctx.x, ctx.y - 27.0f + e.scratch.origin.y, false, ctx.tint);
	},
	.drawMargin = 64.0f,
	.traceShotParts = traceParts,
	.damageShotPart = damagePart,
};

const ShotDef CARRIER_CARGO_DEF = { 144.0f, updateCargo, touchCargo, drawCargo, explodeCargo };
const ShotDef CARRIER_MISSILE_DEF = { 192.0f, updateMissile, touchMissile, drawMissile, explodeMissile };

}
