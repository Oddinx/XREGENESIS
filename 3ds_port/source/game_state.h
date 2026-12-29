/* Global game progress that outlives screens and stage restarts (GameManager of the Godot project).
 *
 * One static struct, no allocation.  Per-Maverick data is a bitmask indexed by Maverick, in the
 * order of the Stage Select grid, so every future Maverick stage reuses the same calls.
 */
#pragma once

#include <stdint.h>

enum StageId : int;

enum Maverick
{
	MAV_AIR = 0,
	MAV_FIRE,
	MAV_TRAIN,
	MAV_WATER,
	MAV_SNOW,
	MAV_DESERT,
	MAV_SPACE,
	MAV_SWAMP,
	MAV_COUNT
};

/* The weapons of X, in the order weapons.gd cycles through them (cycle_weapon).  Every special
 * weapon is the Maverick after it minus one, so WEAPON_FIRE - 1 == MAV_FIRE and the unlock bit of
 * GameState.weaponsUnlocked is shared by both. */
enum WeaponId
{
	WEAPON_BUSTER = 0,
	WEAPON_AIR,
	WEAPON_FIRE,
	WEAPON_TRAIN,
	WEAPON_WATER,
	WEAPON_SNOW,
	WEAPON_DESERT,
	WEAPON_SPACE,
	WEAPON_SWAMP,
	WEAPON_COUNT
};

static_assert(WEAPON_COUNT == MAV_COUNT + 1, "one special weapon per Maverick, after the buster");
static_assert(WEAPON_AIR - 1 == MAV_AIR && WEAPON_FIRE - 1 == MAV_FIRE && WEAPON_TRAIN - 1 == MAV_TRAIN &&
              WEAPON_WATER - 1 == MAV_WATER && WEAPON_SNOW - 1 == MAV_SNOW &&
              WEAPON_DESERT - 1 == MAV_DESERT && WEAPON_SPACE - 1 == MAV_SPACE &&
              WEAPON_SWAMP - 1 == MAV_SWAMP, "WeaponId and Maverick share the Stage Select order");

/* GameManager.MAX_AMMO_AMOUNT: the energy of every special weapon. */
constexpr int GAME_WEAPON_MAX_AMMO = 32;

/* GameManager.SMALL_AMMO_AMOUNT / LARGE_AMMO_AMOUNT on normal difficulty (item_pickup.gd). */
constexpr int GAME_SMALL_AMMO_AMOUNT = 4;
constexpr int GAME_LARGE_AMMO_AMOUNT = 10;

/* Bits of GameState.upgradesUnlocked. */
constexpr uint32_t UPGRADE_HELMET = 1u << 0;   /* GameManager.helmet_upgrade */
constexpr uint32_t UPGRADE_BUSTER = 1u << 1;   /* GameManager.buster_upgrade */
constexpr uint32_t UPGRADE_LEG2 = 1u << 2;     /* GameManager.leg_upgrade2 */
constexpr uint32_t UPGRADE_CHEST = 1u << 3;    /* GameManager.chest_upgrade */
constexpr uint32_t UPGRADE_BUSTER2 = 1u << 4;  /* GameManager.buster_upgrade2 */
constexpr uint32_t UPGRADE_ARM = 1u << 5;      /* GameManager.arm_upgrade */
constexpr uint32_t UPGRADE_LEG = 1u << 6;      /* GameManager.leg_upgrade */
constexpr uint32_t UPGRADE_CHEST2 = 1u << 7;   /* GameManager.chest_upgrade2 */
constexpr uint32_t UPGRADE_HADOUKEN = 1u << 8; /* GameManager.hadouken_upgrade */

/* GameManager.lives starts at 2 (normal difficulty); the HUD shows one digit and Godot stops
 * granting extra lives at 9, the stored value is clamped at 99. */
constexpr int GAME_LIVES_START = 2;
constexpr int GAME_LIVES_EASY = 4;
constexpr int GAME_LIVES_MAX = 99;
constexpr int GAME_LIVES_PICKUP_CAP = 9;

