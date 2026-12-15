/* Fire Stage disappearing blocks, large boxes, destroyable platforms, shutter doors and
 * pickups. */
#include <math.h>

#include "audio.h"
#include "camera.h"
#include "collectibles.h"
#include "fire_entity_internal.h"
#include "game_state.h"
#include "gameplay_anims.h"
#include "pickups.h"
#include "stage.h"
#include "vfx.h"

namespace fireEntity {

bool doorSolid(int i)
{
	const Door& door = s_doors[i];
	return bossDoorSolid(door.open, door.anim.frame);
}

void spawnFeDebris(float x, float y, const FeDebrisPart* parts, size_t count)
{
	float dx = x - s_focusX, dy = y - s_focusY;
	if (dx * dx + dy * dy > 300.0f * 300.0f)
		return;
	for (size_t i = 0; i < count; ++i)
		vfxSpawnDebris(parts[i].rect, x + (float)parts[i].offsetX, y + (float)parts[i].offsetY,
		               parts[i].direction, DEBRIS_FIRE_ENTITIES);
}

void blowUp(Box& box, float x, float y, bool big)
{
	box.alive = false;
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	if (big)
	{
		vfxSpawnExplosion(x - 5.0f, y + 5.0f);
		spawnFeDebris(x - 5.0f, y + 5.0f, feBoxDebris);
		box.dying = BOX_SECOND_BLAST_TICKS;
	}
	else
	{
		vfxSpawnExplosion(x - 10.0f, y + 4.0f);
		vfxSpawnExplosion(x + 10.0f, y - 2.0f);
		spawnFeDebris(x, y, fePlatformDebris);
	}
}

void updateBlocks(const Player& player)
{
	bool dp1 = false, dp2 = false;
	Rect pr = playerRect(player);
	for (int i = 0; i < BLOCK_COUNT; ++i)
	{
		Block& b = s_blocks[i];
		float x = feBlocks[i].x, y = feBlocks[i].y;
		if (fabsf(x - s_focusX) > 900.0f || fabsf(y - s_focusY) > 700.0f)
		{
			// Far blocks still run their timers so the cycle stays in step.
		}
		bool overlapping = overlap(pr, { x - 15.0f, y - 12.0f, x + 15.0f, y + 23.0f });

		if (b.out && b.anim.id == FE_BLOCK_APPEAR && b.anim.frame == 5)
			play(b.anim, FE_BLOCK_IDLE);
		else if (b.out && b.anim.id == FE_BLOCK_DISAPPEAR)
		{
			if (!overlapping)
			{
				play(b.anim, FE_BLOCK_APPEAR);
				b.solid = true;
			}
		}
		else if (!b.out)
		{
			if (b.anim.id != FE_BLOCK_DISAPPEAR)
				play(b.anim, FE_BLOCK_DISAPPEAR);
			b.solid = false;
		}

		bool near = wallNear(blockRect(x, y));
		if (near && !b.waiting)
		{
			b.waiting = true;
			b.out = false;
		}
		else if (!near && b.waiting)
			b.waiting = false;

		if (b.timer > 0 && --b.timer == 0)
		{
			b.timer = -1;
			b.timer2 = BLOCK_WARNING_TICKS;
			if (b.out)
			{
				play(b.anim, FE_BLOCK_OUT);
				if (b.type == 1)
					dp1 = true;
				else
					dp2 = true;
			}
		}
		if (b.timer2 > 0 && --b.timer2 == 0)
		{
			b.timer2 = -1;
			if (!b.waiting)
				b.out = false;
		}
		advance(b.anim);
	}
	for (Block& b : s_blocks)
	{
		if ((b.type == 2 && dp1) || (b.type == 1 && dp2))
		{
			if (!b.waiting)
				b.out = true;
			b.timer = BLOCK_VISIBLE_TICKS;
		}
	}
}

void updateBoxes(float dt)
{
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		Box& box = s_boxes[i];
		if (box.flash > 0)
			--box.flash;
		if (box.alive)
		{
			const float bottom = box.y + 22.0f;
			float floorY = (float)STAGE_NO_ROW;
			const int probeRow = (int)floorf(bottom);
			const float offsets[] = { -20.0f, -10.0f, 0.0f, 10.0f, 20.0f };
			for (float ox : offsets)
			{
				int row = stageColumnFloor((int)floorf(box.x + ox), probeRow);
				if (row != STAGE_NO_ROW && (float)row < floorY)
					floorY = (float)row;
			}
			for (int j = 0; j < BOX_COUNT; ++j)
			{
				if (j == i || !s_boxes[j].alive)
					continue;
				if (box.x - 22.0f < s_boxes[j].x + 24.0f &&
				    box.x + 22.0f > s_boxes[j].x - 24.0f)
				{
					float otherTop = s_boxes[j].y - 24.0f;
					if (otherTop >= bottom - 2.0f && otherTop < floorY)
						floorY = otherTop;
				}
			}
			for (int p = 0; p < PLATFORM_COUNT; ++p)
			{
				if (!s_platforms[p].alive)
					continue;
				if (box.x - 22.0f < fePlatforms[p].x + 15.0f &&
				    box.x + 22.0f > fePlatforms[p].x - 16.0f)
				{
					float platTop = fePlatforms[p].y - 7.0f;
					if (platTop >= bottom - 2.0f && platTop < floorY)
						floorY = platTop;
				}
			}
			if (bottom < floorY)
			{
				box.vy = fminf(box.vy + BOX_GRAVITY * dt, BOX_MAX_FALL);
				float nextBottom = bottom + box.vy * dt;
				if (nextBottom >= floorY)
				{
					box.y = floorY - 22.0f;
					box.vy = 0.0f;
				}
				else
					box.y = nextBottom - 22.0f;
			}
			else
				box.vy = 0.0f;
		}
		if (box.dying > 0 && --box.dying == 0)
		{
			vfxSpawnExplosion(box.x - 15.0f, box.y + 12.0f);
			spawnFeDebris(box.x - 15.0f, box.y + 30.0f, feBoxDebris);
			audioPlaySfx(SFX_ENEMY_EXPLOSION);
			pickupsTryDrop(box.x, box.y, true);
		}
	}
	for (Box& p : s_platforms)
		if (p.flash > 0)
			--p.flash;
}

