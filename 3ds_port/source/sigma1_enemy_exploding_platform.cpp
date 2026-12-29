/* Sigma 1 ExplodingPlatform (scenes/Objects/exploding_platform.tscn).
 * Publishes active platform solids into sigma1::gimmicks's stage solid array instead of
 * props_world extra slots so Sigma 1's vertical shaft can hold 6+ platforms simultaneously.
 */
#include "collision_rect.h"
#include "enemy_exploding_platform.h"
#include "enemy_system.h"
#include "game_state.h"
#include "sigma1_enemies.h"
#include "sigma1_enemy_internal.h"

namespace sigma1::enemies {
namespace {

u32 s_blastRng = 0x51A1E97Fu;

void spawnDebris(const Enemy& e)
{
	enemySpawnDebrisParts(e.x, e.y, explodingPlatformDebris, DEBRIS_SIGMA1_ENEMIES);
}

constexpr explodingPlatform::Art ART = {
	EXPLODING_PLATFORM_DEFAULT, EXPLODING_PLATFORM_COUNTDOWN, EXPLODING_PLATFORM_JET,
	advance, spawnDebris,
};

void init(Enemy& e, const Player&)
{
	explodingPlatform::init(e, ART);
}

void update(Enemy& e, const Player& player, float)
{
	explodingPlatform::update(e, player, ART, s_blastRng);
}

void drawPlatform(const Enemy& e, const EnemyDrawCtx& ctx)
{
	if (explodingPlatform::exploded(e))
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
		if (!explodingPlatform::isSolid(e))
			continue;
		const collision::Rect box = explodingPlatform::solidBox(e);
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
	.extraContact = explodingPlatform::extraContact,
	.debris = [](const Enemy&) {},
	.draw = drawPlatform,
	.drawMargin = 48.0f,
	.fixedFacing = true,
	.noDrop = true,
	.customDeathDebris = true,
};

} // namespace sigma1::enemies
