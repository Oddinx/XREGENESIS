#include "boss_train.h"
#include "boss_train_internal.h"

#include <math.h>

#include "audio.h"
#include "props.h"

namespace train::boss {
namespace {

constexpr int WALL_HP = 12;
constexpr int FLASH_TICKS = 6;
constexpr int BREAK_TICKS = 12;
constexpr int FIRST_WALL_SOLID = 8; // Train doors, arena shutter and Barwaying use slots 0–7.
constexpr int LAST_WALL_STEP = sizeof(trainWallSteps) / sizeof(*trainWallSteps) - 2; // Exclude RESET.
constexpr float WALL_HALF_W = 10.0f;
constexpr float WALL_HALF_H = 27.625f;

float wallX(int slot)
{
	return boss.arena.spawnX - (slot == 0 ? 170.0f : 70.0f);
}

float wallY()
{
	return boss.arena.spawnY + 211.0f;
}

int wallSolidBase()
{
	return boss.arena.wallSolidSlot > 0 ? boss.arena.wallSolidSlot : FIRST_WALL_SOLID;
}

struct Wall
{
	bool active, flip;
	int hp, step, flash, breaking;
};

Wall walls[WALL_COUNT];
uint32_t particleRng = 0xA57B39E1u;

void syncSolid(int slot, bool enabled = true)
{
	const Wall& wall = walls[slot];
	const TrainWallStep& step = trainWallSteps[wall.step];
	const float x = wallX(slot) + step.bodyX, y = wallY() + step.bodyY;
	// CollisionShape2D in train_boss_wall.tscn is 20 x 55.25 px.
	propsSetExtraSolid(wallSolidBase() + slot, enabled && wall.active,
	                   x - WALL_HALF_W, y - WALL_HALF_H, x + WALL_HALF_W, y + WALL_HALF_H);
}

void burstWall(int slot, bool second)
{
	const float x = wallX(slot), y = wallY();
	constexpr int parts[] = { TRB_PART_1_RECT, TRB_PART_2_RECT, TRB_PART_3_RECT, TRB_PART_4_RECT };
	for (int i = 0; i < 4; ++i)
		vfxSpawnDebris(parts[i], x, y, i % 2 == 0 ? 1 : -1, DEBRIS_TRAIN_BOSS);
	vfxSpawnExplosion(x + (second ? -15.0f : -5.0f), y + (second ? 30.0f : 5.0f), true);
}

void drawWall(int slot, float ox, float oy)
{
	const Wall& wall = walls[slot];
	const TrainWallStep& step = trainWallSteps[wall.step];
	const C2D_Image sprite = image(TRB_WALL_RECT);
	const TrainBossPose& pose = TRB_WALL_POSE;
	const bool flip = wall.flip != pose.flip;
	const int w = sprite.subtex->width, h = sprite.subtex->height;
	const float spriteX = step.clipX + pose.x + pose.offsetX - w * 0.5f;
	const float spriteY = step.clipY + pose.y + pose.offsetY - h * 0.5f;
	const int x0 = (int)fmaxf(0, ceilf(step.clipX - spriteX));
	const int x1 = (int)fminf(w, floorf(step.clipX + step.clipW - spriteX));
	const int y0 = (int)fmaxf(0, ceilf(step.clipY - spriteY));
	const int y1 = (int)fminf(h, floorf(step.clipY + step.clipH - spriteY));
	if (x0 >= x1 || y0 >= y1)
		return;

	Tex3DS_SubTexture crop = *sprite.subtex;
	const float du = (crop.right - crop.left) / w;
	const float dv = (crop.bottom - crop.top) / h;
	crop.right = crop.left + du * (flip ? w - x0 : x1);
	crop.left += du * (flip ? w - x1 : x0);
	crop.bottom = crop.top + dv * y1;
	crop.top += dv * y0;
	crop.width = x1 - x0;
	crop.height = y1 - y0;
	if (flip)
	{
		const float left = crop.left;
		crop.left = crop.right;
		crop.right = left;
	}
	const C2D_DrawParams params = {
		{ roundf(wallX(slot) + ox + spriteX + x0), roundf(wallY() + oy + spriteY + y0),
		  float(crop.width), float(crop.height) },
		{ 0.0f, 0.0f }, 0.0f, 0.0f
	};
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(183, 174, 255, 255), 0.60f);
	C2D_DrawImage({ sprite.tex, &crop }, &params, wall.flash || wall.breaking ? &tint : nullptr);
}

} // namespace

