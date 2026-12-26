/* The enemy system shared by every stage: pool, spawn cycle, update, hit, death, contact
 * damage and draw.  A stage describes itself with one StageEnemySet and binds it with
 * enemySystemBind(); the system never switches on the enemy type.
 */
#pragma once

#include <citro2d.h>

struct BusterSweep;

#include "enemy_def.h"
#include "game_state.h"
#include "enemy_shot.h"
#include "enemy_types.h"
#include "player.h"

constexpr int MAX_ENEMY_SPAWNS = 128;
constexpr float ENEMY_SPAWN_MARGIN = 48.0f;
constexpr float ENEMY_DESPAWN_MARGIN = 144.0f;

struct StageEnemySet
{
	const EnemySpawn* spawns;
	int count;                                  // at most MAX_ENEMY_SPAWNS
	const EnemyDef* const* defs;                // indexed by EnemyType; null = never spawned here
	int (*damage)(int);                         // contact damage rule; null = unchanged
	void (*drawDefault)(const Enemy& e, const EnemyDrawCtx& ctx, bool flip);
	bool (*spawnsEnabled)();                    // null = always
	const ShotDef* shots;                       // indexed by ShotKind; null = no shots
	// Differences kept from the stages before they shared this system.
	bool dropAsProp;           // a kill drops its pickup as a prop (Fire)
	bool armorFirst;           // armor box is traced before the body box (Fire)
	bool flashRefresh;         // a hit always restarts the white flash (Fire)
	bool hitSfxOnKill;         // the hit sound and flash also play on the killing hit (Intro)
	bool shotsBeforeEnemies;   // enemy shots update before the enemies (Intro)
	bool flameLoop;            // submit the enemy flame volume immediately (Fire)
	bool (*spawnAllowed)(const EnemySpawn&);
	float hitFlashBlend;      // zero keeps the stage's existing tint
	bool trainWeaponHits;     // enable WEAPON_TRAIN through the shared target
	bool (*drawOverride)(const Enemy& e, const EnemyDrawCtx& ctx); // true if the stage drew the sprite
	bool (*hitTellyTarget)(BusterSweep& sweep, int damage); // applies a stage target closer than the enemy in the sweep
};

extern Enemy enemyPool[MAX_ENEMIES];

const StageEnemySet* enemySystemSet();   // the bound stage, null before the first bind

// Clears the pool and binds the stage.  opening: spawn the `opening` markers on the next update.
void enemySystemBind(const StageEnemySet& set, bool opening);
// Populate the level's Godot transition spawn band without advancing enemy AI.
void enemySystemSpawnForTransition(const Player& player);
void enemySystemUnbind();
bool enemySystemSpawn(const EnemySpawn& spawn, const Player& player);
bool enemySystemSpawnMarked(int index, const Player& player);
// Returns the flame sound volume so stages with another source can merge it before playback.
float enemySystemUpdate(const Player& player, float dt);
void enemyPlayFlameLoop(float volume);
void enemySystemDamagePlayer(Player* player);
void enemySystemDraw(const C2D_Image* images, float ox, float oy, unsigned tick);
int enemySystemActiveCount();

// Buster hooks (BUSTER_ENEMY).  apply returns true when the stage solids must be rebuilt.
void enemiesTraceBuster(BusterSweep& sweep);
int enemiesBusterHp(int index);
bool enemiesApplyBuster(const BusterSweep& sweep, int damage, WeaponId weapon);
void enemiesArmorHit(int index, BusterCharge charge);

const EnemyDef& enemyDef(const Enemy& e);
EnemyHurtBox enemyHurtBox(const Enemy& e);
bool enemyCanBeHit(const Enemy& e);
// Returns true when the stage solids must be rebuilt.
bool enemyHit(Enemy& e, int damage, int part = 0);
void enemyKill(Enemy& e);
void enemyRetire(Enemy& e);
