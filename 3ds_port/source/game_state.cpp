/* Global game progress, see game_state.h. */
#include <string.h>

#include "game_state.h"

GameState gameState;

namespace {

constexpr int DEBUG_CHIP_BONUS = 20;

inline bool validMaverick(int m) { return m >= 0 && m < MAV_COUNT; }
inline bool validChip(int c) { return c >= 0 && c < GAME_CHIP_SLOTS; }
inline bool validWeapon(WeaponId w) { return w >= WEAPON_BUSTER && w < WEAPON_COUNT; }

int popcount8(uint8_t v)
{
	int n = 0;
	for (; v; v &= (uint8_t)(v - 1))
		++n;
	return n;
}

const char* const WEAPON_NAMES[WEAPON_COUNT] = {
	"BUSTER", "AIR", "FIRE", "TRAIN", "WATER", "SNOW", "DESERT", "SPACE", "SWAMP"
};

} // namespace

void gameStateReset()
{
	memset(&gameState, 0, sizeof(gameState));
	gameState.lightsEnabled = true;
	gameState.lives = GAME_LIVES_START;
	gameState.currentWeapon = WEAPON_BUSTER;
	gameStateRefillWeaponAmmo();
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
	if (--gameState.lives >= 0)
		return false;
	gameState.lives = GAME_LIVES_START;
	return true;
}

int gameStateMaxHp()
{
	return GAME_BASE_MAX_HP + GAME_HEART_HP * popcount8(gameState.heartsCollected);
}

bool gameStateHasHeart(int maverick)
{
	return validMaverick(maverick) && (gameState.heartsCollected >> maverick & 1);
}

void gameStateCollectHeart(int maverick)
{
	if (validMaverick(maverick))
		gameState.heartsCollected |= (uint8_t)(1u << maverick);
}

bool gameStateHasEtank(int maverick)
{
	return validMaverick(maverick) && (gameState.etanksCollected >> maverick & 1);
}

void gameStateCollectEtank(int maverick)
{
	if (validMaverick(maverick))
		gameState.etanksCollected |= (uint8_t)(1u << maverick);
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
		for (; word; word &= word - 1)
			++total;
	return total;
}

int gameStateChipsAvailable()
{
	const int bonus = gameState.debugChipBonus ? DEBUG_CHIP_BONUS : 0;
	const int available = gameStateChipsCollected() + bonus - gameState.chipsSpent;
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

bool gameStateWeaponAvailable(WeaponId weapon)
{
	if (!validWeapon(weapon))
		return false;
	if (weapon == WEAPON_BUSTER)
		return true;
	return gameStateWeaponUnlocked(weapon - 1) ||
	       (weapon == WEAPON_FIRE && gameState.debugFireWeapon) ||
	       (weapon == WEAPON_SWAMP && gameState.debugSwampWeapon);
}

const char* gameStateWeaponName(WeaponId weapon)
{
	return validWeapon(weapon) ? WEAPON_NAMES[weapon] : "?";
}

int gameStateWeaponAmmo(WeaponId weapon)
{
	return validWeapon(weapon) ? gameState.weaponAmmo[weapon] : 0;
}

int gameStateWeaponMaxAmmo(WeaponId weapon)
{
	return validWeapon(weapon) ? gameState.weaponMaxAmmo[weapon] : 0;
}

void gameStateSetWeaponAmmo(WeaponId weapon, int amount)
{
	if (!validWeapon(weapon) || weapon == WEAPON_BUSTER)
		return;
	const int max = gameState.weaponMaxAmmo[weapon];
	gameState.weaponAmmo[weapon] = amount < 0 ? 0 : (amount > max ? max : amount);
}

bool gameStateSpendWeaponAmmo(WeaponId weapon, int amount)
{
	if (!gameStateWeaponUsesAmmo(weapon) || amount <= 0)
		return false;
	if (gameState.weaponAmmo[weapon] <= 0)
		return false;
	const int left = gameState.weaponAmmo[weapon] - amount;
	gameState.weaponAmmo[weapon] = left > 0 ? left : 0;
	return true;
}

void gameStateRefillWeaponAmmo()
{
	for (int weapon = 0; weapon < WEAPON_COUNT; ++weapon)
	{
		const bool special = weapon != WEAPON_BUSTER;
		gameState.weaponMaxAmmo[weapon] = special ? GAME_WEAPON_MAX_AMMO : 0;
		gameState.weaponAmmo[weapon] = gameState.weaponMaxAmmo[weapon];
	}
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

	/* GameManager.gain_ammo: the equipped weapon drinks first and only what does not fit in it
	 * goes on to the others. */
	if (gameStateWeaponUsesAmmo(gameState.currentWeapon))
	{
		const WeaponId weapon = gameState.currentWeapon;
		const int max = gameState.weaponMaxAmmo[weapon];
		const int current = gameState.weaponAmmo[weapon];
		if (current != max)
		{
			if (current + amount > max)
			{
				amount = current + amount - max;
				gameState.weaponAmmo[weapon] = max;
			}
			else
			{
				gameState.weaponAmmo[weapon] = current + amount;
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
		const int max = gameState.weaponMaxAmmo[weapon];
		if (gameState.weaponAmmo[weapon] >= max)
			continue;
		gameState.weaponAmmo[weapon] += amount;
		if (gameState.weaponAmmo[weapon] > max)
		{
			amount = gameState.weaponAmmo[weapon] - max;
			gameState.weaponAmmo[weapon] = max;
		}
		else
		{
			amount = 0;
		}
	}
}

void gameStateSetDebugFireWeapon(bool enabled)
{
	gameState.debugFireWeapon = enabled;
	if (enabled)
	{
		gameState.weaponMaxAmmo[WEAPON_FIRE] = GAME_WEAPON_MAX_AMMO;
		gameState.weaponAmmo[WEAPON_FIRE] = GAME_WEAPON_MAX_AMMO;
		return;
	}
	if (gameState.currentWeapon == WEAPON_FIRE && !gameStateWeaponAvailable(WEAPON_FIRE))
		gameState.currentWeapon = WEAPON_BUSTER;
}

void gameStateSetDebugSwampWeapon(bool enabled)
{
	gameState.debugSwampWeapon = enabled;
	if (enabled)
	{
		gameState.weaponMaxAmmo[WEAPON_SWAMP] = GAME_WEAPON_MAX_AMMO;
		gameStateSetWeaponAmmo(WEAPON_SWAMP, GAME_WEAPON_MAX_AMMO);
	}
	else if (gameState.currentWeapon == WEAPON_SWAMP && !gameStateWeaponAvailable(WEAPON_SWAMP))
		gameState.currentWeapon = WEAPON_BUSTER;
}
