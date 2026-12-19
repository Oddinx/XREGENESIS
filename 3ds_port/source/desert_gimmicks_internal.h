#pragma once

#include "collision_rect.h"
#include "enemy_common.h"
#include "vfx.h"

namespace desert { namespace gimmicks {

struct Point { float x, y; };
struct Picture { int rect; Point center; };
struct Ray { Point origin, delta; };
enum TargetKind { Wall, Rack, Rack2 };
struct TargetSpawn { Point pos; TargetKind kind; };
struct SandSprite
{
	Point pos;
	int clip;
	u8 rgba[4];
	float progress;
	bool behindTiles, stopsWhenCompleted;
};
struct SandGrainEmitter
{
	Point origin, extents;
	int rect, count;
	float lifetime, preprocess, gravity;
	const u8 (*ramp)[4];
	int rampCount;
};

#include "desert_gimmicks_data.h"

enum class FallPhase : u8 { Ready, Warning, Falling, Fallen };
struct Falling
{
	float offset, speed;
	FallPhase phase;
	int timer;
	bool oneWay;
};

enum class CrusherPhase : u8 { Idle, Warning, Descending, Holding, Returning };
struct Crusher
{
	float offset, speed, previousOffset;
	CrusherPhase phase;
	int timer;
};

struct Target
{
	int hp, flash;
	collision::Rect* boundSolid;
};

struct Sand
{
	float offset, speed;
	bool rising, completed;
};

extern Falling platforms[sizeof(sandPlatformSpawns) / sizeof(*sandPlatformSpawns)];
extern Falling blocks[sizeof(fallingBlockSpawns) / sizeof(*fallingBlockSpawns)];
extern Crusher crushers[sizeof(movingWallSpawns) / sizeof(*movingWallSpawns)];
extern Target targets[sizeof(targetSpawns) / sizeof(*targetSpawns)];
extern Sand sand;
extern VfxStream sandStream;
extern VfxStream arenaSandStream;

inline collision::Rect translated(const collision::Rect& box, Point pos, float dy = 0.0f)
{
	return { box.left + pos.x, box.top + pos.y + dy, box.right + pos.x, box.bottom + pos.y + dy };
}

bool loaded();
void resetLogic(const Player& player, int checkpoint);
void resetArt();
void updateArt();

} } // namespace desert::gimmicks
