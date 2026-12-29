/* Fire Stage Wall Cannon: aims at X and fires a fast shot. */
#include <math.h>

#include "audio.h"
#include "enemy_common.h"
#include "enemy_spiky.h"
#include "fire_enemy_internal.h"
#include "gameplay_anims.h"
#include "stage.h"
#include "vfx.h"

namespace fireEnemy {

namespace {

constexpr int CANNON_HP = 8;

void initCannon(Enemy& e, const Player&)
{
	e.scratch.cannon.angle = 4.712389f;
	e.timer1 = 120;
	e.timer2 = 150;
	animPlay(e.anim, FE_CANNON_IDLE);
	for (int push = 0; push < 24; ++push)
	{
		if (!stageBoxSolid(e.x - 10.0f, e.y - 16.0f, e.x + 10.0f, e.y - 4.0f))
			break;
		e.y += 1.0f;
	}
}

void updateCannon(Enemy& e, const Player& player, float)
{
	if (--e.timer2 <= 0)
	{
		e.flag = !e.flag;
		e.timer2 = 150;
	}
	if (!e.flag)
	{
		float aimX = (player.x - 4.0f) - e.x;
		float aimY = player.y - e.y;
		float target = atan2f(aimY, aimX) + 3.14159265f;
		if (target < 0.0f || target > 3.14159265f)
			e.scratch.cannon.angle += (target - e.scratch.cannon.angle) * 0.1f;
	}
	else if (!e.flag2)
		e.scratch.cannon.angle += (4.712389f - e.scratch.cannon.angle) * 0.1f;

	if (--e.timer1 <= 0)
	{
		e.timer1 = 120;
		float dirX = -cosf(e.scratch.cannon.angle);
		float dirY = -sinf(e.scratch.cannon.angle);
		float dx = player.x - e.x;
		float dy = (player.y - 16.0f) - (e.y - 10.0f);
		float along = dx * dirX + dy * dirY;
		float perp = fabsf(dx * dirY - dy * dirX);
		if (along > 0.0f && along <= 201.0f && perp <= 28.0f)
		{
			e.flag2 = true;
			animPlay(e.anim, FE_CANNON_SHOOT);
			audioPlaySfx(SFX_VILE_SHOT);
			e.timer3 = 12;
			e.state = 18;
		}
	}
	if (e.timer3 > 0 && --e.timer3 == 0)
	{
		float dirX = -cosf(e.scratch.cannon.angle);
		float dirY = -sinf(e.scratch.cannon.angle);
		spawnFeShot(true, e.x + dirX * 25.0f, e.y - 10.0f + dirY * 25.0f, dirX * 240.0f, dirY * 240.0f);
	}
	if (e.state > 0 && --e.state == 0)
	{
		e.flag2 = false;
		animPlay(e.anim, FE_CANNON_IDLE);
	}
	advanceFe(e.anim);
}

EnemyHurtBox cannonHurtBox(const Enemy& e) { return { e.x, e.y - 6.0f, 16.0f, 10.0f }; }
void cannonDebris(const Enemy& e) { spawnNearDebris(e.x, e.y, feCannonDebris, DEBRIS_FIRE_ENTITIES); }
void drawCannon(const Enemy& e, const EnemyDrawCtx& ctx)
{
	float ox = ctx.ox, oy = ctx.oy;
	const C2D_ImageTint* tint = ctx.tint;
	drawRect(FE_RECT_CANNON_MOUNT, e.x, e.y - 8.0f, ox, oy, false, tint);
	const FeStep& st = stepOf(e.anim);
	if (st.rect < 0)
		return;
	float lx = -17.735f + st.centerX2 * 0.5f;
	float ly = 1.075f + st.centerY2 * 0.5f;
	float c = cosf(e.scratch.cannon.angle), s = sinf(e.scratch.cannon.angle);
	float bx = e.x + lx * c - ly * s;
	float by = (e.y - 10.0f) + lx * s + ly * c;
	C2D_DrawImageAtRotated(feImage(st.rect), roundf(bx + ox), roundf(by + oy), 0.0f, e.scratch.cannon.angle, tint);
}

}

const EnemyDef CANNON_DEF = {
	.hp = CANNON_HP, .contactDamage = FIRE_CONTACT_DAMAGE,
	.init = initCannon, .update = updateCannon, .hurtBox = cannonHurtBox,
	.debris = cannonDebris, .draw = drawCannon,
	.drawMargin = FIRE_DRAW_MARGIN, .explosionDy = -8.0f, .dropDy = 20.0f,
	.standardDebrisDy = 11.0f,
};

} // namespace fireEnemy
