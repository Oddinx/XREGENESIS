/* The weapons of X: the buster (lemon shot and the two charged shots) and the special weapons.
 *
 * The rules come from the original game:
 *
 *   Regenesisresources/scripts/Player/player.gd   the shooting and charging
 *   Regenesisresources/scripts/Player/shots.gd    the shots themselves
 *   Regenesisresources/scripts/Player/weapons.gd  the weapon cycle
 *   Regenesisresources/scenes/Player/player.tscn  the timers
 *
 * A tap of the shot button fires a lemon shot.  Holding the button charges
 * the shot: after 0.6 seconds it is a shot of level one and after 1.3 more
 * seconds it is a shot of level two.  Letting go of the button fires the
 * charged shot.
 *
 * The shots live in a fixed pool, so nothing is allocated while the game
 * runs.  The buster lives in weapons.cpp, the weapon of Arson Vulpine in
 * weapons_fire.cpp, and the state they share in weapons_internal.h.
 */
#pragma once

#include "game_state.h"
#include "player.h"

/* The number of shots that may be alive at the same time.  A volley of the fire weapon is four
 * shots and its charged shot is a wall of fifteen, so the pool has to hold more than the three
 * volleys the original game allows on the screen. */
#define MAX_PLAYER_SHOTS 64

/* The speed of a shot.  This is the STANDARD_SHOT_SPEED of the original. */
#define SHOT_SPEED 550.0f

/* The frames before another shot may be fired.  This is the
 * canShootAgainTimer of the original: 0.06 s. */
#define SHOT_COOLDOWN_FRAMES 4

/* The frames the shooting picture of X is shown.  This is the shootingTimer
 * of the original: 0.2 s. */
#define SHOT_ANIM_FRAMES 12

/* The frames the shot button has to be held before the shot is charged to
 * level one.  This is the startChargingTimer of the original: 0.6 s. */
#define CHARGE_LEVEL1_FRAMES 36

/* The frames the shot button has to be held after the first level before the
 * shot is charged to level two.  This is the shotChargeTimer2 of the
 * original: 1.3 s. */
#define CHARGE_LEVEL2_FRAMES 78

/* The frames before another special shot may be fired.  This is the
 * defaultSpecialShotTimer of the original: 0.3 s. */
#define SPECIAL_SHOT_COOLDOWN_FRAMES 18

/* The kinds of shots. */
typedef enum
{
	SHOT_NONE = 0,
	SHOT_LEMON,          /* the lemon shot */
	SHOT_CHARGE1,        /* the charged shot of level one */
	SHOT_CHARGE2,        /* the charged shot of level two */
	SHOT_FIRE_MAIN,      /* the big fireball of the standard fire shot */
	SHOT_FIRE,           /* one of the three small fireballs of the standard fire shot */
	SHOT_FIRE_CHARGED,   /* one pillar of the wall of the charged fire shot */
	SHOT_SWAMP,
	SHOT_SWAMP_SHIELD,
	SHOT_SNOW,
	SHOT_SNOW_CHARGED,
	SHOT_DESERT,
	SHOT_DESERT_CHARGED,
	SHOT_TRAIN,
	SHOT_TRAIN_CHARGED,
	SHOT_CHARGE_BEAM,
	SHOT_AIR,
	SHOT_AIR_CHARGED,
	SHOT_WATER,
	SHOT_WATER_CHARGED,
	SHOT_SPACE,
	SHOT_SPACE_SHARD,
	SHOT_SPACE_SHIELD,
	SHOT_HADOUKEN
} ShotKind;

enum BusterTarget { BUSTER_NO_TARGET, BUSTER_ENEMY, BUSTER_PROP, BUSTER_BEE_BLADER, BUSTER_VILE, BUSTER_INTRO_BOSS, BUSTER_FIRE_ENTITY, BUSTER_FIRE_BOSS, BUSTER_SWAMP_GIMMICK, BUSTER_SWAMP_BOSS, BUSTER_SNOW_GIMMICK, BUSTER_SNOW_BOSS, BUSTER_DESERT_GIMMICK, BUSTER_DESERT_BOSS, BUSTER_TRAIN_GIMMICK, BUSTER_TRAIN_BOSS, BUSTER_AIR_GIMMICK, BUSTER_AIR_BOSS, BUSTER_WATER_GIMMICK, BUSTER_WATER_BOSS, BUSTER_WATER_BOSS_ROCK, BUSTER_SPACE_GIMMICK, BUSTER_SPACE_BOSS, BUSTER_SIGMA1_GIMMICK, BUSTER_VILE_BOSS, BUSTER_SIGMA1_BOSS, BUSTER_SIGMA2_GIMMICK, BUSTER_SIGMA2_BOSS, BUSTER_SIGMA3_GIMMICK, BUSTER_VILE_ONFOOT_BOSS, BUSTER_VELGUARDER_BOSS, BUSTER_SIGMA_BOSS, BUSTER_SIGMAWOLF_BOSS };

