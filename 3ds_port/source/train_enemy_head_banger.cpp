#include <math.h>

#include "audio.h"
#include "collision_rect.h"
#include "game_state.h"
#include "props.h"
#include "tex_loader.h"
#include "train_enemies.h"
#include "train_enemy_internal.h"

namespace train::enemies {
namespace {

#include "sigma1_head_banger_lighting.h"

C3D_Tex s_fortressTexture;
Tex3DS_SubTexture s_fortressSprites[sizeof(litHeadBangerRects) / sizeof(*litHeadBangerRects)];
static_assert(LIT_SHOOT_LEFT - LIT_IDLE_LEFT == clips[HEAD_BANGER_IDLE].count);
static_assert(LIT_IDLE_RIGHT - LIT_SHOOT_LEFT == clips[HEAD_BANGER_SHOOT].count);
static_assert(LIT_SHOOT_RIGHT - LIT_IDLE_RIGHT == clips[HEAD_BANGER_IDLE].count);
static_assert(sizeof(litHeadBangerSteps) / sizeof(*litHeadBangerSteps) - LIT_SHOOT_RIGHT ==
              clips[HEAD_BANGER_SHOOT].count);

constexpr WalkerBody BODY = { 7.0f, 34, 0.0f, 0.0f };
constexpr int CHECK_TICKS = 60;
constexpr float BALL_SPEED = 11000.0f / 60.0f;
constexpr float BALL_RADIUS = 4.0f;
constexpr float GRAVITY = 700.0f;
constexpr int BALL_LIFE_TICKS = 120;
constexpr int BALL_LAUNCH_TICKS = 12;

struct Ray { float x, y; };
constexpr Ray SIGHT[] = { { 240, 0 }, { 130, 68 }, { 2, -85 }, { 137, -58 } };
struct Volley { int frame, type; float x, y; };
constexpr Volley VOLLEY[] = {
	{ 3, 1, -2, -40 }, { 5, 1, -11, -39 }, { 10, 2, -8, -28 },
	{ 12, 2, -15, -28 }, { 19, 0, 9, -44 }, { 22, 0, -2, -44 },
};

bool seesPlayer(const Enemy& e, const Player& player, const Ray& ray)
{
	const collision::Rect p = collision::playerRect(player);
	const float x = e.x + e.dir, y = e.y - 17.0f;
	const float dx = ray.x * e.dir;
	const float t0 = ((e.dir < 0 ? p.right : p.left) - x) / dx;
	const float t1 = ((e.dir < 0 ? p.left : p.right) - x) / dx;
	const float start = fmaxf(0.0f, t0), end = fminf(1.0f, t1);
	if (start > end)
		return false;
	const float a = y + ray.y * start, b = y + ray.y * end;
	return fminf(a, b) <= p.bottom && fmaxf(a, b) >= p.top;
}

void shoot(const Enemy& e, const Volley& v)
{
	Shot shot = {};
	shot.kind = SHOT_TRAIN_CANNON_BALL;
	shot.x = e.x - e.dir * v.x;
	shot.y = e.y + v.y;
	shot.vx = v.type == 0 ? 0.0f : BALL_SPEED * e.dir;
	shot.vy = v.type == 2 ? 0.0f : -BALL_SPEED;
	shot.life = BALL_LIFE_TICKS;
	if (enemyShotSpawn(shot))
	{
		audioPlaySfx(v.type == 0 ? SFX_ENEMY_SHOT_FIRED2 : SFX_ENEMY_SHOT_FIRED3);
		smallSmoke(shot.x, shot.y);
	}
}

void update(Enemy& e, const Player& player, float dt)
{
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt, BODY, false, true, GRAVITY);
	if (--e.timer1 <= 0)
	{
		e.timer1 = CHECK_TICKS;
		if (e.anim.id == HEAD_BANGER_IDLE)
			for (const Ray& ray : SIGHT)
				if (seesPlayer(e, player, ray))
				{
					animPlay(e.anim, HEAD_BANGER_SHOOT);
					break;
				}
	}

