/* The pickups the enemies, the props and the boxes of the stages drop.
 *
 * Health and weapon energy share one pool and one drop helper, so no stage carries its own
 * copy (pickups.h).  The weapon energy follows item_pickup.gd: it fills the equipped weapon
 * first and only what does not fit in it goes on to the other unlocked weapons.
 */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "audio.h"
#include "enemy_common.h"
#include "game_state.h"
#include "gameplay_anims.h"
#include "pickups.h"
#include "props.h"

namespace {

constexpr int MAX_PICKUPS = 8;
constexpr int PICKUP_LIFE = 360;
constexpr int PICKUP_BLINK_TICKS = 90;
constexpr int PLACED_PICKUP = -1;

/* GameManager.SMALL_HEALTH_AMOUNT / LARGE_HEALTH_AMOUNT and SMALL_AMMO_AMOUNT /
 * LARGE_AMMO_AMOUNT on normal difficulty (item_pickup.gd). */
constexpr int PICKUP_AMOUNT[] = { 2, 4, GAME_SMALL_AMMO_AMOUNT, GAME_LARGE_AMMO_AMOUNT };

/* chance_drop.gd, normal difficulty: out of one hundred, how many rolls drop the small and the
 * large weapon energy.  The port has no extra life drop and keeps its own health roll, so the
 * weapon energy is rolled on its own, next to the health. */
constexpr uint32_t WEAPON_ENERGY_SMALL_SPECIAL = 27;   /* roll < 0.27 */
constexpr uint32_t WEAPON_ENERGY_LARGE_SPECIAL = 18;   /* roll < 0.45 */
constexpr uint32_t WEAPON_ENERGY_SMALL_BUSTER = 20;    /* roll < 0.20 */
constexpr uint32_t WEAPON_ENERGY_LARGE_BUSTER = 12;    /* roll < 0.32 */

struct Pickup
{
	float x, feet, vy;
	int ticks;
	int kind;
	bool grounded;
};

Pickup s_pickups[MAX_PICKUPS];
unsigned s_placedTicks;
uint32_t s_dropRandom = 0xA342F731u;

uint32_t nextRandom()
{
	s_dropRandom = s_dropRandom * 1664525u + 1013904223u;
	return s_dropRandom;
}

const GameplayRect& pickupRect(int kind)
{
	if (kind >= PICKUP_WEAPON_SMALL)
		return gameplayRects[gameplayWeaponPickupFrames[kind - PICKUP_WEAPON_SMALL][0]];
	return gameplayRects[gameplayPickupFrames[kind][0]];
}

void spawnPickup(float x, float y, int kind)
{
	for (Pickup& pickup : s_pickups)
	{
		if (pickup.ticks != 0)
			continue;
		const GameplayRect& rect = pickupRect(kind);
		pickup = { x, y + rect.h * 0.5f, 0.0f, PICKUP_LIFE, kind, false };
		return;
	}
}

/* The weapon energy share of chance_drop.gd, only once X owns a special weapon. */
void tryDropWeaponEnergy(float x, float y)
{
	if (!gameState.weaponsUnlocked)
		return;
	const uint32_t roll = (nextRandom() >> 16) % 100;
	const bool special = gameStateWeaponUsesAmmo(gameState.currentWeapon);
	const uint32_t small = special ? WEAPON_ENERGY_SMALL_SPECIAL : WEAPON_ENERGY_SMALL_BUSTER;
	const uint32_t large = special ? WEAPON_ENERGY_LARGE_SPECIAL : WEAPON_ENERGY_LARGE_BUSTER;
	if (roll < small)
		spawnPickup(x, y, PICKUP_WEAPON_SMALL);
	else if (roll < small + large)
		spawnPickup(x, y, PICKUP_WEAPON_LARGE);
}

} // namespace

void pickupsReset()
{
	memset(s_pickups, 0, sizeof(s_pickups));
	s_placedTicks = 0;
}

void pickupsSpawnPlaced(PickupKind kind, float x, float feet)
{
	for (Pickup& pickup : s_pickups)
	{
		if (pickup.ticks != 0)
			continue;
		// ItemBase._ready moves placed pickups 15 px up, then lifts them at 80 px/s for 0.2 s.
		pickup = { x, feet - 15.0f, -80.0f, PLACED_PICKUP, kind, false };
		return;
	}
}

