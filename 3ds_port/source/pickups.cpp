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
#include "game_view.h"
#include "gameplay_anims.h"
#include "pickups.h"
#include "props.h"
#include "zero_fx.h"

namespace {

constexpr int MAX_PICKUPS = 8;
constexpr int PICKUP_LIFE = 360;
constexpr int PICKUP_BLINK_TICKS = 90;
constexpr int PLACED_PICKUP = -1;
// extra_life.tscn's freeTimer, fadeTimer and moveUpTimer.
constexpr int EXTRA_LIFE_TICKS = 7 * 60;
constexpr int EXTRA_LIFE_BLINK_TICKS = 3 * 60;
constexpr int PICKUP_RISE_TICKS = 12;
constexpr unsigned DROP_ROLL_RANGE = 1u << 16;

/* GameManager.SMALL_HEALTH_AMOUNT / LARGE_HEALTH_AMOUNT and SMALL_AMMO_AMOUNT /
 * LARGE_AMMO_AMOUNT on normal difficulty (item_pickup.gd). */
constexpr int PICKUP_AMOUNT[] = { 2, 4, GAME_SMALL_AMMO_AMOUNT, GAME_LARGE_AMMO_AMOUNT };
struct PickupSize { int w, h; };
// Keep the port's pickup hitboxes independent of the art's transparent canvas.
constexpr PickupSize PICKUP_SIZE[] = { {8, 7}, {10, 9}, {8, 8}, {16, 16}, {16, 16} };

// Extra life shares from chance_drop.gd, by difficulty and Buster/special weapon.
constexpr unsigned EXTRA_LIFE_CHANCE[][2] = { {2, 3}, {2, 2}, {1, 1} };
static_assert(sizeof(gameplayPickupArt) / sizeof(*gameplayPickupArt) == PICKUP_EXTRA_LIFE + 1,
              "Every pickup needs art");

/* chance_drop.gd, normal difficulty: out of one hundred, how many rolls drop the small and the
 * large weapon energy.  The port keeps its own health roll, so the
 * weapon energy is rolled on its own, next to the health. */
constexpr uint32_t WEAPON_ENERGY_SMALL_SPECIAL = 27;   /* roll < 0.27 */
constexpr uint32_t WEAPON_ENERGY_LARGE_SPECIAL = 18;   /* roll < 0.45 */
constexpr uint32_t WEAPON_ENERGY_SMALL_BUSTER = 20;    /* roll < 0.20 */
constexpr uint32_t WEAPON_ENERGY_LARGE_BUSTER = 12;    /* roll < 0.32 */

struct Pickup
{
	float x, feet, vy;
	int ticks;
	PickupKind kind;
	bool grounded;
	unsigned landedTick;
};

Pickup s_pickups[MAX_PICKUPS];
unsigned s_pickupTick;
uint32_t s_dropRandom = 0xA342F731u;

uint32_t nextRandom()
{
	s_dropRandom = s_dropRandom * 1664525u + 1013904223u;
	return s_dropRandom;
}

void spawnPickup(float x, float y, PickupKind kind)
{
	for (Pickup& pickup : s_pickups)
	{
		if (pickup.ticks != 0)
			continue;
		pickup = { x, y + PICKUP_SIZE[kind].h * 0.5f, 0.0f, PICKUP_LIFE, kind, false, 0 };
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

void spawnRisingPickup(PickupKind kind, float x, float feet, int ticks)
{
	for (Pickup& pickup : s_pickups)
	{
		if (pickup.ticks != 0)
			continue;
		// ItemBase moves the pickup 15 px up, then lifts it at 80 px/s for 0.2 s.
		pickup = { x, feet - 15.0f, -80.0f, ticks, kind, false, 0 };
		return;
	}
}

} // namespace

void pickupsReset()
{
	memset(s_pickups, 0, sizeof(s_pickups));
	s_pickupTick = 0;
}

void pickupsSpawnPlaced(PickupKind kind, float x, float feet)
{
	spawnRisingPickup(kind, x, feet, PLACED_PICKUP);
}

void pickupsTryDropExtraLife(float x, float y)
{
	// breakable_desert_wall.gd drops one life on a roll above 0.9.
	if ((nextRandom() >> 16) % 10 == 0)
		spawnRisingPickup(PICKUP_EXTRA_LIFE, x, y, EXTRA_LIFE_TICKS);
}

void pickupsTryDropPropHealth(float x, float y)
{
	const unsigned roll = (nextRandom() >> 16) % 100;
	if (roll < 30 || roll >= 80)
		spawnPickup(x, y, roll >= 80 ? PICKUP_HEALTH_LARGE : PICKUP_HEALTH_SMALL);
}

void pickupsTryDrop(float x, float y, bool fromProp)
{
	if (fromProp)
		pickupsTryDropPropHealth(x, y);
	else
	{
		const unsigned roll = nextRandom() >> 16;
		const unsigned health = roll >> 12;
		if (health < 4)
			spawnPickup(x, y, health == 0 ? PICKUP_HEALTH_LARGE : PICKUP_HEALTH_SMALL);
		else
		{
			const bool special = gameStateWeaponUsesAmmo(gameState.currentWeapon);
			const unsigned chance = EXTRA_LIFE_CHANCE[unsigned(gameStateDifficulty())][special];
			if (roll >= DROP_ROLL_RANGE - chance * DROP_ROLL_RANGE / 100)
				spawnRisingPickup(PICKUP_EXTRA_LIFE, x, y, EXTRA_LIFE_TICKS);
		}
	}
	tryDropWeaponEnergy(x, y);
}

void pickupsGiveHealth(Player& player, int amount)
{
	const int before = player.hp;
	playerHeal(&player, amount);
	const int recovered = player.hp - before;
	gameview::queueHealthRefillSfx(recovered);
	if (player.hp > 0 && gameStateStoreEtankEnergy(amount - recovered))
		audioPlaySfx(SFX_ETANK_FILL);
}

void pickupsUpdate(Player* player, float dt)
{
	++s_pickupTick;
	for (Pickup& pickup : s_pickups)
	{
		const bool placed = pickup.ticks == PLACED_PICKUP;
		const bool life = pickup.kind == PICKUP_EXTRA_LIFE;
		if (pickup.ticks == 0 || (!placed && --pickup.ticks == 0))
			continue;

		if (placed ? s_pickupTick <= PICKUP_RISE_TICKS
		           : life && pickup.ticks >= EXTRA_LIFE_TICKS - PICKUP_RISE_TICKS)
			pickup.feet += pickup.vy * dt;
		else if (!pickup.grounded)
		{
			pickup.vy = placed || life ? fminf(fmaxf(0.0f, pickup.vy) + 980.0f * dt, 600.0f)
			                           : fminf(pickup.vy + 600.0f * dt, 240.0f);
			float nextFeet = pickup.feet + pickup.vy * dt;
			int column = (int)floorf(pickup.x);
			int first = (int)ceilf(pickup.feet);
			int last = (int)floorf(nextFeet);
			if (worldColumnSolid(column, first, last + 1))
			{
				nextFeet = (float)worldColumnFloor(column, first);
				pickup.grounded = true;
				pickup.landedTick = s_pickupTick;
				pickup.vy = 0.0f;
			}
			pickup.feet = nextFeet;
		}

		const PickupSize& size = PICKUP_SIZE[pickup.kind];
		if (player->hp > 0 &&
		    enemyOverlapsPlayer({ pickup.x, pickup.feet - (life ? 7.0f : placed ? 6.0f : size.h * 0.5f),
		                          placed || life ? 8.0f : size.w * 0.5f,
		                          placed || life ? 8.0f : size.h * 0.5f }, *player))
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
				pickupsGiveHealth(*player, PICKUP_AMOUNT[pickup.kind]);
			}
			pickup.ticks = 0;
		}
	}
}