constexpr int DESERT_SHOT_HIT_WORDS = 3; // One bit per Desert wall or rack.

/* The most targets one shot remembers touching. */
constexpr int MAX_SHOT_HITS = 8;

/* One shot. */
typedef struct
{
	int active;       /* the place is used */
	ShotKind kind;
	WeaponId weapon;  /* the weapon that fired it, handed to whatever it hits */
	int damage;       /* includes the dash bonus at the moment of firing */
	float x;          /* the place of the shot */
	float y;
	float vx;         /* the speed of the shot */
	float vy;
	int flip;         /* the picture is mirrored */
	int anim;         /* the animation that is shown */
	int startAnim;    /* the animation before the shot flies */
	int flyAnim;      /* the animation of the shot that flies */
	int hitAnim;      /* the animation of the shot that hits a wall */
	int fallAnim;     /* the animation of a shot that falls to the floor */
	int frame;        /* the current frame of the animation */
	float frameTimer; /* the time the current frame is shown */
	float life;       /* the seconds the shot still lives */
	float delay;      /* the seconds the shot waits before it flies */
	int flying;       /* the shot flies */
	int hit;          /* the shot hit a wall and shows the flash of the hit */
	bool deflected;
	uint8_t ricochetDelay; /* StandardShot deflectedTimer, in 60 Hz steps. */
	BusterTarget ricochetSurface;
	int ricochetSurfaceIndex;
	bool counted;     /* the shot holds one of the simultaneous shot slots */
	bool pierces;     /* the shot goes on after it hit a target */
	bool grounded;    /* a falling shot came to rest on the floor */
	bool underwater;  /* fire variants keep their underwater animation after entering a WaterLine */
	bool spawnedNext; /* the pillar already made the next one of its wall */
	int iteration;    /* the number of the pillar inside its wall */
	int direction;    /* the way the wall of pillars grows: -1 or 1 */
	int bornFrame;    /* the frame the shot was made in, so it is not moved twice */
	float hitW;       /* the width of the box of the shot */
	float hitH;       /* the height of the box of the shot */
	float hitOffsetY; /* the middle of the box above the place of the shot */
	float drawOffsetY;/* the middle of the picture above the place of the shot */
	float fade;       /* fraction of opacity already faded */
	float angle;      /* rotating projectiles */
	float targetVx;   /* the speed the shot eases towards */
	float targetVy;
	float landTimer;  /* the seconds a shot has rested on the floor */
	BusterTarget homingTarget;
	int homingIndex;
	uint32_t contacts[MAX_SHOT_HITS];
	int contactCount;
	uint8_t swampHits;
	uint32_t desertHits[DESERT_SHOT_HIT_WORDS];
	uint32_t multipartEnemyHits; // A projectile can hit only one part of each enemy.
	uint32_t trainBossHits; // Piercing shots damage each boss or scrap wall once.
	bool airBossHit;
	bool waterBossHit;
	bool sigmaBeamContact;     // Level-three beam body-entry latches.
	bool swampBeamContact;
	uint8_t spaceBossHits;
	bool zeroBuster;
} PlayerShot;

struct MuzzleFlash
{
	float x, y;
	ShotKind kind;
	int ticks;
};

int weaponsBusterBaseDamage(ShotKind kind);
bool weaponsBusterDashBonus(const PlayerShot& shot);
int weaponsSpecialEnemyDamage(int baseDamage);
int weaponsBossShotDamage(const PlayerShot& shot, WeaponId weakness);

struct BusterHoming
{
	float x, y;
	BusterTarget previousTarget;
	int previousIndex;
	float bestDistance;
	float targetX, targetY;
	bool locked;
};

struct SaberTrace
{
	BusterTarget comboTarget;
	int comboIndex;
	bool passGuard;
	const uint32_t* touched;
	int touchedCount;
	const float* waveCenter;
};

