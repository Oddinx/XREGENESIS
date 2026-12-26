#pragma once

#include "collision_rect.h"
#include "enemy_common.h"
#include "props.h"

namespace sigma2 { namespace gimmicks {

struct Point { float x, y; };
struct Ray { Point origin, delta; };
struct ArtRect { int x, y, w, h; };
struct AnimStep { int rect, ticks, offsetX2, offsetY2; };
struct AnimDef { int start, count, loop; };
struct DebrisPart { int rect, offsetX, offsetY, direction; };
struct MovingLight { Point offset, radius; float rgb[3]; unsigned mask; };
struct Conveyor { Point pos; collision::Rect area; int direction; };
struct FloorSpawn { Point pos, artOffset; collision::Rect solid, area; };
struct LavaSpawn { Point pos; float scaleX; int width; };
struct ElevatorSpawn
{
	Point pos;
	collision::Rect solid, trigger;
	Point artOffset;
	Ray stopRay;
	float speed;
	int motorLoopTicks, smokeTicks;
	float cameraOffset;
	MovingLight backLight;
};

#include "sigma2_gimmicks_data.h"

constexpr int SMALL_BOX_COUNT = sizeof(boxSpawns) / sizeof(*boxSpawns);
constexpr int LARGE_BOX_COUNT = sizeof(largeBoxSpawns) / sizeof(*largeBoxSpawns);
constexpr int BOX_COUNT = SMALL_BOX_COUNT + LARGE_BOX_COUNT;
constexpr int WALL_COUNT = sizeof(wallSpawns) / sizeof(*wallSpawns);
constexpr int FLOOR_COUNT = sizeof(floorSpawns) / sizeof(*floorSpawns);
constexpr int ELEVATOR_COUNT = sizeof(elevatorSpawns) / sizeof(*elevatorSpawns);
constexpr int LAVA_COUNT = sizeof(lavaSpawns) / sizeof(*lavaSpawns);
constexpr int MAX_LAVA_SPARKS = 16;

struct Box
{
	Point pos;
	float speed;
	int hp, flash, fuse;
	bool gone, settled;
};

struct Elevator
{
	float y;
	int motorTimer, smokeTimer;
	bool moving, complete, motorLooping;
	SpriteAnim anim;
};

struct LavaEmitter
{
	float energy;
	int glowTimer, sparkTimer;
	bool glowHigh;
};

struct LavaSpark
{
	float x, y, vx, vy, targetVx;
	int upTicks, lifeTicks;
	SpriteAnim anim;
	bool active;
};

extern Box boxes[BOX_COUNT];
extern int wallHp[WALL_COUNT];
extern bool brokenFloors[FLOOR_COUNT];
extern Elevator elevators[ELEVATOR_COUNT];
extern LavaEmitter lavaEmitters[LAVA_COUNT];
extern LavaSpark lavaSparks[MAX_LAVA_SPARKS];

bool loaded();
void unbindCollision();
void resetArt();
void stepArt();

} } // namespace sigma2::gimmicks
