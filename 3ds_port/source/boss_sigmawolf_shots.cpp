#include "boss_sigmawolf_internal.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "camera.h"
#include "enemy_system.h"
#include "game_view.h"
#include "intro_enemy_internal.h"
#include "lighting.h"
#include "props.h"
#include "sigma4_internal.h"
#include "sigma4_progression.h"
#include "sigmawolf_boss_data.h"
#include "stage.h"

namespace sigma4::wolf {
namespace {

constexpr float ORB_SPEED = 320.0f, FIRE_SPEED = 180.0f;
constexpr float RADIAN = 3.14159265358979323846f;
ShotDef s_shots[SHOT_KIND_COUNT];
EnemySpawn s_spawns[sizeof(wolfSummons) / sizeof(*wolfSummons)];
const EnemyDef* s_enemies[ENEMY_TYPE_COUNT];
EnemyDef s_phunter;
bool s_defeated;
int s_smoke;

bool autoSpawn() { return false; }

void phunterInit(Enemy& enemy, const Player& player)
{
	Player origin = player;
	origin.x -= SIGMA4_PLAYER_ORIGIN_X;
	introEnemy::PHUNTER_DEF.init(enemy, origin);
}

void phunterUpdate(Enemy& enemy, const Player& player, float dt)
{
	Player origin = player;
	origin.x -= SIGMA4_PLAYER_ORIGIN_X;
	const int oldFrame = enemy.anim.frame;
	introEnemy::PHUNTER_DEF.update(enemy, origin, dt);
	const int frame = enemy.anim.frame;
	if (s_smoke >= 0 && enemy.anim.id == PHUNTER_SHOOT && oldFrame != frame &&
	    (frame == 4 || frame == 9 || frame == 14))
	{
		// phunter.gd's emission origin includes the offset of SmallSmoke's sprite.
		vfxSpawn(s_smoke, enemy.x + 29 * enemy.dir + 10, enemy.y + 3,
		         0.0f, 0.0f, false, vfxAnimLength(s_smoke), false);
	}
}

void drawEnemy(const Enemy& enemy, const EnemyDrawCtx& ctx, bool flip)
{
	C2D_ImageTint tint;
	const bool lit = lighting::waterLightsActive() && !ctx.tint;
	if (lit)
	{
		const auto beam = lighting::waterBeamColor(enemy.x, enemy.y - 3.0f, 2);
		const float gain = ambientGain() + (enemy.type == ENEMY_PHUNTER ? 0.25f : 0.3f);
		C2D_PlainImageTint(&tint, scaledTint(gain + beam.rgb[0], gain + beam.rgb[1], gain + beam.rgb[2]), 1.0f);
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
	}
	introEnemy::drawIntroAnimation(ctx.images, enemy.anim, ctx.x, ctx.y, flip, lit ? &tint : ctx.tint);
	if (lit)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
}
constexpr StageEnemySet SET = {
	.spawns = s_spawns, .count = sizeof(s_spawns) / sizeof(*s_spawns), .defs = s_enemies,
	.drawDefault = drawEnemy, .spawnsEnabled = autoSpawn, .shots = s_shots,
};

void spawn(EnemyShotKind kind, int clip, int life, float x, float y, float vx = 0, float vy = 0, bool flip = false)
{
	Shot shot = {};
	shot.kind = kind;
	shot.x = x;
	shot.y = y;
	shot.vx = vx;
	shot.vy = vy;
	shot.life = life;
	shot.targetVy = flip ? -1.0f : 1.0f;
	shot.targetVx = 1.0f;
	shot.anim = { clip, 0, 0, false };
	const int index = kind - SHOT_SIGMAWOLF_ORB;
	if (index < int(sizeof(wolfShotStarts) / sizeof(*wolfShotStarts)))
	{
		const WolfShotStart& start = wolfShotStarts[index];
		shot.anim.frame = start.frame;
		shot.anim.ticks = int(start.progress * sigmawolfSteps[atlas.step(shot.anim)].ticks);
		if (kind == SHOT_SIGMAWOLF_DOWN_FIRE || kind == SHOT_SIGMAWOLF_GROUND_FIRE)
			shot.targetVx = bossRandom(0.85f, 1.15f);
	}
	enemyShotSpawn(shot);
}

void advance(Shot& shot, float dt)
{
	if (atlas.advance(shot.anim))
	{
		shot.active = false;
		return;
	}
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
}

void updateOrb(Shot& shot, float dt)
{
	atlas.advance(shot.anim);
	if (shot.anim.id == SW_ORB_PRE_SHOT && shot.anim.frame >= 8)
		animPlay(shot.anim, SW_ORB_SHOT);
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
}

void updateBolt(Shot& shot, float dt)
{
	advance(shot, dt);
	if (shot.anim.frame >= 15)
		shot.active = false;
}

void updateDownFire(Shot& shot, float dt)
{
	animAdvance(shot.anim, sigmawolfClips, sigmawolfSteps, int(shot.targetVx * BOSS_ANIM_TICK));
	// The source ray casts against world layer 1. The moving paws use layers 9 and 20.
	const collision::Rect ray = { shot.x - 0.5f, shot.y, shot.x + 0.5f, shot.y + 12.0f };
	bool ground = stageBoxSolid(ray.left, ray.top, ray.right, ray.bottom);
	for (const collision::Rect& solid : wolfArenaSolids)
		ground |= collision::overlap(solid, ray);
	if (ground)
	{
		for (int direction = -1; direction <= 1; direction += 2)
			spawn(SHOT_SIGMAWOLF_GROUND_FIRE, SW_GROUND_DEFAULT, 240, shot.x + direction * 5, shot.y,
			      direction * FIRE_SPEED);
		shot.active = false;
		return;
	}
	shot.y += shot.vy * dt;
}

void updateGroundFire(Shot& shot, float dt)
{
	animAdvance(shot.anim, sigmawolfClips, sigmawolfSteps, int(shot.targetVx * BOSS_ANIM_TICK));
	shot.x += shot.vx * dt;
	if (s_defeated)
		return;

	// GroundFire targets the Phunter's body capsule (height 38, radius 10, center y - 3).
	// Godot sets enemy_health to -1 here. Telly does not start its death from that health change.
	const WolfBox& box = wolfShotBoxes[SHOT_SIGMAWOLF_GROUND_FIRE - SHOT_SIGMAWOLF_ORB];
	const float x = shot.x + box.x, y = shot.y + box.y;
	constexpr float phunterRadius = 10.0f, phunterSpine = 9.0f;
	const float radius = box.halfW + phunterRadius;
	for (Enemy& enemy : enemyPool)
	{
		if (enemy.type != ENEMY_PHUNTER || !enemyCanBeHit(enemy))
			continue;
		const float dx = x - enemy.x;
		const float dy = std::max(0.0f, std::fabs(y - (enemy.y - 3.0f)) - phunterSpine);
		if (dx * dx + dy * dy <= radius * radius)
			enemyHit(enemy, enemy.hp + 1);
	}
}

void updateClaw(Shot& shot, float dt)
{
	advance(shot, dt);
	if (shot.anim.frame >= 4)
		shot.active = false;
}

void touch(Shot& shot, Player* player)
{
	if (s_defeated)
		return;
	const int index = shot.kind - SHOT_SIGMAWOLF_ORB;
	if (shot.kind == SHOT_SIGMAWOLF_BOLT && (shot.anim.frame < 11 || shot.anim.frame >= 14))
		return;
	const WolfBox& box = wolfShotBoxes[index];
	const float x = shot.x + box.x, y = shot.y + box.y * shot.targetVy;
	bool overlaps = enemyOverlapsPlayer({ x, y, box.halfW, box.halfH }, *player);
	if (overlaps && shot.kind != SHOT_SIGMAWOLF_BOLT)
	{
		// Each of these shapes is a circle or a vertical capsule. Test its
		// rounded ends against the port's player bounds after the AABB check.
		const float halfSpine = std::max(0.0f, box.halfH - box.halfW);
		const float dx = std::max(0.0f, std::fabs(x - player->x) - PLAYER_HITBOX_WIDTH * 0.5f);
		const float dy = std::max({ 0.0f, y - halfSpine - player->y,
		                           player->y - PLAYER_HITBOX_HEIGHT - y - halfSpine });
		overlaps = dx * dx + dy * dy < box.halfW * box.halfW;
	}
	if (overlaps)
	{
		playerDamage(player, index <= 1 ? 10 : 12, shot.x);
		if (shot.kind == SHOT_SIGMAWOLF_ORB)
			shot.active = false;
	}
}

void draw(Shot const& shot, const C2D_Image*, float ox, float oy)
{
	const int* lit = lighting::waterLightsActive() ? sigmawolfAltRects : nullptr;
	if (shot.kind == SHOT_SIGMAWOLF_FLASH)
	{
		C2D_ImageTint tint;
		const u32 color = shot.targetVy > 0 ? C2D_Color32f(0.604f, 0.929f, 1.0f, 0.557f)
		                                  : C2D_Color32f(0.761f, 0.173f, 0.0f, 0.447f);
		C2D_PlainImageTint(&tint, color, 1.0f);
		C2D_SetTintMode(C2D_TintMult);
		atlas.draw(shot.anim, ox + shot.x, oy + shot.y, false, 0.0f, &tint, nullptr, 0.0f);
		C2D_SetTintMode(C2D_TintSolid);
		return;
	}
	if (shot.kind != SHOT_SIGMAWOLF_BOLT || shot.targetVy > 0)
	{
		atlas.draw(shot.anim, ox + shot.x, oy + shot.y, false, 0.0f, nullptr, lit, 0.0f);
		return;
	}
	const int index = atlas.step(shot.anim);
	const BossStep& step = sigmawolfSteps[index];
	const int rect = lit ? lit[index] : step.rect;
	if (rect < 0)
		return;
	C2D_Image image = atlas.image(rect);
	const float w = image.subtex->width, h = image.subtex->height;
	const BossPose& anchor = sigmawolfPoses[shot.anim.id];
	const C2D_DrawParams params = {
		{ std::round(ox + shot.x) + anchor.offsetX + step.centerX2 * 0.5f,
		  std::round(oy + shot.y) - anchor.offsetY - step.centerY2 * 0.5f, w, -h },
		{ w * 0.5f, h * 0.5f }, 0.0f, 0.0f,
	};
	C2D_DrawImage(image, &params, nullptr);
}

void hunterUpdate(Shot& shot, float dt)
{
	if (shot.motionTicks++ == 0)
		audioPlaySfx(SFX_ENEMY_SHOT_FIRED2);
	if (introEnemy::advance(shot.anim))
		shot.active = false;
	if (shot.anim.id == HUNTER_SHOT)
	{
		shot.vx += (shot.targetVx - shot.vx) * 0.8f;
		shot.vy += (shot.targetVy - shot.vy) * 0.8f;
		shot.x += shot.vx * dt;
		shot.y += shot.vy * dt;
	}
}

void hunterTouch(Shot& shot, Player* player)
{
	if (!s_defeated && shot.anim.id == HUNTER_SHOT && enemyOverlapsPlayer({ shot.x, shot.y, 3, 3 }, *player))
	{
		playerDamage(player, 3, shot.x);
		introEnemy::play(shot.anim, HUNTER_SHOT_HIT);
	}
}

void hunterDraw(const Shot& shot, const C2D_Image* images, float ox, float oy)
{
	introEnemy::drawIntroAnimation(images, shot.anim, ox + shot.x, oy + shot.y, false, nullptr);
}

} // namespace

void bindEnemies()
{
	s_defeated = false;
	s_smoke = vfxFindAnim("smallSmoke");
	for (unsigned i = 0; i < sizeof(s_spawns) / sizeof(*s_spawns); ++i)
		s_spawns[i] = { i < 2 ? ENEMY_PHUNTER : ENEMY_TELLY, wolfSummons[i].x, wolfSummons[i].y,
		                i == 0 ? 1 : i == 1 ? -1 : 0, false, false };
	s_phunter = introEnemy::PHUNTER_DEF;
	s_phunter.hp = 12; // phunter.gd only uses seven HP in the Intro stage.
	s_phunter.init = phunterInit;
	s_phunter.update = phunterUpdate;
	s_enemies[ENEMY_PHUNTER] = &s_phunter;
	s_enemies[ENEMY_TELLY] = &introEnemy::TELLY_DEF;
	s_shots[SHOT_HUNTER] = { 48, hunterUpdate, hunterTouch, hunterDraw, nullptr };
	s_shots[SHOT_SIGMAWOLF_ORB] = { 112, updateOrb, touch, nullptr, nullptr };
	s_shots[SHOT_SIGMAWOLF_BOLT] = { 148, updateBolt, touch, nullptr, nullptr };
	s_shots[SHOT_SIGMAWOLF_DOWN_FIRE] = { 48, updateDownFire, touch, nullptr, nullptr };
	s_shots[SHOT_SIGMAWOLF_GROUND_FIRE] = { 32, updateGroundFire, touch, nullptr, nullptr };
	s_shots[SHOT_SIGMAWOLF_CLAW] = { 48, updateClaw, touch, nullptr, nullptr };
	s_shots[SHOT_SIGMAWOLF_FLASH] = { 48, advance, nullptr, nullptr, nullptr };
	s_shots[SHOT_SIGMAWOLF_SUMMON] = { 48, advance, nullptr, nullptr, nullptr };
	enemyShotsBindExtra(SHOT_HUNTER, nullptr, 0);
	enemySystemBind(SET, false);
	enemyShotsReset(MAX_WATER_ENEMY_SHOTS);
}

void clearEnemies() { enemySystemUnbind(); }

void defeatEnemies()
{
	s_defeated = true;
	for (Enemy& enemy : enemyPool)
	{
		if (!enemy.active || enemy.deathTimer != 0)
			continue;
		if (enemy.type == ENEMY_PHUNTER)
			enemyHit(enemy, 99);
		else
			enemyKill(enemy);
	}
}

void summonEnemies(const Player& player, bool flying)
{
	const float x = player.x - SIGMA4_PLAYER_ORIGIN_X;
	for (int i = flying ? 2 : 0; i < (flying ? 6 : 2); ++i)
	{
		const auto& summon = wolfSummons[i];
		if (summon.greater ? x <= summon.cutoff : x >= summon.cutoff)
			continue;
		if (enemySystemSpawnMarked(i, player))
			spawn(SHOT_SIGMAWOLF_SUMMON, SW_SUMMON_DEFAULT, 90, summon.x, summon.y);
	}
}

void updateShots(const Player& player, float dt) { enemySystemUpdate(player, dt); }
void touchShots(Player& player) { enemySystemDamagePlayer(&player); }

void drawAttacks(float ox, float oy)
{
	using namespace gameview;
	enemySystemDraw(gameplayImages, ox, oy, 0);
	for (int layer = 4; layer <= 7; ++layer)
		for (int i = 0; i < enemyShotsCapacity(); ++i)
		{
			const Shot& shot = enemyShotAt(i);
			if (!shot.active || shot.kind < SHOT_SIGMAWOLF_ORB || shot.kind > SHOT_SIGMAWOLF_SUMMON ||
			    shot.kind == SHOT_SIGMAWOLF_FLASH)
				continue;
			const int z = shot.kind == SHOT_SIGMAWOLF_SUMMON ? 7 : shot.kind <= SHOT_SIGMAWOLF_BOLT ? 6 : 4;
			if (z == layer)
				draw(shot, gameplayImages, ox, oy);
		}
}

void drawFlashes(float ox, float oy)
{
	for (int i = 0; i < enemyShotsCapacity(); ++i)
	{
		const Shot& shot = enemyShotAt(i);
		if (shot.active && shot.kind == SHOT_SIGMAWOLF_FLASH)
			draw(shot, nullptr, ox, oy);
	}
}

void submitLight(const WolfLight& light, float x, float y, bool flipY)
{
	const float rgb[] = { light.r, light.g, light.b };
	lighting::addWaterLight(x + light.x, y + (flipY ? -light.y : light.y), light.rx, light.ry, 0.0f,
	                        rgb, light.mask, wolfLightProfiles[light.profile], wolfLightSize, wolfLightSize);
}

void submitShotLights()
{
	for (const Enemy& enemy : enemyPool)
	{
		if (!enemy.active)
			continue;
		const int first = enemy.type == ENEMY_PHUNTER ? 0 : 2;
		submitLight(wolfEnemyLights[first], enemy.x, enemy.y);
		submitLight(wolfEnemyLights[first + 1], enemy.x, enemy.y);
	}
	// Keep the visible heavy attacks ahead of the small flashes in the existing light budget.
	constexpr EnemyShotKind kinds[] = { SHOT_SIGMAWOLF_BOLT, SHOT_SIGMAWOLF_CLAW, SHOT_SIGMAWOLF_SUMMON,
	                                    SHOT_SIGMAWOLF_ORB, SHOT_SIGMAWOLF_DOWN_FIRE, SHOT_SIGMAWOLF_GROUND_FIRE,
	                                    SHOT_HUNTER, SHOT_SIGMAWOLF_FLASH };
	int submitted = 0;
	for (EnemyShotKind kind : kinds)
		for (int i = 0; i < enemyShotsCapacity() && submitted < 10; ++i)
		{
			const Shot& shot = enemyShotAt(i);
			if (!shot.active || shot.kind != kind || !enemyNearView(shot.x, shot.y, 64.0f))
				continue;
			const auto& light = kind == SHOT_HUNTER ? wolfEnemyLights[4] : wolfShotLights[kind - SHOT_SIGMAWOLF_ORB];
			submitLight(light, shot.x, shot.y, kind == SHOT_SIGMAWOLF_BOLT && shot.targetVy < 0);
			++submitted;
		}
}

void spawnOrb(float x, float y, int direction)
{
	const float angle = RADIAN * direction / 39.0f;
	spawn(SHOT_SIGMAWOLF_ORB, SW_ORB_PRE_SHOT, 180, x, y, std::cos(angle) * ORB_SPEED, std::sin(angle) * ORB_SPEED);
	spawn(SHOT_SIGMAWOLF_FLASH, SW_FLASH_DEFAULT, 40, x, y);
	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
	cameraShakeAt(1.0f, x, y, true);
}

void spawnBolt(float x, float y, bool flip)
{
	spawn(SHOT_SIGMAWOLF_BOLT, SW_BOLT_DEFAULT, 90, x, y, 0, 0, flip);
	cameraShakeAt(0.7f, x, y, true);
}

void playBoltSound(SfxId sound, float x, float y)
{
	const Camera& listener = *cameraGet();
	const float dx = x - listener.x, dy = y - listener.y;
	const float radius = wolfBoltAttenuation[0];
	const float distanceSquared = dx * dx + dy * dy;
	if (distanceSquared < radius * radius)
		audioPlaySfxAtVolume(sound, std::pow(1.0f - std::sqrt(distanceSquared) / radius, wolfBoltAttenuation[1]));
}

void spawnClaw(float x, float y) { spawn(SHOT_SIGMAWOLF_CLAW, SW_CLAW_DEFAULT, 45, x, y); }

void spawnFire(float x, float y)
{
	spawn(SHOT_SIGMAWOLF_DOWN_FIRE, SW_DOWN_DEFAULT, 180, x, y, 0, FIRE_SPEED);
	spawn(SHOT_SIGMAWOLF_FLASH, SW_FLASH_DEFAULT, 40, x, y, 0, 0, true);
	audioPlaySfx(SFX_FIRE1);
}

} // namespace sigma4::wolf
