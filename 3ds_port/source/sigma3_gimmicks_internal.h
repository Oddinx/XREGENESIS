#pragma once

#include "collision_rect.h"
#include "enemy_common.h"
#include "props.h"

namespace sigma3 { namespace gimmicks {

struct Point { float x, y; };
struct ArtRect { int x, y, w, h; };
struct AnimStep { int rect, ticks, offsetX2, offsetY2; };
struct AnimDef { int start, count, loop; };
struct DebrisPart { int rect, offsetX, offsetY, direction; };
struct MovingLight { Point offset, radius; float rgb[3]; unsigned mask; };
struct ThinPlatformSpawn { Point pos; int direction; };
struct ElevatorLightDef { Point offset; int startTicks; };
struct ElevatorSpawn
{
	Point pos;
	collision::Rect solid, trigger;
	Point artOffset, backOffset;
	float speed, travelDistance;
	int motorLoopTicks, smokeTicks;
	MovingLight backLight;
};

#include "sigma3_gimmicks_data.h"

constexpr int FALL_PLATFORM_COUNT = sizeof(fallPlatformSpawns) / sizeof(*fallPlatformSpawns);
constexpr int ELEVATOR_COUNT = sizeof(elevatorSpawns) / sizeof(*elevatorSpawns);
constexpr int ELEVATOR_LIGHT_COUNT = sizeof(elevatorLights) / sizeof(*elevatorLights);
constexpr int THIN_PLATFORM_COUNT = sizeof(thinPlatformSpawns) / sizeof(*thinPlatformSpawns);
constexpr int SMALL_BOX_COUNT = sizeof(boxSpawns) / sizeof(*boxSpawns);
constexpr int LARGE_BOX_COUNT = sizeof(largeBoxSpawns) / sizeof(*largeBoxSpawns);
constexpr int BOX_COUNT = SMALL_BOX_COUNT + LARGE_BOX_COUNT;
constexpr int EXPLODING_SPIKE_COUNT = sizeof(explodingSpikeSpawns) / sizeof(*explodingSpikeSpawns);
constexpr int FALL_WARNING_COUNT = sizeof(fallWarningSpawns) / sizeof(*fallWarningSpawns);
constexpr int PIPE_SMOKE_COUNT = sizeof(pipeSmokeSpawns) / sizeof(*pipeSmokeSpawns);

enum class FallMode { Ready, Falling, Fallen };
enum class SpikeMode { Live, Fusing, Gone };

struct FallPlatform
{
	float y, speed, fanSpeed, fanTicks;
	SpriteAnim fan;
	FallMode mode;
};

struct Elevator
{
	float y;
	int motorTimer, smokeTimer;
	bool moving, complete, motorLooping;
	SpriteAnim anim;
};

struct ThinPlatform
{
	float y, previousY;
	int direction;
	bool startElevating;
	SpriteAnim jet;
};

struct Box
{
	Point pos;
	float speed;
	int hp, flash, fuse;
	bool gone, settled;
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

extern FallPlatform fallPlatforms[FALL_PLATFORM_COUNT];
extern Elevator elevators[ELEVATOR_COUNT];
extern ThinPlatform thinPlatforms[THIN_PLATFORM_COUNT];
extern Box boxes[BOX_COUNT];
extern ExplodingSpike explodingSpikes[EXPLODING_SPIKE_COUNT];
extern PipeSmoke pipeSmokes[PIPE_SMOKE_COUNT];

bool loaded();
void unbindCollision();
void resetArt();
void stepArt();

} } // namespace sigma3::gimmicks
