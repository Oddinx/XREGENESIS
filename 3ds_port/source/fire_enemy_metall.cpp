/* Metall in Fire and Swamp: hides under its helmet and reacts to X's facing. */
#include <math.h>

#include "audio.h"
#include "enemy_catalog.h"
#include "enemy_common.h"
#include "fire_enemy_internal.h"
#include "vfx.h"

namespace fireEnemy {

namespace {

constexpr int METALL_HP = 2;
constexpr WalkerBody METALL_BODY = { 8.0f, 16, 0.0f, 0.0f };
constexpr WalkerBody SWAMP_METALL_BODY = { 8.0f, 16, 0.0f, 0.0f, true };
constexpr int EXPOSE_TICKS = 12; // protectedHitTimer in metall.tscn
constexpr float EXPOSE_SPEED = -200.0f;

struct MetallClips { int hiding, unhiding, walking, exposed; };
constexpr MetallClips UNBURNT = { FE_METALL_HIDING, FE_METALL_UNHIDING, FE_METALL_WALKING, FE_METALL_EXPOSED };
constexpr MetallClips BURNT = {
	FE_METALL_BURNT_HIDING, FE_METALL_BURNT_UNHIDING, FE_METALL_BURNT_WALKING, FE_METALL_BURNT_EXPOSED
};

const MetallClips& clipsFor(const Enemy& e) { return e.state ? BURNT : UNBURNT; }

void initMetall(Enemy& e, const WalkerBody& body)
{
	e.dir = -1;
	animPlay(e.anim, FE_METALL_HIDING);
	e.timer1 = 72;
	enemySnapWalker(e.x, e.y, e.grounded, e.dir, body);
}

void stepExposed(Enemy& e, float dt, const WalkerBody& body)
{
	--e.hurtTimer;
	e.vy += (EXPOSE_SPEED - e.vy) * 0.7f;
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt, body, false, false);
	advanceFe(e.anim);
}

void updateMetall(Enemy& e, const Player& player, float dt, const WalkerBody& body)
{
	const auto& clips = clipsFor(e);
	bool toLeft = e.x < player.x + 16.0f;
	e.dir = toLeft ? 1 : -1;
	bool playerLeft = player.facing < 0;

	if (e.hurtTimer > 0)
	{
		stepExposed(e, dt, body);
		return;
	}

	if (e.timer1 > 0 && --e.timer1 == 0)
	{
		float dx = (player.x - e.x) * e.dir;
		float dy = fabsf((player.y - 16.0f) - (e.y - 11.0f));
		if (dx >= 8.0f && dx <= 64.0f && dy < 28.0f)
		{
			animPlay(e.anim, clips.unhiding);
			e.flag2 = true;
			if (e.timer3 <= 0)
				e.timer3 = 30;
		}
		else
			e.timer1 = 72;
	}
	if (e.timer3 > 0 && --e.timer3 == 0)
	{
		float sx = e.x + e.dir * 3.0f;
		float sy = e.y - 3.0f;
		spawnFeShot(false, sx, sy, e.dir * 145.0f, -145.0f / 3.0f);
		audioPlaySfx(SFX_VILE_SHOT);
		e.timer2 = 36;
	}
	if (e.timer2 > 0 && --e.timer2 == 0)
		e.flag2 = false;

	if (e.flag && (e.anim.id == clips.walking || (e.anim.id == clips.unhiding && e.anim.frame >= 6)))
	{
		if (e.grounded || e.vx != 0.0f)
		{
			animPlay(e.anim, clips.walking);
			e.vx += (e.dir * 110.0f - e.vx) * 0.1f;
		}
	}

	if (!e.flag2)
	{
		bool playerLookingAway = (playerLeft && !toLeft) || (!playerLeft && toLeft);
		bool playerLookingAt = (playerLeft && toLeft) || (!playerLeft && !toLeft);
		if (playerLookingAway && !e.flag)
		{
			e.flag = true;
			e.timer1 = 0;
			animPlay(e.anim, clips.unhiding);
		}
		else if (playerLookingAt && e.anim.id != clips.hiding && e.grounded)
		{
			e.flag = false;
			e.vx = 0.0f;
			if (e.timer1 <= 0)
				e.timer1 = 72;
			animPlay(e.anim, clips.hiding);
		}
	}

	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, e.vx, dt, body, false, false);
	advanceFe(e.anim);
}

EnemyHurtBox metallHurtBox(const Enemy& e) { return { e.x, e.y - 8.0f, 9.0f, 8.0f }; }
bool metallProtected(const Enemy& e)
{
	const auto& clips = clipsFor(e);
	bool vuln = e.hurtTimer > 0 || (e.anim.id == clips.exposed && e.anim.frame > 0) ||
	            (e.anim.id == clips.hiding && e.anim.frame < 3) ||
	            (e.anim.id == clips.unhiding && e.anim.frame > 0) ||
	            e.anim.id == clips.walking;
	return !vuln;
}

void exposeMetall(Enemy& e)
{
	if (!e.state)
	{
		const int smoke = vfxFindAnim("dashSmoke");
		if (smoke >= 0)
			vfxSpawn(smoke, e.x - 8.0f, e.y - 11.0f, 0.0f, -10.0f, 0, vfxAnimLength(smoke));
		e.state = 1; // the charred sprite set stays active until this Metall despawns
	}
	e.vx = 0.0f;
	e.flag = e.flag2 = false;
	e.timer1 = e.timer2 = e.timer3 = 0;
	e.hurtTimer = EXPOSE_TICKS;
	animPlay(e.anim, BURNT.exposed);
}

void metallDebris(const Enemy& e) { spawnNearDebris(e.x, e.y, feMetallDebris, DEBRIS_FIRE_ENTITIES); }
void drawMetall(const Enemy& e, const EnemyDrawCtx& c)
{
	drawStep(e.anim, e.x, e.y - 17.0f, c.ox, c.oy, c.tint, e.dir > 0);
}

}

const EnemyDef METALL_DEF = {
	.hp = METALL_HP, .contactDamage = FIRE_CONTACT_DAMAGE,
	.init = [](Enemy& e, const Player&) { initMetall(e, METALL_BODY); },
	.update = [](Enemy& e, const Player& player, float dt) { updateMetall(e, player, dt, METALL_BODY); },
	.hurtBox = metallHurtBox,
	.bodyArmored = metallProtected,
	.onArmorHit = [](Enemy& e, BusterCharge charge) {
		if (charge != BusterCharge::None)
			exposeMetall(e);
	},
	.debris = metallDebris, .draw = drawMetall,
	.drawMargin = FIRE_DRAW_MARGIN, .explosionDy = -10.0f,
	.onSaberGuard = exposeMetall,
};

const EnemyDef SWAMP_METALL_DEF = [] {
	EnemyDef def = METALL_DEF;
	def.init = [](Enemy& e, const Player&) { initMetall(e, SWAMP_METALL_BODY); };
	def.update = [](Enemy& e, const Player& player, float dt) { updateMetall(e, player, dt, SWAMP_METALL_BODY); };
	def.debris = [](const Enemy& e) {
		if (enemyNearView(e.x, e.y, 32.0f))
			enemySpawnDebrisParts(e.x, e.y, feMetallDebris, DEBRIS_FIRE_ENTITIES);
	};
	return def;
}();

} // namespace fireEnemy
