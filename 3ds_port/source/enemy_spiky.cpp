#include <math.h>

#include "audio.h"
#include "enemy_spiky.h"
#include "fire_enemy_internal.h"
#include "gameplay_anims.h"
#include "intro_enemy_internal.h"

namespace {

constexpr float SPIKY_SPEED = 110.0f;
constexpr int SPIKY_TURN_TICKS = 12;
// spiky.tscn Damage: CircleShape2D radius 13.
constexpr float SPIKY_HURT_RADIUS = 13.0f;
// Narrower footprint to approximate the bottom of Spiky's circular shape.
constexpr WalkerBody SPIKY_BODY = { 9.0f, 31, 16.0f, 0.0f };

}

void enemySpikySpawn(float& x, float& y, bool& grounded, int direction, SpriteAnim& anim)
{
	animPlay(anim, SPIKY_ROLL);
	enemySnapWalker(x, y, grounded, direction, SPIKY_BODY);
}

void enemySpikyUpdate(float& x, float& y, float& vy, bool& grounded, int& direction,
                      int& turnTimer, SpriteAnim& anim, float dt, bool rideProps)
{
	if (turnTimer > 0)
		--turnTimer;
	if (enemyMoveWalker(x, y, vy, grounded, direction, direction * SPIKY_SPEED, dt, SPIKY_BODY,
	                    false, rideProps) &&
	    turnTimer == 0)
	{
		direction = -direction;
		turnTimer = SPIKY_TURN_TICKS;
		vy = -SPIKY_SPEED;
		grounded = false;
	}
	animAdvance(anim, gameplayAnims, gameplaySteps);
}

void enemySpikyBeginDeath(SpriteAnim& anim)
{
	animPlay(anim, SPIKY_DYING);
}

EnemyHurtBox enemySpikyHurtBox(float x, float y)
{
	return { x, y, SPIKY_HURT_RADIUS, SPIKY_HURT_RADIUS };
}

void enemySpikyDebris(float x, float y)
{
	enemySpawnDebrisParts(x, y, spikyDebris);
}

void enemySpikyDraw(const C2D_Image* images, const SpriteAnim& anim, float x, float y,
                    int direction, const C2D_ImageTint* tint)
{
	const GameplayStep& step = gameplaySteps[gameplayAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	C2D_Image image = images[step.rect];
	float side = direction > 0 ? -1.0f : 1.0f;
	C2D_DrawImageAt(image, roundf(x) + (step.centerX2 * side - image.subtex->width) * 0.5f,
	                roundf(y) + (step.centerY2 - image.subtex->height) * 0.5f, 0.0f, tint, side);
}

// ---- Stage rows -------------------------------------------------------------------------

namespace introEnemy {

namespace {

void initIntroSpiky(Enemy& e, const Player&)
{
	enemySpikySpawn(e.x, e.y, e.grounded, e.dir, e.anim);
}

void moveIntroSpiky(Enemy& e, float dt)
{
	enemySpikyUpdate(e.x, e.y, e.vy, e.grounded, e.dir, e.timer3, e.anim, dt, true);
}

void updateIntroSpiky(Enemy& e, const Player&, float dt) { moveIntroSpiky(e, dt); }

bool introSpikyHit(Enemy& e)
{
	if (e.hp != 0)
		return false;
	enemySpikyBeginDeath(e.anim);
	e.deathTimer = ENEMY_SPIKY_DEATH_TICKS;
	e.flash = 0;
	return true;
}

void introSpikyDebris(const Enemy& e) { enemySpikyDebris(e.x, e.y); }

void drawIntroSpiky(const Enemy& e, const EnemyDrawCtx& c)
{
	enemySpikyDraw(c.images, e.anim, c.x, c.y, e.dir, c.tint);
}

} // namespace

const EnemyDef SPIKY_DEF = {
	.hp = ENEMY_SPIKY_HP, .contactDamage = 4,
	.init = initIntroSpiky, .update = updateIntroSpiky, .updateDying = moveIntroSpiky,
	.hurtBox = [](const Enemy& e) { return enemySpikyHurtBox(e.x, e.y); },
	.onHit = introSpikyHit, .debris = introSpikyDebris, .draw = drawIntroSpiky,
	.drawMargin = 32.0f
};

} // namespace introEnemy

namespace fireEnemy {

namespace {

void initFireSpiky(Enemy& e, const Player& player)
{
	e.dir = player.x < e.x ? -1 : 1;
	enemySpikySpawn(e.x, e.y, e.grounded, e.dir, e.anim);
}

void moveFireSpiky(Enemy& e, float dt)
{
	enemySpikyUpdate(e.x, e.y, e.vy, e.grounded, e.dir, e.timer3, e.anim, dt, false);
}

void updateFireSpiky(Enemy& e, const Player&, float dt) { moveFireSpiky(e, dt); }

DefeatResult fireSpikyDefeat(Enemy& e)
{
	if (e.hp != 0 || e.deathTimer > 0)
		return DEFEAT_KILL;
	enemySpikyBeginDeath(e.anim);
	e.deathTimer = ENEMY_SPIKY_DEATH_TICKS;
	audioPlaySfx(SFX_ENEMY_HIT);
	return DEFEAT_DEFERRED;
}

void fireSpikyDebris(const Enemy& e) { spawnNearDebris(e.x, e.y, spikyDebris, DEBRIS_GAMEPLAY); }

void drawFireSpiky(const Enemy& e, const EnemyDrawCtx& c)
{
	enemySpikyDraw(c.images, e.anim, c.x, c.y, e.dir, c.tint);
}

} // namespace

const EnemyDef SPIKY_DEF = {
	.hp = ENEMY_SPIKY_HP, .contactDamage = FIRE_CONTACT_DAMAGE,
	.init = initFireSpiky, .update = updateFireSpiky, .updateDying = moveFireSpiky,
	.hurtBox = [](const Enemy& e) { return enemySpikyHurtBox(e.x, e.y); },
	.onDefeat = fireSpikyDefeat, .debris = fireSpikyDebris, .draw = drawFireSpiky,
	.drawMargin = FIRE_DRAW_MARGIN
};

} // namespace fireEnemy
