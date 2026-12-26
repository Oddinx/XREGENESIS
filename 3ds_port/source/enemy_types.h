/* Enemy type ids and the spawn record shared by every stage.
 * One id per enemy, whatever stage spawns it.  The stage generators
 * (tools/make_gameplay_assets.py, tools/make_fire_entities_assets.py) emit these names,
 * so no generated table depends on the numeric value.
 */
#pragma once

enum EnemyType : unsigned char
{
	ENEMY_PHUNTER,
	ENEMY_SPIKY,
	ENEMY_TELLY,
	ENEMY_BALL_DE_VOUX,
	ENEMY_SMASHER,
	ENEMY_PUSHER,
	ENEMY_CITY_STORMER,
	ENEMY_BIRDY,
	ENEMY_METALL,
	ENEMY_WALL_CANNON,
	ENEMY_BAR_WAYING,
	ENEMY_HOGANMER,
	ENEMY_HOPPER_SR,
	ENEMY_CANNON_DRIVER,
	ENEMY_BATTON_BONE,
	ENEMY_GROUND_CANNON,
	ENEMY_TOMBORT,
	ENEMY_SWAMP_SPIDER,
	ENEMY_ICE_JUMPER,
	ENEMY_WOLF,
	ENEMY_STORK,
	ENEMY_FROST_HOGANMER,
	ENEMY_FROST_RAVEN,
	ENEMY_RIDE_ARMOR,
	ENEMY_WOLF_ICE_BLOCK,
	ENEMY_TURN_CANNON,
	ENEMY_SPIKE_ROLLER,
	ENEMY_SPINE,
	ENEMY_ASPIS,
	ENEMY_SAND_STORMER,
	ENEMY_COPTER,
	ENEMY_GANSEKI_CARRIER,
	ENEMY_HEAD_BANGER,
	ENEMY_AIR_CANNON,
	ENEMY_JAMMINGER,
	ENEMY_CLAM,
	ENEMY_PROP_FISH,
	ENEMY_VICTOROID,
	ENEMY_JELLY_FISH,
	ENEMY_UTUBORITA,
	ENEMY_RIDE_ARMOR_SPACE,
	ENEMY_SPIKY_BOUNCE,
	ENEMY_DEJIRA,
	ENEMY_EXPLODING_PLATFORM,
	ENEMY_CATERKILLER,
	ENEMY_FALLING_SPIKE,
	ENEMY_ICE_SPIKE_PLATFORM,
	ENEMY_BREAKING_EARTH,
	ENEMY_TYPE_COUNT
};

constexpr int MAX_ENEMIES = 24;

// dir: -1 or 1 fixes the facing; 0 lets the stage choose it (the Intro faces X).
// opening: spawned when the stage intro ends instead of by distance.
struct EnemySpawn
{
	EnemyType type;
	float x, y;
	int dir;
	bool opening;
	bool requiresRespawn;
};
