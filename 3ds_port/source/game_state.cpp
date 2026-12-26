/* Global game progress, see game_state.h. */
#include <cstring>
#include <atomic>
#include <algorithm>
#include <cstdio>
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>

#include <3ds.h>

#include "game_state.h"
#include "stage_manager.h"

GameState gameState;
bool gameStateDebugHadoukenPod;

namespace {

constexpr char SAVE_DIR[] = "sdmc:/3ds/XRegenesis";
constexpr char LEGACY_VERSION[] = "XRG3P001";
constexpr char SLOT_VERSION[] = "XRG3P002";
constexpr char SAVE_VERSION[] = "XRG3P003";
constexpr int COLLECTIBLE_CHIPS = 160;
constexpr uint32_t ARMOR_UPGRADES =
	UPGRADE_HELMET | UPGRADE_BUSTER | UPGRADE_LEG2 | UPGRADE_CHEST |
	UPGRADE_BUSTER2 | UPGRADE_ARM | UPGRADE_LEG | UPGRADE_CHEST2;
constexpr uint8_t ETANK_STAGES = (1u << MAV_SNOW) | (1u << MAV_WATER) | (1u << MAV_AIR) | (1u << MAV_SPACE);

struct SlotSettings
{
	GameDifficulty difficulty;
	GameMode mode;
	bool introCleared;
	uint8_t visualOptions;
};

struct SlotSnapshot { GameState progress; SlotSettings settings; };
struct SlotPaths { char save[48], temp[48], backup[48]; };
struct StageClearFlags
{
	uint8_t bosses, weapons;
	bool sigma1, sigma2, sigma3;
};

struct SaveRequest
{
	int slot;
	uint32_t ticket;
	SlotSnapshot snapshot;
};

int s_activeSlot;
int s_debugWeaponAmmo[WEAPON_COUNT];
bool s_stageActive;
StageClearFlags s_stageStart;
StageRunStats s_stageStats;
Thread s_saveWorker;
LightLock s_saveLock;
LightEvent s_saveWork, s_saveDone;
SaveRequest s_pendingSave;
uint32_t s_lastRequest, s_lastCompleted;
bool s_lastSaveOk, s_stopSaving;
std::atomic<uint32_t> s_saveRevision;
enum OptionBit : uint8_t { ENVIRONMENT = 1, DISPLAY_FPS = 2, LOW_HEALTH_PULSE = 4 };
constexpr uint8_t DEFAULT_VISUAL_OPTIONS = ENVIRONMENT | DISPLAY_FPS | LOW_HEALTH_PULSE;
constexpr SlotSettings DEFAULT_SETTINGS = { GameDifficulty::Normal, GameMode::Standard, false, DEFAULT_VISUAL_OPTIONS };
SlotSettings s_settings = DEFAULT_SETTINGS;

bool weaponGranted(const GameState& state, WeaponId weapon)
{
	return weapon == WEAPON_BUSTER || state.debugAllWeapons ||
	       (weapon == WEAPON_SWAMP && state.debugSwampWeapon) ||
	       (state.weaponsUnlocked & (1u << (weapon - 1)));
}

void restoreStageStart(GameState& state)
{
	if (!s_stageActive)
		return;
	state.bossesDefeated = s_stageStart.bosses;
	state.weaponsUnlocked = s_stageStart.weapons;
	state.sigma_level_1_complete = s_stageStart.sigma1;
	state.sigma_level_2_complete = s_stageStart.sigma2;
	state.sigma_level_3_complete = s_stageStart.sigma3;
	if (!weaponGranted(state, state.currentWeapon))
		state.currentWeapon = WEAPON_BUSTER;
}

uint8_t maverickStageFlag(StageId stage)
{
	constexpr Maverick mavericks[] = { MAV_FIRE, MAV_SWAMP, MAV_SNOW, MAV_DESERT,
	                                  MAV_TRAIN, MAV_AIR, MAV_WATER, MAV_SPACE };
	static_assert(STAGE_SPACE - STAGE_FIRE + 1 == MAV_COUNT, "Maverick stage table");
	return stage >= STAGE_FIRE && stage <= STAGE_SPACE ? uint8_t(1u << mavericks[stage - STAGE_FIRE]) : 0;
}

void applyStageClear(StageId stage, GameState& state, SlotSettings& settings)
{
	state.lives = std::max(state.lives, GAME_LIVES_START);
	const auto flag = maverickStageFlag(stage);
	state.bossesDefeated |= flag;
	state.weaponsUnlocked |= flag;
	switch (stage)
	{
		case STAGE_INTRO: settings.introCleared = true; break;
		case STAGE_SIGMA1: state.sigma_level_1_complete = true; break;
		case STAGE_SIGMA2: state.sigma_level_2_complete = true; break;
		case STAGE_SIGMA3: state.sigma_level_3_complete = true; break;
		default: break;
	}
}

void clearDebug(GameState& state)
{
	state.debugInvincible = state.debugInfJump = state.debugAllWeapons = false;
	state.debugSwampWeapon = state.debugAllChips = false;
	if (!weaponGranted(state, state.currentWeapon))
		state.currentWeapon = WEAPON_BUSTER;
}

inline bool validMaverick(int m) { return m >= 0 && m < MAV_COUNT; }
inline bool validChip(int c) { return c >= 0 && c < GAME_CHIP_SLOTS; }
inline bool validWeapon(WeaponId w) { return w >= WEAPON_BUSTER && w < WEAPON_COUNT; }
inline bool validSlot(int slot) { return slot >= 1 && slot <= GAME_SAVE_SLOT_COUNT; }

int bitCount(uint32_t v)
{
	int n = 0;
	for (; v; v &= v - 1)
		++n;
	return n;
}

void refillAmmo(GameState& state)
{
	for (int weapon = 0; weapon < WEAPON_COUNT; ++weapon)
	{
		const int amount = weapon == WEAPON_BUSTER ? 0 : GAME_WEAPON_MAX_AMMO;
		state.weaponAmmo[weapon] = state.weaponMaxAmmo[weapon] = amount;
	}
}

GameState newProgress()
{
	GameState state = {};
	state.lightsEnabled = true;
	state.lives = GAME_LIVES_START;
	state.currentWeapon = WEAPON_BUSTER;
	refillAmmo(state);
	return state;
}

SlotPaths slotPaths(int slot)
{
	SlotPaths paths;
	char name[16] = "progress";
	if (slot != 1)
		std::snprintf(name, sizeof(name), "slot%d", slot);
	std::snprintf(paths.save, sizeof(paths.save), "%s/%s.bin", SAVE_DIR, name);
	std::snprintf(paths.temp, sizeof(paths.temp), "%s/%s.tmp", SAVE_DIR, name);
	std::snprintf(paths.backup, sizeof(paths.backup), "%s/%s.bak", SAVE_DIR, name);
	return paths;
}

GameSlotStatus readSnapshot(const char* path, SlotSnapshot& snapshot)
{
	FILE* file = std::fopen(path, "rb");
	if (!file)
		return errno == ENOENT ? GameSlotStatus::Empty : GameSlotStatus::Unreadable;
	char version[sizeof(SAVE_VERSION)];
	uint8_t settings[3] = {};
	const bool header = std::fread(version, sizeof(version), 1, file) == 1;
	const bool legacy = header && std::memcmp(version, LEGACY_VERSION, sizeof(version)) == 0;
	const bool previous = header && std::memcmp(version, SLOT_VERSION, sizeof(version)) == 0;
	const bool current = header && std::memcmp(version, SAVE_VERSION, sizeof(version)) == 0;
	GameState& progress = snapshot.progress;
	int visualOptions = DEFAULT_VISUAL_OPTIONS;
	const bool read = (legacy || previous || current) && std::fread(&progress, sizeof(progress), 1, file) == 1 &&
	                  (legacy || std::fread(settings, sizeof(settings), 1, file) == 1) &&
	                  (!current || (visualOptions = std::fgetc(file)) != EOF) &&
	                  std::fgetc(file) == EOF && !std::ferror(file);
	std::fclose(file);
	if (!read || !validWeapon(progress.currentWeapon) || progress.lives < 0 || progress.lives > GAME_LIVES_MAX ||
	    settings[0] >= uint8_t(GameDifficulty::Count) || settings[1] >= uint8_t(GameMode::Count) ||
	    settings[2] > 1 || (visualOptions & ~DEFAULT_VISUAL_OPTIONS))
		return GameSlotStatus::Unreadable;
	// The single-slot port saved after the fortress and routed directly to Stage Select.
	snapshot.settings = legacy ? DEFAULT_SETTINGS
	                           : SlotSettings{ GameDifficulty(settings[0]), GameMode(settings[1]),
	                                           settings[2] != 0, uint8_t(visualOptions) };
	if (legacy)
		snapshot.settings.introCleared = true;
	clearDebug(progress);
	return GameSlotStatus::Saved;
}

GameSlotStatus readSlot(int slot, SlotSnapshot& snapshot)
{
	if (!validSlot(slot))
		return GameSlotStatus::Unreadable;
	const SlotPaths paths = slotPaths(slot);
	const auto primary = readSnapshot(paths.save, snapshot);
	if (primary == GameSlotStatus::Saved)
		return primary;
	const auto backup = readSnapshot(paths.backup, snapshot);
	return backup == GameSlotStatus::Empty ? primary : backup;
}

bool removeIfPresent(const char* path)
{
	return std::remove(path) == 0 || errno == ENOENT;
}

bool promoteSave(const SlotPaths& paths)
{
	if (std::rename(paths.temp, paths.save) != 0)
	{
		// On FAT, keep a readable snapshot until the new one reaches the primary name.
		SlotSnapshot snapshot;
		if (readSnapshot(paths.save, snapshot) == GameSlotStatus::Saved)
		{
			if (!removeIfPresent(paths.backup) || std::rename(paths.save, paths.backup) != 0)
				return false;
		}
		else if (!removeIfPresent(paths.save))
			return false;
		if (std::rename(paths.temp, paths.save) != 0)
			return false;
	}
	removeIfPresent(paths.backup);
	return true;
}

bool writeSlot(int slot, SlotSnapshot snapshot)
{
	const SlotPaths paths = slotPaths(slot);
	mkdir("sdmc:/3ds", 0777);
	mkdir(SAVE_DIR, 0777);
	FILE* file = std::fopen(paths.temp, "wb");
	if (!file)
		return false;
	clearDebug(snapshot.progress);
	const uint8_t settings[] = { uint8_t(snapshot.settings.difficulty), uint8_t(snapshot.settings.mode),
	                             uint8_t(snapshot.settings.introCleared), snapshot.settings.visualOptions };
	const bool written = std::fwrite(SAVE_VERSION, sizeof(SAVE_VERSION), 1, file) == 1 &&
	                     std::fwrite(&snapshot.progress, sizeof(snapshot.progress), 1, file) == 1 &&
	                     std::fwrite(settings, sizeof(settings), 1, file) == 1 &&
	                     std::fflush(file) == 0 && fsync(fileno(file)) == 0;
	const bool closed = std::fclose(file) == 0;
	if (written && closed && promoteSave(paths))
	{
		s_saveRevision.fetch_add(1, std::memory_order_relaxed);
		return true;
	}
	removeIfPresent(paths.temp);
	return false;
}

void saveWorker(void*)
{
	for (;;)
	{
		LightEvent_Wait(&s_saveWork);
		for (;;)
		{
			LightLock_Lock(&s_saveLock);
			const SaveRequest request = s_pendingSave;
			s_pendingSave.ticket = 0;
			const bool stopping = s_stopSaving;
			LightLock_Unlock(&s_saveLock);
			if (!request.ticket)
			{
				if (stopping)
					return;
				break;
			}

			const bool saved = writeSlot(request.slot, request.snapshot);
			LightLock_Lock(&s_saveLock);
			s_lastCompleted = request.ticket;
			s_lastSaveOk = saved;
			LightLock_Unlock(&s_saveLock);
			LightEvent_Signal(&s_saveDone);
		}
	}
}

uint32_t queueSave(const SlotSnapshot& snapshot)
{
	if (!s_saveWorker || !validSlot(s_activeSlot))
		return 0;
	// There is only one active slot. A newer autosave includes the state of
	// any pending save, so one pending snapshot is enough even on a slow SD.
	LightLock_Lock(&s_saveLock);
	const uint32_t ticket = ++s_lastRequest;
	s_pendingSave = { s_activeSlot, ticket, snapshot };
	LightLock_Unlock(&s_saveLock);
	LightEvent_Signal(&s_saveWork);
	return ticket;
}

void waitForSaves()
{
	while (s_saveWorker && s_lastRequest && gameStateSaveStatus(s_lastRequest) == GameSaveStatus::Pending)
		LightEvent_Wait(&s_saveDone);
}

void activateSlot(int slot, const SlotSnapshot& snapshot)
{
	gameStateDebugHadoukenPod = false;
	gameState = snapshot.progress;
	s_settings = snapshot.settings;
	s_activeSlot = slot;
	s_stageActive = false;
}

GameSlotSummary summarize(const SlotSnapshot& snapshot)
{
	const GameState& state = snapshot.progress;
	GameSlotSummary summary = {};
	summary.difficulty = snapshot.settings.difficulty;
	summary.gameMode = snapshot.settings.mode;
	summary.etanks = bitCount(state.etanksCollected & ETANK_STAGES);
	summary.hearts = bitCount(state.heartsCollected);
	summary.upgrades = bitCount(state.upgradesUnlocked & ARMOR_UPGRADES);
	static_assert(COLLECTIBLE_CHIPS % 32 == 0, "Count whole words of collectible chips");
	for (int i = 0; i < COLLECTIBLE_CHIPS / 32; ++i)
		summary.chips += bitCount(state.chipsCollected[i]);

	// SaveLoad weights the intro, Mavericks and Sigma 1/2 at 3, Sigma 3 at 1.
	// After the ending it excludes stage clears, which the story can reset.
	constexpr int CHIP_WEIGHT_DENOMINATOR = 20;
	int total = (MAV_COUNT + MAV_COUNT + 4 + 8 + 1) * CHIP_WEIGHT_DENOMINATOR + COLLECTIBLE_CHIPS;
	int score = (bitCount(state.weaponsUnlocked) + summary.hearts + summary.etanks + summary.upgrades +
	             bool(state.upgradesUnlocked & UPGRADE_HADOUKEN)) * CHIP_WEIGHT_DENOMINATOR + summary.chips;
	if (!state.gameBeaten)
	{
		total += ((1 + MAV_COUNT + 2) * 3 + 1) * CHIP_WEIGHT_DENOMINATOR;
		score += ((snapshot.settings.introCleared + bitCount(state.bossesDefeated) +
		           state.sigma_level_1_complete + state.sigma_level_2_complete) * 3 +
		          state.sigma_level_3_complete) * CHIP_WEIGHT_DENOMINATOR;
	}
	summary.completePercent = (score * 100 + total / 2) / total;
	return summary;
}

const char* const WEAPON_NAMES[WEAPON_COUNT] = {
	"BUSTER", "AIR", "FIRE", "TRAIN", "WATER", "SNOW", "DESERT", "SPACE", "SWAMP"
};

} // namespace

