#include "audio.h"
#include "game_view.h"
#include "snow_enemy_internal.h"

namespace snow { namespace enemies {
namespace {

constexpr float SPEED = 410.0f;
constexpr float START_DISTANCE = 340.0f;
constexpr float WAKE_DISTANCE = 60.0f;
constexpr int SMOKE_TICKS = 4;
constexpr int STREAK_TICKS = 10;          // AnimationPlayer "default": 0.167 s
constexpr float STREAK_GROW = 4.0f;       // ticks to reach the full 19 px (0.067 s)
constexpr float STREAK_HEIGHT = 19.0f;
constexpr float STREAK_ALPHA = 170.0f;

void init(Enemy& e, const Player& player)
{
	e.scratch.origin.x = e.x;
	e.scratch.origin.y = e.y;
	e.dir = player.x - PLAYER_GODOT_X_OFFSET < e.x ? -1 : 1;
	e.x += e.dir > 0 ? -START_DISTANCE : START_DISTANCE;
	animPlay(e.anim, STORK_BODY);
	animPlay(e.anim2, STORK_JETS);
}

void update(Enemy& e, const Player& player, float dt)
{
	if (!e.flag)
	{
		const float dx = player.x - PLAYER_GODOT_X_OFFSET - e.scratch.origin.x;
		const float dy = player.y - e.scratch.origin.y;
		e.flag = dx * dx + dy * dy < WAKE_DISTANCE * WAKE_DISTANCE;
		e.timer2 = e.flag ? STREAK_TICKS : 0;
		if (e.flag)
			audioPlaySfx(SFX_WING_FLAP);
		return;
	}
	if (e.timer2 > 0)
		--e.timer2;
	e.vx += (SPEED * e.dir - e.vx) * 0.1f;
	e.x += e.vx * dt;
	if (++e.timer1 >= SMOKE_TICKS)
	{
		e.timer1 = 0;
		smoke(e.x - 25.0f * e.dir, e.y + 24.0f, e.dir < 0);
	}
	advance(e.anim);
	advance(e.anim2);
}

void drawStreak(const Enemy& e, const EnemyDrawCtx& c)
{
	if (!e.flag)
		return;
	if (e.timer2 > 0)
	{
		// ColorRect 2000 px wide that swells to 19 px and fades out when the stork takes off.
		const float t = (float)(STREAK_TICKS - e.timer2);
		const float h = STREAK_HEIGHT * (t < STREAK_GROW ? t / STREAK_GROW
		                                                  : (STREAK_TICKS - t) / (STREAK_TICKS - STREAK_GROW));
		const int alpha = (int)(STREAK_ALPHA * (1.0f - t / (float)STREAK_TICKS));
		if (h > 0.0f && alpha > 0)
			gameview::drawRect((float)VIEW_X, c.y - h * 0.5f, (float)VIEW_WIDTH, h, C2D_Color32(255, 255, 255, alpha), 0.1f);
	}
}

void draw(const Enemy& e, const EnemyDrawCtx& c)
{
	if (!e.flag)
		return;
	drawClip(e.anim, c.x, c.y, e.dir > 0, c.tint);
	drawClip(e.anim2, c.x - 22.0f * e.dir, c.y + 4.0f, e.dir > 0, c.tint);
}

}

const EnemyDef STORK_DEF = {
	.hp = 2, .contactDamage = 3, .init = init, .update = update,
	.hurtBox = [](const Enemy& e) {
		return e.flag ? EnemyHurtBox{ e.x, e.y + 4.0f, 9.5f, 2.5f } : hiddenBox(e);
	},
	.debris = [](const Enemy& e) { debris(e, storkDebris); },
	.draw = draw, .drawUnculled = drawStreak,
	.drawMargin = 400.0f, .fixedFacing = true, .despawnDistance = 1200.0f,
};

} }
