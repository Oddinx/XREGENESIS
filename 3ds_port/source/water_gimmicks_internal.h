#pragma once

#include "collision_rect.h"
#include "enemy_common.h"
#include "enemy_shot.h"
#include "water_gimmicks.h"

namespace water { namespace gimmicks {

struct Point { float x, y; };
#include "water_gimmicks_data.h"

constexpr float STEP = 1.0f / 60.0f;
constexpr int SHIPS = sizeof(ships) / sizeof(*ships);
constexpr int RIDERS = sizeof(riders) / sizeof(*riders);
constexpr int SPIKES = sizeof(spikes) / sizeof(*spikes);
constexpr int LAMPS = sizeof(lamps) / sizeof(*lamps);
constexpr int PIPES = sizeof(pipes) / sizeof(*pipes);
constexpr int SHIP_PARTS = 1 + PIPES, FIRST_RIDER = SHIPS * SHIP_PARTS;
constexpr int FIRST_BOMB = FIRST_RIDER + RIDERS;
constexpr int EARTH_PLATFORMS = sizeof(earthSpawns) / sizeof(*earthSpawns);

struct Ship
{
	float y, previousY, sinkVelocity;
	int hp, direction, flash, pipesEnd, pipesExplode, sinkingTimer;
	int pipeHp[PIPES];
	bool active, sinking, settled, mainFlash, pipeGone[PIPES];
	bool pipeStarted[PIPES], pipeFlash[PIPES];
	int bombTimer[3];
	SpriteAnim anim;
};

struct Rider
{
	float x, y, previousY, fallVelocity;
	int hp, direction, flash, shoot, braceCountdown, braceBursts;
	bool started, broken, exploding, gone, muzzleLeft;
	SpriteAnim anim, brace, muzzle;
};

struct Lamp { SpriteAnim anim; float angle; };
enum class SpikeMode { Live, Fusing, Gone };
struct Spike { SpikeMode mode; int timer; };

extern Ship shipState[SHIPS];
extern Rider riderState[RIDERS];
extern Spike spikeState[SPIKES];
extern Lamp lampState[LAMPS];
extern float ambientTime;

bool loaded();
bool enabledInView(const collision::Rect& bounds, float x, float y);
void unbind();
void bindShots();
void touchShots(Player* player);
void drawShots(float ox, float oy);
void resetEarth(bool finalCheckpoint);
void updateEarth(const Player& player, bool finalCheckpoint);
int bindEarthSolids(collision::Rect* solids, float left, float right);
void drawEarth(float ox, float oy);
void launchBomb(Point pos, int type);
float shipSoundGain(Point pos, float maxDistance, float attenuation);
bool launchBolt(Point pos, int direction);
void traceBombs(BusterSweep& sweep);
void detonateBomb(Shot& shot);
void drawSprite(int rect, float x, float y, float angle = 0, float scaleX = 1, float scaleY = 1,
                float depth = 0, const C2D_ImageTint* tint = nullptr);
void drawAnim(const SpriteAnim& anim, float x, float y, float angle = 0, float scaleX = 1, float scaleY = 1,
              float depth = 0, const C2D_ImageTint* tint = nullptr);
int randomBetween(int low, int high);
void spawnExplosion(float x, float y, bool flip);

inline collision::Rect translated(const collision::Rect& r, float x, float y)
{
	return { r.left + x, r.top + y, r.right + x, r.bottom + y };
}

} }