void gameStateReset()
{
	activateSlot(0, { newProgress(), DEFAULT_SETTINGS });
}

void gameStateFinishFortress()
{
	gameState.bossesDefeated = 0;
	gameState.sigma_level_1_complete = false;
	gameState.sigma_level_2_complete = false;
	gameState.sigma_level_3_complete = false;
	gameState.currentWeapon = WEAPON_BUSTER;
}

bool gameStateStartSaving()
{
	LightLock_Init(&s_saveLock);
	LightEvent_Init(&s_saveWork, RESET_ONESHOT);
	LightEvent_Init(&s_saveDone, RESET_ONESHOT);
	s_pendingSave = {};
	s_lastRequest = s_lastCompleted = 0;
	s_stopSaving = false;
	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	s_saveWorker = threadCreate(saveWorker, nullptr, 16 * 1024, std::min<s32>(priority + 2, 0x3f), 0, false);
	return s_saveWorker != nullptr;
}

void gameStateStopSaving()
{
	if (!s_saveWorker)
		return;
	LightLock_Lock(&s_saveLock);
	s_stopSaving = true;
	LightLock_Unlock(&s_saveLock);
	LightEvent_Signal(&s_saveWork);
	threadJoin(s_saveWorker, UINT64_MAX);
	threadFree(s_saveWorker);
	s_saveWorker = nullptr;
}

