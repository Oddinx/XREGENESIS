#include "boss_air_internal.h"

#include <math.h>

#include "air_progression.h"
#include "audio.h"
#include "collision_rect.h"

namespace air::boss {
namespace {

constexpr float SHOT_MARGIN = 96.0f;
constexpr int SWORD_LIFE = 240;
constexpr float SWORD_SPEED = 580.0f;
constexpr int WIND_DAMAGE_TICKS = 24;
constexpr int WIND_FADE_TICKS = 15;
constexpr float WIND_SPEED = 200.0f;
constexpr float SHOT_DEPTH = 0.01f;

bool isAirShot(EnemyShotKind kind)
{
	return kind >= SHOT_AIR_SWORD && kind <= SHOT_AIR_FLASH_LOW;
}

void spawn(EnemyShotKind kind, AirBossClip clip, float x, float y, int direction, int life)
{
	Shot shot = {};
	shot.kind = kind;
	shot.x = x;
	shot.y = y;
	shot.targetVx = (float)direction;
	shot.life = life;
	shot.anim = { clip, 0, 0 };
	enemyShotSpawn(shot);
}

void moveSword(Shot& shot, float dt)
{
	shot.vx += (SWORD_SPEED * shot.targetVx - shot.vx) * 0.2f;
	shot.x += shot.vx * dt;
	advance(shot.anim);
	if (shot.life % 3 == 0 && enemyNearView(shot.x, shot.y, 12.0f))
		vfxSpawnParticle(shot.x, shot.y, -shot.vx * 0.1f, 0.0f, 0.0f, 0.15f,
		                 C2D_Color32(104, 247, 237, 150), C2D_Color32(104, 247, 237, 0));
}

void moveWind(Shot& shot, float dt)
{
	shot.vx += (WIND_SPEED * shot.targetVx - shot.vx) * (dt * 2.0f);
	shot.x += shot.vx * dt;
	advance(shot.anim);
}

void updateOneShot(Shot& shot, float)
{
	advance(shot.anim);
	// The scripts free each flash/impact as soon as its last frame is reached.
	shot.active = shot.anim.frame < airBossAnims[shot.anim.id].count - 1;
}

void ignoreContact(Shot&, Player*) {}

void touchSword(Shot& shot, Player* player)
{
	// sword_attack.gd changes the hitbox position only for a leftward sword.
	const float x = shot.x + (shot.targetVx < 0.0f ? -22.0f : AB_SWORD_HURT.x);
	const float y = shot.y + AB_SWORD_HURT.y;
	const float halfH = AB_SWORD_HURT.halfH;
	const float radius = AB_SWORD_HURT.halfW;
	const collision::Rect body = collision::playerRect(*player);
	const float stem = halfH - radius;
	const float dy = fmaxf(0.0f, fmaxf(body.top - y - stem, y - stem - body.bottom));
	if (dy >= radius)
		return;
	const float halfW = sqrtf(radius * radius - dy * dy);
	if (collision::playerBodyOverlaps(*player, { x - halfW, y - halfH, x + halfW, y + halfH }))
		playerDamage(player, 3, x);
}

void touchBox(Shot& shot, Player* player, const AirBossBox& box)
{
	const float x = shot.x + box.x, y = shot.y + box.y;
	if (collision::playerBodyOverlaps(*player, { x - box.halfW, y - box.halfH, x + box.halfW, y + box.halfH }))
		playerDamage(player, 6, x);
}

void touchImpact(Shot& shot, Player* player)
{
	touchBox(shot, player, AB_IMPACT_HURT);
}

void touchWind(Shot& shot, Player* player)
{
	if (shot.life > WIND_FADE_TICKS)
		touchBox(shot, player, AB_WIND_HURT);
}

void drawAttack(const Shot& shot, float ox, float oy, const AirBossPose& pose, bool flip, float alpha)
{
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(255, 255, 255, (u8)roundf(alpha * 255.0f)), 0.0f);
	drawFrame(shot.anim, pose, shot.x + ox, shot.y + oy, flip, &tint, SHOT_DEPTH);
}

void drawSword(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	drawAttack(shot, ox, oy, AB_SWORD_POSE, shot.targetVx < 0.0f, AB_SWORD_POSE.alpha);
}

void drawImpact(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	drawAttack(shot, ox, oy, AB_IMPACT_POSE, shot.targetVx > 0.0f, AB_IMPACT_POSE.alpha);
}

void drawWind(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	// The original subtracts 4 alpha units per second after lifeTimer expires.
	const float fade = fmaxf(0.0f, (WIND_FADE_TICKS - shot.life) * (4.0f / 60.0f));
	drawAttack(shot, ox, oy, AB_WIND_POSE, shot.targetVx > 0.0f, fmaxf(0.0f, AB_WIND_POSE.alpha - fade));
}

void drawFlash(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	const AirBossPose& pose = shot.kind == SHOT_AIR_FLASH_HIGH ? AB_FLASH_HIGH_POSE : AB_FLASH_LOW_POSE;
	drawAttack(shot, ox, oy, pose, shot.targetVx > 0.0f, pose.alpha);
}

constexpr ShotDef SHOTS[] = {
	{ SHOT_MARGIN, moveSword, touchSword, drawSword, nullptr },
	{ SHOT_MARGIN, updateOneShot, touchImpact, drawImpact, nullptr },
	{ SHOT_MARGIN, moveWind, touchWind, drawWind, nullptr },
	{ SHOT_MARGIN, updateOneShot, ignoreContact, drawFlash, nullptr },
	{ SHOT_MARGIN, updateOneShot, ignoreContact, drawFlash, nullptr },
};
static_assert(sizeof(SHOTS) / sizeof(*SHOTS) == SHOT_AIR_FLASH_LOW - SHOT_AIR_SWORD + 1);

} // namespace

