#pragma once

#include <citro2d.h>

#include "player.h"

/* The kinds of pickup, in the order of the PICKUP_AMOUNT table of pickups.cpp. */
enum PickupKind
{
	PICKUP_HEALTH_SMALL = 0,
	PICKUP_HEALTH_LARGE,
	PICKUP_WEAPON_SMALL,
	PICKUP_WEAPON_LARGE,
	PICKUP_EXTRA_LIFE
};

void pickupsReset();
// Scene pickups return on a level reset and stay available until collected.
void pickupsSpawnPlaced(PickupKind kind, float x, float feet);
/* Rolls the drop of an enemy, a prop or a box: the health roll of the port and, next to it, the
 * weapon energy of chance_drop.gd. */
void pickupsTryDrop(float x, float y, bool fromProp = false);
void pickupsTryDropPropHealth(float x, float y);
void pickupsTryDropExtraLife(float x, float y);
void pickupsUpdate(Player* player, float dt);
void pickupsGiveHealth(Player& player, int amount);
void pickupsDrawSprite(const C2D_Image* images, PickupKind kind, float x, float feet,
                       bool flashing, unsigned age);
void pickupsDraw(const C2D_Image* images, float offsetX, float offsetY);
void pickupsDrawPlaced(const C2D_Image* images, C2D_Image extraLife, float offsetX, float offsetY);
