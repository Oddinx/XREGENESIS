#include <math.h>

#include "audio.h"
#include "props.h"
#include "stage.h"
#include "swamp_boss_data.h"
#include "tex_loader.h"
#include "train_enemy_internal.h"

namespace train::enemies {
namespace {

constexpr float CHASE_SPEED = 85.0f;
constexpr float RETURN_SPEED = 100.0f;
constexpr float CHASE_LIMIT = 150.0f;
constexpr int SPAWN_REST_TICKS = 90;
constexpr int REST_TICKS = 72;
constexpr int SMOKE_TICKS = 12;
constexpr float BOMB_RADIUS = 7.0f;
constexpr float BOMB_SPEED = 200.0f;
constexpr int BOMB_FUSE_TICKS = 120;
constexpr int BOMB_LIFE_TICKS = 300;
constexpr int BOMB_DAMAGE = 3;
constexpr WalkerBody BOMB_BODY = { BOMB_RADIUS, 14, 0.0f, 0.0f };

enum Phase { CHASE, REST_AFTER_BOMB, RETURN, REST_AT_SPAWN };

C3D_Tex s_bombTexture;
Tex3DS_SubTexture s_bombRects[SWAMP_BOSS_BEAM_RECT_START];

void dropBomb(const Enemy& e, const Player& player)
{
	const float dx = e.x - player.x, dy = e.y - 15.0f - player.y;
	if (dx * dx + dy * dy > 400.0f * 400.0f)
		return;
	Shot shot = {};
	shot.kind = SHOT_TRAIN_COPTER_BOMB;
	shot.x = e.x;
	shot.y = e.y - 15.0f;
	shot.life = BOMB_LIFE_TICKS;
	shot.anim.id = SB_COPTER;
	enemyShotSpawn(shot);
}

void move(Enemy& e, float dt, float vx, float vy)
{
	e.vx += (vx - e.vx) * 0.8f;
	e.vy += (vy - e.vy) * 0.8f;
	const float x = e.x + e.vx * dt;
	const float y = e.y + e.vy * dt;
	if (!worldBoxSolid(x - 11.0f, e.y - 10.0f, x + 11.0f, e.y + 12.0f))
		e.x = x;
	if (!worldBoxSolid(e.x - 11.0f, y - 10.0f, e.x + 11.0f, y + 12.0f))
		e.y = y;
	if (++e.timer3 == SMOKE_TICKS)
	{
		e.timer3 = 0;
		smallSmoke(e.x - 8.0f, e.y + 10.0f);
	}
}

void rest(Enemy& e, Phase phase)
{
	e.state = phase;
	e.timer1 = REST_TICKS;
	e.vx = e.vy = 0.0f;
}

void update(Enemy& e, const Player& player, float dt)
{
	advance(e.anim);
	if (e.timer1 > 0 && --e.timer1 != 0)
		return;
	if (e.state == REST_AFTER_BOMB)
		e.state = RETURN;
	else if (e.state == REST_AT_SPAWN)
		e.state = CHASE;

	const float toSpawnX = e.scratch.origin.x - e.x;
	const float toSpawnY = e.scratch.origin.y - e.y;
	if (e.state == RETURN)
	{
		if (fabsf(toSpawnX) <= 2.0f && fabsf(toSpawnY) <= 2.0f)
			rest(e, REST_AT_SPAWN);
		else
			move(e, dt, copysignf(RETURN_SPEED, toSpawnX), copysignf(RETURN_SPEED, toSpawnY));
		return;
	}

	const float dx = player.x - 1.0f - e.x;
	const float dy = player.y - 50.0f - e.y;
	const bool close = fabsf(dx) < 35.0f && fabsf(dy) < 35.0f;
	if (close || fabsf(toSpawnX) > CHASE_LIMIT || fabsf(toSpawnY) > CHASE_LIMIT)
	{
		rest(e, REST_AFTER_BOMB);
		if (fabsf(dy) < 180.0f)
			dropBomb(e, player);
		return;
	}

	const float factor = CHASE_SPEED / hypotf(dx, dy);
	float vy = dy * factor;
	const int column = (int)floorf(e.x);
	const int rayStart = (int)floorf(e.y) + 1;
	if (worldColumnSolid(column, rayStart, rayStart + 46))
		vy = -CHASE_SPEED;
	else if (fabsf(dx) > 100.0f)
		vy *= 0.9f;
	move(e, dt, dx * factor, vy);
}

void explodeBomb(Shot& s)
{
	s.hit = true;
	s.anim = { SB_COPTER_COUNTDOWN, 3, 0 };
	s.vy = 0.0f;
	audioPlaySfx(SFX_SMALL_BOMB);
	vfxSpawnExplosion(s.x, s.y + 18.0f);
}

void updateBomb(Shot& s, float dt)
{
	if (!s.hit)
	{
		const bool falling = s.anim.id == SB_COPTER;
		if (falling)
			s.vy += (BOMB_SPEED - s.vy) * 0.8f;
		const float feet = s.y + BOMB_RADIUS;
		const float next = feet + s.vy * dt;
		const int floor = enemyWalkerFloor(s.x, BOMB_BODY, (int)ceilf(feet), (int)floorf(next));
		const bool landed = floor != STAGE_NO_ROW;
		s.y = (landed ? (float)floor : next) - BOMB_RADIUS;
		if (landed)
			s.vy = 0.0f;
		if (falling && (landed || ++s.motionTicks >= BOMB_FUSE_TICKS))
			animPlay(s.anim, SB_COPTER_COUNTDOWN);
	}
	animAdvance(s.anim, swampBossAnims, swampBossSteps);
	if (s.anim.id == SB_COPTER_COUNTDOWN && s.anim.frame == 3 && !s.hit)
		explodeBomb(s);
	if (s.anim.id == SB_COPTER_COUNTDOWN && s.anim.frame >= 4)
		s.active = false;
}

void touchBomb(Shot& s, Player* player)
{
	const float radius = s.hit ? 2.0f * BOMB_RADIUS : BOMB_RADIUS;
	if (!enemyOverlapsPlayer({ s.x, s.y, radius, radius }, *player))
		return;
	if (!s.hit)
		explodeBomb(s);
	playerDamage(player, BOMB_DAMAGE, s.x);
}

void drawBomb(const Shot& s, const C2D_Image*, float ox, float oy)
{
	const auto& step = swampBossSteps[swampBossAnims[s.anim.id].start + s.anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = { &s_bombTexture, &s_bombRects[step.rect] };
	C2D_DrawImageAt(sprite, roundf(s.x + ox + (step.centerX2 - sprite.subtex->width) * 0.5f),
	                roundf(s.y + oy + (step.centerY2 - sprite.subtex->height) * 0.5f), 0.0f);
}

}

bool loadCopterBombArt()
{
	// Swamp already packs these two Copter Shot animations in its body atlas.
	if (!texLoad("romfs:/boss_swamp.t3x", s_bombTexture, TextureMemory::Ram))
		return false;
	for (int i = 0; i < SWAMP_BOSS_BEAM_RECT_START; ++i)
	{
		const auto& r = swampBossRects[i];
		s_bombRects[i] = { (u16)r.w, (u16)r.h, (float)r.x / s_bombTexture.width,
		                   1.0f - (float)r.y / s_bombTexture.height,
		                   (float)(r.x + r.w) / s_bombTexture.width,
		                   1.0f - (float)(r.y + r.h) / s_bombTexture.height };
	}
	return true;
}

void exitCopterBombArt()
{
	if (s_bombTexture.data)
	{
		C3D_TexDelete(&s_bombTexture);
		s_bombTexture.data = nullptr;
	}
}

const EnemyDef COPTER_DEF = {
	.hp = 4, .contactDamage = 4,
	.init = [](Enemy& e, const Player&) {
		e.scratch.origin = { e.x, e.y };
		e.timer1 = SPAWN_REST_TICKS;
		animPlay(e.anim, COPTER_IDLE);
	},
	.update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y, 11.0f, 11.0f }; },
	.debris = [](const Enemy& e) { debris(e.x, e.y, copterDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& ctx) {
		drawClip(e.anim, ctx.x, ctx.y - 5.0f, false, ctx.tint);
	},
	.drawMargin = 32.0f,
};

const ShotDef COPTER_BOMB_DEF = { 144.0f, updateBomb, touchBomb, drawBomb, nullptr };

}
