#pragma once

#include "collision_rect.h"
#include "enemy_common.h"
#include "props.h"
#include "vfx.h"

namespace sigma1 { namespace gimmicks {

struct Point { float x, y; };
struct Ray { Point origin, delta; };
struct ArtRect { int x, y, w, h; };
struct AnimStep { int rect, ticks, offsetX2, offsetY2; };
struct AnimDef { int start, count, loop; };
struct DebrisPart { int rect, offsetX, offsetY, direction; };
struct MovingLight { Point offset, radius; float rgb[3]; unsigned mask; };
struct ThinPlatformSpawn { Point pos; int direction; };
struct SearchLightSpawn { Point pos; float alpha; };
struct SearchLightCone { float x, y, w, h; unsigned char tint; };
struct SandGrainEmitter
{
	Point origin, extents;
	int rect, count;
	float lifetime, preprocess, gravity;
	const u8 (*ramp)[4];
	int rampCount;
};
struct MovingWallSpawn
{
	Point pos;
	int direction;
	bool rotated;
	collision::Rect solid, killArea;
	Ray rayTop, rayBottom, rayMiddle;
};

#include "sigma1_gimmicks_data.h"

constexpr int SMALL_BOX_COUNT = sizeof(boxSpawns) / sizeof(*boxSpawns);
constexpr int LARGE_BOX_COUNT = sizeof(largeBoxSpawns) / sizeof(*largeBoxSpawns);
constexpr int BOX_COUNT = SMALL_BOX_COUNT + LARGE_BOX_COUNT;
constexpr int FALLING_BLOCK_COUNT = sizeof(fallingBlockSpawns) / sizeof(*fallingBlockSpawns);
constexpr int CRUSHER_COUNT = sizeof(crusherSpawns) / sizeof(*crusherSpawns);
constexpr int MOVING_WALL_COUNT = sizeof(movingWallSpawns) / sizeof(*movingWallSpawns);
constexpr int PLATFORM_FAN_COUNT = sizeof(platformFanSpawns) / sizeof(*platformFanSpawns);
constexpr int THIN_PLATFORM_COUNT = sizeof(thinPlatformSpawns) / sizeof(*thinPlatformSpawns);
constexpr int DESTROYABLE_PLATFORM_COUNT = sizeof(destroyablePlatformSpawns) / sizeof(*destroyablePlatformSpawns);
constexpr int EXPLODING_SPIKE_COUNT = sizeof(explodingSpikeSpawns) / sizeof(*explodingSpikeSpawns);
constexpr int FALL_WARNING_COUNT = sizeof(fallWarningSpawns) / sizeof(*fallWarningSpawns);
constexpr int PIPE_SMOKE_COUNT = sizeof(pipeSmokeSpawns) / sizeof(*pipeSmokeSpawns);
constexpr int SEARCH_LIGHT_COUNT = sizeof(searchLightSpawns) / sizeof(*searchLightSpawns);

// Sigma 1 uses extra solid slots 0..9 (5 doors + 4 tall doors + 1 no-climb wall).
constexpr int CRUSHER_SHAFT_SLOT = 10;

enum class FallPhase { Ready, Warning, Falling, Fallen };
enum class CrusherPhase { Idle, Warning, Descending, Holding, Returning };
enum class SpikeMode { Live, Fusing, Gone };

struct Box
{
	Point pos;
	float speed;
	int hp, flash, fuse;
	bool gone, settled;
};

struct FallingBlock
{
	float offset, speed;
	FallPhase phase;
	int timer;
	bool oneWay;
};

struct Crusher
{
	float offset, previousOffset, speed;
	CrusherPhase phase;
	int timer;
};

struct MovingWall
{
	float y, previousY;
	bool moving;
};

struct ThinPlatform
{
	float y, previousY;
	int direction;
	bool startElevating;
	SpriteAnim jet;
};

struct ExplodingSpike
{
	SpikeMode mode;
	int timer;
};

struct PipeSmoke
{
	int untilPuff, waitTicks;
	SpriteAnim anim;
	bool playing;
};

struct SearchLightState
{
	float angle;
	int dir;
	bool active;
};

extern Box boxes[BOX_COUNT];
extern FallingBlock fallingBlocks[FALLING_BLOCK_COUNT];
extern Crusher crushers[CRUSHER_COUNT];
extern MovingWall movingWalls[MOVING_WALL_COUNT];
extern ThinPlatform thinPlatforms[THIN_PLATFORM_COUNT];
extern bool destroyablePlatformGone[DESTROYABLE_PLATFORM_COUNT];
extern ExplodingSpike explodingSpikes[EXPLODING_SPIKE_COUNT];
extern PipeSmoke pipeSmokes[PIPE_SMOKE_COUNT];
extern SearchLightState searchLights[SEARCH_LIGHT_COUNT];
extern VfxStream arenaSandStream;

bool loaded();
void unbindCollision();
void resetArt();
void stepArt();

} } // namespace sigma1::gimmicks
