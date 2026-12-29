/* Sigma 2 ice enemies (falling_spike.gd and ice_spike_platform.gd) wired into enemy_system. */
#include <math.h>

#include "audio.h"
#include "camera.h"
#include "collision_rect.h"
#include "props.h"
#include "sigma2_enemy_internal.h"
#include "stage.h"

namespace sigma2 { namespace enemies {
namespace {

constexpr int MAX_PLATFORMS = 4;
constexpr int PLATFORM_SOLID_SLOTS = MAX_PLATFORMS * 2;
constexpr float SPIKE_SPEED = 270.0f;
constexpr float SPIKE_ACCEL = 0.4f;
constexpr float SPIKE_RAY = 169.0f;
constexpr float PLATFORM_SPEED = 260.0f;
constexpr float SOUND_RANGE = 250.0f;
constexpr float DESPAWN_DIST = 600.0f;
constexpr int SPIKE_SPARK_TICKS = 6;
constexpr int PLATFORM_FALL_TICKS = 48;
constexpr int PLATFORM_SMOKE_TICKS = 9;

constexpr collision::Rect PLATFORM_CAP = { -12.0f, 1.375f, 12.0f, 8.625f };
constexpr collision::Rect PLATFORM_BODY = { -8.0f, 9.0f, 8.0f, 55.0f };

struct Piece { float x, y; int dir; };
constexpr Piece SPIKE_START[] = { { 0, 3, 1 }, { 0, 8, -1 }, { 0, 10, 1 } };
constexpr Piece SPIKE_END[] = { { 0, 4, 1 }, { 0, 0, -1 }, { 0, 4, 1 }, { 0, 0, -1 }, { 0, 4, -1 } };
constexpr Piece PLATFORM_PIECES[] = { { -8, 10, 1 }, { 8, 10, -1 }, { -4, 30, 1 }, { 4, 30, -1 }, { 0, 50, 1 } };

collision::Rect s_platformSolids[PLATFORM_SOLID_SLOTS];
const Player* s_player;
unsigned s_random = 0x51C21CE0u;

float randomRange(float halfRange)
{
	s_random = s_random * 1664525u + 1013904223u;
	return (static_cast<float>(s_random >> 16) / 65535.0f * 2.0f - 1.0f) * halfRange;
}

collision::Rect pixelBody(const collision::Rect& bounds, float x, float y)
{
	return { floorf(bounds.left + x), floorf(bounds.top + y),
	         floorf(bounds.right + x), floorf(bounds.bottom + y) };
}

template <int N>
void spawnPieces(const Piece (&pieces)[N], const int* rects, float x, float y)
{
	for (int i = 0; i < N; ++i)
		vfxSpawnDebris(rects[i], x + pieces[i].x, y + pieces[i].y, pieces[i].dir, DEBRIS_SIGMA2_ENEMIES);
}

void chipParticles(float x, float y, bool dark)
{
	const u32 from = dark ? C2D_Color32(150, 200, 235, 255) : C2D_Color32(235, 248, 255, 255);
	const u32 to = C2D_Color32(180, 220, 245, 0);
	for (int i = 0; i < 3; ++i)
		vfxSpawnParticle(x + randomRange(14.0f), y + randomRange(4.0f), randomRange(40.0f),
		                 -50.0f - randomRange(30.0f), 120.0f, 0.5f, from, to);
}

void smokePuff(float x, float y)
{
	const u32 from = C2D_Color32(220, 235, 250, 200);
	const u32 to = C2D_Color32(220, 235, 250, 0);
	vfxSpawnParticle(x, y, randomRange(8.0f), -20.0f, 0.0f, 0.6f, from, to);
}

int floorBelow(float left, float right, float from)
{
	int floor = STAGE_NO_ROW;
	for (int x = static_cast<int>(left); x < static_cast<int>(right); ++x)
	{
		const int row = worldColumnFloor(x, static_cast<int>(from));
		if (row < floor)
			floor = row;
	}
	return floor;
}

EnemyHurtBox spikeHurtBox(const Enemy& e)
{
	return { e.x - 1.0f, e.y - 2.0f, 3.0f, 13.0f };
}

void breakSpike(Enemy& e, const Player* player)
{
	spawnPieces(SPIKE_END, fallingSpikeDebris, e.x, e.y);
	if (player)
	{
		const float dx = player->x - e.x;
		const float dy = player->y - e.y;
		if (dx * dx + dy * dy < SOUND_RANGE * SOUND_RANGE)
		{
			audioPlaySfx(SFX_ICE_BREAK2);
			cameraShake(1.0f);
		}
	}
	enemyRetire(e);
}

void initSpike(Enemy&, const Player&) {}

void updateSpike(Enemy& e, const Player& player, float dt)
{
	if (e.flag2)
	{
		breakSpike(e, &player);
		return;
	}
	if (!e.flag)
	{
		const auto body = collision::playerRect(player);
		if (player.x - 7.0f < e.x && player.x + 7.0f > e.x &&
		    body.top < e.y + SPIKE_RAY && body.bottom > e.y)
		{
			e.flag = true;
			spawnPieces(SPIKE_START, fallingSpikeDebris, e.x, e.y);
		}
		return;
	}
	e.vy = e.vy >= SPIKE_SPEED ? e.vy + 8.0f * dt
	                           : e.vy + (SPIKE_SPEED - e.vy) * SPIKE_ACCEL;
	e.y += e.vy * dt;
	if (++e.timer1 >= SPIKE_SPARK_TICKS)
	{
		e.timer1 = 0;
		chipParticles(e.x, e.y - 7.0f, true);
	}
	if (worldBoxSolid(e.x - 4.0f, e.y - 15.0f, e.x + 2.0f, e.y + 11.0f))
	{
		breakSpike(e, &player);
		return;
	}
	if (enemyOverlapsPlayer(spikeHurtBox(e), player))
		e.flag2 = true;
}

DefeatResult defeatSpike(Enemy& e)
{
	breakSpike(e, s_player);
	return DEFEAT_DEFERRED;
}

void drawSpike(const Enemy& e, const EnemyDrawCtx& ctx)
{
	C2D_ImageTint flash;
	const C2D_ImageTint* tint = nullptr;
	if (e.flash > 0)
	{
		C2D_PlainImageTint(&flash, C2D_Color32(120, 140, 255, 255), 0.6f);
		tint = &flash;
	}
	drawRect(FALLING_SPIKE_RECT, ctx.x, ctx.y, tint);
}

void initPlatform(Enemy& e, const Player&)
{
	animPlay(e.anim, ICE_PLATFORM_DEFAULT);
	syncPlatformSolids();
}

void updatePlatform(Enemy& e, const Player&, float dt)
{
	advance(e.anim);
	if (e.state == 0 || e.state == 3)
		return;
	if (++e.timer2 >= PLATFORM_SMOKE_TICKS)
	{
		e.timer2 = 0;
		smokePuff(e.x + randomRange(18.0f), e.y + 4.0f + randomRange(10.0f));
	}
	if (e.state == 1)
	{
		if (++e.timer1 >= PLATFORM_FALL_TICKS)
			e.state = 2;
		return;
	}

	syncPlatformSolids(&e);
	e.vy = e.vy >= PLATFORM_SPEED ? e.vy + dt
	                              : e.vy + (PLATFORM_SPEED - e.vy) * 0.4f;
	float nextY = e.y + e.vy * dt;
	const int floor = floorBelow(e.x + PLATFORM_BODY.left, e.x + PLATFORM_BODY.right,
	                             e.y + PLATFORM_BODY.bottom - 1.0f);
	if (nextY + PLATFORM_BODY.bottom >= floor)
	{
		nextY = static_cast<float>(floor) - PLATFORM_BODY.bottom;
		e.vy = 0.0f;
		e.state = 3;
	}
	e.y = nextY;
	syncPlatformSolids();
}

DefeatResult defeatPlatform(Enemy& e)
{
	e.state = 1;
	e.timer1 = 0;
	e.timer2 = 0;
	audioPlaySfx(SFX_ICE_BREAK2);
	cameraShake(3.0f);
	spawnPieces(PLATFORM_PIECES, icePlatformDebris, e.x, e.y);
	for (int i = 0; i < 4; ++i)
		chipParticles(e.x, e.y + 10.0f + i * 10.0f, true);
	return DEFEAT_DEFERRED;
}

void drawPlatform(const Enemy& e, const EnemyDrawCtx& ctx)
{
	C2D_ImageTint flash;
	const C2D_ImageTint* tint = nullptr;
	if (e.flash > 0)
	{
		C2D_PlainImageTint(&flash, C2D_Color32(120, 140, 255, 255), 0.6f);
		tint = &flash;
	}
	drawClip(e.anim, ctx.x, ctx.y + 27.0f, tint);
}

} // namespace

void resetIceState()
{
	s_player = nullptr;
	s_random = 0x51C21CE0u;
	clearPlatformSolids();
}

void setIcePlayer(const Player* player)
{
	s_player = player;
}

void clearPlatformSolids()
{
	worldBindPodSolids(nullptr, 0);
}

void syncPlatformSolids(const Enemy* exclude)
{
	int count = 0;
	for (const Enemy& e : enemyPool)
	{
		if (!e.active || e.type != ENEMY_ICE_SPIKE_PLATFORM || &e == exclude)
			continue;
		if (count + 2 > PLATFORM_SOLID_SLOTS)
			break;
		s_platformSolids[count++] = pixelBody(PLATFORM_CAP, e.x, e.y);
		s_platformSolids[count++] = pixelBody(PLATFORM_BODY, e.x, e.y);
	}
	worldBindPodSolids(count > 0 ? s_platformSolids : nullptr, count);
}

const EnemyDef FALLING_SPIKE_DEF = {
	.hp = 2,
	.contactDamage = 1,
	.init = initSpike,
	.update = updateSpike,
	.hurtBox = spikeHurtBox,
	.onDefeat = defeatSpike,
	.debris = [](const Enemy&) {},
	.draw = drawSpike,
	.drawMargin = 32.0f,
	.fixedFacing = true,
	.despawnDistance = DESPAWN_DIST,
	.noDrop = true,
	.customDeathDebris = true,
};

const EnemyDef ICE_SPIKE_PLATFORM_DEF = {
	.hp = 14,
	.contactDamage = 0,
	.init = initPlatform,
	.update = updatePlatform,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y + 24.0f, 3.0f, 23.5f }; },
	.onDefeat = defeatPlatform,
	.debris = [](const Enemy&) {},
	.draw = drawPlatform,
	.drawMargin = 64.0f,
	.fixedFacing = true,
	.despawnDistance = DESPAWN_DIST,
	.noDrop = true,
	.weakToFire = true,
	.isExposed = [](const Enemy& e) { return e.state == 0; },
	.customDeathDebris = true,
};

} } // namespace sigma2::enemies
