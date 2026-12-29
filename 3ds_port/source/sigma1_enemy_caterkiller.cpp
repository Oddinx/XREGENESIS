/* Caterkiller wall crawler and killer_shot (scenes/Enemies/caterkiller.tscn, scripts/Enemies/caterkiller.gd). */
#include <math.h>

#include "audio.h"
#include "camera.h"
#include "collision_rect.h"
#include "enemy_system.h"
#include "game_state.h"
#include "props.h"
#include "sigma1_enemy_internal.h"
#include "stage.h"

namespace sigma1::enemies {
namespace {

constexpr int CATER_HP = 8;
constexpr int CATER_CONTACT_DAMAGE = 4;
constexpr int SHOT_DAMAGE = 3;
constexpr float CATER_SPEED = 140.0f;
constexpr float SHOT_SPEED = 80.0f;
constexpr float SHOT_RADIUS = 4.0f;
constexpr float SHOOT_RANGE = 300.0f;
constexpr float SOUND_RANGE = 400.0f;
constexpr int SHOOT_INTERVAL_TICKS = 90; // shootTimer 1.5 s
constexpr int SHOT_LIFE_TICKS = 150;     // timer 2.5 s
constexpr int SHOT_HIT_LIFE_TICKS = 20;

bool activeShotExists(int spawnIndex)
{
	const int cap = enemyShotsCapacity();
	for (int i = 0; i < cap; ++i)
	{
		const Shot& s = enemyShotAt(i);
		if (s.active && s.kind == SHOT_CATERKILLER && !s.hit && s.motionTicks == spawnIndex)
			return true;
	}
	return false;
}

bool bodyHitsWorld(float x, float y, int dir)
{
	const float cx = x + (dir < 0 ? -5.25f : 6.0f);
	return worldBoxSolid(cx - 5.25f, y - 9.0f, cx + 5.25f, y + 9.0f);
}

void init(Enemy& e, const Player&)
{
	e.vy = 0.0f;
	e.timer1 = SHOOT_INTERVAL_TICKS;
	e.flag = false;  // shooting
	e.flag2 = true;  // canShoot
	animPlay(e.anim, CATER_IDLE);
	animPlay(e.anim2, CATER_EYE_IDLE);
}

void fireShot(const Enemy& e, const Player& player)
{
	const float sx = e.x + (e.dir < 0 ? -7.0f : 7.0f);
	const float sy = e.y;
	const float px = player.x - PLAYER_GODOT_X_OFFSET;
	const float dx = px + 15.0f - sx;
	const float dy = player.y - 8.0f - sy;
	const float len = hypotf(dx, dy);
	const float scale = len > 0.0f ? SHOT_SPEED / len : 0.0f;
	enemyShotSpawn({
		true, SHOT_CATERKILLER, false,
		sx, sy, 0.0f, 0.0f, dx * scale, dy * scale,
		SHOT_LIFE_TICKS, { KILLER_SHOT_FLY, 0, 0 }, e.spawnIndex,
	});
	const float dpx = e.x - px, dpy = e.y - player.y;
	if (dpx * dpx + dpy * dpy < SOUND_RANGE * SOUND_RANGE)
	{
		cameraShake(0.7f);
		audioPlaySfx(SFX_ENEMY_SOUND2);
	}
}

void update(Enemy& e, const Player& player, float dt)
{
	const float px = player.x - PLAYER_GODOT_X_OFFSET;
	if (--e.timer1 <= 0)
	{
		e.timer1 = SHOOT_INTERVAL_TICKS;
		const float dx = e.x - px, dy = e.y - player.y;
		if (e.vy <= 0.5f && dx * dx + dy * dy < SHOOT_RANGE * SHOOT_RANGE &&
		    !activeShotExists(e.spawnIndex))
			e.flag = true;
	}

	const collision::Rect pRect = collision::playerRect(player);
	const float rx = e.x + (e.dir < 0 ? -9.0f : 9.0f);
	const bool seesDown = player.hp > 0 && rx >= pRect.left && rx <= pRect.right &&
	                      pRect.bottom >= e.y + 10.0f && pRect.top <= e.y + 125.0f;
	const bool seesUp = player.hp > 0 && rx >= pRect.left && rx <= pRect.right &&
	                    pRect.bottom >= e.y - 122.0f && pRect.top <= e.y - 10.0f;

	const float wx = e.x + (e.dir < 0 ? -10.0f : 10.0f);
	const bool worldDown = worldBoxSolid(wx, e.y + 9.0f, wx + 1.0f, e.y + 19.0f);
	const bool worldUp = worldBoxSolid(wx, e.y - 19.0f, wx + 1.0f, e.y - 9.0f);

	const float inLeft = e.dir < 0 ? e.x : e.x - 10.0f;
	const float inRight = e.dir < 0 ? e.x + 10.0f : e.x;
	const bool insideUp = worldBoxSolid(inLeft, e.y - 25.0f, inRight, e.y - 24.0f);
	const bool insideDown = worldBoxSolid(inLeft, e.y + 22.0f, inRight, e.y + 23.0f);

	if (!e.flag)
	{
		float targetVy = 0.0f;
		if (seesDown && !worldDown && insideDown)
			targetVy = CATER_SPEED;
		else if (seesUp && !worldUp && insideUp)
			targetVy = -CATER_SPEED;
		e.vy += (targetVy - e.vy) * (dt * 3.0f);
		if ((e.vy > 0.0f && (worldDown || !insideDown)) ||
		    (e.vy < 0.0f && (worldUp || !insideUp)))
			e.vy = 0.0f;
	}
	else
		e.vy = 0.0f;

	if (e.vy != 0.0f)
	{
		const float nextY = e.y + e.vy * dt;
		if (!bodyHitsWorld(e.x, nextY, e.dir))
			e.y = nextY;
		else
			e.vy = 0.0f;
	}

	if (e.flag)
	{
		animPlay(e.anim, CATER_SHOOT);
		animPlay(e.anim2, CATER_EYE_SHOOT);
		if (e.anim2.frame == 2 && e.flag2)
		{
			e.flag2 = false;
			fireShot(e, player);
		}
		if (e.anim2.frame == 4)
		{
			e.flag = false;
			e.flag2 = true;
		}
	}
	else if (e.vy > 0.5f)
	{
		animPlay(e.anim, CATER_MOVING);
		animPlay(e.anim2, CATER_EYE_MOVING);
	}
	else
	{
		animPlay(e.anim, CATER_IDLE);
		animPlay(e.anim2, CATER_EYE_IDLE);
	}

	advance(e.anim);
	advance(e.anim2);
}

EnemyHurtBox hurtBox(const Enemy& e)
{
	return { e.x + (e.dir < 0 ? -9.0f : 9.0f), e.y, 10.0f, 10.0f };
}

void drawCaterkiller(const Enemy& e, const EnemyDrawCtx& ctx)
{
	const bool right = e.dir > 0;
	const bool lit = gameState.lightsEnabled;
	const bool flip = right && !lit;
	const auto& origin = caterkillerOrigins[right];
	const auto drawPart = [&](const SpriteAnim& anim, float ox, float oy)
	{
		const int raw = steps[clips[anim.id].start + anim.frame].rect;
		const C2D_Image sprite = image(lit ? caterkillerLitRects[right][raw] : raw);
		const float w = sprite.subtex->width;
		const float h = sprite.subtex->height;
		const float x = floorf(ctx.x + ox - w * 0.5f + 0.5f);
		const float y = floorf(ctx.y + oy - h * 0.5f + 0.5f);
		C2D_DrawImageAt(sprite, x + (flip ? w : 0.0f), y, 0.0f, ctx.tint, flip ? -1.0f : 1.0f);
	};
	drawPart(e.anim, origin[0], origin[1]);
	drawPart(e.anim2, origin[2], origin[3]);
}

void startShotHit(Shot& s)
{
	s.hit = true;
	s.vx = s.vy = 0.0f;
	s.life = SHOT_HIT_LIFE_TICKS;
	animPlay(s.anim, KILLER_SHOT_HIT);
}

void updateShot(Shot& s, float dt)
{
	if (s.hit)
	{
		if (advance(s.anim))
			s.active = false;
		return;
	}
	if (s.life <= 1)
	{
		startShotHit(s);
		return;
	}
	s.vx += (s.targetVx - s.vx) * 0.8f;
	s.vy += (s.targetVy - s.vy) * 0.8f;
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	advance(s.anim);
	if (worldBoxSolid(s.x - SHOT_RADIUS, s.y - SHOT_RADIUS, s.x + SHOT_RADIUS, s.y + SHOT_RADIUS))
		startShotHit(s);
}

void touchShot(Shot& s, Player* player)
{
	if (s.hit)
		return;
	if (enemyOverlapsPlayer({ s.x, s.y, SHOT_RADIUS, SHOT_RADIUS }, *player))
	{
		playerDamage(player, SHOT_DAMAGE, s.x);
		startShotHit(s);
	}
}

void drawShot(const Shot& s, const C2D_Image*, float ox, float oy)
{
	const auto& step = steps[clips[s.anim.id].start + s.anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = image(step.rect);
	const float x = floorf(s.x + ox + (step.centerX2 - sprite.subtex->width) * 0.5f + 0.5f);
	const float y = floorf(s.y + oy + (step.centerY2 - sprite.subtex->height) * 0.5f + 0.5f);
	C2D_DrawImageAt(sprite, x, y, 0.0f);
}

} // namespace

const EnemyDef CATERKILLER_DEF = {
	.hp = CATER_HP,
	.contactDamage = CATER_CONTACT_DAMAGE,
	.init = init,
	.update = update,
	.hurtBox = hurtBox,
	.debris = [](const Enemy& e) {
		enemySpawnDebrisParts(e.x, e.y, caterkillerDebris, DEBRIS_SIGMA1_ENEMIES);
	},
	.draw = drawCaterkiller,
	.drawMargin = 32.0f,
	.fixedFacing = true,
};

const ShotDef CATERKILLER_SHOT_DEF = {
	96.0f, updateShot, touchShot, drawShot, nullptr,
};

} // namespace sigma1::enemies
