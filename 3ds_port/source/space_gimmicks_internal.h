#pragma once

#include "audio.h"
#include "enemy_common.h"
#include "props.h"

namespace space { namespace gimmicks {

struct Point { float x, y; };
struct ArtRect { int x, y, w, h; };
struct AnimStep { int rect, ticks, offsetX2, offsetY2; };
struct AnimDef { int start, count, loop; };
struct DebrisPart { int rect, offsetX, offsetY, direction; };
struct PropSpawn { Point pos; collision::Rect solid, area; };
struct Conveyor { Point pos; collision::Rect area; int direction; };
struct GlassSpawn { Point pos; collision::Rect damage, armor; };
struct ShockSpawn { Point pos; collision::Rect damage; float angle; };
struct SwingSpawn { Point pos; int anim, ticks; };
struct LampLight { Point pivot, offset, radius; float angle, rgb[3]; unsigned mask; int profile; };
struct ElevatorSpawn
{
	Point pos;
	collision::Rect solid, trigger;
	float stops[6];
	SfxId motorStarts[5];
	int lastStop, startStop;
	float speed, acceleration, deceleration;
	bool hint, lock;
	int idle, moving;
};

#include "space_gimmicks_data.h"

constexpr int LIFT_COUNT = sizeof(elevatorSpawns) / sizeof(*elevatorSpawns);
constexpr int BOX_COUNT = sizeof(boxSpawns) / sizeof(*boxSpawns);
constexpr int WALL_COUNT = sizeof(wallSpawns) / sizeof(*wallSpawns);
constexpr int FLOOR_COUNT = sizeof(floorSpawns) / sizeof(*floorSpawns);
constexpr int GLASS_COUNT = sizeof(glassSpawns) / sizeof(*glassSpawns);
constexpr int SWING_COUNT = sizeof(swingSpawns) / sizeof(*swingSpawns);
constexpr int SPIN_COUNT = sizeof(spinSpawns) / sizeof(*spinSpawns);

struct Elevator
{
	float y, startY;
	int stop, smoke, motorStart, lockTicks;
	bool moving, slowing, hintShown, touching;
	SpriteAnim anim, hint;
};
struct Box { float y, speed; int hp, flash, fuse; bool gone, settled; };
struct Swing { SpriteAnim anim; float angle; };

extern Elevator elevators[LIFT_COUNT];
extern Box boxes[BOX_COUNT];
extern int wallHp[WALL_COUNT];
extern bool brokenFloors[FLOOR_COUNT], brokenGlass[GLASS_COUNT];

bool loaded();
void unbindCollision();
void resetArt();
void stepArt();

} }
