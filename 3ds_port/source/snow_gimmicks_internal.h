#pragma once

#include "collision_rect.h"
#include "enemy_common.h"
#include "game_state.h"
#include "player.h"

namespace snow { namespace gimmicks {

struct Point { float x, y; };
struct AtlasRect { int x, y, w, h; };
struct AnimClip { int start, count; bool loop; };
struct AnimStep { int rect, ticks, centerX2, centerY2; };
enum SpawnType { SPAWN_ICE, SPAWN_SPIKE, SPAWN_PILLAR, SPAWN_PLATFORM };
struct Spawn { int id; SpawnType type; float x, y; };

constexpr int MAX_ICE = 16;      // 15 authored spawns plus the heart ice
constexpr int MAX_SPIKES = 17;
constexpr int MAX_PILLARS = 4;
constexpr int MAX_PLATFORMS = 7;
constexpr int NO_SPAWN = -1;

// Buster target indices: spikes, then pillars, then platforms, then the box.
constexpr int SPIKE_FIRST = 0;
constexpr int PILLAR_FIRST = SPIKE_FIRST + MAX_SPIKES;
constexpr int PLATFORM_FIRST = PILLAR_FIRST + MAX_PILLARS;
constexpr int BOX_TARGET = PLATFORM_FIRST + MAX_PLATFORMS;

// Solid slots handed to worldBindStageSolids.
constexpr int ICE_SOLID = 0;
constexpr int PLATFORM_SOLID = ICE_SOLID + MAX_ICE;       // two shapes each
constexpr int PILLAR_SOLID = PLATFORM_SOLID + MAX_PLATFORMS * 2;
constexpr int BOX_SOLID = PILLAR_SOLID + MAX_PILLARS;
constexpr int SOLID_COUNT = BOX_SOLID + 1;

constexpr int CONTACT_DAMAGE = 3; // damage.gd: max(contact damage, 3) on normal
constexpr int FLASH_TICKS = 4;
constexpr float DESPAWN_DIST = 600.0f;

struct Ice { bool active; int spawn; float x, y; SpriteAnim anim; int lastFrame; };
struct Spike { bool active; int spawn; float x, y, vy; bool falling; int hp, flash, spark; };
struct Pillar
{
	bool active, damaged;
	int spawn;
	float x, y;
	int hp, flash, dying, smokeA, smokeB;
	SpriteAnim light, cut;
};
struct Platform
{
	bool active, broken, falling, landed;
	int spawn;
	float x, y, vy;
	int hp, flash, fallTimer, smoke;
	SpriteAnim anim;
};
struct Box { bool active; float x, y; int hp, flash, explosion; SpriteAnim anim; float vy; };

struct State
{
	Ice ice[MAX_ICE];
	Spike spikes[MAX_SPIKES];
	Pillar pillars[MAX_PILLARS];
	Platform platforms[MAX_PLATFORMS];
	Box box;
	bool alive[100];
	bool heartIceSpawned;
	const Player* player;
	unsigned random;
	int ticks;
	collision::Rect solids[SOLID_COUNT];
};
extern State state;

float randomRange(float halfRange);
bool tooFar(float x, float y, const Player& player);
void release(int spawn);
void chipParticles(float x, float y, bool dark);

void stepIce(Ice& ice, const Player& player);
void stepSpike(Spike& spike, const Player& player);
void stepPillar(Pillar& pillar, const Player& player);
void stepPlatform(Platform& platform, const Player& player);
void stepBox(Box& box);
void breakIce(Ice& ice);
void breakSpike(Spike& spike);

void damageSpike(Spike& spike, int damage);
void damagePillar(Pillar& pillar, int damage);
void damagePlatform(Platform& platform, int damage, WeaponId weapon);
void damageBox(Box& box, int damage);

} } // namespace snow::gimmicks