uint32_t gameStateSave()
{
	SlotSnapshot snapshot = { gameState, s_settings };
	restoreStageStart(snapshot.progress);
	return queueSave(snapshot);
}

GameSaveStatus gameStateSaveStatus(uint32_t ticket)
{
	if (!ticket)
		return GameSaveStatus::Failed;
	LightLock_Lock(&s_saveLock);
	const auto status = s_lastCompleted < ticket ? GameSaveStatus::Pending
	                                             : s_lastSaveOk ? GameSaveStatus::Saved : GameSaveStatus::Failed;
	LightLock_Unlock(&s_saveLock);
	return status;
}

uint32_t gameStateSaveRevision()
{
	return s_saveRevision.load(std::memory_order_relaxed);
}

void gameStateBeginStage()
{
	s_stageStart = { gameState.bossesDefeated, gameState.weaponsUnlocked,
	                 gameState.sigma_level_1_complete, gameState.sigma_level_2_complete,
	                 gameState.sigma_level_3_complete };
	s_stageActive = true;
	s_stageStats = {};
}

void gameStateRestartStage()
{
	restoreStageStart(gameState);
}

void gameStateDiscardStageClear()
{
	restoreStageStart(gameState);
	s_stageActive = false;
}

bool gameStateWasMaverickStageCleared(StageId stage)
{
	return (s_stageActive ? s_stageStart.bosses : gameState.bossesDefeated) & maverickStageFlag(stage);
}