void updateDoors(const Player& player)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		Door& door = s_doors[i];
		const FePlacement& placement = feDoors[i];
		const float x = placement.x, y = placement.y;
		const BossDoorDef def = {
			i, x, { x - DOOR_TRIGGER_X, y - DOOR_HALF_H, x + DOOR_TRIGGER_X, y + DOOR_HALF_H },
			placement.a == DOOR_CLOSE_SOUND_TYPE,
		};
		s_doorCrossing.update(def, player, door.open, door.passed, door.anim.frame,
		                      [&door](bool open) { play(door.anim, open ? FE_DOOR_OPEN : FE_DOOR_CLOSE); },
		                      [&door] { advance(door.anim); });
	}
}

// Heart Tank and Chips 20..39 of this stage; GameState decides which ones still spawn.
static_assert(sizeof(feHearts) / sizeof(feHearts[0]) == 1, "one Heart Tank per stage");

void spawnCollectibles()
{
	collectiblesReset();
	for (const FePlacement& heart : feHearts)
		collectiblesSpawn(COLLECTIBLE_HEART, heart.a, heart.x, heart.y);
	for (const FePlacement& chip : feChips)
		collectiblesSpawn(COLLECTIBLE_CHIP, chip.a, chip.x, chip.y);
}

void updatePickups(Player* player)
{
	if (player->hp <= 0)
		return;
	Rect pr = playerRect(*player);
	for (int i = 0; i < PICKUP_COUNT; ++i)
	{
		if (s_pickupTaken[i])
			continue;
		const FePlacement& p = fePickups[i];
		if (!overlap(pr, { p.x - PICKUP_HALF, p.y - PICKUP_HALF, p.x + PICKUP_HALF, p.y + PICKUP_HALF }))
			continue;
		if (p.a == 1)
		{
			playerHeal(player, LARGE_ENERGY_HEAL);
			audioPlaySfx(SFX_MENU_CURSOR);
		}
		else if (gameStateAddLife()) // Extra Life: +1 life, nothing happens at 9 lives (Godot)
			audioPlaySfx(SFX_EXTRA_LIFE);
		else
			continue;
		s_pickupTaken[i] = true;
	}
}

