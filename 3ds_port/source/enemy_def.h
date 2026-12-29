/* The enemy struct and EnemyDef shared by every stage.
 * Each enemy type exports one const EnemyDef; a stage manager indexes them by EnemyType, so the
 * manager never switches on the type.  Optional hooks may be null.
 */
#pragma once

#include <citro2d.h>

#include "enemy_common.h"
#include "enemy_types.h"
#include "player.h"

struct BusterSweep;

// Scratch state of the enemies that need more than the generic fields.  Only the active
// type's member is valid; a freshly spawned enemy is zeroed.
struct StormerState
{
	int volleyCount, upBursts, missileTimer, missileShift;
	float hoverY;
};

struct CannonState
{
	float angle;
};

struct HoganState
{
	float flameX, flameY, emitX, emitY, emitDeg;
};

struct CopterState
{
	float spawnX, spawnY;
	int laneX;
	bool searchedForLane;
};

struct AirCannonState
{
	float spawnY, rotation, aimAngle;
	int openTicks;
};

struct JammingerState
{
	float spawnX, spawnY, retreatX, retreatY;
};

constexpr int ASPIS_SEGMENT_COUNT = 4;
struct AspisState
{
	u8 segmentHp[ASPIS_SEGMENT_COUNT];
	s8 headX, headY;
	bool playerInTurnArea, turnQueued, actionTriggered;
};

union EnemyScratch
{
	StormerState stormer;
	CannonState cannon;
	HoganState hogan;
	CopterState copter;
	AirCannonState airCannon;
	JammingerState jamminger;
	AspisState aspis;
	struct { float x, y; } origin;
};

static_assert(sizeof(StormerState) == sizeof(EnemyScratch),
              "the first union member must be the largest so a zeroed enemy zeroes all of it");

struct Enemy
{
	bool active;
	EnemyType type;
	int spawnIndex;
	float x, y, vx, vy;
	int dir;
	int hp;
	bool grounded;
	bool flag, flag2;
	int state;
	int flash;
	int hurtTimer;
	int deathTimer;
	int launchTimer;
	int timer1, timer2, timer3;
	SpriteAnim anim;
	SpriteAnim anim2;
	EnemyScratch scratch;
};

// x, y: draw position with the world offset already added (and the def's adjustDraw applied
// when the manager has one).  ox, oy: the world offset alone, for hooks that add it themselves.
struct EnemyDrawCtx
{
	const C2D_Image* images;
	float x, y;
	float ox, oy;
	unsigned tick;
	const C2D_ImageTint* tint;
};

// What happens when a hit takes an enemy to 0 hp (onDefeat).
enum DefeatResult { DEFEAT_KILL, DEFEAT_DEFERRED, DEFEAT_DEFERRED_SOLIDS };
enum class BusterCharge { None, Partial, Full };

// One entry per EnemyType.  Optional hooks may be null.
struct EnemyDef
{
	int hp;
	int contactDamage;                                   // 0 = no touch damage; before the stage's damage rule
	void (*init)(Enemy& e, const Player& player);        // after hp/position/direction defaults
	void (*update)(Enemy& e, const Player& player, float dt);
	void (*updateDying)(Enemy& e, float dt);             // while deathTimer runs
	void (*updateLaunched)(Enemy& e, float dt);          // non-null: a Buster hit launches it
	EnemyHurtBox (*hurtBox)(const Enemy& e);
	bool (*armorBox)(const Enemy& e, EnemyHurtBox& out); // second, deflecting box
	bool (*bodyArmored)(const Enemy& e);                 // shots hitting the body are deflected
	bool (*flameBox)(const Enemy& e, EnemyHurtBox& out); // damaging flame; also drives the fire loop
	int (*extraContact)(const Enemy& e, const Player& player, int damage);
	bool (*onHit)(Enemy& e);                             // after hp is lowered; true = handled
	void (*onArmorHit)(Enemy& e, BusterCharge charge);   // a Buster shot was deflected by armor
	DefeatResult (*onDefeat)(Enemy& e);                  // hp reached 0; null = die immediately
	void (*debris)(const Enemy& e);
	void (*adjustDraw)(const Enemy& e, float& x, float& y);
	void (*drawExtra)(const Enemy& e, const EnemyDrawCtx& ctx);
	void (*draw)(const Enemy& e, const EnemyDrawCtx& ctx);   // replaces the default sprite draw
	void (*drawUnculled)(const Enemy& e, const EnemyDrawCtx& ctx); // runs even when the enemy is outside drawMargin
	bool (*spawnInRange)(const EnemySpawn& spawn);
	bool (*stayInRange)(const Enemy& e);
	float drawMargin;
	float explosionDy;         // explosion offset from the enemy position
	float dropDy;              // pickup drop offset
	bool fixedFacing;          // sprite is never mirrored
	bool explodeOnContact;
	bool blinkWhenDying;
	bool clearsSpawn;          // never respawns once destroyed
	bool persistWhileDying;    // not despawned by distance while its death timer runs
	float despawnDistance;     // distance from X, when nonzero
	bool noDrop;
	bool dropAtSpawn;
	bool weakToFire;           // WEAPON_FIRE deals double damage
	bool ignoresDashShotBonus;
	void (*traceShotParts)(const Enemy& e, BusterSweep& sweep, int index);
	void (*damageShotPart)(Enemy& e, int part, int damage); // updates HP and leaves death handling to the system
	bool weakToDesert;        // WEAPON_DESERT deals double damage
	bool weakToSpace;         // WEAPON_SPACE doubles damage and destroys the closed Air Cannon
	bool weakToTrain;
	bool weakToWater;
	bool (*isExposed)(const Enemy& e);                    // null = hittable whenever alive
	bool armorIgnoresSaber;                              // only the hurt box responds to saber swings
	void (*onSaberGuard)(Enemy& e);                       // optional reaction to a blocked saber swing
	bool sceneDeathExplosion;                            // EnemyExplosion scene origin and SFX
	bool customDeathDebris;                             // death does not use EnemyBase's standard fragments
	float standardDebrisDy;                             // EnemyBase.adjustment_pos.y
};