uint32_t gameStateSaveStageClear(StageId stage)
{
	SlotSnapshot snapshot = { gameState, s_settings };
	applyStageClear(stage, snapshot.progress, snapshot.settings);
	return queueSave(snapshot);
}

void gameStateAcceptStageClear(StageId stage)
{
	applyStageClear(stage, gameState, s_settings);
}

StageRunStats gameStateStageStats() { return s_stageStats; }
void gameStateAddStageTime(float seconds) { s_stageStats.seconds += seconds; }
void gameStateRecordEnemyKill()
{
	if (s_stageActive)
		++s_stageStats.enemies;
}

void gameStateRecordDamage(int hpBefore, int hpAfter)
{
	s_stageStats.damage += std::max(0, hpBefore - hpAfter);
}

GameSlotStatus gameStateReadSlot(int slot, GameSlotSummary& summary)
{
	SlotSnapshot snapshot;
	const auto status = readSlot(slot, snapshot);
	summary = status == GameSlotStatus::Saved ? summarize(snapshot) : GameSlotSummary{};
	return status;
}

bool gameStateLoadSlot(int slot)
{
	waitForSaves();
	SlotSnapshot snapshot;
	if (readSlot(slot, snapshot) != GameSlotStatus::Saved || snapshot.settings.mode != GameMode::Standard)
		return false;
	activateSlot(slot, snapshot);
	return true;
}

