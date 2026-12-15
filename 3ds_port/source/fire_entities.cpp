/* Fire Stage gimmick system: texture, shared state, the solid list and the public API.
 * The gimmicks themselves live in fire_walls.cpp, fire_gimmicks.cpp and fire_lava.cpp; the
 * Fire enemies live in fire_enemies.cpp.
 */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "audio.h"
#include "camera.h"
#include "collectibles.h"
#include "fire_enemies.h"
#include "fire_entity_internal.h"
#include "gameplay_anims.h"
#include "stage.h"
#include "tex_loader.h"
#include "enemy_catalog.h"
#include "upgrade_pod.h"
#include "vfx.h"
#include "weapons.h"

namespace fireEntity {

void resetWalls();

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[FE_RECT_COUNT];
bool s_loaded;

Block s_blocks[BLOCK_COUNT];
Wall s_walls[ALL_WALLS];
Box s_boxes[BOX_COUNT];
Box s_platforms[PLATFORM_COUNT];
Door s_doors[DOOR_COUNT];
bool s_pickupTaken[PICKUP_COUNT];
BossDoorCrossing s_doorCrossing;
unsigned s_tick;
float s_focusX, s_focusY;

C2D_Image image(int rect)
{
	return { &s_texture, &s_subtextures[rect] };
}

const FeStep& stepOf(const Anim& anim)
{
	return feSteps[feAnims[anim.id].start + anim.frame];
}

void play(Anim& anim, int id)
{
	anim = { id, 0, 0 };
}

bool animDone(const Anim& anim)
{
	return !feAnims[anim.id].loop && anim.frame + 1 >= feAnims[anim.id].count;
}

void advance(Anim& anim)
{
	const FeAnim& clip = feAnims[anim.id];
	if (++anim.ticks < stepOf(anim).ticks)
		return;
	anim.ticks = 0;
	if (anim.frame + 1 < clip.count)
		++anim.frame;
	else if (clip.loop)
		anim.frame = 0;
}

// The frame a looping clip shows at the given global tick.
int loopFrame(int id, unsigned tick)
{
	const FeAnim& clip = feAnims[id];
	unsigned total = 0;
	for (int i = 0; i < clip.count; ++i)
		total += (unsigned)feSteps[clip.start + i].ticks;
	if (!total)
		return 0;
	unsigned t = tick % total;
	for (int i = 0; i < clip.count; ++i)
	{
		unsigned ticks = (unsigned)feSteps[clip.start + i].ticks;
		if (t < ticks)
			return i;
		t -= ticks;
	}
	return 0;
}

bool inView(float left, float top, float right, float bottom, float margin)
{
	return right >= cameraLeft() - margin && left <= cameraRight() + margin &&
	       bottom >= cameraTop() - margin && top <= cameraBottom() + margin;
}

void drawRect(int rect, float cx, float cy, float ox, float oy, bool flip,
              const C2D_ImageTint* tint)
{
	if (rect < 0)
		return;
	C2D_Image img = image(rect);
	float w = (float)img.subtex->width;
	float h = (float)img.subtex->height;
	float left = roundf(cx + ox) - w * 0.5f;
	float top = roundf(cy + oy) - h * 0.5f;
	// Citro2D mirrors UVs in-place when scaleX is negative without shifting X.
	C2D_DrawImageAt(img, left, top, 0.0f, tint, flip ? -1.0f : 1.0f, 1.0f);
}

void drawStep(const Anim& anim, float x, float y, float ox, float oy,
              const C2D_ImageTint* tint, bool flip)
{
	const FeStep& step = stepOf(anim);
	drawRect(step.rect, x + step.centerX2 * 0.5f * (flip ? -1.0f : 1.0f), y + step.centerY2 * 0.5f,
	         ox, oy, flip, tint);
}

void drawLoop(int id, unsigned tick, float x, float y, float ox, float oy, bool flip,
              const C2D_ImageTint* tint)
{
	const FeStep& step = feSteps[feAnims[id].start + loopFrame(id, tick)];
	drawRect(step.rect, x + step.centerX2 * 0.5f * (flip ? -1.0f : 1.0f), y + step.centerY2 * 0.5f,
	         ox, oy, flip, tint);
}

} // namespace fireEntity

using namespace fireEntity;

