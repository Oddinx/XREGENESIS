#include "snow_gimmicks.h"

#include <math.h>
#include <string.h>

#include "audio.h"
#include "props.h"
#include "snow_gimmicks_data.h"
#include "tex_loader.h"
#include "weapons.h"

namespace snow { namespace gimmicks {

State state;

namespace {

constexpr float SPAWN_MIN_DIST = 450.0f, SPAWN_MAX_DIST = 460.0f;
constexpr float PLAYER_NODE_OFFSET_X = 19.0f; // Godot's player node sits 19 px left of the port's x.
constexpr int TRANSITION_TICKS = 60;
constexpr int PILLAR_FLICKER_TICKS = 2; // ice_pillar.tscn flickerTimer, 0.03 s.
constexpr float HEART_ICE_X = 4450.0f, HEART_ICE_Y = 100.0f;
constexpr int SPAWN_COUNT = sizeof(spawns) / sizeof(spawns[0]);
constexpr int SPRITE_COUNT = sizeof(spriteRects) / sizeof(spriteRects[0]);
constexpr int FIRST_PLATFORM_SPAWN = 7; // snow_level.gd spawns SpawnPoint7 itself on checkpoint 1.

constexpr collision::Rect ICE_BODY = { -24.0f, -12.0f, 24.0f, 11.0f };
constexpr collision::Rect PLATFORM_CAP = { -12.0f, 1.375f, 12.0f, 8.625f };
constexpr collision::Rect PLATFORM_BODY = { -8.0f, 9.0f, 8.0f, 55.0f };
constexpr collision::Rect PILLAR_BODY = { -13.0f, -62.0f, 14.0f, 0.0f };
constexpr collision::Rect BOX_BODY = { -24.0f, -24.0f, 24.0f, 22.0f };
constexpr collision::Rect SPIKE_HURT = { -4.0f, -15.0f, 2.0f, 11.0f };
constexpr collision::Rect PILLAR_HURT = { -10.0f, -63.0f, 10.0f, 0.0f };
constexpr collision::Rect PLATFORM_HURT = { -3.0f, 0.5f, 3.0f, 47.5f };
constexpr collision::Rect BOX_HURT = { -23.0f, -26.0f, 23.0f, 23.0f };
constexpr Point SPIKE_SPRITE = { 0.0f, 0.0f };
constexpr Point PILLAR_SPRITE = { 2.5f, -41.5f }, PILLAR_LIGHT_SPRITE = { 0.0f, -27.0f };
constexpr Point PLATFORM_SPRITE = { 0.0f, 27.0f };

C3D_Tex s_texture;
bool s_loaded;
Tex3DS_SubTexture s_subtextures[SPRITE_COUNT];

collision::Rect pixelBody(const collision::Rect& bounds, float x, float y)
{
	return { floorf(bounds.left + x), floorf(bounds.top + y), floorf(bounds.right + x),
	         floorf(bounds.bottom + y) };
}

collision::Rect translated(const collision::Rect& bounds, float x, float y)
{
	return { bounds.left + x, bounds.top + y, bounds.right + x, bounds.bottom + y };
}

template <typename T, int N>
int freeSlot(T (&pool)[N])
{
	for (int i = 0; i < N; ++i)
		if (!pool[i].active)
			return i;
	return -1;
}

bool spawnIce(int spawn, float x, float y)
{
	const int i = freeSlot(state.ice);
	if (i < 0)
		return false;
	state.ice[i] = { true, spawn, x, y, { ICE_BREAK, 0, 0 }, 0 };
	state.solids[ICE_SOLID + i] = pixelBody(ICE_BODY, x, y);
	return true;
}

bool spawnSpike(int spawn, float x, float y)
{
	const int i = freeSlot(state.spikes);
	if (i < 0)
		return false;
	state.spikes[i] = { true, spawn, x, y, 0.0f, false, 2, 0, 0 };
	return true;
}

bool spawnPillar(int spawn, float x, float y)
{
	const int i = freeSlot(state.pillars);
	if (i < 0)
		return false;
	state.pillars[i] = { true, false, spawn, x, y, 36, 0, 0, 0, 0, { PILLAR_LIGHT, 0, 0 }, {} };
	state.solids[PILLAR_SOLID + i] = pixelBody(PILLAR_BODY, x, y);
	return true;
}

bool spawnPlatform(int spawn, float x, float y)
{
	const int i = freeSlot(state.platforms);
	if (i < 0)
		return false;
	state.platforms[i] = { true, false, false, false, spawn, x, y, 0.0f, 14, 0, 0, 0, { PLATFORM, 0, 0 } };
	state.solids[PLATFORM_SOLID + i * 2] = pixelBody(PLATFORM_CAP, x, y);
	state.solids[PLATFORM_SOLID + i * 2 + 1] = pixelBody(PLATFORM_BODY, x, y);
	return true;
}

bool spawnGimmick(const Spawn& spawn)
{
	switch (spawn.type)
	{
		case SPAWN_ICE: return spawnIce(spawn.id, spawn.x, spawn.y);
		case SPAWN_SPIKE: return spawnSpike(spawn.id, spawn.x, spawn.y);
		case SPAWN_PILLAR: return spawnPillar(spawn.id, spawn.x, spawn.y);
		case SPAWN_PLATFORM: return spawnPlatform(spawn.id, spawn.x, spawn.y);
	}
	return false;
}

float distanceSquared(const Player& player, float x, float y)
{
	const float dx = player.x - PLAYER_NODE_OFFSET_X - x, dy = player.y - y;
	return dx * dx + dy * dy;
}

// level_base.gd _spawn_enemies(): the first free spawn point inside the 450..460 px ring.
void runSpawner(const Player& player)
{
	// TransitionScreen.transitioning lowers the inner radius to a fifth of its square.
	const float minDist = state.ticks < TRANSITION_TICKS ? SPAWN_MIN_DIST / sqrtf(5.0f) : SPAWN_MIN_DIST;
	for (const Spawn& spawn : spawns)
	{
		if (state.alive[spawn.id])
			continue;
		const float dist = distanceSquared(player, spawn.x, spawn.y);
		if (dist > minDist * minDist && dist < SPAWN_MAX_DIST * SPAWN_MAX_DIST)
		{
			if (spawnGimmick(spawn))
				state.alive[spawn.id] = true;
			return;
		}
	}
}

// snow_level.gd _spawnHeartIce().
void spawnHeartIce(const Player& player)
{
	const float x = player.x - PLAYER_NODE_OFFSET_X;
	if (!state.heartIceSpawned && x >= 4000.0f && x <= 4160.0f && player.y >= 5.0f)
	{
		spawnIce(NO_SPAWN, HEART_ICE_X, HEART_ICE_Y);
		state.heartIceSpawned = true;
	}
}

void spawnStartingPlatform()
{
	for (const Spawn& spawn : spawns)
		if (spawn.id == FIRST_PLATFORM_SPAWN && spawnGimmick(spawn))
			state.alive[spawn.id] = true;
}

void drawSprite(int rect, float x, float y, float ox, float oy, const C2D_ImageTint* tint)
{
	const C2D_Image sprite = image(rect);
	if (sprite.subtex && enemyNearView(x, y, 80.0f))
		C2D_DrawImageAt(sprite, roundf(x + ox - sprite.subtex->width * 0.5f),
		                roundf(y + oy - sprite.subtex->height * 0.5f), 0.0f, tint);
}

void drawAnim(const SpriteAnim& anim, float x, float y, float ox, float oy, const C2D_ImageTint* tint)
{
	const auto& frame = steps[clips[anim.id].start + anim.frame];
	drawSprite(frame.rect, x + frame.centerX2 * 0.5f, y + frame.centerY2 * 0.5f, ox, oy, tint);
}

void testHurt(BusterSweep& sweep, const collision::Rect& hurt, float x, float y, int slot)
{
	const auto box = translated(hurt, x, y);
	sweep.test(box.left, box.top, box.right, box.bottom, BUSTER_SNOW_GIMMICK, slot, false);
}

} // namespace

float randomRange(float halfRange)
{
	state.random = state.random * 1664525u + 1013904223u;
	return ((float)(state.random >> 16) / 65535.0f * 2.0f - 1.0f) * halfRange;
}

bool tooFar(float x, float y, const Player& player)
{
	return distanceSquared(player, x, y) > DESPAWN_DIST * DESPAWN_DIST;
}

void release(int spawn)
{
	if (spawn >= 0)
		state.alive[spawn] = false;
}

bool load()
{
	if (!texLoad("romfs:/snow_gimmicks.t3x", s_texture, TextureMemory::Ram))
		return false;
	s_loaded = true;
	for (int i = 0; i < SPRITE_COUNT; ++i)
	{
		const auto& r = spriteRects[i];
		s_subtextures[i] = { (u16)r.w, (u16)r.h, (float)r.x / s_texture.width,
		                     1.0f - (float)r.y / s_texture.height,
		                     (float)(r.x + r.w) / s_texture.width,
		                     1.0f - (float)(r.y + r.h) / s_texture.height };
	}
	return true;
}

void exit()
{
	if (!s_loaded)
		return;
	worldBindStageSolids(nullptr, 0);
	C3D_TexDelete(&s_texture);
	s_loaded = false;
}

void reset(int checkpoint)
{
	memset(&state, 0, sizeof(state));
	state.random = 0x51c0de11u;
	state.box = { true, largeBoxes[0].x, largeBoxes[0].y, 8, 0, 0, { BOX, 0, 0 } };
	state.solids[BOX_SOLID] = pixelBody(BOX_BODY, state.box.x, state.box.y);
	if (checkpoint == 1)
		spawnStartingPlatform();
	worldBindStageSolids(state.solids, SOLID_COUNT);
}

void update(const Player& player, int checkpoint)
{
	if (!s_loaded || player.hp <= 0)
		return;
	state.player = &player;
	++state.ticks;
	spawnHeartIce(player);
	if (checkpoint != 2)
		runSpawner(player);
	for (Ice& ice : state.ice)
		stepIce(ice, player);
	for (Spike& spike : state.spikes)
		stepSpike(spike, player);
	for (Pillar& pillar : state.pillars)
		stepPillar(pillar, player);
	for (Platform& platform : state.platforms)
		stepPlatform(platform, player);
	stepBox(state.box);
}

void damagePlayer(Player* player)
{
	for (const Spike& spike : state.spikes)
	{
		if (!spike.active)
			continue;
		const EnemyHurtBox box = { spike.x - 1.0f, spike.y - 2.0f, 3.0f, 13.0f };
		if (enemyOverlapsPlayer(box, *player))
			playerDamage(player, CONTACT_DAMAGE, spike.x);
	}
}

void trace(BusterSweep& sweep)
{
	if (!s_loaded)
		return;
	for (int i = 0; i < MAX_SPIKES; ++i)
		if (state.spikes[i].active && state.spikes[i].hp > 0)
			testHurt(sweep, SPIKE_HURT, state.spikes[i].x, state.spikes[i].y, SPIKE_FIRST + i);
	for (int i = 0; i < MAX_PILLARS; ++i)
		if (state.pillars[i].active && state.pillars[i].hp > 0)
			testHurt(sweep, PILLAR_HURT, state.pillars[i].x, state.pillars[i].y, PILLAR_FIRST + i);
	for (int i = 0; i < MAX_PLATFORMS; ++i)
		if (state.platforms[i].active && state.platforms[i].hp > 0)
			testHurt(sweep, PLATFORM_HURT, state.platforms[i].x, state.platforms[i].y, PLATFORM_FIRST + i);
	if (state.box.active && state.box.hp > 0)
		testHurt(sweep, BOX_HURT, state.box.x, state.box.y, BOX_TARGET);
}

int hp(int index)
{
	if (index >= BOX_TARGET)
		return state.box.hp;
	if (index >= PLATFORM_FIRST)
		return state.platforms[index - PLATFORM_FIRST].hp;
	if (index >= PILLAR_FIRST)
		return state.pillars[index - PILLAR_FIRST].hp;
	return state.spikes[index - SPIKE_FIRST].hp;
}

void hit(int index, int damage, WeaponId weapon)
{
	if (index >= BOX_TARGET)
		damageBox(state.box, damage);
	else if (index >= PLATFORM_FIRST)
		damagePlatform(state.platforms[index - PLATFORM_FIRST], damage, weapon);
	else if (index >= PILLAR_FIRST)
		damagePillar(state.pillars[index - PILLAR_FIRST], damage);
	else
		damageSpike(state.spikes[index - SPIKE_FIRST], damage);
}

void punch(float left, float top, float right, float bottom, uint32_t& hitMask, int damage)
{
	if (!s_loaded)
		return;
	auto touch = [&](const collision::Rect& hurt, float x, float y, int slot, int hp)
	{
		if (hp <= 0 || (hitMask >> slot & 1u))
			return false;
		const auto box = translated(hurt, x, y);
		if (right < box.left || left > box.right || bottom < box.top || top > box.bottom)
			return false;
		hitMask |= 1u << slot;
		return true;
	};
	for (int i = 0; i < MAX_SPIKES; ++i)
		if (state.spikes[i].active && touch(SPIKE_HURT, state.spikes[i].x, state.spikes[i].y, SPIKE_FIRST + i, state.spikes[i].hp))
			hit(SPIKE_FIRST + i, damage, WEAPON_BUSTER);
	for (int i = 0; i < MAX_PILLARS; ++i)
		if (state.pillars[i].active && touch(PILLAR_HURT, state.pillars[i].x, state.pillars[i].y, PILLAR_FIRST + i, state.pillars[i].hp))
			hit(PILLAR_FIRST + i, damage, WEAPON_BUSTER);
	for (int i = 0; i < MAX_PLATFORMS; ++i)
		if (state.platforms[i].active && touch(PLATFORM_HURT, state.platforms[i].x, state.platforms[i].y, PLATFORM_FIRST + i, state.platforms[i].hp))
			hit(PLATFORM_FIRST + i, damage, WEAPON_BUSTER);
	if (state.box.active && touch(BOX_HURT, state.box.x, state.box.y, BOX_TARGET, state.box.hp))
		hit(BOX_TARGET, damage, WEAPON_BUSTER);
}

C2D_Image image(int rect)
{
	return s_loaded && rect >= 0 ? C2D_Image{ &s_texture, &s_subtextures[rect] } : C2D_Image{};
}

void drawBack(float ox, float oy)
{
	if (!s_loaded)
		return;
	for (const Ice& ice : state.ice)
		if (ice.active)
			drawAnim(ice.anim, ice.x, ice.y, ox, oy, nullptr);
}

void draw(float ox, float oy)
{
	if (!s_loaded)
		return;
	C2D_ImageTint flash;
	C2D_PlainImageTint(&flash, C2D_Color32(120, 140, 255, 255), 0.6f);
	C2D_ImageTint dying;
	C2D_AlphaImageTint(&dying, 0.5f);
	for (const Pillar& pillar : state.pillars)
	{
		if (!pillar.active || (pillar.dying && (pillar.dying / PILLAR_FLICKER_TICKS) % 2))
			continue;
		const SpriteAnim body = pillar.cut.id == PILLAR_DAMAGED_SABER ? pillar.cut :
		                        SpriteAnim{ pillar.damaged ? PILLAR_DAMAGED : PILLAR, 0, 0 };
		drawAnim(body, pillar.x + PILLAR_SPRITE.x, pillar.y + PILLAR_SPRITE.y, ox, oy,
		         pillar.dying ? &dying : pillar.flash ? &flash : nullptr);
		if (!pillar.dying)
			drawAnim(pillar.light, pillar.x + PILLAR_LIGHT_SPRITE.x, pillar.y + PILLAR_LIGHT_SPRITE.y, ox, oy,
			         nullptr);
	}
	for (const Platform& platform : state.platforms)
		if (platform.active)
		{
			drawAnim(platform.anim, platform.x + PLATFORM_SPRITE.x, platform.y + PLATFORM_SPRITE.y, ox, oy,
			         platform.flash ? &flash : nullptr);
		}
	for (const Spike& spike : state.spikes)
		if (spike.active)
			drawSprite(SPIKE_RECT, spike.x + SPIKE_SPRITE.x, spike.y + SPIKE_SPRITE.y, ox, oy,
			           spike.flash ? &flash : nullptr);
	if (state.box.active)
	{
		SpriteAnim anim = state.box.anim;
		if (state.box.flash)
			anim.id = BOX_HIT;
		drawAnim(anim, state.box.x, state.box.y, ox, oy, nullptr);
	}
}

} } // namespace snow::gimmicks
