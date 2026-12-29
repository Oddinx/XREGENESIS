/* Private to the Fire boss modules (boss_fire.cpp, boss_fire_fight.cpp, boss_fire_fx.cpp,
 * boss_fire_draw.cpp). */
#pragma once

#include <citro2d.h>
#include <stdint.h>

#include "boss_fire_data.h"
#include "camera.h"
#include "player.h"
#include "tex_loader.h"
#include "weapons.h"

namespace fireBoss {

enum class Phase { Dormant, RunIn, Warning, Appear, Dialogue, Intro, Fight, Dying, Done };
enum class Action
{
	Idle, MoveToWall, SpawnBabies, Spawning, ReturnToSpawn, ReturnToIdle,
	Hover, StartIdleHover, HoverAttack, HoverIdle, StartRisingLava, RisingLava, WaitLava,
	StopHover, EndHover, StartDash, StartDash2, Dashing, FireBlast, Resuming
};

constexpr int ticks(float seconds) { return (int)(seconds * 60.0f + 0.5f); }

constexpr int WARNING_TICKS = 232;
constexpr int APPEAR_TICKS = 160;
constexpr int INVULN_TICKS = 60;
constexpr int MAX_HP = (int)FB_HP;
constexpr int MAX_SHOTS = 28;
constexpr int MAX_BLASTS = 2;
constexpr int MAX_BABIES = 6;
constexpr int MAX_FLASHES = 6;
constexpr int MAX_SPARKS = 200;
constexpr int MAX_TRAILS = 56;
constexpr float MIDDLE_X = FB_SPAWN_X - FB_ROOM_MIDDLE_OFFSET;
constexpr float OFF_FLOOR_Y = FB_SPAWN_Y - FB_HOVER_HEIGHT;
constexpr float WALL_Y = FB_SPAWN_Y - FB_WALL_HEIGHT;
constexpr float PLAYER_MIN_X = FB_DOOR_WALL_X + PLAYER_HITBOX_WIDTH * 0.5f;
constexpr int BODY_DAMAGE = (int)FB_BODY_DAMAGE;
constexpr int SHOT_DAMAGE = (int)FB_SHOT_DAMAGE;
constexpr int BLAST_DAMAGE = (int)FB_SHOT_DAMAGE;
constexpr int BABY_DAMAGE = 3;   // max(round(2), 3) in damage.gd
constexpr int LAVA_DAMAGE = (int)FB_LAVA_DAMAGE_NORMAL;

struct Playback
{
	int frame, ticks;
	bool entered;
};

struct Boss
{
	Phase phase;
	Action action, previous;
	int phaseTicks, hp, invuln;
	bool flip, visible, protect, firstDone, onGround, dialogStarted, talking, tankSpawned;
	float x, y, vx, vy;
	FireBossAnim anim;
	Playback pb, mouthPb;
	int idleT, hoverT, blastT, blastActT, shotT, baby1T, baby2T, baby3T;
	int lavaCdT, lavaT, partT, resumeT;
	int shotCount, blastDir, dashDir, attackDir, moveTicks, barShown;
	bool rematch, defeatedBySaber;
	float spawnX, spawnY, minPlayerX;
	int bgmTrack;
};

struct Shot
{
	int life, type, state; // state: 0 start, 1 flying, 2 hit
	float x, y, vx, vy;
	Playback pb;
};

struct Blast
{
	int life, dir, sfxT, sparkT;
	float x, y;
	Playback pb;
};

struct Baby
{
	bool active;
	int hp, life, dir;
	float x, y, vx, vy;
	bool walking;
	Playback pb;
};

struct Flash
{
	bool active;
	float x, y;
	Playback pb;
};

struct Spark
{
	int life, kind;
	float x, y, vx, vy;
};

struct Trail
{
	int life, maxLife;
	float x, y, vx, vy, ax, angle, spin;
};

struct Lava
{
	bool active, falling, loopOn;
	int ticks, fallTicks;
	float drop;
};

extern Boss s_b;
inline float arenaSpawnX() { return s_b.spawnX; }
inline float arenaSpawnY() { return s_b.spawnY; }
inline float arenaMiddleX() { return s_b.spawnX - FB_ROOM_MIDDLE_OFFSET; }
inline float arenaOffFloorY() { return s_b.spawnY - FB_HOVER_HEIGHT; }
inline float arenaWallY() { return s_b.spawnY - FB_WALL_HEIGHT; }
extern Shot s_shots[MAX_SHOTS];
extern Blast s_blasts[MAX_BLASTS];
extern Baby s_babies[MAX_BABIES];
extern Flash s_flashes[MAX_FLASHES];
extern Spark s_sparks[MAX_SPARKS];
extern Trail s_trails[MAX_TRAILS];
extern Lava s_lava;
extern const Player* s_pl;
extern uint32_t s_random;

// boss_fire_fight.cpp
int randomRange(int low, int high);
void setAnim(FireBossAnim id);
void advance(Playback& pb, int id);
void fightTick(const Player& player, float dt);
void enterDying();
void moveBoss(float dt);

// boss_fire_fx.cpp
void fxReset();
void fxUpdate(float dt);
void fxBossDied();
void spawnShot(int type, int dir, float x, float y);
void spawnFlash(float x, float y);
void spawnBlast(int dir, float y);
void spawnBaby(float offset);
void startLava();
float lavaOffsetY();
WorldRect lavaHitRect();

// boss_fire_draw.cpp
bool drawLoad(TextureMemory memory);
void drawFree();
float lavaMouthX();
float lavaMouthY();
void drawFrame(int id, int frame, float cx, float cy, bool mirror, const C2D_ImageTint* tint = nullptr,
               float angle = 0.0f);

} // namespace fireBoss
