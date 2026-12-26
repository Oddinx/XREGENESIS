/* Collectibles of the stages: Heart Tanks and Chips (scenes/Items/heart.tscn, chip.tscn).
 *
 * Stage-agnostic: a stage glue module calls collectiblesReset() and then collectiblesSpawn()
 * for every authored point that GameState says is not collected yet.  Picking one up writes
 * to GameState, so it never comes back after a death or a restart of the stage.  The sprites
 * live in the permanent gameplay atlas, so no stage texture is needed.
 */
#pragma once

#include <citro2d.h>

#include "player.h"
#include "stage.h"

enum CollectibleKind
{
	COLLECTIBLE_CHIP,
	COLLECTIBLE_HEART,
	COLLECTIBLE_ETANK
};

/* The surfaces and the covers of one stage.  Both hooks are optional (NULL keeps the plain
 * world collision of props.h and lets X take every item he touches).
 *
 * floorAt: the row where an item standing at the row y of the column x comes to rest, or
 *          STAGE_NO_ROW when nothing holds it.  The Fire Stage passes the surfaces of the
 *          collision mask of chip.tscn (321: World, Objects and Free Objects), so an item
 *          lands on the tiles, the doors, the moving walls, the destroyable platforms and the
 *          Bar Waying, but falls through the destroyable boxes and the disappearing blocks.
 * covered: true while a destructible object still hides the pickup circle, so that X cannot
 *          take the item through the wall of the object. */
struct CollectibleStage
{
	int (*floorAt)(int x, int y);
	bool (*covered)(float left, float top, float right, float bottom);
};

/* Empties the pool (call on every stage reset, also for stages without collectibles). */
void collectiblesReset();

/* kind COLLECTIBLE_CHIP: id is the chip number.  COLLECTIBLE_HEART / COLLECTIBLE_ETANK: id is the Maverick.
 * x, y is the node origin of the Godot scene (the feet); the item falls to the floor. */
void collectiblesSpawn(int kind, int id, float x, float y);

/* The hooks of the stage that owns the items; pass NULL to go back to the defaults. */
void collectiblesSetStage(const CollectibleStage* stage);

// A null player advances gravity and animation without collecting items.
void collectiblesUpdate(Player* player);
// Optional sprite renderer. The position is the centre of the chip in world pixels.
using CollectibleChipDraw = void (*)(C2D_Image, float x, float y, float offsetX, float offsetY);
void collectiblesDraw(const C2D_Image* images, float offsetX, float offsetY, CollectibleChipDraw drawChip = nullptr);
