/* Ball De Voux, shared by the Intro and Fire stages: patrols and turns at walls and ledges.
 * One update drives both stages through BallParams; each stage keeps its own EnemyDef row
 * because the sprite sheet, hurt box and debris differ.
 */
#include <math.h>

#include "enemy_common.h"
#include "fire_enemy_internal.h"
#include "intro_enemy_internal.h"
#include "stage.h"

namespace {

constexpr int BALL_HP = 4;
constexpr int BALL_CONTACT_DAMAGE = 4;
constexpr int BALL_TURN_TICKS = 36;
constexpr float BALL_SPEED = 50.0f;
constexpr WalkerBody BALL_BODY = { 10.0f, 24, 37.0f, 0.0f };

struct BallParams
{
	int walkAnim, turnAnim;
	bool smoothSpeed;       // vx eases toward the target instead of jumping to it
	bool stopAtLedge;       // the walker itself reports ledges
	bool probeFloorAhead;   // look for missing floor 15 and 30 px ahead
	bool rideProps;
	bool advanceAfterTurnStart;
};

constexpr BallParams INTRO_PARAMS = { BALL_DE_VOUX_WALK, BALL_DE_VOUX_TURN,
                                      false, true, false, true, false };
constexpr BallParams FIRE_PARAMS = { FE_BALL_WALK, FE_BALL_TURN,
                                     true, false, true, false, true };

void introAdvance(SpriteAnim& anim) { introEnemy::advance(anim); }

bool noFloorAhead(const Enemy& e)
{
	int y0 = (int)floorf(e.y + 18.0f);
	int y1 = y0 + 40;
	int f1 = fireEnemy::feWorldFloor((int)floorf(e.x + e.dir * 15.0f), y0);
	int f2 = fireEnemy::feWorldFloor((int)floorf(e.x + e.dir * 30.0f), y0);
	return (f1 == STAGE_NO_ROW || f1 > y1) && (f2 == STAGE_NO_ROW || f2 > y1);
}

void initBall(Enemy& e, int walkAnim)
{
	e.dir = -1;
	animPlay(e.anim, walkAnim);
	enemySnapWalker(e.x, e.y, e.grounded, e.dir, BALL_BODY);
}

void updateBall(Enemy& e, float dt, const BallParams& p, void (*advance)(SpriteAnim&))
{
	bool turning = e.timer3 > 0;
	float speed = turning ? 0.0f : e.dir * BALL_SPEED;
	if (p.smoothSpeed)
	{
		e.vx += (speed - e.vx) * 0.8f;
		speed = e.vx;
	}
	bool blocked = enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, speed, dt, BALL_BODY,
	                               p.stopAtLedge, p.rideProps);
	if (turning)
	{
		advance(e.anim);
		if (--e.timer3 == 0)
		{
			e.dir = -e.dir;
			animPlay(e.anim, p.walkAnim);
		}
		return;
	}

	if (p.probeFloorAhead && e.grounded && noFloorAhead(e))
		blocked = true;
	if (blocked)
	{
		e.timer3 = BALL_TURN_TICKS;
		animPlay(e.anim, p.turnAnim);
		if (p.advanceAfterTurnStart)
			advance(e.anim);
	}
	else
		advance(e.anim);
}

} // namespace

namespace introEnemy {

namespace {

void initIntroBall(Enemy& e, const Player&) { initBall(e, INTRO_PARAMS.walkAnim); }

void updateIntroBall(Enemy& e, const Player&, float dt)
{
	updateBall(e, dt, INTRO_PARAMS, introAdvance);
}

EnemyHurtBox introBallHurtBox(const Enemy& e) { return { e.x, e.y - 3.0f, 10.0f, 12.0f }; }
void introBallDebris(const Enemy& e) { enemySpawnDebrisParts(e.x, e.y, ball_de_vouxDebris); }
void introBallOffset(const Enemy&, float&, float& y) { y += 7.0f; }

} // namespace

const EnemyDef BALL_DE_VOUX_DEF = {
	.hp = BALL_HP, .contactDamage = BALL_CONTACT_DAMAGE,
	.init = initIntroBall, .update = updateIntroBall, .hurtBox = introBallHurtBox,
	.debris = introBallDebris, .adjustDraw = introBallOffset, .drawMargin = 32.0f
};

} // namespace introEnemy

namespace fireEnemy {

namespace {

void initFireBall(Enemy& e, const Player&) { initBall(e, FIRE_PARAMS.walkAnim); }

void updateFireBall(Enemy& e, const Player&, float dt)
{
	updateBall(e, dt, FIRE_PARAMS, advanceFe);
}

EnemyHurtBox fireBallHurtBox(const Enemy& e) { return { e.x, e.y + 9.0f, 12.0f, 21.0f }; }
void fireBallDebris(const Enemy& e) { spawnNearDebris(e.x, e.y, feBallDebris, DEBRIS_FIRE_ENTITIES); }
void drawFireBall(const Enemy& e, const EnemyDrawCtx& c)
{
	drawStep(e.anim, e.x, e.y + 7.0f, c.ox, c.oy, c.tint, e.dir > 0);
}

} // namespace

const EnemyDef BALL_DEF = {
	.hp = BALL_HP, .contactDamage = BALL_CONTACT_DAMAGE,
	.init = initFireBall, .update = updateFireBall, .hurtBox = fireBallHurtBox,
	.debris = fireBallDebris, .draw = drawFireBall, .drawMargin = FIRE_DRAW_MARGIN
};

} // namespace fireEnemy
