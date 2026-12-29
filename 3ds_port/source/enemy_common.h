#pragma once

#include <stddef.h>

#include "player.h"
#include "vfx.h"

constexpr int ENEMY_WALKER_STEP = 6;
constexpr int ENEMY_WALKER_SPAWN_DROP = 32;

struct SpriteAnim
{
	int id;
	int frame;
	int ticks;
	bool backward;
};

inline void animPlay(SpriteAnim& anim, int id)
{
	if (anim.id != id)
		anim = { id, 0, 0 };
}

// Returns true when a non-looping animation finishes.
template <typename AnimT, typename StepT>
inline bool animAdvance(SpriteAnim& anim, const AnimT* anims, const StepT* steps, int ticks = 1, int loopStart = 0)
{
	anim.ticks += ticks;
	const AnimT& clip = anims[anim.id];
	const int loop = clip.loop; // Legacy clips store a bool, Godot clips can also ping-pong.
	while (anim.ticks >= steps[clip.start + anim.frame].ticks)
	{
		anim.ticks -= steps[clip.start + anim.frame].ticks;
		if (loop == 2 && clip.count > 1)
		{
			if (anim.frame == clip.count - 1)
				anim.backward = true;
			else if (anim.frame == 0)
				anim.backward = false;
			anim.frame += anim.backward ? -1 : 1;
		}
		else if (anim.frame + 1 < clip.count)
			anim.frame++;
		else if (loop)
			anim.frame = loopStart;
		else
			return true;
	}
	return false;
}

struct WalkerBody
{
	float halfW;
	int height;
	float feetOffset;
	float backwardOffset;
	bool useLadderTop;
	int floorSnap; // Extra downward reach while grounded, in pixels.
};

struct EnemyHurtBox
{
	float x, y, halfW, halfH;
};

bool enemyNearView(float x, float y, float margin);
bool enemyOverlapsPlayer(const EnemyHurtBox& box, const Player& player);

bool enemyWalkerSolid(float x, float feet, const WalkerBody& body);
int enemyWalkerFloor(float x, const WalkerBody& body, int from, int to);
void enemySnapWalker(float x, float& y, bool& grounded, int direction, const WalkerBody& body);
bool enemyMoveWalker(float& x, float& y, float& vy, bool& grounded, int direction,
                     float speed, float dt, const WalkerBody& body,
                     bool stopAtLedge, bool rideProps = true,
                     float gravity = 700.0f, float terminalSpeed = 500.0f);

template <typename PartT, size_t N>
inline void enemySpawnDebrisParts(float x, float y, const PartT (&parts)[N],
                                  DebrisSheet sheet = DEBRIS_GAMEPLAY)
{
	for (const PartT& part : parts)
		vfxSpawnDebris(part.rect, x + (float)part.offsetX, y + (float)part.offsetY,
		               part.direction, sheet);
}

void enemySpawnExplosion(float x, float y);
void enemySpawnSceneExplosion(float x, float y, bool flip = false);
constexpr int ENEMY_DEATH_BURST_TICKS = 18; // EnemyBase's dyingFXTimer, 0.3 s.
void enemySpawnDeathBursts(float x, float y, int maxXOffset = 28, int maxYOffset = 25);
void enemyFinishExplosion(float x, float y, float dropX, float dropY, bool dropAsProp, bool drop,
                          bool sceneExplosion = false, bool showExplosion = true);
