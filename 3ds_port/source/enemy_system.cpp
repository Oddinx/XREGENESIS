/* Enemy system shared by every stage.  See enemy_system.h. */
#include <math.h>
#include <string.h>

#include "audio.h"
#include "enemy_common.h"
#include "enemy_system.h"
#include "game_state.h"
#include "gameplay_anims.h"
#include "weapons.h"

Enemy enemyPool[MAX_ENEMIES];

namespace {

constexpr float OPENING_DESPAWN_DISTANCE = 600.0f;
constexpr float FLAME_LOOP_RANGE = 250.0f;
constexpr int TRIGGERED_SPAWN = -1;

// Keep each marker spent until the encounter and its origin leave the view.
struct SpentSpawn
{
	bool spent, cleared;
	float x, y;
};

struct FlameProbe
{
	bool any;
	float minDist;
};

const StageEnemySet* s_set;
SpentSpawn s_spent[MAX_ENEMY_SPAWNS];
bool s_openingPending;
float s_playerX, s_playerY;
bool s_hasPlayerPosition;

void hitFeedback(Enemy& e)
{
	audioPlaySfx(SFX_ENEMY_HIT);
	if (s_set->flashRefresh || e.flash == 0)
		e.flash = 6;
}

void spawnStandardDebris(const Enemy& e, const EnemyDef& def)
{
	if (def.customDeathDebris)
		return;
	constexpr float rangeSquared = 300.0f * 300.0f; // EnemyBase._create_broken_part
	for (const auto& part : standardEnemyDebris)
	{
		const float x = e.x + part.offsetX;
		const float y = e.y + def.standardDebrisDy + part.offsetY;
		const float dx = x - s_playerX, dy = y - s_playerY;
		if (!s_hasPlayerPosition || dx * dx + dy * dy <= rangeSquared)
			vfxSpawnDebris(part.rect, x, y, part.direction);
	}
}

void retireFar(const Player& player)
{
	for (Enemy& e : enemyPool)
	{
		if (!e.active)
			continue;
		const EnemyDef& def = enemyDef(e);
		const bool opening = e.spawnIndex >= 0 && s_set->spawns[e.spawnIndex].opening;
		if (opening || def.despawnDistance > 0.0f)
		{
			float dx = e.x - player.x;
			float dy = e.y - player.y;
			float distance = opening ? OPENING_DESPAWN_DISTANCE : def.despawnDistance;
			if (dx * dx + dy * dy > distance * distance &&
			    !(def.persistWhileDying && e.deathTimer != 0))
				enemyRetire(e);
			continue;
		}
		bool inRange = def.stayInRange ? def.stayInRange(e) :
		               enemyNearView(e.x, e.y, ENEMY_DESPAWN_MARGIN);
		if (!inRange && !(def.persistWhileDying && e.deathTimer != 0))
			enemyRetire(e);
	}
}

Enemy* freeSlotFor(int spawnIndex)
{
	Enemy* slot = nullptr;
	for (Enemy& e : enemyPool)
	{
		if (spawnIndex >= 0 && e.active && e.spawnIndex == spawnIndex)
			return nullptr;
		if (!e.active && !slot)
			slot = &e;
	}
	return slot;
}

bool spawnOne(const EnemySpawn& spawn, int index, const Player& player, const EnemyDef& def)
{
	Enemy* slot = freeSlotFor(index);
	if (!slot)
		return false;

	*slot = {};
	slot->active = true;
	slot->spawnIndex = index;
	slot->type = spawn.type;
	slot->x = spawn.x;
	slot->y = spawn.y;
	slot->dir = spawn.dir != 0 ? (spawn.dir < 0 ? -1 : 1) : (player.x < spawn.x ? -1 : 1);
	slot->hp = def.hp;
	def.init(*slot, player);
	return true;
}

bool inTransitionSpawnBand(const EnemySpawn& spawn, const Player& player)
{
	// LevelBase._spawn_enemies widens the inner boundary while TransitionScreen is active.
	constexpr float INNER_DISTANCE_SQUARED = 450.0f * 450.0f / 5.0f;
	constexpr float OUTER_DISTANCE_SQUARED = 460.0f * 460.0f;
	const float dx = player.x - PLAYER_GODOT_X_OFFSET - spawn.x;
	const float dy = player.y - spawn.y;
	const float distanceSquared = dx * dx + dy * dy;
	return distanceSquared > INNER_DISTANCE_SQUARED && distanceSquared < OUTER_DISTANCE_SQUARED;
}

void activate(const Player& player, bool duringTransition = false)
{
	for (int i = 0; i < s_set->count; ++i)
	{
		const EnemySpawn& spawn = s_set->spawns[i];
		const EnemyDef* def = s_set->defs[spawn.type];
		SpentSpawn& spent = s_spent[i];
		if (!def || spent.cleared || (s_set->spawnAllowed && !s_set->spawnAllowed(spawn)))
			continue;
		if (spent.spent)
		{
			if (enemyNearView(spawn.x, spawn.y, ENEMY_DESPAWN_MARGIN) ||
			    enemyNearView(spent.x, spent.y, ENEMY_DESPAWN_MARGIN))
				continue;
			spent.spent = false;
		}
		const bool atStart = !duringTransition && s_openingPending && spawn.opening;
		const bool inRange = duringTransition ? inTransitionSpawnBand(spawn, player) :
		                     (def->spawnInRange ? def->spawnInRange(spawn) :
		                                          enemyNearView(spawn.x, spawn.y, ENEMY_SPAWN_MARGIN));
		if (inRange || atStart)
			spawnOne(spawn, i, player, *def);
	}
}

void updateOne(Enemy& e, const Player& player, float dt, FlameProbe& flame)
{
	if (e.flash > 0)
		--e.flash;

	const EnemyDef& def = enemyDef(e);
	if (e.deathTimer > 0)
	{
		if (--e.deathTimer == 0)
			enemyKill(e);
		else if (def.updateDying)
			def.updateDying(e, dt);
		return;
	}
	if (e.launchTimer > 0 && def.updateLaunched)
	{
		def.updateLaunched(e, dt);
		return;
	}
	def.update(e, player, dt);

	EnemyHurtBox box;
	if (def.flameBox && def.flameBox(e, box))
	{
		flame.any = true;
		float d = hypotf(e.x - player.x, (e.y - 17.0f) - (player.y - 16.0f));
		if (d < flame.minDist)
			flame.minDist = d;
	}
}

float flameLoopVolume(const FlameProbe& flame)
{
	if (flame.any && flame.minDist < FLAME_LOOP_RANGE)
		return powf(1.0f - flame.minDist / FLAME_LOOP_RANGE, 0.36602148f);
	return 0.0f;
}

} // namespace

