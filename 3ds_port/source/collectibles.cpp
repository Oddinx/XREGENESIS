/* Heart Tanks and Chips: one shared pool, see collectibles.h. */
#include <math.h>
#include <string.h>

#include "audio.h"
#include "collectibles.h"
#include "enemy_common.h"
#include "game_state.h"
#include "gameplay_anims.h"
#include "props.h"

namespace {

constexpr int MAX_COLLECTIBLES = 24;
constexpr float GRAVITY = 980.0f;         // the default 2D gravity of Godot (chip.gd get_gravity())
constexpr float MAX_FALL_SPEED = 600.0f;  // safety cap only, a CharacterBody2D has none
constexpr float MAX_FALL_DISTANCE = 900.0f; // a point without floor must not fall forever
constexpr float STEP = 1.0f / 60.0f;
constexpr float HALF_SIZE = 7.0f;           // the pickup circle of item_pickup.tscn (radius 8)
constexpr float CENTER_HEIGHT = 7.0f;       // the sprite and the pickup sit 7 px above the origin
constexpr int REST_HALF_WIDTH = 2;          // the flat bottom of the capsule of chip.tscn (16 px wide, r=6)

struct Collectible
{
	bool active, grounded;
	int kind, id;
	float x, feet, vy, startFeet;
};

Collectible s_items[MAX_COLLECTIBLES];
const CollectibleStage* s_stage;
int s_tick;

int floorAt(int x, int y)
{
	return s_stage && s_stage->floorAt ? s_stage->floorAt(x, y) : worldColumnFloor(x, y);
}

bool covered(float left, float top, float right, float bottom)
{
	return s_stage && s_stage->covered && s_stage->covered(left, top, right, bottom);
}

// The row where the item rests when it stands at the row from: the highest surface under the
// flat bottom of its capsule.
int restRow(float x, int from)
{
	int best = STAGE_NO_ROW;
	const int column = (int)floorf(x);
	for (int probe = column - REST_HALF_WIDTH; probe <= column + REST_HALF_WIDTH; ++probe)
	{
		const int row = floorAt(probe, from);
		if (row < best)
			best = row;
	}
	return best;
}

void fall(Collectible& item)
{
	item.vy = fminf(item.vy + GRAVITY * STEP, MAX_FALL_SPEED);
	const float nextFeet = item.feet + item.vy * STEP;
	const int first = (int)ceilf(item.feet);
	const int last = (int)floorf(nextFeet);
	const int row = restRow(item.x, first);
	if (row != STAGE_NO_ROW && row <= last)
	{
		item.feet = (float)row;
		item.grounded = true;
		item.vy = 0.0f;
		return;
	}
	item.feet = nextFeet;
	if (item.feet - item.startFeet > MAX_FALL_DISTANCE)
		item.active = false;
}

void collect(const Collectible& item, Player* player)
{
	if (item.kind == COLLECTIBLE_HEART)
	{
		// item_pickup.gd _heart_powerup: +2 max health and a full refill.
		gameStateCollectHeart(item.id);
		player->maxHp = gameStateMaxHp();
		player->hp = player->maxHp;
		audioPlaySfx(SFX_POWER_UP);
	}
	else if (item.kind == COLLECTIBLE_ETANK)
	{
		// item_pickup.gd _etank: stored as GameManager.etank_<level>; the reserve tank is not ported yet.
		gameStateCollectEtank(item.id);
		audioPlaySfx(SFX_POWER_UP);
	}
	else
	{
		gameStateCollectChip(item.id);
		audioPlaySfx(SFX_CHIP_COLLECT);
	}
}

} // namespace

void collectiblesReset()
{
	memset(s_items, 0, sizeof(s_items));
	s_tick = 0;
}

void collectiblesSetStage(const CollectibleStage* stage)
{
	s_stage = stage;
}

void collectiblesSpawn(int kind, int id, float x, float y)
{
	if (kind == COLLECTIBLE_HEART ? gameStateHasHeart(id)
	    : kind == COLLECTIBLE_ETANK ? gameStateHasEtank(id) : gameStateHasChip(id))
		return;
	for (Collectible& item : s_items)
	{
		if (!item.active)
		{
			item = { true, false, kind, id, x, y, 0.0f, y };
			return;
		}
	}
}

void collectiblesUpdate(Player* player)
{
	++s_tick;
	for (Collectible& item : s_items)
	{
		if (!item.active)
			continue;
		// chip.gd only adds gravity while it is not on the floor, so an item that lost what
		// held it (a destroyable platform, a Bar Waying) starts to fall again.
		const int feet = (int)ceilf(item.feet);
		if (item.grounded && restRow(item.x, feet) != feet)
			item.grounded = false;
		if (!item.grounded)
			fall(item);
		if (!item.active || !player || player->hp <= 0)
			continue;
		const float centre = item.feet - CENTER_HEIGHT;
		if (covered(item.x - HALF_SIZE, centre - HALF_SIZE, item.x + HALF_SIZE, centre + HALF_SIZE))
			continue;
		if (enemyOverlapsPlayer({ item.x, centre, HALF_SIZE, HALF_SIZE }, *player))
		{
			collect(item, player);
			item.active = false;
		}
	}
}

void collectiblesDraw(const C2D_Image* images, float offsetX, float offsetY, CollectibleChipDraw drawChip)
{
	const int frame = (s_tick * 8 / 60) % 4; // 8 fps, like the AnimatedSprite2D of the scenes
	const int etankFrame = (s_tick * 14 / 60) % 2; // etank.tscn "flashing", 14 fps
	for (const Collectible& item : s_items)
	{
		if (!item.active || !enemyNearView(item.x, item.feet, 16.0f))
			continue;
		const int rect = item.kind == COLLECTIBLE_ETANK ? gameplayEtankFrames[etankFrame]
		               : (item.kind == COLLECTIBLE_HEART ? gameplayHeartFrames : gameplayChipFrames)[frame];
		const C2D_Image image = images[rect];
		const float centre = item.feet - CENTER_HEIGHT;
		if (drawChip && item.kind == COLLECTIBLE_CHIP)
			drawChip(image, item.x, centre, offsetX, offsetY);
		else
			C2D_DrawImageAt(image, roundf(item.x + offsetX - image.subtex->width * 0.5f),
			                roundf(centre + offsetY - image.subtex->height * 0.5f), 0.0f);
	}
}
