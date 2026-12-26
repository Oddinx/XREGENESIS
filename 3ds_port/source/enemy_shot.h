/* Enemy shots shared by every stage: one pool, one lifetime rule.  Each EnemyShotKind has a ShotDef
 * row (in the stage that owns the kind) holding what differs: movement, contact and drawing.
 */
#pragma once

#include <citro2d.h>

#include "enemy_common.h"
#include "player.h"

constexpr int MAX_ENEMY_SHOTS = 24;
constexpr int MAX_WATER_ENEMY_SHOTS = 80;

enum EnemyShotKind : unsigned char
{
	SHOT_HUNTER,
	SHOT_CITY_STORMER_MISSILE,
	SHOT_METALL,
	SHOT_WALL_CANNON,
	SHOT_HOPPER,
	SHOT_CANNON_DRIVER,
	SHOT_GROUND_CANNON,
	SHOT_TOMBORT,
	SHOT_ICE,
	SHOT_FROST_RAVEN,
	SHOT_TURN_CANNON,
	SHOT_ASPIS,
	SHOT_TRAIN_COPTER_BOMB,
	SHOT_TRAIN_CARRIER_CARGO,
	SHOT_TRAIN_CARRIER_MISSILE,
	SHOT_TRAIN_CANNON_BALL,
	SHOT_TRAIN_SCRAP,
	SHOT_TRAIN_LOW,
	SHOT_TRAIN_HIGH,
	SHOT_AIR_SWORD,
	SHOT_AIR_IMPACT,
	SHOT_AIR_WIND,
	SHOT_AIR_FLASH_HIGH,
	SHOT_AIR_FLASH_LOW,
	SHOT_WATER_BOMB,
	SHOT_WATER_RIDER,
	SHOT_WATER_CLAM,
	SHOT_WATER_VICTOROID,
	// Preserve the contiguous Swamp and Snow tail checked by their shot tables.
	SHOT_DESERT_TAIL,
	SHOT_DESERT_BIG,
	SHOT_WATER_BOSS_ORB,
	SHOT_WATER_BOSS_BOLT,
	SHOT_WATER_BOSS_BUBBLE,
	SHOT_WATER_BOSS_ROCK,
	SHOT_WATER_BOSS_FLASH,
	SHOT_SPACE_BOSS_LASER,
	SHOT_SPACE_BOSS_BALL,
	SHOT_SPACE_BOSS_AIR_BALL,
	SHOT_SPACE_BOSS_FLASH,
	SHOT_SPACE_BOSS_SPAWN_ELECT,
	SHOT_CATERKILLER,
	SHOT_SIGMA4_FIRE,
	SHOT_SIGMA4_ICE,
	SHOT_SIGMA4_AIMED,
	SHOT_SIGMA4_SWING,
	SHOT_SIGMA4_DOG_FLASH,
	SHOT_SIGMA4_SIGMA_FLASH,
	SHOT_SIGMA4_CAPE,
	SHOT_SIGMA4_BOSS_SMOKE,
	SHOT_SIGMAWOLF_ORB,
	SHOT_SIGMAWOLF_BOLT,
	SHOT_SIGMAWOLF_DOWN_FIRE,
	SHOT_SIGMAWOLF_GROUND_FIRE,
	SHOT_SIGMAWOLF_CLAW,
	SHOT_SIGMAWOLF_FLASH,
	SHOT_SIGMAWOLF_SUMMON,
	// The Swamp and Snow encounters expect their shot tables to share the tail of this enum.
	SHOT_SWAMP_PARACHUTE,
	SHOT_SWAMP_HOMING,
	SHOT_SWAMP_COPTER_BOMB,
	SHOT_SNOW_BLAST,
	SHOT_SNOW_BOUNCE,
	SHOT_SNOW_RAIN,
	SHOT_SNOW_SPIKE,
	SHOT_KIND_COUNT
};

struct Shot
{
	bool active;
	EnemyShotKind kind;
	bool hit;
	float x, y, vx, vy, targetVx, targetVy;
	int life;
	SpriteAnim anim;
	int motionTicks;
};

struct ShotDef
{
	float margin;                                          // despawn distance from the view
	void (*update)(Shot& s, float dt);                     // null = this table does not update the kind
	void (*touch)(Shot& s, Player* player);                // contact with the player
	void (*draw)(const Shot& s, const C2D_Image* images, float ox, float oy); // null = drawn by the owning encounter
	void (*onExpire)(Shot& s);                             // null = nothing; life or view ran out
};

void enemyShotsReset(int capacity = MAX_ENEMY_SHOTS);
// A stage boss can supply definitions for a contiguous range in the shared pool.
// With multiple dispatch tables in a stage, owner selects the one that runs these definitions.
void enemyShotsBindExtra(EnemyShotKind first, const ShotDef* defs, int count, const ShotDef* owner = nullptr);
bool enemyShotSpawn(const Shot& shot);   // false when the pool is full
void enemyShotsUpdate(const ShotDef* defs, float dt);
void enemyShotsTouch(const ShotDef* defs, Player* player);
void enemyShotsDraw(const ShotDef* defs, const C2D_Image* images, float ox, float oy);
Shot& enemyShotAt(int index);
int enemyShotsCapacity();