struct BusterSweep
{
	float fromX, toX, y, halfW, halfH;
	float impactX;
	BusterTarget target;
	int index;
	bool armored;
	/* Targets the shot already hit; a shot that goes on after a hit skips them. */
	BusterTarget skipTarget[MAX_SHOT_HITS];
	int skipIndex[MAX_SHOT_HITS];
	int skipCount;
	uint8_t swampHits;
	WeaponId weapon;
	const uint32_t* desertHits;
	uint32_t multipartEnemyHits;
	int part; // 0 for targets with one pool of HP.
	uint32_t trainBossHits;
	BusterHoming* homing;
	bool airBossHit;
	bool waterBossHit;
	ShotKind shotKind;
	uint8_t spaceBossHits;
	const SaberTrace* saber;
	bool saberAgainstGuard;
	float saberX, saberY;

	void test(float left, float top, float right, float bottom,
	          BusterTarget kind, int slot, bool armor, int hitPart = 0, bool saberGuard = false);
	void testBoss(float left, float top, float right, float bottom,
	              BusterTarget kind, int slot, bool guard, bool invulnerable);
	bool saberFollowup(BusterTarget kind, int slot = 0) const
	{
		return saber && saber->comboTarget == kind && saber->comboIndex == slot;
	}
};

/* Put every shot away and forget the charge. */
void weaponsReset(void);

/* The frame of the picture of X, which moves the tip of the cannon. */
void weaponsSetPlayerAnimation(int animation, int frame, float frameMs, float elapsedMs);

enum class WeaponControls { Active, SceneLocked, Disabled };
/* Fire or advance shots according to the player's control state. */
void weaponsUpdate(Player* p, const PlayerInput* input, float dt, WeaponControls controls);
/* Tick the active character's pending Buster charge while the scene freezes shots. */
void weaponsAdvanceSceneCharge(const Player& player, bool shotHeld);
/* Move existing projectiles without updating firing input or charge. */
void weaponsAdvanceShots(const Player* player, float dt);
bool weaponsShootZeroBuster(Player& player, int charge, float x, float y, int direction);

enum class SaberHit { Miss, Guarded, Damaged, Boss };
SaberHit weaponsHitSaber(const BusterSweep& sweep, bool rising);
bool weaponsApplyingSaberHit();
bool weaponsSaberFollowup();
bool weaponsSaberThroughGuard();

/* Spawn a Hadouken projectile from X's palms (piercing, 99 enemy / 64 boss damage). */
void weaponsShootHadouken(Player* player);

/* Step over the unlocked weapons the way L and R do.  A change of weapon ends the charge. */
void weaponsCycleWeapon(int direction);

/* Forget the charge in progress, for when the equipped weapon changes from the outside. */
void weaponsCancelCharge(void);
void weaponsResetForSwap();

/* The weapon obtain screen has no stage, so its demonstration shots neither test a target nor
 * leave the picture.  These calls put a volley of the standard fire shot at a place of the
 * picture and move the shots of the pool. */
using WeaponDemoCollision = bool (*)(float x, float y, float radius);
using WeaponDemoSeek = bool (*)(float x, float y, float halfW, float halfH, float& targetX, float& targetY);
void weaponsDemoReset(WeaponDemoCollision solid = nullptr, WeaponDemoCollision target = nullptr,
                      WeaponDemoSeek seek = nullptr);
void weaponsDemoFireVolley(float x, float y, int direction, int shotType);
void weaponsDemoSwampShot(float x, float y, int aim);
void weaponsDemoSnowVolley(float x, float y);
void weaponsDemoDesertShot(float x, float y);
void weaponsDemoTrainShot(float x, float y);
void weaponsDemoAirShot(float x, float y);
void weaponsDemoWaterShot(float x, float y);
void weaponsDemoSpaceShot(float x, float y);
void weaponsDemoUpdate(float dt);
bool weaponsBusterPodDemo(Player& player, int ticks, const char*& pose);

/* The number of shots that are alive. */
int weaponsShotCount(void);
int weaponsShotLimit();

/* The shot with the given number, NULL when there is none. */
const PlayerShot* weaponsShotAt(int index);
int weaponsShotAgeTicks(const PlayerShot& shot);

const MuzzleFlash* weaponsMuzzleFlash(void);

/* The level of the charge: 0 through 3. */
int weaponsChargeLevel(void);

/* How much of the next level is charged, from 0 to 1. */
float weaponsChargeProgress(void);

enum class SpaceShotHit { None, Pierced, Stopped, Protected };
SpaceShotHit weaponsHitSpaceArmorShot(float fromX, float toX, float y, float halfW, float halfH,
                                      int damage, int bossDamage, uint32_t (&gimmickHits)[DESERT_SHOT_HIT_WORDS],
                                      float& impactX);
