#include <math.h>

#include "air_enemy_internal.h"
#include "audio.h"
#include "enemy_catalog.h"
#include "props.h"

namespace air::enemies {
namespace {

// air_cannon.tscn and air_cannon.gd.
constexpr float PI = 3.14159265f;
constexpr float RADIUS = 11.0f;
constexpr float HOVER_SPEED = 20.0f;
constexpr float HOVER_RANGE = 2.0f;
constexpr float VIEW_DISTANCE = 250.0f;
constexpr float SCREEN_MARGIN = 10.0f;
constexpr float SHOT_SPEED = 240.0f; // Same directed projectile as Fire's Wall Cannon.
constexpr float SPRITE_Y = 1.0f;
constexpr float ART_OFFSET_X = -0.55f;
constexpr float ART_OFFSET_Y = -1.51f; // Sprite offset plus half the 48 px frame.
constexpr float MUZZLE_X = -16.0f;
constexpr float MUZZLE_Y = -1.0f;
constexpr float JET_Y = 23.0f;
constexpr int ATTACK_TICKS = 144;
constexpr int OPEN_TICKS = 66;
constexpr int REST_TICKS = 150;
constexpr int MIN_CLOSED_TICKS = 60;
constexpr int CLOSED_TICK_RANGE = 61;
constexpr int FINAL_CLOSE_FRAME = 4;
constexpr int FINAL_SHOOT_FRAME = 10;

void init(Enemy& e, const Player&)
{
	e.scratch.airCannon = { e.y, 0.0f, -1.57f, 0 };
	e.dir = 1;
	e.timer1 = ATTACK_TICKS;
	e.timer2 = REST_TICKS;
	animPlay(e.anim, CANNON_IDLE);
	animPlay(e.anim2, CANNON_JET);
}

bool armored(const Enemy& e)
{
	return e.anim.id == CANNON_IDLE;
}

void open(Enemy& e)
{
	animPlay(e.anim, CANNON_OPEN);
	e.scratch.airCannon.openTicks = OPEN_TICKS;
}

void onArmorHit(Enemy& e, BusterCharge charge)
{
	if (charge == BusterCharge::None)
		return;
	e.timer2 = e.timer3 = 0;
	e.flag = false;
	open(e);
}

void fire(const Enemy& e)
{
	const AirCannonState& state = e.scratch.airCannon;
	const float c = cosf(state.rotation), s = sinf(state.rotation);
	const float x = e.x + MUZZLE_X * c - MUZZLE_Y * s;
	const float y = e.y + SPRITE_Y + MUZZLE_X * s + MUZZLE_Y * c;
	fireEnemy::spawnFeShot(true, x, y, cosf(state.aimAngle) * SHOT_SPEED,
	                       sinf(state.aimAngle) * SHOT_SPEED);
	audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
}

void tickAttack(Enemy& e, bool visible, bool targetInRange)
{
	auto& state = e.scratch.airCannon;
	if (e.timer3 > 0)
		--e.timer3;
	if (e.timer2 > 0 && --e.timer2 == 0)
	{
		e.timer2 = REST_TICKS;
		if (visible && e.timer3 == 0 && !state.openTicks && e.anim.id != CANNON_SHOOTING)
			e.flag = !e.flag;
	}
	if (--e.timer1 == 0)
	{
		e.timer1 = ATTACK_TICKS;
		if (visible && !e.flag && e.timer3 == 0)
			open(e);
	}
	if (state.openTicks > 0 && --state.openTicks == 0)
	{
		if (visible && targetInRange)
		{
			animPlay(e.anim, CANNON_SHOOTING);
			fire(e);
		}
		else if (visible)
			animPlay(e.anim, CANNON_CLOSE);
		if (visible && e.timer3 == 0)
			e.timer3 = MIN_CLOSED_TICKS + (e.spawnIndex * 17) % CLOSED_TICK_RANGE;
	}
}

void hover(Enemy& e, float dt)
{
	if (!armored(e))
		e.vy *= 0.9f;
	else if ((e.y - e.scratch.airCannon.spawnY) * e.dir >= HOVER_RANGE)
		e.dir = -e.dir;
	else
		e.vy += (HOVER_SPEED * e.dir - e.vy) * 0.05f;
	const float nextY = e.y + e.vy * dt;
	if (!worldBoxSolid(e.x - RADIUS, nextY - RADIUS, e.x + RADIUS, nextY + RADIUS))
		e.y = nextY;
	else
		e.vy = 0.0f;
}

void update(Enemy& e, const Player& player, float dt)
{
	auto& state = e.scratch.airCannon;
	const bool visible = enemyNearView(e.x, e.y, SCREEN_MARGIN);
	const float playerX = player.x - PLAYER_GODOT_X_OFFSET;
	const float dx = playerX - e.x;
	const float dy = player.y - state.spawnY;
	const bool targetInRange = dx * dx + dy * dy < VIEW_DISTANCE * VIEW_DISTANCE;
	if (visible && !e.flag && targetInRange)
	{
		state.aimAngle = atan2f(player.y - e.y, dx + 15.0f);
		state.rotation += remainderf(state.aimAngle + PI - state.rotation, 2.0f * PI) * 0.1f;
	}
	if (!visible || (e.anim.id == CANNON_CLOSE && e.anim.frame == FINAL_CLOSE_FRAME) ||
	    (e.anim.id == CANNON_SHOOTING && e.anim.frame == FINAL_SHOOT_FRAME))
		animPlay(e.anim, CANNON_IDLE);
	tickAttack(e, visible, targetInRange);
	hover(e, dt);
	advance(e.anim);
	advance(e.anim2);
}

void draw(const Enemy& e, const EnemyDrawCtx& ctx)
{
	C2D_ImageTint jetTint;
	C2D_PlainImageTint(&jetTint, C2D_Color32(255, 255, 255, 83), 0.0f);
	drawClip(e.anim2, ctx.x, ctx.y + JET_Y, &jetTint);
	drawClip(e.anim, ctx.x, ctx.y + SPRITE_Y, ctx.tint, e.scratch.airCannon.rotation,
	         ART_OFFSET_X, ART_OFFSET_Y);
}

}

const EnemyDef AIR_CANNON_DEF = {
	.hp = 2, .contactDamage = 4,
	.init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y, RADIUS, RADIUS }; },
	.bodyArmored = armored, .onArmorHit = onArmorHit,
	.debris = [](const Enemy& e) { enemySpawnDebrisParts(e.x, e.y, cannonDebris, DEBRIS_AIR_ENEMIES); },
	.draw = draw,
	.drawMargin = 32.0f,
	.dropAtSpawn = true,
	.weakToSpace = true,
};

}