void bindShots()
{
	enemyShotsBindExtra(SHOT_AIR_SWORD, SHOTS, sizeof(SHOTS) / sizeof(*SHOTS));
}

void clearShots()
{
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		Shot& shot = enemyShotAt(i);
		if (shot.active && isAirShot(shot.kind))
			shot.active = false;
	}
}

bool windActive()
{
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		const Shot& shot = enemyShotAt(i);
		if (shot.active && shot.kind == SHOT_AIR_WIND)
			return true;
	}
	return false;
}

void swordSwing(bool high)
{
	const int dir = boss.direction;
	spawn(SHOT_AIR_SWORD, AB_SWORD, boss.x + 35 * dir, boss.y + (high ? -10 : 29), dir, SWORD_LIFE);
	spawn(high ? SHOT_AIR_FLASH_HIGH : SHOT_AIR_FLASH_LOW, high ? AB_FLASH_HIGH : AB_FLASH_LOW,
	      boss.x + (high ? 32 : 30) * dir, boss.y + (high ? 5 : 29), dir, SWORD_LIFE);
	audioPlaySfx(SFX_SWAMP_SHOT); // enemySound4.wav.
}

void landAttack(const Player& player)
{
	const int dir = boss.direction;
	const float x = boss.x + 55 * dir;
	spawn(SHOT_AIR_IMPACT, AB_IMPACT, x, boss.y, dir, SWORD_LIFE);
	spawn(SHOT_AIR_WIND, AB_WIND, x, boss.y, dir, WIND_DAMAGE_TICKS + WIND_FADE_TICKS);
	spawn(SHOT_AIR_WIND, AB_WIND, x, boss.y, -dir, WIND_DAMAGE_TICKS + WIND_FADE_TICKS);
	const float dx = player.x - AIR_PLAYER_ORIGIN_X + 12.0f - x;
	boss.windDirection = dx > 0.0f ? 1 : dx < 0.0f ? -1 : 0;
	audioPlaySfx(SFX_AIR_BOSS_IMPACT);
}

} // namespace air::boss