namespace {

constexpr int SOLID_CAPACITY = MAX_SOLIDS + UPGRADE_POD_SOLID_COUNT;
Solid s_solids[SOLID_CAPACITY];
int s_solidCount;

void rebuildSolids()
{
	s_solidCount = 0;
	const float range = 700.0f;
	auto add = [](const Rect& r)
	{
		if (r.right < s_focusX - 700.0f || r.left > s_focusX + 700.0f ||
		    r.bottom < s_focusY - 700.0f || r.top > s_focusY + 700.0f)
			return;
		if (s_solidCount < SOLID_CAPACITY)
			s_solids[s_solidCount++] = { r.left, r.top, r.right, r.bottom };
	};
	(void)range;
	Rect podSolids[UPGRADE_POD_SOLID_COUNT];
	if (upgradePodSolids(podSolids))
		for (const Rect& rect : podSolids)
			add(rect);
	for (int i = 0; i < BLOCK_COUNT; ++i)
		if (s_blocks[i].solid)
			add(blockRect(feBlocks[i].x, feBlocks[i].y));
	for (int i = 0; i < ALL_WALLS; ++i)
		add(wallRect(s_walls[i]));
	for (int i = 0; i < BOX_COUNT; ++i)
		if (s_boxes[i].alive)
			add(boxRect(s_boxes[i].x, s_boxes[i].y));
	for (int i = 0; i < PLATFORM_COUNT; ++i)
		if (s_platforms[i].alive)
			add(platformRect(fePlatforms[i].x, fePlatforms[i].y));
	for (int i = 0; i < DOOR_COUNT; ++i)
		if (doorSolid(i))
			add(doorRect(i));
	FeBarSolid bars[MAX_BAR_SOLIDS];
	int barCount = feEnemiesBarSolids(bars, MAX_BAR_SOLIDS);
	for (int i = 0; i < barCount; ++i)
		add({ bars[i].left, bars[i].top, bars[i].right, bars[i].bottom });
}

bool columnSpan(const Solid& s, int x, int& top, int& end)
{
	int left = (int)ceilf(s.left - 0.5f);
	int right = (int)ceilf(s.right - 0.5f);
	if (x < left || x >= right)
		return false;
	top = (int)ceilf(s.top);
	end = (int)ceilf(s.bottom);
	return true;
}

// The row where an item standing at the row y comes to rest on the rectangle, or best.
int itemFloorOf(const Rect& r, int x, int y, int best)
{
	const Solid solid = { r.left, r.top, r.right, r.bottom };
	int top, end;
	if (!columnSpan(solid, x, top, end) || y >= end)
		return best;
	const int floor = top > y ? top : y;
	return floor < best ? floor : best;
}

} // namespace

/* The surfaces a Chip or a Heart Tank rests on.  chip.tscn has collision_mask 321 (World,
 * Objects and Free Objects) and heart.tscn 257 (World and Free Objects), so an item lands on
 * the tiles, on the doors and the moving walls (layer 1), on the destroyable platforms and on
 * the Bar Waying (layer 9), but it falls through the destroyable boxes (layer 19) and through
 * the disappearing blocks (layer 27).  Unlike feColumnFloor this walks the whole tables: an
 * item must land on its platform even while X is far away from it. */
int feItemColumnFloor(int x, int y)
{
	int best = stageColumnFloor(x, y);
	for (int i = 0; i < DOOR_COUNT; ++i)
		if (doorSolid(i))
			best = itemFloorOf(doorRect(i), x, y, best);
	for (int i = 0; i < ALL_WALLS; ++i)
		best = itemFloorOf(wallRect(s_walls[i]), x, y, best);
	for (int i = 0; i < PLATFORM_COUNT; ++i)
		if (s_platforms[i].alive)
			best = itemFloorOf(platformRect(fePlatforms[i].x, fePlatforms[i].y), x, y, best);
	FeBarSolid bars[MAX_BAR_SOLIDS];
	const int barCount = feEnemiesBarSolids(bars, MAX_BAR_SOLIDS);
	for (int i = 0; i < barCount; ++i)
		best = itemFloorOf({ bars[i].left, bars[i].top, bars[i].right, bars[i].bottom }, x, y, best);
	return best;
}

/* True while a destroyable box still hides the pickup circle.  The box (z_index 4) draws over
 * the item (z_index 3) and X is solid against it, so he must not take the item through its
 * wall either. */