/* GameManager.chips has 200 slots (the stages use 0..159 for the 160 chips). */
constexpr int GAME_CHIP_SLOTS = 200;
constexpr int GAME_CHIP_WORDS = (GAME_CHIP_SLOTS + 31) / 32;

constexpr int GAME_BASE_MAX_HP = 16;
constexpr int GAME_HEART_HP = 2;

struct GameState
{
	int lives;
	uint8_t heartsCollected;  /* bit per Maverick */
	uint8_t etanksCollected;  /* bit per Maverick, GameManager.etank_<level> */
	uint8_t bossesDefeated;   /* bit per Maverick */
	uint8_t weaponsUnlocked;  /* bit per Maverick */
	uint32_t upgradesUnlocked; /* bit per upgrade capsule */
	uint32_t chipsCollected[GAME_CHIP_WORDS]; /* bit per chip number */
	int chipsSpent;           /* chips paid to the Upgrade Pods */

	/* GameManager.current_weapon and GameManager.ammo_<weapon> / MAX_AMMO_AMOUNT.  The buster
	 * holds no energy, so its slot stays at zero. */
	WeaponId currentWeapon;
	int weaponAmmo[WEAPON_COUNT];
	int weaponMaxAmmo[WEAPON_COUNT];

	/* Debug toggles of the pause menu, never saved. */
	bool debugInvincible;
	bool debugInfJump;
	bool debugAllWeapons;     /* grants the eight special weapons for testing */
	bool debugZeroSwap;       /* temporarily enables SELECT to swap X and Zero */
	bool debugAllChips;       /* grants all virtual chips and waives capsule payments */

	/* GameManager.global_lights_on: the lightmap composed over the world (see lighting.h). */
	bool lightsEnabled;
	bool sigma_level_1_complete;
	bool sigma_level_2_complete;
	bool sigma_level_3_complete;
	int totalDeaths;           /* GameManager.total_deaths; -1 if the imported slot did not track deaths */
	int hadoukenPlatformCount; /* GameManager.on_hadouken_platform_count */
	bool gameBeaten;
	bool zeroUnlocked;         /* unlocked in this slot, independently of the active character */
	int etankEnergy;           /* reserve shared by X and Zero, displayed in filled rows */
};

extern GameState gameState;
extern bool gameStateDebugHadoukenPod;  /* Session-only Sigma 1 capsule override. */

// SaveLoad.SAVE_SLOT_COUNT. Public slot numbers are 1-based.
constexpr int GAME_SAVE_SLOT_COUNT = 6;
enum class GameDifficulty : uint8_t { Easy, Normal, Hard, Count };
enum class GameMode : uint8_t { Standard, Zero, Coop, BossRush, Pvp, Count };
enum class GameSlotStatus { Empty, Saved, Unreadable };

constexpr bool gameModePlayable(GameMode mode)
{
	return mode == GameMode::Standard || mode == GameMode::Zero;
}

struct GameSlotSummary
{
	int completePercent;
	GameDifficulty difficulty;
	GameMode gameMode;
	int etanks, chips, hearts, upgrades;
};

struct GameOptions
{
	bool environmentParticles, lights, displayFps, lowHealthPulse;
};

/* A new game: everything back to the start values, debug toggles off. */
void gameStateReset();
void gameStateFinishFortress();
bool gameStateStartSaving();
void gameStateStopSaving();

// Gameplay saves are queued to the SD worker. A ticket of zero means the
// request could not be queued. Poll from the results screen while it saves.
enum class GameSaveStatus { Pending, Saved, Failed };
uint32_t gameStateSave();
GameSaveStatus gameStateSaveStatus(uint32_t ticket);
uint32_t gameStateSaveRevision();

// Global achievement progress uses the same SD worker independently of slots.
uint32_t gameStateLoadAchievements();
uint32_t gameStateSavedAchievements();
void gameStateQueueAchievements(uint32_t flags);

void gameStateBeginStage();
void gameStateRestartStage();
void gameStateDiscardStageClear();
bool gameStateWasMaverickStageCleared(StageId stage);
uint32_t gameStateSaveStageClear(StageId stage);
void gameStateAcceptStageClear(StageId stage);