bool gameStateCreateSlot(int slot, GameDifficulty difficulty, GameMode mode)
{
	waitForSaves();
	SlotSnapshot ignored;
	if (difficulty >= GameDifficulty::Count || mode != GameMode::Standard ||
	    readSlot(slot, ignored) != GameSlotStatus::Empty)
		return false;
	SlotSnapshot snapshot = { newProgress(), { difficulty, mode, false, DEFAULT_VISUAL_OPTIONS } };
	if (difficulty == GameDifficulty::Easy)
		snapshot.progress.lives = GAME_LIVES_EASY;
	if (!writeSlot(slot, snapshot))
		return false;
	activateSlot(slot, snapshot);
	return true;
}

bool gameStateDeleteSlot(int slot)
{
	waitForSaves();
	if (!validSlot(slot))
		return false;
	const SlotPaths paths = slotPaths(slot);
	if (!removeIfPresent(paths.temp) || !removeIfPresent(paths.backup) || !removeIfPresent(paths.save))
		return false;
	if (slot == s_activeSlot)
		gameStateReset();
	return true;
}

bool gameStateIntroCleared() { return s_settings.introCleared; }
int gameStateActiveSlot() { return s_activeSlot; }
GameDifficulty gameStateDifficulty() { return s_settings.difficulty; }