bool feItemCovered(float left, float top, float right, float bottom)
{
	const Rect pickup = { left, top, right, bottom };
	for (int i = 0; i < BOX_COUNT; ++i)
		if (s_boxes[i].alive && overlap(pickup, boxRect(s_boxes[i].x, s_boxes[i].y)))
			return true;
	return false;
}

namespace {

void initEntities()
{
	memset(s_blocks, 0, sizeof(s_blocks));
	for (int i = 0; i < BLOCK_COUNT; ++i)
	{
		Block& b = s_blocks[i];
		b.type = feBlocks[i].a;
		b.timer = b.timer2 = -1;
		if (b.type == 1)
		{
			play(b.anim, FE_BLOCK_APPEAR);
			b.out = b.solid = true;
			b.timer = BLOCK_VISIBLE_TICKS;
		}
		else
		{
			play(b.anim, FE_BLOCK_DISAPPEAR);
			b.anim.frame = feAnims[FE_BLOCK_DISAPPEAR].count - 1;
		}
	}
	memset(s_walls, 0, sizeof(s_walls));
	for (int i = 0; i < ALL_WALLS; ++i)
	{
		Wall& w = s_walls[i];
		w.small = i >= WALL_COUNT;
		const FePlacement& p = w.small ? feSmallWalls[i - WALL_COUNT] : feWalls[i];
		w.x = w.startX = p.x;
		w.y = w.startY = p.y;
		w.dir = p.a < 0 ? -1 : 1;
		w.springs = !w.small && (p.b & 1);
		w.spikes = w.small || (p.b & 2);
		w.state = WALL_IDLE;
	}
	for (int i = 0; i < BOX_COUNT; ++i)
		s_boxes[i] = { true, BOX_HP, 0, 0, feBoxes[i].x, feBoxes[i].y, 0.0f };
	for (int i = 0; i < PLATFORM_COUNT; ++i)
		s_platforms[i] = { true, PLATFORM_HP, 0, 0, fePlatforms[i].x, fePlatforms[i].y, 0.0f };
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		s_doors[i] = { false, false, {} };
		play(s_doors[i].anim, FE_DOOR_IDLE);
	}
	s_doorCrossing = {};
	feEnemiesReset();
}

}

bool feLoadAtlas(TextureMemory memory)
{
	if (!texLoad("romfs:/fire_entities.t3x", s_texture, memory))
		return false;
	for (int i = 0; i < FE_RECT_COUNT; ++i)
	{
		const FeRect& r = feRects[i];
		s_subtextures[i] = { (u16)r.w, (u16)r.h,
		                     r.x / (float)FE_ATLAS_SIZE, 1.0f - r.y / (float)FE_ATLAS_SIZE,
		                     (r.x + r.w) / (float)FE_ATLAS_SIZE,
		                     1.0f - (r.y + r.h) / (float)FE_ATLAS_SIZE };
	}
	return true;
}

bool feLoad()
{
	feExit();
	if (!feLoadAtlas(TextureMemory::Vram))
		return false;
	memset(s_pickupTaken, 0, sizeof(s_pickupTaken));
	s_loaded = true;
	feReset();
	return true;
}

void feExit()
{
	audioSetLoop(SFX_FIRE_LOOP, false);
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
	s_loaded = false;
	s_solidCount = 0;
	collectiblesSetStage(nullptr);
}

C2D_Image feImage(int rect)
{
	return image(rect);
}

void feReset()
{
	audioSetLoop(SFX_FIRE_LOOP, false);
	initEntities();
	static const CollectibleStage stage = { feItemColumnFloor, feItemCovered };
	collectiblesSetStage(&stage);
	spawnCollectibles();
	s_tick = 0;
	resetWalls();
	s_focusX = s_focusY = 0.0f;
	s_solidCount = 0;
	if (s_loaded)
	{
		s_focusX = (cameraLeft() + cameraRight()) * 0.5f;
		s_focusY = (cameraTop() + cameraBottom()) * 0.5f;
		rebuildSolids();
	}
}

void feRefreshSolids()
{
	if (s_loaded)
		rebuildSolids();
}

