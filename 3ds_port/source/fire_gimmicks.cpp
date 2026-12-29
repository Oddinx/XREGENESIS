/* Fire Stage disappearing blocks, large boxes, destroyable platforms, shutter doors and
 * pickups. */
#include <math.h>

#include "audio.h"
#include "camera.h"
#include "collectibles.h"
#include "fire_entity_internal.h"
#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "lighting_data.h"
#include "pickups.h"
#include "stage.h"
#include "vfx.h"
#include "zero_fx.h"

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

static bool platformRayBlocked(const Box& platform, const FePlatformRay& ray)
{
	const float x = platform.x + ray.x, y = platform.y + ray.y;
	const float left = fminf(x, x + ray.dx), right = fmaxf(x, x + ray.dx);
	const float slope = ray.dy / ray.dx;
	for (const Wall& wall : s_walls)
	{
		const Rect rect = wallRect(wall);
		const float lo = fmaxf(left, rect.left), hi = fminf(right, rect.right);
		if (lo > hi)
			continue;
		const float a = y + (lo - x) * slope, b = y + (hi - x) * slope;
		if (fmaxf(a, b) >= rect.top && fminf(a, b) <= rect.bottom)
			return true;
	}
	const int steps = (int)ceilf(fabsf(ray.dx));
	for (int i = 0; i <= steps; ++i)
	{
		const float t = (float)i / steps;
		const float px = x + ray.dx * t, py = y + ray.dy * t;
		if (stageSolidPixel((int)floorf(px), (int)floorf(py)))
			return true;
	}
	return false;
}

void updatePlatforms()
{
	for (int i = 0; i < PLATFORM_COUNT; ++i)
	{
		Box& p = s_platforms[i];
		if (p.alive && platformRayBlocked(p, fePlatformRays[i]))
			blowUp(p, p.x, p.y, false);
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
		const float centerY = s_pickupY[i] - (p.a == 1 ? 0.0f : 7.0f);
		if (!overlap(pr, { p.x - PICKUP_HALF, centerY - PICKUP_HALF,
		                   p.x + PICKUP_HALF, centerY + PICKUP_HALF }))
			continue;
		if (p.a == 1)
		{
			pickupsGiveHealth(*player, LARGE_ENERGY_HEAL);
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
	const bool lit = gameState.lightsEnabled;
	C2D_ImageTint fixtureTint;
	if (lit)
	{
		const float gain = 1.0f - lightdata::FIRE_AMBIENT.energy + feWallLightEnergy();
		const u8 shade = (u8)roundf(255.0f * gain / lighting::WATER_TERRAIN_TINT_SCALE);
		C2D_PlainImageTint(&fixtureTint, C2D_Color32(shade, shade, shade, 255), 1.0f);
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
	}
	for (int i = 0; i < WALL_LIGHT_COUNT; ++i)
	{
		float x = feWallLights[i].x, y = feWallLights[i].y;
		if (!inView(x - 28.0f, y - 20.0f, x + 28.0f, y + 20.0f, 0.0f))
			continue;
		drawLoop(FE_WALL_LIGHT, gameview::fireBgTicks, x, y, ox, oy, false, lit ? &fixtureTint : nullptr);
	}
	if (lit)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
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
		drawLoop(FE_PLATFORM, gameview::fireBgTicks, x, y, ox, oy);
	}
}

// z_index 4 and 7: the LargeBox (z_index 4) draws over the Chips and the Heart Tank (z_index 3),
// so an item behind a box stays hidden until the box is destroyed.
void drawGimmicksFront(const C2D_Image* images, float ox, float oy)
{
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		const Box& box = s_boxes[i];
		if (!box.alive && !box.dying)
			continue;
		float x = box.x, y = box.y;
		if (!inView(x - 30.0f, y - 30.0f, x + 30.0f, y + 30.0f, 0.0f))
			continue;
		drawLoop(box.flash ? FE_HIT_BOX : FE_BOX, s_tick, x, y, ox, oy);
	}
	for (int i = 0; i < PICKUP_COUNT; ++i)
	{
		if (s_pickupTaken[i])
			continue;
		const float x = fePickups[i].x, y = s_pickupY[i];
		if (!inView(x - 16.0f, y - 16.0f, x + 16.0f, y + 16.0f, 0.0f))
			continue;
		if (fePickups[i].a == 1)
			pickupsDrawSprite(images, PICKUP_HEALTH_LARGE, x + ox, y + oy, true, s_tick);
		else if (gameStateIsZeroActive())
			zeroFx::drawLifePickup(x + ox, y + oy, s_tick);
		else
			drawLoop(FE_EXTRA_LIFE, s_tick, x, y - 7.0f, ox, oy);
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
