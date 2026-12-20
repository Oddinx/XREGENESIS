#pragma once

#include "collision_rect.h"
#include "enemy_common.h"

namespace air { namespace gimmicks {

struct Point { float x, y; };

#include "air_gimmicks_data.h"

constexpr int FALL_COUNT = sizeof(fallSpawns) / sizeof(*fallSpawns);
constexpr int JET_COUNT = sizeof(jetSpawns) / sizeof(*jetSpawns);
constexpr int SMALL_BOX_COUNT = sizeof(boxSpawns) / sizeof(*boxSpawns);
constexpr int BOX_COUNT = SMALL_BOX_COUNT + sizeof(largeBoxSpawns) / sizeof(*largeBoxSpawns);

enum class FallMode { Ready, Falling, Fallen };
struct FallPlatform
{
	float y, speed, fanSpeed, fanTicks;
	SpriteAnim fan;
	FallMode mode;
};
struct JetPlatform
{
	float y;
	int direction;
	SpriteAnim jet, lamp;
};
struct Box
{
	Point pos;
	float speed;
	int hp, flash, fuse;
	bool settled, gone;
};
struct Visuals
{
	SpriteAnim fan, largeBox, warning;
	float seconds, rotorSeconds;
};

extern FallPlatform falls[FALL_COUNT];
extern JetPlatform jets[JET_COUNT];
extern Box boxes[BOX_COUNT];
extern Visuals visuals;

bool loaded();
void unbindCollision();

} } // namespace air::gimmicks