GameOptions gameStateOptions()
{
	return { bool(s_settings.visualOptions & ENVIRONMENT), gameState.lightsEnabled,
	         bool(s_settings.visualOptions & DISPLAY_FPS), bool(s_settings.visualOptions & LOW_HEALTH_PULSE) };
}

bool gameStateSaveOptions(const GameOptions& options)
{
	waitForSaves();
	if (!validSlot(s_activeSlot))
		return false;
	SlotSnapshot snapshot = { gameState, s_settings };
	snapshot.settings.visualOptions = (options.environmentParticles ? ENVIRONMENT : 0) |
	                                  (options.displayFps ? DISPLAY_FPS : 0) |
	                                  (options.lowHealthPulse ? LOW_HEALTH_PULSE : 0);
	snapshot.progress.lightsEnabled = options.lights;
	if (!writeSlot(s_activeSlot, snapshot))
		return false;
	gameState.lightsEnabled = options.lights;
	s_settings.visualOptions = snapshot.settings.visualOptions;
	return true;
}

bool gameStateAddLife()
{
	if (gameState.lives >= GAME_LIVES_PICKUP_CAP)
		return false;
	if (++gameState.lives > GAME_LIVES_MAX)
		gameState.lives = GAME_LIVES_MAX;
	return true;
}

bool gameStateLoseLife()
{
	++s_stageStats.retries;
	++gameState.totalDeaths;
	if (--gameState.lives >= 0)
		return false;
	gameState.lives = s_settings.difficulty == GameDifficulty::Easy ? GAME_LIVES_EASY : GAME_LIVES_START;
	return true;
}

int gameStateMaxHp()
{
	return GAME_BASE_MAX_HP + GAME_HEART_HP * bitCount(gameState.heartsCollected);
}

bool gameStateHasHeart(int maverick)
{
	return validMaverick(maverick) && (gameState.heartsCollected >> maverick & 1);
}

void gameStateCollectHeart(int maverick)
{
	if (validMaverick(maverick) && !gameStateHasHeart(maverick))
	{
		gameState.heartsCollected |= (uint8_t)(1u << maverick);
		gameStateSave();
	}
}

bool gameStateHasEtank(int maverick)
{
	return validMaverick(maverick) && (gameState.etanksCollected >> maverick & 1);
}

void gameStateCollectEtank(int maverick)
{
	if (validMaverick(maverick) && !gameStateHasEtank(maverick))
	{
		gameState.etanksCollected |= (uint8_t)(1u << maverick);
		gameStateSave();
	}
}