void feUpdate(Player* player, float dt, int activeCheckpoint, bool worldFrozen)
{
	if (!s_loaded || worldFrozen)
		return;
	++s_tick;
	s_focusX = player->x;
	s_focusY = player->y;
	updateBlocks(*player);
	updateWalls(player, dt);
	updateBoxes(dt);
	updateDoors(*player);
	updatePickups(player);
	collectiblesUpdate(player);
	rebuildSolids();
	feEnemiesUpdate(*player, dt, activeCheckpoint, s_focusX, s_focusY);
	// Push X out if a dropping Bar Waying overlapped him, then refresh solids for playerUpdate.
	const float half = PLAYER_HITBOX_WIDTH * 0.5f;
	Rect pr = playerRect(*player);
	FeBarSolid bars[MAX_BAR_SOLIDS];
	int barCount = feEnemiesBarSolids(bars, MAX_BAR_SOLIDS);
	for (int i = 0; i < barCount; ++i)
	{
		const FeBarSolid& bar = bars[i];
		Rect br = { bar.left, bar.top, bar.right, bar.bottom };
		if (!overlap(pr, br))
			continue;
		player->x = player->x < bar.x ? br.left - half : br.right + half;
		pr = playerRect(*player);
		Rect inner = { pr.left + 0.5f, pr.top + 0.5f, pr.right - 0.5f, pr.bottom - 0.5f };
		bool squeezed = stageBoxSolid(inner.left, inner.top, inner.right, inner.bottom) != 0;
		if (!squeezed)
		{
			for (int j = 0; j < ALL_WALLS; ++j)
				if (overlap(inner, wallRect(s_walls[j]))) { squeezed = true; break; }
		}
		if (squeezed)
			playerKill(player, bar.x);
	}
	rebuildSolids();
}

void feDamagePlayer(Player* player)
{
	if (!s_loaded || player->hp <= 0)
		return;
	Rect pr = playerRect(*player);
	for (int i = 0; i < ALL_WALLS; ++i)
	{
		const Wall& w = s_walls[i];
		if (w.spikes && overlap(pr, spikeRect(w)))
			playerDamage(player, WALL_DAMAGE, w.x);
	}
	feEnemiesDamagePlayer(player);
}

bool feInstantDeath(float left, float right, float top, float feet)
{
	if (!s_loaded)
		return false;
	for (int i = 0; i < SPIKE_COUNT; ++i)
	{
		const FeRectF& r = feSpikes[i];
		if (left < r.right && right > r.left && top < r.bottom && feet > r.top)
			return true;
	}
	return false;
}

bool feDoorActive(int* direction, bool* walking)
{
	return s_loaded && s_doorCrossing.active(direction, walking);
}

void feConstrainDoors(Player& player)
{
	if (!s_loaded)
		return;
	for (int i = 0; i < DOOR_COUNT; ++i)
		if (doorSolid(i))
			bossDoorConstrain(player, feDoors[i].x, doorRect(i));
}

bool feColumnSolid(int x, int y0, int y1)
{
	if (y0 >= y1)
		return false;
	for (int i = 0; i < s_solidCount; ++i)
	{
		int top, end;
		if (columnSpan(s_solids[i], x, top, end) && y0 < end && y1 > top)
			return true;
	}
	return false;
}

int feColumnFloor(int x, int y, int best)
{
	for (int i = 0; i < s_solidCount; ++i)
	{
		int top, end;
		if (columnSpan(s_solids[i], x, top, end) && y < end)
		{
			int floor = top > y ? top : y;
			if (floor < best)
				best = floor;
		}
	}
	return best;
}

int feColumnCeiling(int x, int y0, int y1, int best)
{
	for (int i = 0; i < s_solidCount; ++i)
	{
		int top, end;
		if (columnSpan(s_solids[i], x, top, end) && y0 < end && y1 >= top && y0 <= y1)
		{
			int ceiling = end - 1 < y1 ? end - 1 : y1;
			if (best == STAGE_NO_ROW || ceiling > best)
				best = ceiling;
		}
	}
	return best;
}

bool feBoxSolid(float x0, float y0, float x1, float y1)
{
	for (int i = 0; i < s_solidCount; ++i)
	{
		const Solid& s = s_solids[i];
		if (x0 < s.right && x1 > s.left && y0 < s.bottom && y1 > s.top)
			return true;
	}
	return false;
}