bool wallsFull()
{
	return walls[0].active && walls[1].active;
}

void spawnWall()
{
	// train_boss.gd gates placement at the arena edges and takes the first free slot.
	if ((boss.direction > 0 && boss.x >= boss.arena.spawnX) ||
	    (boss.direction < 0 && boss.x <= boss.arena.spawnX - 300.0f) || wallsFull())
		return;
	const int slot = walls[0].active ? 1 : 0;
	walls[slot] = { true, boss.direction > 0, WALL_HP, 0, 0, 0 };
	syncSolid(slot);
	audioPlaySfx(SFX_ENEMY_SOUND3);
}

void setWallSolids(bool enabled)
{
	for (int slot = 0; slot < WALL_COUNT; ++slot)
		if (walls[slot].active)
			syncSolid(slot, enabled);
}

void updateWalls()
{
	for (int i = 0; i < WALL_COUNT; ++i)
	{
		Wall& wall = walls[i];
		if (!wall.active)
			continue;
		if (wall.breaking && --wall.breaking == 0)
		{
			burstWall(i, true);
			wall.active = false;
		}
		if (wall.flash > 0)
			--wall.flash;
		if (wall.step < LAST_WALL_STEP)
			++wall.step;
		syncSolid(i);
		const TrainWallStep& step = trainWallSteps[wall.step];
		if (wall.active && step.particles && wall.step % 5 == 0)
		{
			const float vx = (randomUnit(particleRng) - 0.5f) * 110.0f;
			vfxSpawnParticle(wallX(i), wallY() + step.clipY, vx, -75.0f, 225.0f, 0.4f,
			                 C2D_Color32(151, 109, 84, 255), C2D_Color32(86, 61, 55, 0));
		}
	}
}

void clearWalls()
{
	for (int i = 0; i < WALL_COUNT; ++i)
	{
		const bool wasActive = walls[i].active;
		walls[i] = {};
		if (wasActive)
			syncSolid(i);
	}
}

void drawWalls(float ox, float oy)
{
	for (int i = 0; i < WALL_COUNT; ++i)
		if (walls[i].active)
			drawWall(i, ox, oy);
}

void traceWalls(BusterSweep& sweep)
{
	for (int i = 0; i < WALL_COUNT; ++i)
	{
		const int index = i + 1;
		if (!wallHp(i) || (sweep.trainBossHits & (1u << index)))
			continue;
		const TrainWallStep& step = trainWallSteps[walls[i].step];
		const float x = wallX(i) + step.hurtX, y = wallY() + step.hurtY;
		// Damage/CollisionShape2D: 18 x 58.25 px.
		sweep.test(x - 9.0f, y - 29.125f, x + 9.0f, y + 29.125f, BUSTER_TRAIN_BOSS, index, false);
	}
}

int wallHp(int slot)
{
	return slot >= 0 && slot < WALL_COUNT && walls[slot].active ? walls[slot].hp : 0;
}

void hitWall(int slot, int damage)
{
	if (!wallHp(slot) || damage <= 0)
		return;
	Wall& wall = walls[slot];
	wall.hp = wall.hp > damage ? wall.hp - damage : 0;
	if (!wall.flash)
		wall.flash = FLASH_TICKS;
	if (wall.hp == 0)
	{
		wall.breaking = BREAK_TICKS;
		burstWall(slot, false);
	}
}

} // namespace train::boss