struct StageRunStats
{
	float seconds;
	int enemies, damage, retries;
};

StageRunStats gameStateStageStats();
void gameStateAddStageTime(float seconds);
void gameStateRecordEnemyKill();
void gameStateRecordDamage(int hpBefore, int hpAfter);
// Returns the slot's status and fills the summary when a save was read.
GameSlotStatus gameStateReadSlot(int slot, GameSlotSummary& summary);
bool gameStateLoadSlot(int slot);
bool gameStateCreateSlot(int slot, GameDifficulty difficulty, GameMode mode);
bool gameStateDeleteSlot(int slot);
int gameStateActiveSlot();
bool gameStateIsZeroMode();
bool gameStateZeroUnlocked();
bool gameStateZeroAvailable();
bool gameStateIsZeroActive();
void gameStateSelectCharacter(bool zero);
void gameStateResetStageWeapon();
GameDifficulty gameStateDifficulty();
GameOptions gameStateOptions();
bool gameStateSaveOptions(const GameOptions& options);
void gameStateLoadLanguage();
bool gameStateSaveLanguage();
bool gameStateIntroCleared();

/* Lives. gameStateLoseLife returns true on Game Over (lives dropped below 0) and then refills
 * the lives for the next run, like GameManager._on_died_timer_timeout. */
bool gameStateAddLife();
bool gameStateLoseLife();

/* Health: the base bar plus two points per Heart Tank. */
int gameStateMaxHp();
bool gameStateHasHeart(int maverick);
void gameStateCollectHeart(int maverick);
bool gameStateHasEtank(int maverick);
void gameStateCollectEtank(int maverick);
int gameStateEtankCount();
int gameStateEtankCapacity();
int gameStateEtankCharge(int index);
bool gameStateStoreEtankEnergy(int amount);
int gameStateSpendEtankEnergy(int index, int amount);

/* Chips. */
bool gameStateHasChip(int chip);
void gameStateCollectChip(int chip);
int gameStateChipsCollected();
int gameStateChipsAvailable(); /* collected minus spent, or the full count in debug mode */

/* Mavericks: a defeated boss unlocks his weapon. */
bool gameStateBossDefeated(int maverick);
bool gameStateWeaponUnlocked(int maverick);
void gameStateDefeatBoss(int maverick, bool unlockWeapon = true);
bool gameStateSigma1Complete();
void gameStateCompleteSigma1();
bool gameStateSigma2Complete();
void gameStateCompleteSigma2();
bool gameStateSigma3Complete();
void gameStateCompleteSigma3();
bool gameStateEverythingCollected();
bool gameStateArmorAndTanksCollected();
bool gameStateHasArmorOrTanks();

/* Weapons. */
inline bool gameStateWeaponUsesAmmo(WeaponId weapon) { return weapon > WEAPON_BUSTER && weapon < WEAPON_COUNT; }
bool gameStateWeaponAvailable(WeaponId weapon);
const char* gameStateWeaponName(WeaponId weapon);
int gameStateWeaponAmmo(WeaponId weapon);
int gameStateWeaponMaxAmmo(WeaponId weapon);
void gameStateSetWeaponAmmo(WeaponId weapon, int amount);
/* Takes energy off a special weapon without ever going below zero; false when it was empty. */
bool gameStateSpendWeaponAmmo(WeaponId weapon, int amount);
/* Every special weapon back to full energy (new game and Game Over). */
void gameStateRefillWeaponAmmo();
/* Equips a weapon that is unlocked.  Returns false and changes nothing otherwise. */
bool gameStateSetWeapon(WeaponId weapon);
/* GameManager.weapons.cycle_weapon: steps over the locked weapons, always able to reach the
 * buster, and returns the weapon that is equipped afterwards. */
WeaponId gameStateCycleWeapon(int direction);
/* GameManager.gain_ammo: fills the equipped weapon first and spills what is left over into the
 * unlocked weapons, in the order of the Stage Select grid. */
void gameStateGainAmmo(int amount);

/* Debug toggle of the pause menu: unlocks or locks WEAPON_FIRE with full energy. */
void gameStateSetDebugAllWeapons(bool enabled);