void feTraceBuster(BusterSweep& sweep)
{
	if (!s_loaded)
		return;
	float lo = fminf(sweep.fromX, sweep.toX) - sweep.halfW - 64.0f;
	float hi = fmaxf(sweep.fromX, sweep.toX) + sweep.halfW + 64.0f;
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		float x = s_boxes[i].x;
		if (!s_boxes[i].alive || x < lo - 24.0f || x > hi + 24.0f)
			continue;
		float y = s_boxes[i].y;
		sweep.test(x - 23.0f, y - 26.0f, x + 23.0f, y + 23.0f, BUSTER_FIRE_ENTITY, i, false);
	}
	for (int i = 0; i < PLATFORM_COUNT; ++i)
	{
		if (!s_platforms[i].alive)
			continue;
		Rect r = platformRect(fePlatforms[i].x, fePlatforms[i].y);
		sweep.test(r.left, r.top, r.right, r.bottom, BUSTER_FIRE_ENTITY, BOX_COUNT + i, false);
	}
}

int feBusterHp(int index)
{
	if (index < BOX_COUNT)
		return s_boxes[index].hp;
	if (index < BOX_COUNT + PLATFORM_COUNT)
		return s_platforms[index - BOX_COUNT].hp;
	return 0;
}

void feApplyBuster(int index, int damage, WeaponId weapon)
{
	/* Boxes and platforms take the damage of the shot whatever weapon fired it. */
	(void)weapon;
	if (index >= BOX_COUNT + PLATFORM_COUNT)
		return;
	bool platform = index >= BOX_COUNT;
	Box& box = platform ? s_platforms[index - BOX_COUNT] : s_boxes[index];
	if (!box.alive)
		return;
	if (damage < box.hp)
	{
		box.hp -= damage;
		box.flash = 6;
		audioPlaySfx(SFX_ENEMY_HIT);
		return;
	}
	box.hp = 0;
	blowUp(box, box.x, box.y, !platform);
	rebuildSolids();
}

/* z_index 0 to 2: the wall lights, the disappearing blocks and the destroyable platforms, all
 * behind the Chips and the Heart Tank (z_index 3), so game_draw.cpp draws the collectibles
 * between this call and feDraw. */
void feDrawBack(float ox, float oy)
{
	if (!s_loaded)
		return;
	drawGimmicksBack(ox, oy);
}

/* z_index 4 and up: the destroyable boxes, the pickups and the enemies, in front of the Chips
 * and the Heart Tank. */
void feDraw(const C2D_Image* images, float ox, float oy)
{
	if (!s_loaded)
		return;
	drawGimmicksFront(images, ox, oy);
	feEnemiesDraw(images, ox, oy, s_tick);
}

void feDrawDoors(float ox, float oy)
{
	if (!s_loaded)
		return;
	drawDoors(ox, oy);
	drawWalls(ox, oy);
}

// Flame Hoganmer flameParticles: FlameHoganmer z_index 4 + child z_index 7 = 11 (above Front z=9).
void feDrawFlames(float ox, float oy)
{
	if (!s_loaded)
		return;
	feEnemiesDrawFlames(ox, oy);
}

// Additive SpikeLights (43 SmallLight nodes: color 1.0/0.285/0.223, scale 0.5 -> r=16) and WallLights.
void feDrawLights(float ox, float oy, C2D_Image radialLight)
{
	if (!s_loaded)
		return;
	auto drawGlow = [&](float wx, float wy, float radius, u32 color)
	{
		if (!inView(wx - radius, wy - radius, wx + radius, wy + radius, 0.0f))
			return;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, color, 1.0f);
		float s = 2.0f * radius / radialLight.subtex->width;
		C2D_DrawImageAt(radialLight, wx + ox - radius, wy + oy - radius, 0.0f, &tint, s, s);
	};
	constexpr int SPIKE_LIGHT_COUNT = (int)(sizeof(feSpikeLights) / sizeof(feSpikeLights[0]));
	for (int i = 0; i < SPIKE_LIGHT_COUNT; ++i)
	{
		float x = feSpikeLights[i].x, y = feSpikeLights[i].y;
		drawGlow(x, y, 16.0f, C2D_Color32(255, 73, 57, 55));
	}
	constexpr int WALL_LIGHT_COUNT = (int)(sizeof(feWallLights) / sizeof(feWallLights[0]));
	for (int i = 0; i < WALL_LIGHT_COUNT; ++i)
	{
		float x = feWallLights[i].x, y = feWallLights[i].y;
		drawGlow(x, y, 28.0f, C2D_Color32(255, 195, 180, 75));
	}
}