void pickupsDrawSprite(const C2D_Image* images, PickupKind kind, float x, float feet,
                       bool flashing, unsigned age)
{
	if (kind == PICKUP_EXTRA_LIFE && gameStateIsZeroActive())
	{
		zeroFx::drawLifePickup(x, feet, age);
		return;
	}
	const GameplayPickupArt& art = gameplayPickupArt[kind];
	const int rect = flashing ? art.flashing[(age * art.fps / 60) % art.count] : art.opening;
	const C2D_Image image = images[rect];
	if (image.subtex)
		C2D_DrawImageAt(image, roundf(x - image.subtex->width * 0.5f),
		                roundf(feet + art.offsetY - image.subtex->height * 0.5f), 0.0f);
}

static void drawPickups(const C2D_Image* images, C2D_Image extraLife, bool placed, float offsetX, float offsetY)
{
	for (const Pickup& pickup : s_pickups)
	{
		const bool life = pickup.kind == PICKUP_EXTRA_LIFE;
		const int blinkTicks = life ? EXTRA_LIFE_BLINK_TICKS : PICKUP_BLINK_TICKS;
		if ((pickup.ticks == PLACED_PICKUP) != placed || pickup.ticks == 0 ||
		    (pickup.ticks > 0 && pickup.ticks <= blinkTicks && (pickup.ticks / 6) % 2 == 0) ||
		    !enemyNearView(pickup.x, pickup.feet, 10.0f))
			continue;

		const float x = pickup.x + offsetX, y = pickup.feet + offsetY;
		if (life && placed && extraLife.subtex && !gameStateIsZeroActive())
		{
			C2D_DrawImageAt(extraLife, roundf(x - extraLife.subtex->width * 0.5f),
			                roundf(y - 7.0f - extraLife.subtex->height * 0.5f), 0.0f);
		}
		else
		{
			const unsigned age = life ? (placed ? s_pickupTick : EXTRA_LIFE_TICKS - pickup.ticks)
			                          : s_pickupTick - pickup.landedTick;
			pickupsDrawSprite(images, pickup.kind, x, y, life || pickup.grounded, age);
		}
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
