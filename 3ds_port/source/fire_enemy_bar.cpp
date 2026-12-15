/* Fire Stage Bar Waying: drops from the ceiling and becomes a solid pillar. */
#include <math.h>

#include "audio.h"
#include "enemy_common.h"
#include "enemy_spiky.h"
#include "fire_enemy_internal.h"
#include "gameplay_anims.h"
#include "stage.h"
#include "vfx.h"

namespace fireEnemy {

constexpr int BAR_HP = 16;

namespace {

constexpr float BAR_DROP_Y[12] = {
	-65.5f, -65.5f, -61.0f, -55.0f, -48.0f, -41.0f,
	-34.0f, -27.0f, -19.0f, -12.0f, -6.0f, 0.0f
};

}

Rect barSolidRect(const Enemy& e)
{
	int f = e.state == 2 ? 11 : (e.anim.frame < 12 ? e.anim.frame : 11);
	float cy = e.y + BAR_DROP_Y[f];
	// bar_waying.tscn CollisionShape2D: CapsuleShape2D radius 10, height 98.
	return { e.x - 10.0f, cy - 49.0f, e.x + 10.0f, cy + 49.0f };
}

namespace {

void initBar(Enemy& e, const Player&)
{
	e.state = 0;
	animPlay(e.anim, FE_BAR_START);
}

void updateBar(Enemy& e, const Player& player, float)
{
	if (e.state == 3)
	{
		if (e.timer1 % 18 == 0)
		{
			audioPlaySfx(SFX_ENEMY_EXPLOSION);
			vfxSpawnExplosion(e.x + ((e.timer1 % 36 == 0) ? 10.0f : -10.0f), e.y - 16.0f + (e.timer1 % 40));
		}
		if (--e.timer1 <= 0)
			enemyKill(e);
		return;
	}
	if (e.state == 0)
	{
		Rect pr = playerRect(player);
		Rect trig = { e.x - 180.0f, e.y - 43.0f, e.x + 182.0f, e.y + 46.0f };
		if (player.hp > 0 && overlap(pr, trig))
		{
			e.state = 1;
			animPlay(e.anim, FE_BAR_DROP);
		}
	}
	else if (e.state == 1)
	{
		advanceFe(e.anim);
		if (e.anim.frame >= 16)
		{
			e.state = 2;
			animPlay(e.anim, FE_BAR_END);
		}
	}
	else
		advanceFe(e.anim);
}

EnemyHurtBox barHurtBox(const Enemy& e)
{
	if (e.state == 0)
		return { e.x, e.y - 32.0f, 15.0f, 16.0f };
	int f = e.state == 2 ? 11 : (e.anim.frame < 12 ? e.anim.frame : 11);
	return { e.x, e.y + BAR_DROP_Y[f], 14.0f, 46.0f };
}
bool barProtected(const Enemy& e) { return e.state == 0; }

// bar_waying.tscn Damage has collision_mask = 4 (player shots only), so contactDamage is 0.

DefeatResult barDefeat(Enemy& e)
{
	if (e.state == 3)
		return DEFEAT_KILL;
	e.state = 3;
	e.timer1 = 72;
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	return DEFEAT_DEFERRED_SOLIDS;
}

void barDebris(const Enemy& e) { spawnNearDebris(e.x, e.y, feBarDebris, DEBRIS_FIRE_ENTITIES); }
void drawBar(const Enemy& e, const EnemyDrawCtx& c)
{
	if (e.state == 3 && (c.tick / 2) % 2 == 0)
		return;
	drawStep(e.anim, e.x, e.y, c.ox, c.oy, c.tint, false);
}

}

const EnemyDef BAR_DEF = {
	.hp = BAR_HP, .contactDamage = 0,
	.init = initBar, .update = updateBar, .hurtBox = barHurtBox,
	.bodyArmored = barProtected, .onDefeat = barDefeat,
	.debris = barDebris, .draw = drawBar, .drawMargin = FIRE_DRAW_MARGIN
};

} // namespace fireEnemy