void enemySystemBind(const StageEnemySet& set, bool opening)
{
	s_set = &set;
	memset(enemyPool, 0, sizeof(enemyPool));
	memset(s_spent, 0, sizeof(s_spent));
	s_openingPending = opening;
	s_hasPlayerPosition = false;
	enemyShotsReset();
}

void enemySystemSpawnForTransition(const Player& player)
{
	if (s_set && player.hp > 0 && (!s_set->spawnsEnabled || s_set->spawnsEnabled()))
		activate(player, true);
}

bool enemySystemSpawn(const EnemySpawn& spawn, const Player& player)
{
	const EnemyDef* def = s_set ? s_set->defs[spawn.type] : nullptr;
	return def && spawnOne(spawn, TRIGGERED_SPAWN, player, *def);
}

bool enemySystemSpawnMarked(int index, const Player& player)
{
	if (!s_set || index < 0 || index >= s_set->count || index >= MAX_ENEMY_SPAWNS)
		return false;
	const EnemySpawn& spawn = s_set->spawns[index];
	const EnemyDef* def = s_set->defs[spawn.type];
	return def && spawnOne(spawn, index, player, *def);
}

void enemySystemUnbind()
{
	s_set = nullptr;
	memset(enemyPool, 0, sizeof(enemyPool));
	enemyShotsReset();
}

void enemyPlayFlameLoop(float volume)
{
	const bool active = volume > 0.01f;
	audioSetLoop(SFX_FIRE_LOOP, active);
	if (active)
		audioSetLoopVolume(SFX_FIRE_LOOP, volume);
}

float enemySystemUpdate(const Player& player, float dt)
{
	if (!s_set)
		return 0.0f;
	s_playerX = player.x - PLAYER_GODOT_X_OFFSET;
	s_playerY = player.y;
	s_hasPlayerPosition = true;
	retireFar(player);
	if (player.hp > 0 && (!s_set->spawnsEnabled || s_set->spawnsEnabled()))
		activate(player);
	s_openingPending = false;

	if (s_set->shotsBeforeEnemies && s_set->shots)
		enemyShotsUpdate(s_set->shots, dt);

	FlameProbe flame = { false, 1e9f };
	for (Enemy& e : enemyPool)
		if (e.active)
			updateOne(e, player, dt, flame);
	const float volume = player.hp > 0 ? flameLoopVolume(flame) : 0.0f;
	if (s_set->flameLoop)
		enemyPlayFlameLoop(volume);

	if (!s_set->shotsBeforeEnemies && s_set->shots)
		enemyShotsUpdate(s_set->shots, dt);
	return volume;
}

const StageEnemySet* enemySystemSet()
{
	return s_set;
}

const EnemyDef& enemyDef(const Enemy& e)
{
	return *s_set->defs[e.type];
}

EnemyHurtBox enemyHurtBox(const Enemy& e)
{
	return enemyDef(e).hurtBox(e);
}

