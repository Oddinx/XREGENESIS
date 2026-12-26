/* Fire Stage moving walls: trigger, push/crush X, break boxes, and draw. */
#include <math.h>

#include "audio.h"
#include "camera.h"
#include "fire_enemies.h"
#include "fire_entity_internal.h"
#include "game_view.h"
#include "stage.h"
#include "vfx.h"

namespace fireEntity {

namespace {

int s_lastWallSfxTick = -100;

}

void resetWalls()
{
	s_lastWallSfxTick = -100;
}

Rect wallRect(const Wall& w)
{
	if (w.small)
		return { w.x - WALL_HALF_W, w.y - 47.0f, w.x + WALL_HALF_W, w.y + 47.0f };
	// CollisionShape2D is size (432, 125.5) at offset (0, -0.75).
	return { w.x - WALL_HALF_W, w.y - 63.5f, w.x + WALL_HALF_W, w.y + 62.0f };
}

Rect spikeRect(const Wall& w)
{
	// Spikes child has scale.x = 1.485 over width 9.428 -> halfW = 7.0.
	float halfH = w.small ? 41.75f : 50.5f;
	float cx = w.x + w.dir * (w.small ? 211.0f : 216.0f);
	float cy = w.small ? w.y - 2.0f : w.y;
	return { cx - 7.0f, cy - halfH, cx + 7.0f, cy + halfH };
}

bool wallNear(const Rect& r)
{
	Rect probe = { r.left - BLOCK_WALL_MARGIN, r.top, r.right + BLOCK_WALL_MARGIN, r.bottom };
	for (int i = 0; i < ALL_WALLS; ++i)
		if (overlap(probe, wallRect(s_walls[i])))
			return true;
	return false;
}

namespace {

// Matches VisibleOnScreenNotifier2D in moving_wall_right/left and small_moving_wall_right.
bool onScreen(const Wall& w)
{
	if (w.small)
		return inView(w.x - 262.0f, w.y - 107.0f, w.x + 521.0f, w.y + 110.0f, 0.0f);
	if (w.dir > 0)
		return inView(w.x - 259.0f, w.y - 103.0f, w.x + 524.0f, w.y + 114.0f, 0.0f);
	return inView(w.x - 499.0f, w.y - 105.0f, w.x + 284.0f, w.y + 112.0f, 0.0f);
}

bool wallTriggerHit(const Wall& w, const Rect& pr)
{
	float topStart, topLen, topY;
	float botStart, botLen, botY;
	if (w.small)
	{
		topStart = 220.0f; topLen = 199.0f; topY = -29.0f;
		botStart = 221.0f; botLen = 199.0f; botY = 32.0f;
	}
	else if (w.dir > 0)
	{
		topStart = 220.0f; topLen = 199.0f; topY = -45.0f;
		botStart = 221.0f; botLen = 199.0f; botY = 46.0f;
	}
	else
	{
		topStart = -220.0f; topLen = -200.0f; topY = -44.0f;
		botStart = -219.0f; botLen = -195.0f; botY = 47.0f;
	}
	auto rayHits = [&](float startX, float lenX, float offY)
	{
		float a = w.x + startX;
		float b = a + lenX;
		float l = fminf(a, b), r = fmaxf(a, b);
		float y = w.y + offY;
		return pr.right > l && pr.left < r && pr.top <= y && pr.bottom >= y;
	};
	return rayHits(topStart, topLen, topY) || rayHits(botStart, botLen, botY);
}

bool wallBlocked(int index, float nextX)
{
	const Wall& w = s_walls[index];
	const float probes[] = { 209.0f, 213.0f, 217.0f };
	if (w.small)
	{
		int y = (int)w.y - 5;
		for (float off : probes)
			if (stageSolidPixel((int)floorf(w.x + w.dir * off), y))
				return true;
	}
	else
	{
		const int ys[] = { (int)w.y, (int)w.y - 57, (int)w.y + 59 };
		for (int y : ys)
			for (float off : probes)
				if (stageSolidPixel((int)floorf(w.x + w.dir * off), y))
					return true;
	}
	Rect next = wallRect(w);
	float shift = nextX - w.x;
	next.left += shift;
	next.right += shift;
	for (int j = 0; j < ALL_WALLS; ++j)
	{
		if (j == index)
			continue;
		const Wall& other = s_walls[j];
		if ((other.x - w.x) * w.dir <= 0.0f)
			continue;
		if (overlap(next, wallRect(other)))
			return true;
	}
	return false;
}

void playWallImpactSfx(float wx, float wy, const Player& player)
{
	// sound_manager.tscn heavyMachine1SFX: volume_db = -5.0 (0.56), max_distance = 800,
	// attenuation = 3.24901, positioned at wall center (216+ px from the impact face).
	if (s_tick - s_lastWallSfxTick < 8)
		return;
	float d = hypotf(wx - player.x, wy - player.y);
	if (d >= 800.0f)
		return;
	float att = powf(1.0f - d / 800.0f, 3.24901f);
	if (att > 0.01f)
	{
		s_lastWallSfxTick = s_tick;
		audioPlaySfxAtVolume(SFX_HEAVY_MACHINE, att);
	}
}

bool playerCrushedExceptWall(const Rect& inner, int ignoreWall)
{
	if (stageBoxSolid(inner.left, inner.top, inner.right, inner.bottom))
		return true;
	for (int j = 0; j < ALL_WALLS; ++j)
		if (j != ignoreWall && overlap(inner, wallRect(s_walls[j])))
			return true;
	FeBarSolid bars[MAX_BAR_SOLIDS];
	int barCount = feEnemiesBarSolids(bars, MAX_BAR_SOLIDS);
	for (int i = 0; i < barCount; ++i)
		if (overlap(inner, { bars[i].left, bars[i].top, bars[i].right, bars[i].bottom }))
			return true;
	for (int b = 0; b < BOX_COUNT; ++b)
		if (s_boxes[b].alive && overlap(inner, boxRect(s_boxes[b].x, s_boxes[b].y)))
			return true;
	for (int b = 0; b < BLOCK_COUNT; ++b)
		if (s_blocks[b].solid && overlap(inner, blockRect(feBlocks[b].x, feBlocks[b].y)))
			return true;
	for (int p = 0; p < PLATFORM_COUNT; ++p)
		if (s_platforms[p].alive && overlap(inner, platformRect(fePlatforms[p].x, fePlatforms[p].y)))
			return true;
	for (int d = 0; d < DOOR_COUNT; ++d)
		if (doorSolid(d) && overlap(inner, doorRect(d)))
			return true;
	return false;
}

void pushPlayer(Player* player, int wallIndex, float dx)
{
	const Wall& w = s_walls[wallIndex];
	Rect wr = wallRect(w);
	Rect pr = playerRect(*player);
	if (!overlap(wr, pr))
		return;
	const float half = PLAYER_HITBOX_WIDTH * 0.5f;
	player->x = dx > 0.0f ? wr.right + half : wr.left - half;
	Rect after = playerRect(*player);
	Rect inner = { after.left + 0.5f, after.top + 0.5f, after.right - 0.5f, after.bottom - 0.5f };
	if (playerCrushedExceptWall(inner, wallIndex))
		playerKill(player, w.x);
}

}

void updateWalls(Player* player, float dt)
{
	Rect pr = playerRect(*player);
	for (int i = 0; i < ALL_WALLS; ++i)
	{
		Wall& w = s_walls[i];
		const float speed = w.small ? SMALL_SPEED : BIG_SPEED;
		const float lerp = w.small ? 0.2f : 0.1f;
		const bool visible = onScreen(w);
		float dx = 0.0f;

		switch (w.state)
		{
			case WALL_IDLE:
				if (visible && player->hp > 0 && wallTriggerHit(w, pr))
					w.state = WALL_MOVING;
				break;
			case WALL_MOVING:
				w.vx += (w.dir * speed - w.vx) * lerp;
				dx = w.vx * dt;
				if (wallBlocked(i, w.x + dx))
				{
					dx = 0.0f;
					w.vx = 0.0f;
					if (w.small)
					{
						playWallImpactSfx(w.x, w.y, *player);
						w.state = WALL_DONE;
					}
					else if (visible)
					{
						w.state = WALL_WAITING;
						w.timer = WALL_RETURN_TICKS;
						cameraShake(3.0f);
						playWallImpactSfx(w.x, w.y, *player);
					}
					else
					{
						w.x = w.startX;
						w.state = WALL_IDLE;
					}
				}
				break;
			case WALL_WAITING:
				if (!visible)
				{
					w.x = w.startX;
					w.vx = 0.0f;
					w.timer = 0;
					w.state = WALL_IDLE;
				}
				else if (--w.timer <= 0)
					w.state = WALL_RETURNING;
				break;
			case WALL_RETURNING:
				w.vx += (-w.dir * speed - w.vx) * lerp;
				dx = w.vx * dt;
				if ((w.x + dx - w.startX) * w.dir <= 0.0f)
				{
					dx = w.startX - w.x;
					w.vx = 0.0f;
					w.state = WALL_IDLE;
				}
				break;
			default: break;
		}

		if (dx != 0.0f)
		{
			Rect before = wallRect(w);
			bool riding = player->hp > 0 && player->vy >= 0.0f &&
			              fabsf(pr.bottom - before.top) < 1.0f &&
			              pr.right > before.left && pr.left < before.right;
			w.x += dx;
			if (riding)
			{
				const float half = PLAYER_HITBOX_WIDTH * 0.5f;
				float nx = player->x + dx;
				if (!stageBoxSolid(nx - half, player->y - PLAYER_HITBOX_HEIGHT, nx + half, player->y - 1.0f))
					player->x = nx;
			}
			else
				pushPlayer(player, i, dx);
			pr = playerRect(*player);

			Rect now = wallRect(w);
			for (int b = 0; b < BOX_COUNT; ++b)
			{
				if (!s_boxes[b].alive)
					continue;
				Rect br = boxRect(s_boxes[b].x, s_boxes[b].y);
				if (overlap(now, { br.left - 1.0f, br.top, br.right + 1.0f, br.bottom }))
					blowUp(s_boxes[b], s_boxes[b].x, s_boxes[b].y, true);
			}
			feEnemiesKillInRect(now.left, now.top, now.right, now.bottom);
		}
	}
}

void drawWalls(float ox, float oy)
{
	for (int i = 0; i < ALL_WALLS; ++i)
	{
		const Wall& w = s_walls[i];
		Rect r = wallRect(w);
		if (!inView(r.left - 300.0f, r.top, r.right + 300.0f, r.bottom, 0.0f))
			continue;
		const FeSlice* slices = w.small ? feSmallWall : feBigWall;
		int sliceCount = w.small ? (int)(sizeof(feSmallWall) / sizeof(feSmallWall[0]))
		                         : (int)(sizeof(feBigWall) / sizeof(feBigWall[0]));
		const float width = w.small ? (float)FE_SMALL_WALL_W : (float)FE_BIG_WALL_W;
		const float height = w.small ? (float)FE_SMALL_WALL_H : (float)FE_BIG_WALL_H;
		const bool flip = w.dir < 0;
		for (int s = 0; s < sliceCount; ++s)
		{
			const FeRect& fr = feRects[slices[s].rect];
			for (int k = 0; k < slices[s].repeat; ++k)
			{
				float off = (float)(slices[s].srcX + k * fr.w);
				float left = flip ? w.x + width * 0.5f - off - fr.w : w.x - width * 0.5f + off;
				float cx = left + fr.w * 0.5f;
				if (cx + fr.w < cameraLeft() || cx - fr.w > cameraRight())
					continue;
				drawRect(slices[s].rect, cx, w.y, ox, oy, flip);
			}
		}
		if (w.spikes && !w.small)
			drawRect(FE_RECT_WALL_SPIKES, w.x + w.dir * 216.0f, w.y, ox, oy, flip);
		(void)height;
		if (w.small)
		{
			drawLoop(FE_BIG_LIGHT, gameview::fireBgTicks, w.x + w.dir * 198.0f, w.y, ox, oy, flip);
		}
		else
		{
			drawLoop(FE_BIG_LIGHT, gameview::fireBgTicks, w.x + w.dir * 202.0f, w.y, ox, oy, flip);
			drawLoop(FE_SMALL_LIGHT, gameview::fireBgTicks, w.x + (w.dir > 0 ? 204.5f : -204.0f), w.y - 40.0f, ox, oy, flip);
			drawLoop(FE_SMALL_LIGHT, gameview::fireBgTicks, w.x + (w.dir > 0 ? 203.5f : -205.0f), w.y + 40.0f, ox, oy, flip);
			if (w.springs)
			{
				const float ys[] = { -47.5f, -16.5f, 16.5f, 47.5f };
				for (float dy : ys)
					drawLoop(FE_SPRING, s_tick, w.x - w.dir * 288.0f, w.y + dy, ox, oy, !flip);
			}
		}
	}
}

} // namespace fireEntity