// z_index 0 to 2: behind the Chips and the Heart Tank (z_index 3).
void drawGimmicksBack(float ox, float oy)
{
	C2D_ImageTint flash;
	C2D_PlainImageTint(&flash, C2D_Color32(255, 255, 255, 255), 1.0f);

	for (int i = 0; i < WALL_LIGHT_COUNT; ++i)
	{
		float x = feWallLights[i].x, y = feWallLights[i].y;
		if (!inView(x - 28.0f, y - 20.0f, x + 28.0f, y + 20.0f, 0.0f))
			continue;
		drawLoop(FE_WALL_LIGHT, s_tick, x, y, ox, oy);
	}
	for (int i = 0; i < BLOCK_COUNT; ++i)
	{
		const Block& b = s_blocks[i];
		if (b.anim.id == FE_BLOCK_DISAPPEAR && animDone(b.anim))
			continue;
		float x = feBlocks[i].x, y = feBlocks[i].y;
		if (!inView(x - 20.0f, y - 20.0f, x + 20.0f, y + 20.0f, 0.0f))
			continue;
		drawStep(b.anim, x, y, ox, oy);
	}
	for (int i = 0; i < PLATFORM_COUNT; ++i)
	{
		if (!s_platforms[i].alive)
			continue;
		float x = fePlatforms[i].x, y = fePlatforms[i].y;
		if (!inView(x - 20.0f, y - 20.0f, x + 20.0f, y + 20.0f, 0.0f))
			continue;
		drawLoop(FE_PLATFORM, s_tick / 1, x, y, ox, oy, false, s_platforms[i].flash ? &flash : nullptr);
	}
}

// z_index 4 and 7: the LargeBox (z_index 4) draws over the Chips and the Heart Tank (z_index 3),
// so an item behind a box stays hidden until the box is destroyed.
void drawGimmicksFront(const C2D_Image* images, float ox, float oy)
{
	C2D_ImageTint flash;
	C2D_PlainImageTint(&flash, C2D_Color32(255, 255, 255, 255), 1.0f);
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		if (!s_boxes[i].alive)
			continue;
		float x = s_boxes[i].x, y = s_boxes[i].y;
		if (!inView(x - 30.0f, y - 30.0f, x + 30.0f, y + 30.0f, 0.0f))
			continue;
		drawLoop(FE_BOX, s_tick, x, y, ox, oy, false,
		         s_boxes[i].flash && (s_boxes[i].flash / 2) % 2 == 0 ? &flash : nullptr);
	}
	for (int i = 0; i < PICKUP_COUNT; ++i)
	{
		if (s_pickupTaken[i])
			continue;
		float x = fePickups[i].x, y = fePickups[i].y;
		if (!inView(x - 16.0f, y - 16.0f, x + 16.0f, y + 16.0f, 0.0f))
			continue;
		if (fePickups[i].a == 1)
		{
			C2D_Image img = images[gameplayPickupFrames[1][(s_tick / 12) % 2]];
			C2D_DrawImageAt(img, roundf(x + ox - img.subtex->width * 0.5f),
			                roundf(y + oy - img.subtex->height * 0.5f), 0.0f);
		}
		else
			drawLoop(FE_EXTRA_LIFE, s_tick, x, y, ox, oy);
	}
}

// Shutter doors, drawn over X like z_index 5 in Godot.
void drawDoors(float ox, float oy)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		float x = feDoors[i].x, y = feDoors[i].y;
		if (inView(x - 40.0f, y - 40.0f, x + 40.0f, y + 40.0f, 0.0f))
			drawStep(s_doors[i].anim, x, y, ox, oy);
	}
}

} // namespace fireEntity