bool enemyCanBeHit(const Enemy& e)
{
	if (!e.active || e.hp <= 0 || e.launchTimer != 0)
		return false;
	const auto exposed = enemyDef(e).isExposed;
	return !exposed || exposed(e);
}

void enemyRetire(Enemy& e)
{
	if (e.spawnIndex >= 0)
	{
		SpentSpawn& spawn = s_spent[e.spawnIndex];
		spawn.spent = true;
		spawn.x = e.x;
		spawn.y = e.y;
	}
	e.active = false;
}

void enemyKill(Enemy& e, bool showFinalExplosion)
{
	gameStateRecordEnemyKill();
	const EnemyDef& def = enemyDef(e);
	def.debris(e);
	spawnStandardDebris(e, def);
	if (def.clearsSpawn && e.spawnIndex >= 0)
		s_spent[e.spawnIndex].cleared = true;
	float dropX = e.x, dropY = e.y + def.dropDy;
	if (def.dropAtSpawn && e.spawnIndex >= 0)
	{
		dropX = s_set->spawns[e.spawnIndex].x;
		dropY = s_set->spawns[e.spawnIndex].y;
	}
	enemyFinishExplosion(e.x, e.y + def.explosionDy, dropX, dropY, s_set->dropAsProp, !def.noDrop,
	                     def.sceneDeathExplosion, showFinalExplosion);
	enemyRetire(e);
}

bool enemyHit(Enemy& e, int damage, int part)
{
	const EnemyDef& def = enemyDef(e);
	if (def.updateLaunched)
	{
		// Telly overrides EnemyBase's Buster hit. It becomes a friendly
		// projectile without deducting HP. Its 4 HP still governs piercing.
		hitFeedback(e);
		e.launchTimer = 300;
		e.vx = e.vy = 0.0f;
		return false;
	}

	if (part && def.damageShotPart)
	{
		def.damageShotPart(e, part, damage);
		if (s_set->hitSfxOnKill || e.hp > 0)
			hitFeedback(e);
	}
	else
	{
		if (s_set->hitSfxOnKill || e.hp - damage > 0)
			hitFeedback(e);
		e.hp -= damage;
	}
	if (def.onHit && def.onHit(e))
		return false;
	if (e.hp > 0)
		return false;
	if (def.onDefeat)
	{
		DefeatResult result = def.onDefeat(e);
		if (result != DEFEAT_KILL)
			return result == DEFEAT_DEFERRED_SOLIDS;
	}
	enemyKill(e);
	return false;
}

void enemySystemDamagePlayer(Player* player)
{
	if (!s_set || player->hp <= 0)
		return;
	for (Enemy& e : enemyPool)
	{
		if (!enemyCanBeHit(e))
			continue;

		const EnemyDef& def = enemyDef(e);
		int damage = enemyOverlapsPlayer(def.hurtBox(e), *player) ? def.contactDamage : 0;
		if (def.extraContact)
			damage = def.extraContact(e, *player, damage);
		if (damage != 0)
		{
			playerDamage(player, s_set->damage ? s_set->damage(damage) : damage, e.x);
			if (def.explodeOnContact)
				enemyKill(e);
		}

		EnemyHurtBox flame;
		if (def.contactDamage != 0 && def.flameBox && def.flameBox(e, flame) &&
		    enemyOverlapsPlayer(flame, *player))
			playerDamage(player, s_set->damage ? s_set->damage(def.contactDamage) :
			             def.contactDamage, e.x);
	}
	if (s_set->shots)
		enemyShotsTouch(s_set->shots, player);
}

void enemiesTraceBuster(BusterSweep& sweep)
{
	for (int i = 0; i < MAX_ENEMIES; ++i)
	{
		const Enemy& e = enemyPool[i];
		if (!enemyCanBeHit(e))
			continue;

		const EnemyDef& def = enemyDef(e);
		if (def.traceShotParts)
		{
			static_assert(MAX_ENEMIES <= 32, "multipart enemy indices exceed the shot hit mask");
			if (!(sweep.multipartEnemyHits & (1u << i)))
				def.traceShotParts(e, sweep, i);
			continue;
		}

		auto test = [&](const EnemyHurtBox& box, bool armored)
		{
			sweep.test(box.x - box.halfW, box.y - box.halfH, box.x + box.halfW,
			           box.y + box.halfH, BUSTER_ENEMY, i, armored);
		};
		EnemyHurtBox armor;
		const bool hasArmor = def.armorBox && !(sweep.saber && def.armorIgnoresSaber) && def.armorBox(e, armor);
		if (s_set->armorFirst && hasArmor)
			test(armor, true);
		const bool bypassArmor = def.weakToSpace && sweep.weapon == WEAPON_SPACE;
		test(def.hurtBox(e), !bypassArmor && def.bodyArmored && def.bodyArmored(e));
		if (!s_set->armorFirst && hasArmor)
			test(armor, true);
	}
}