void pickupsTryDrop(float x, float y, bool fromProp)
{
	const uint32_t random = nextRandom();
	const unsigned roll = fromProp ? (random >> 16) % 100 : random >> 28;
	/* The health roll of the port, kept as it was: a prop drops on 30 of 100 rolls, an enemy on
	 * 4 of 16, and the first of them is always the large pickup. */
	if (fromProp ? (roll < 30 || roll >= 80) : roll < 4)
		spawnPickup(x, y, (fromProp ? roll >= 80 : roll == 0) ? PICKUP_HEALTH_LARGE
		                                                      : PICKUP_HEALTH_SMALL);
	tryDropWeaponEnergy(x, y);
}

void pickupsUpdate(Player* player, float dt)
{
	++s_placedTicks;
	for (Pickup& pickup : s_pickups)
	{
		const bool placed = pickup.ticks == PLACED_PICKUP;
		if (pickup.ticks == 0 || (!placed && --pickup.ticks == 0))
			continue;

		if (placed && s_placedTicks <= 12)
			pickup.feet += pickup.vy * dt;
		else if (!pickup.grounded)
		{
			pickup.vy = placed ? fminf(fmaxf(0.0f, pickup.vy) + 980.0f * dt, 600.0f)
			                   : fminf(pickup.vy + 600.0f * dt, 240.0f);
			float nextFeet = pickup.feet + pickup.vy * dt;
			int column = (int)floorf(pickup.x);
			int first = (int)ceilf(pickup.feet);
			int last = (int)floorf(nextFeet);
			if (worldColumnSolid(column, first, last + 1))
			{
				nextFeet = (float)worldColumnFloor(column, first);
				pickup.grounded = true;
				pickup.vy = 0.0f;
			}
			pickup.feet = nextFeet;
		}

		const bool life = pickup.kind == PICKUP_EXTRA_LIFE;
		const GameplayRect& rect = pickupRect(life ? PICKUP_WEAPON_LARGE : pickup.kind);
		if (player->hp > 0 &&
		    enemyOverlapsPlayer({ pickup.x, pickup.feet - (placed ? (life ? 7.0f : 6.0f) : rect.h * 0.5f),
		                          placed ? 8.0f : rect.w * 0.5f,
		                          placed ? 8.0f : rect.h * 0.5f }, *player))
		{
			if (life)
			{
				if (gameStateAddLife())
					audioPlaySfx(SFX_EXTRA_LIFE);
			}
			else if (pickup.kind >= PICKUP_WEAPON_SMALL)
			{
				gameStateGainAmmo(PICKUP_AMOUNT[pickup.kind]);
				audioPlaySfx(SFX_ETANK_FILL);
			}
			else
			{
				playerHeal(player, PICKUP_AMOUNT[pickup.kind]);
			}
			pickup.ticks = 0;
		}
	}
}

static void drawPickups(const C2D_Image* images, C2D_Image extraLife, bool placed, float offsetX, float offsetY)
{
	for (const Pickup& pickup : s_pickups)
	{
		if ((pickup.ticks == PLACED_PICKUP) != placed || pickup.ticks == 0 ||
		    (!placed && pickup.ticks <= PICKUP_BLINK_TICKS && (pickup.ticks / 6) % 2 == 0) ||
		    !enemyNearView(pickup.x, pickup.feet, 10.0f))
			continue;

		C2D_Image image;
		if (pickup.kind == PICKUP_EXTRA_LIFE)
			image = extraLife;
		else if (pickup.kind >= PICKUP_WEAPON_SMALL)
		{
			const int frame = ((placed ? s_placedTicks : (unsigned)pickup.ticks) / 12) % 3;
			image = images[gameplayWeaponPickupFrames[pickup.kind - PICKUP_WEAPON_SMALL][frame]];
		}
		else
		{
			image = images[gameplayPickupFrames[pickup.kind][(pickup.ticks / 12) % 2]];
		}
		const float y = placed ? pickup.feet - 7.0f - image.subtex->height * 0.5f
		                       : pickup.feet - image.subtex->height;
		C2D_DrawImageAt(image, roundf(pickup.x + offsetX - image.subtex->width * 0.5f),
		                roundf(y + offsetY), 0.0f);
	}
}

void pickupsDraw(const C2D_Image* images, float offsetX, float offsetY)
{
	drawPickups(images, {}, false, offsetX, offsetY);
}

void pickupsDrawPlaced(const C2D_Image* images, C2D_Image extraLife, float offsetX, float offsetY)
{
	drawPickups(images, extraLife, true, offsetX, offsetY);
}