bool gameStateHasChip(int chip)
{
	return validChip(chip) && (gameState.chipsCollected[chip >> 5] >> (chip & 31) & 1);
}

void gameStateCollectChip(int chip)
{
	if (validChip(chip))
		gameState.chipsCollected[chip >> 5] |= 1u << (chip & 31);
}

int gameStateChipsCollected()
{
	int total = 0;
	for (uint32_t word : gameState.chipsCollected)
		total += bitCount(word);
	return total;
}

int gameStateChipsAvailable()
{
	if (gameState.debugAllChips)
		return COLLECTIBLE_CHIPS;
	const int available = gameStateChipsCollected() - gameState.chipsSpent;
	return available > 0 ? available : 0;
}

bool gameStateBossDefeated(int maverick)
{
	return validMaverick(maverick) && (gameState.bossesDefeated >> maverick & 1);
}

bool gameStateWeaponUnlocked(int maverick)
{
	return validMaverick(maverick) && (gameState.weaponsUnlocked >> maverick & 1);
}

void gameStateDefeatBoss(int maverick, bool unlockWeapon)
{
	if (!validMaverick(maverick))
		return;
	gameState.bossesDefeated |= (uint8_t)(1u << maverick);
	if (unlockWeapon)
		gameState.weaponsUnlocked |= (uint8_t)(1u << maverick);
}

bool gameStateSigma1Complete()
{
	return gameState.sigma_level_1_complete;
}

void gameStateCompleteSigma1()
{
	gameState.sigma_level_1_complete = true;
}

bool gameStateSigma2Complete()
{
	return gameState.sigma_level_2_complete;
}

void gameStateCompleteSigma2()
{
	gameState.sigma_level_2_complete = true;
}

bool gameStateSigma3Complete()
{
	return gameState.sigma_level_3_complete;
}

void gameStateCompleteSigma3()
{
	gameState.sigma_level_3_complete = true;
}

bool gameStateEverythingCollected()
{
	constexpr uint8_t ALL_HEARTS = (uint8_t)((1u << MAV_COUNT) - 1u);
	return (gameState.upgradesUnlocked & ARMOR_UPGRADES) == ARMOR_UPGRADES &&
	       (gameState.etanksCollected & ETANK_STAGES) == ETANK_STAGES &&
	       (gameState.heartsCollected & ALL_HEARTS) == ALL_HEARTS &&
	       (gameState.debugAllChips || gameStateChipsCollected() == COLLECTIBLE_CHIPS);
}

bool gameStateWeaponAvailable(WeaponId weapon)
{
	return validWeapon(weapon) && weaponGranted(gameState, weapon);
}

const char* gameStateWeaponName(WeaponId weapon)
{
	return validWeapon(weapon) ? WEAPON_NAMES[weapon] : "?";
}

int gameStateWeaponAmmo(WeaponId weapon)
{
	if (!validWeapon(weapon))
		return 0;
	return gameState.debugAllWeapons ? s_debugWeaponAmmo[weapon] : gameState.weaponAmmo[weapon];
}

int gameStateWeaponMaxAmmo(WeaponId weapon)
{
	if (!gameStateWeaponUsesAmmo(weapon))
		return 0;
	return gameState.debugAllWeapons ? GAME_WEAPON_MAX_AMMO : gameState.weaponMaxAmmo[weapon];
}

void gameStateSetWeaponAmmo(WeaponId weapon, int amount)
{
	if (!validWeapon(weapon) || weapon == WEAPON_BUSTER)
		return;
	int* ammo = gameState.debugAllWeapons ? s_debugWeaponAmmo : gameState.weaponAmmo;
	ammo[weapon] = std::max(0, std::min(amount, gameStateWeaponMaxAmmo(weapon)));
}