int enemiesBusterHp(int index)
{
	if (index < 0 || index >= MAX_ENEMIES)
		return 0;
	return enemyPool[index].hp;
}

bool enemiesApplyBuster(const BusterSweep& sweep, int damage, WeaponId weapon)
{
	const int index = sweep.index;
	if (index < 0 || index >= MAX_ENEMIES || !enemyCanBeHit(enemyPool[index]))
		return false;
	// The shot carries the damage of its firing mode.
	switch (weapon)
	{
		case WEAPON_FIRE:
			if (enemyDef(enemyPool[index]).weakToFire)
				damage *= 2;
			return enemyHit(enemyPool[index], damage, sweep.part);
		case WEAPON_BUSTER:
		case WEAPON_SWAMP:
		case WEAPON_SNOW:
			return enemyHit(enemyPool[index], damage, sweep.part);
		case WEAPON_WATER:
			if (enemyDef(enemyPool[index]).weakToWater)
				damage *= 2;
			return enemyHit(enemyPool[index], damage, sweep.part);
		case WEAPON_DESERT:
			if (enemyDef(enemyPool[index]).weakToDesert)
				damage *= 2;
			return enemyHit(enemyPool[index], damage, sweep.part);
		case WEAPON_AIR:
			// Cannon Driver is the ported enemy with weakness_to_air.
			if (enemyPool[index].type == ENEMY_CANNON_DRIVER)
				damage *= 2;
			return enemyHit(enemyPool[index], damage, sweep.part);
		case WEAPON_TRAIN:
			if (enemyDef(enemyPool[index]).weakToTrain)
				damage *= 2;
			return enemyHit(enemyPool[index], damage, sweep.part);
		case WEAPON_SPACE:
		{
			Enemy& enemy = enemyPool[index];
			const EnemyDef& def = enemyDef(enemy);
			if (!def.weakToSpace)
				return enemyHit(enemy, damage, sweep.part);
			const bool closed = def.bodyArmored && def.bodyArmored(enemy);
			return enemyHit(enemy, closed ? enemy.hp : damage * 2, sweep.part);
		}
		default:
			return false;
	}
}

void enemiesArmorHit(int index, BusterCharge charge)
{
	if (index < 0 || index >= MAX_ENEMIES || !enemyPool[index].active)
		return;
	const EnemyDef& def = enemyDef(enemyPool[index]);
	if (def.onArmorHit)
		def.onArmorHit(enemyPool[index], charge);
}

void enemiesSaberGuard(int index)
{
	if (index < 0 || index >= MAX_ENEMIES || !enemyCanBeHit(enemyPool[index]))
		return;
	Enemy& enemy = enemyPool[index];
	if (const auto react = enemyDef(enemy).onSaberGuard)
		react(enemy);
}

int enemySystemActiveCount()
{
	int count = 0;
	for (const Enemy& e : enemyPool)
		count += e.active;
	return count;
}

void enemySystemDraw(const C2D_Image* images, float ox, float oy, unsigned tick)
{
	if (!s_set)
		return;
	C2D_ImageTint flash;
	float blend = s_set->hitFlashBlend > 0.0f ? s_set->hitFlashBlend : 1.0f;
	C2D_PlainImageTint(&flash, C2D_Color32(255, 255, 255, 255), blend);
	for (const Enemy& e : enemyPool)
	{
		if (!e.active)
			continue;
		const EnemyDef& def = enemyDef(e);
		if (!enemyNearView(e.x, e.y, def.drawMargin))
		{
			if (def.drawUnculled)
			{
				EnemyDrawCtx far = { images, e.x + ox, e.y + oy, ox, oy, tick, nullptr };
				def.drawUnculled(e, far);
			}
			continue;
		}
		if (def.blinkWhenDying && e.deathTimer > 0 && (e.deathTimer / 2) % 2 == 0)
			continue;
		float x = e.x;
		float y = e.y;
		if (def.adjustDraw)
			def.adjustDraw(e, x, y);
		const C2D_ImageTint* tint = e.flash > 0 ? &flash : nullptr;
		EnemyDrawCtx ctx = { images, x + ox, y + oy, ox, oy, tick, tint };
		if (def.drawUnculled)
			def.drawUnculled(e, ctx);
		if (def.drawExtra)
			def.drawExtra(e, ctx);
		if (s_set->drawOverride && s_set->drawOverride(e, ctx))
			continue;
		if (def.draw)
			def.draw(e, ctx);
		else if (s_set->drawDefault)
			s_set->drawDefault(e, ctx, !def.fixedFacing && e.dir > 0);
	}
	if (s_set->shots)
		enemyShotsDraw(s_set->shots, images, ox, oy);
}
