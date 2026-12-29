#include "collision_rect.h"
#include "enemy_exploding_platform.h"
#include "enemy_system.h"
#include "props.h"
#include "space_enemy_internal.h"
#include "space_progression.h"

namespace space::enemies {
namespace {

// exploding_platform.gd and exploding_platform.tscn.
constexpr int FIRST_PLATFORM_SOLID = sizeof(spaceDoors) / sizeof(*spaceDoors) + 1;
constexpr int MAX_PLATFORM_SOLIDS = 11; // slots 5..15 of props_world's 16 extra solids
int s_platformSolids;
u32 s_blastRng = 0xB6D3997Fu;

void spawnDebris(const Enemy& e)
{
	enemySpawnDebrisParts(e.x, e.y, explodingPlatformDebris, DEBRIS_SPACE_ENEMIES);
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
	drawEnemyClip(e, ctx, e.anim2, ctx.x, ctx.y + 25.0f, false, 1.0f, 2); // Jet light_mask.
	drawEnemyClip(e, ctx, e.anim, ctx.x, ctx.y);
}

} // namespace

void clearPlatformSolids()
{
	for (int i = 0; i < s_platformSolids; ++i)
		propsSetExtraSolid(FIRST_PLATFORM_SOLID + i, false, 0, 0, 0, 0);
	s_platformSolids = 0;
}

void syncPlatformSolids()
{
	clearPlatformSolids();
	int count = 0;
	for (const Enemy& e : enemyPool)
	{
		if (!explodingPlatform::isSolid(e))
			continue;
		if (count >= MAX_PLATFORM_SOLIDS)
			break;
		const collision::Rect box = explodingPlatform::solidBox(e);
		propsSetExtraSolid(FIRST_PLATFORM_SOLID + count, true, box.left, box.top, box.right, box.bottom);
		++count;
	}
	s_platformSolids = count;
}

const EnemyDef EXPLODING_PLATFORM_DEF = {
	.hp = 1, .contactDamage = 0,
	.init = init, .update = update,
	.hurtBox = hiddenBox,
	.extraContact = explodingPlatform::extraContact,
	.debris = [](const Enemy&) {},
	.draw = drawPlatform,
	.drawMargin = 48.0f, .fixedFacing = true, .noDrop = true,
	.customDeathDebris = true,
};

}
