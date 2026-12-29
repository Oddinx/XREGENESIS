/* Private to the Fire Stage gimmick modules (fire_entities.cpp, fire_walls.cpp,
 * fire_gimmicks.cpp, fire_lava.cpp): shared constants, state and helpers.
 */
#pragma once

#include <citro2d.h>
#include <stddef.h>

#include "boss_door.h"
#include "collision_rect.h"
#include "fire_entities.h"
#include "fire_entities_data.h"
#include "player.h"

namespace fireEntity {

constexpr int BLOCK_COUNT = (int)(sizeof(feBlocks) / sizeof(feBlocks[0]));
constexpr int WALL_COUNT = (int)(sizeof(feWalls) / sizeof(feWalls[0]));
constexpr int SMALL_WALL_COUNT = (int)(sizeof(feSmallWalls) / sizeof(feSmallWalls[0]));
constexpr int ALL_WALLS = WALL_COUNT + SMALL_WALL_COUNT;
constexpr int BOX_COUNT = (int)(sizeof(feBoxes) / sizeof(feBoxes[0]));
constexpr int PLATFORM_COUNT = (int)(sizeof(fePlatforms) / sizeof(fePlatforms[0]));
constexpr int DOOR_COUNT = (int)(sizeof(feDoors) / sizeof(feDoors[0]));
constexpr int PICKUP_COUNT = (int)(sizeof(fePickups) / sizeof(fePickups[0]));
constexpr int WALL_LIGHT_COUNT = (int)(sizeof(feWallLights) / sizeof(feWallLights[0]));
constexpr int SPIKE_COUNT = (int)(sizeof(feSpikes) / sizeof(feSpikes[0]));
constexpr int MAX_BAR_SOLIDS = 8;
constexpr int MAX_SOLIDS = BLOCK_COUNT + ALL_WALLS + BOX_COUNT + PLATFORM_COUNT + DOOR_COUNT + MAX_BAR_SOLIDS;

constexpr int BLOCK_VISIBLE_TICKS = 180;   // Timer 3.0 s.
constexpr int BLOCK_WARNING_TICKS = 30;    // Timer2 0.5 s.
constexpr float BLOCK_WALL_MARGIN = 8.0f;

constexpr float BIG_SPEED = 60.0f;
constexpr float SMALL_SPEED = 80.0f;
constexpr int WALL_RETURN_TICKS = 120;
constexpr float WALL_HALF_W = 216.0f;
constexpr int WALL_DAMAGE = 8;

constexpr int BOX_HP = 8;
constexpr int BOX_SECOND_BLAST_TICKS = 12;
constexpr float BOX_GRAVITY = 800.0f;
constexpr float BOX_MAX_FALL = 300.0f;

constexpr float DOOR_TRIGGER_X = 22.0f;
constexpr float DOOR_HALF_W = 7.75f;
constexpr float DOOR_HALF_H = 24.0f;
constexpr int DOOR_CLOSE_SOUND_TYPE = 1;

constexpr int LARGE_ENERGY_HEAL = 8;
constexpr float PICKUP_HALF = 8.0f;

struct Anim
{
	int id;
	int frame;
	int ticks;
};

struct Block
{
	Anim anim;
	bool out;
	bool solid;
	bool waiting;
	int type;
	int timer;   // -1 when stopped
	int timer2;  // -1 when stopped
};

enum WallState { WALL_IDLE, WALL_MOVING, WALL_WAITING, WALL_RETURNING, WALL_DONE };

struct Wall
{
	float x, y, vx;
	int dir;
	int state;
	int timer;
	bool small;
	bool springs;
	bool spikes;
	float startX;
	float startY;
};

struct Box
{
	bool alive;
	int hp;
	int flash;
	int dying;
	float x, y, vy;
};

struct Door
{
	bool open;
	bool passed;
	Anim anim;
};

struct Solid
{
	float left, top, right, bottom;
};

using collision::Rect;
using collision::overlap;
using collision::playerRect;

extern bool s_loaded;
extern Block s_blocks[BLOCK_COUNT];
extern Wall s_walls[ALL_WALLS];
extern Box s_boxes[BOX_COUNT];
extern Box s_platforms[PLATFORM_COUNT];
extern Door s_doors[DOOR_COUNT];
extern bool s_pickupTaken[PICKUP_COUNT];
extern float s_pickupY[PICKUP_COUNT];
extern BossDoorCrossing s_doorCrossing;
extern unsigned s_tick;
extern float s_focusX, s_focusY;

// Animation and drawing helpers (fire_entities.cpp).
C2D_Image image(int rect);
const FeStep& stepOf(const Anim& anim);
void play(Anim& anim, int id);
bool animDone(const Anim& anim);
void advance(Anim& anim);
int loopFrame(int id, unsigned tick);
bool inView(float left, float top, float right, float bottom, float margin);
void drawRect(int rect, float cx, float cy, float ox, float oy, bool flip,
              const C2D_ImageTint* tint = nullptr);
void drawStep(const Anim& anim, float x, float y, float ox, float oy,
              const C2D_ImageTint* tint = nullptr, bool flip = false);
void drawLoop(int id, unsigned tick, float x, float y, float ox, float oy, bool flip = false,
              const C2D_ImageTint* tint = nullptr);

inline Rect boxRect(float x, float y) { return { x - 24.0f, y - 24.0f, x + 24.0f, y + 22.0f }; }
inline Rect platformRect(float x, float y) { return { x - 16.0f, y - 7.0f, x + 15.0f, y + 7.0f }; }
inline Rect blockRect(float x, float y) { return { x - 15.0f, y - 11.0f, x + 15.0f, y + 15.0f }; }
inline Rect doorRect(int i)
{
	return { feDoors[i].x - DOOR_HALF_W, feDoors[i].y - DOOR_HALF_H,
	         feDoors[i].x + DOOR_HALF_W, feDoors[i].y + DOOR_HALF_H };
}

// Blocks, boxes, platforms, doors, pickups (fire_gimmicks.cpp).
bool doorSolid(int i);
void spawnFeDebris(float x, float y, const FeDebrisPart* parts, size_t count);
template <size_t N>
inline void spawnFeDebris(float x, float y, const FeDebrisPart (&parts)[N])
{
	spawnFeDebris(x, y, parts, N);
}
void blowUp(Box& box, float x, float y, bool big);
void updatePlatforms();
void updateBlocks(const Player& player);
void updateBoxes(float dt);
void updateDoors(const Player& player);
void updatePickups(Player* player);
void spawnCollectibles();
void drawGimmicksBack(float ox, float oy);
void drawGimmicksFront(const C2D_Image* images, float ox, float oy);
void drawDoors(float ox, float oy);

// Moving walls (fire_walls.cpp).
Rect wallRect(const Wall& w);
Rect spikeRect(const Wall& w);
bool wallNear(const Rect& r);
void updateWalls(Player* player, float dt);
void resetWalls();
void drawWalls(float ox, float oy);

} // namespace fireEntity