bool gameStateSpendWeaponAmmo(WeaponId weapon, int amount)
{
	if (!gameStateWeaponUsesAmmo(weapon) || amount <= 0)
		return false;
	const int ammo = gameStateWeaponAmmo(weapon);
	if (ammo <= 0)
		return false;
	gameStateSetWeaponAmmo(weapon, ammo - amount);
	return true;
}

void gameStateRefillWeaponAmmo()
{
	refillAmmo(gameState);
	if (gameState.debugAllWeapons)
		std::fill_n(s_debugWeaponAmmo + WEAPON_AIR, MAV_COUNT, GAME_WEAPON_MAX_AMMO);
}

bool gameStateSetWeapon(WeaponId weapon)
{
	if (!gameStateWeaponAvailable(weapon))
		return false;
	gameState.currentWeapon = weapon;
	return true;
}

WeaponId gameStateCycleWeapon(int direction)
{
	if (direction == 0)
		return gameState.currentWeapon;
	int index = gameState.currentWeapon;
	for (int step = 0; step < WEAPON_COUNT; ++step)
	{
		index += direction > 0 ? 1 : -1;
		if (index >= WEAPON_COUNT)
			index = 0;
		else if (index < 0)
			index = WEAPON_COUNT - 1;
		const WeaponId candidate = (WeaponId)index;
		if (gameStateWeaponAvailable(candidate))
		{
			gameState.currentWeapon = candidate;
			return candidate;
		}
	}
	return gameState.currentWeapon;
}

void gameStateGainAmmo(int amount)
{
	if (amount <= 0)
		return;

	int* ammo = gameState.debugAllWeapons ? s_debugWeaponAmmo : gameState.weaponAmmo;
	/* GameManager.gain_ammo: the equipped weapon drinks first and only what does not fit in it
	 * goes on to the others. */
	if (gameStateWeaponUsesAmmo(gameState.currentWeapon))
	{
		const WeaponId weapon = gameState.currentWeapon;
		const int max = gameStateWeaponMaxAmmo(weapon);
		const int current = ammo[weapon];
		if (current != max)
		{
			if (current + amount > max)
			{
				amount = current + amount - max;
				ammo[weapon] = max;
			}
			else
			{
				ammo[weapon] = current + amount;
				amount = 0;
			}
		}
	}

	/* Then the unlocked weapons, in the order of the Stage Select grid, each one taking what the
	 * one before left over. */
	for (int weapon = WEAPON_AIR; weapon < WEAPON_COUNT && amount > 0; ++weapon)
	{
		if (!gameStateWeaponAvailable((WeaponId)weapon))
			continue;
		const int max = gameStateWeaponMaxAmmo((WeaponId)weapon);
		if (ammo[weapon] >= max)
			continue;
		ammo[weapon] += amount;
		if (ammo[weapon] > max)
		{
			amount = ammo[weapon] - max;
			ammo[weapon] = max;
		}
		else
		{
			amount = 0;
		}
	}
}

void gameStateSetDebugAllWeapons(bool enabled)
{
	gameState.debugAllWeapons = enabled;
	if (enabled)
		std::fill_n(s_debugWeaponAmmo + WEAPON_AIR, MAV_COUNT, GAME_WEAPON_MAX_AMMO);
	else if (!gameStateWeaponAvailable(gameState.currentWeapon))
		gameState.currentWeapon = WEAPON_BUSTER;
}

void gameStateSetDebugSwampWeapon(bool enabled)
{
	gameState.debugSwampWeapon = enabled;
	if (enabled)
	{
		gameState.weaponMaxAmmo[WEAPON_SWAMP] = GAME_WEAPON_MAX_AMMO;
		gameState.weaponAmmo[WEAPON_SWAMP] = GAME_WEAPON_MAX_AMMO;
	}
	else if (gameState.currentWeapon == WEAPON_SWAMP && !gameStateWeaponAvailable(WEAPON_SWAMP))
		gameState.currentWeapon = WEAPON_BUSTER;
}