	const int previousFrame = e.anim.frame;
	advance(e.anim);
	if (e.anim.id != HEAD_BANGER_SHOOT || e.anim.frame == previousFrame)
		return;
	for (const Volley& v : VOLLEY)
		if (e.anim.frame == v.frame)
			shoot(e, v);
	if (e.anim.frame == 24 && !seesPlayer(e, player, SIGHT[0]))
		animPlay(e.anim, HEAD_BANGER_IDLE);
}

void explode(Shot& s)
{
	vfxSpawnExplosion(s.x - 6.0f, s.y + 23.0f);
	s.active = false;
}

void updateBall(Shot& s, float dt)
{
	if (++s.motionTicks > BALL_LAUNCH_TICKS || s.vy >= 0.0f)
		s.vy = fminf(s.vy + GRAVITY * dt, 500.0f);
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	if (worldBoxSolid(s.x - BALL_RADIUS, s.y - BALL_RADIUS, s.x + BALL_RADIUS, s.y + BALL_RADIUS))
		explode(s);
}

void touchBall(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x, s.y, BALL_RADIUS, BALL_RADIUS }, *player))
		playerDamage(player, 3, s.x);
}

void drawBall(const Shot& s, const C2D_Image*, float ox, float oy)
{
	const C2D_Image sprite = image(CANNON_BALL_RECT);
	C2D_DrawImageAt(sprite, roundf(s.x + ox - sprite.subtex->width * 0.5f),
	                roundf(s.y + oy - sprite.subtex->height * 0.5f), 0.0f);
}

void drawHeadBanger(const Enemy& e, const EnemyDrawCtx& ctx)
{
	const bool right = e.dir > 0;
	if (!s_fortressTexture.data || !gameState.lightsEnabled)
	{
		drawClip(e.anim, ctx.x + HEAD_BANGER_SPRITE_X, ctx.y + HEAD_BANGER_SPRITE_Y, right, ctx.tint);
		return;
	}
	const bool shooting = e.anim.id == HEAD_BANGER_SHOOT;
	const int start = right ? (shooting ? LIT_SHOOT_RIGHT : LIT_IDLE_RIGHT)
	                        : (shooting ? LIT_SHOOT_LEFT : LIT_IDLE_LEFT);
	const auto& step = litHeadBangerSteps[start + e.anim.frame];
	const C2D_Image sprite = { &s_fortressTexture, &s_fortressSprites[step.rect] };
	// Each trimmed rect is positioned relative to the same full frame in both clips.
	const float x = floorf(ctx.x + HEAD_BANGER_SPRITE_X +
	                      (step.centerX2 - sprite.subtex->width) * 0.5f + 0.5f);
	const float y = floorf(ctx.y + HEAD_BANGER_SPRITE_Y +
	                      (step.centerY2 - sprite.subtex->height) * 0.5f + 0.5f);
	C2D_DrawImageAt(sprite, x, y, 0.0f, ctx.tint);
}

}

bool loadFortressHeadBangerArt()
{
	if (!texLoad("romfs:/sigma_head_banger.t3x", s_fortressTexture, TextureMemory::Ram))
		return false;
	for (unsigned i = 0; i < sizeof(litHeadBangerRects) / sizeof(*litHeadBangerRects); ++i)
	{
		const auto& r = litHeadBangerRects[i];
		s_fortressSprites[i] = { static_cast<u16>(r.w), static_cast<u16>(r.h),
		                        float(r.x) / s_fortressTexture.width, 1.0f - float(r.y) / s_fortressTexture.height,
		                        float(r.x + r.w) / s_fortressTexture.width,
		                        1.0f - float(r.y + r.h) / s_fortressTexture.height };
	}
	return true;
}

void unloadFortressHeadBangerArt()
{
	if (s_fortressTexture.data)
	{
		C3D_TexDelete(&s_fortressTexture);
		s_fortressTexture.data = nullptr;
	}
}

const EnemyDef HEAD_BANGER_DEF = {
	.hp = 16, .contactDamage = 6,
	.init = [](Enemy& e, const Player&) {
		e.timer1 = CHECK_TICKS;
		animPlay(e.anim, HEAD_BANGER_IDLE);
		enemySnapWalker(e.x, e.y, e.grounded, e.dir, BODY);
	},
	.update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y - 18.0f, 9.0f, 18.0f }; },
	.debris = [](const Enemy& e) { debris(e.x, e.y - 18.0f, head_bangerDebris); },
	.draw = drawHeadBanger,
	.drawMargin = 32.0f,
	.dropAtSpawn = true,
	.weakToDesert = true,
};

const ShotDef CANNON_BALL_DEF = { 144.0f, updateBall, touchBall, drawBall, explode };

}
