/* Private to the prop modules (props.cpp, props_world.cpp, props_behaviors.cpp,
 * props_draw.cpp, props_ambient.cpp): shared types, constants, state and helpers.
 */
#pragma once

#include <citro2d.h>
#include <stddef.h>
#include <stdint.h>

#include "boss_door.h"
#include "intro_props.h"
#include "props.h"
#include "vfx.h"

namespace propsys {

using Bounds = collision::Rect;

struct PlacementState
{
	bool removed, upper, doorPassed, hintSeen;
	uint8_t hp;
};

struct Prop
{
	const PropPlacement* placement;
	PlacementState* saved;
	float y, vy, liftStart;
	float prevTopY, currTopY;
	int age, flash, timer, fallingTicks;
	int frame, frameTicks;
	PropAnimId anim;
	bool moving, doorOpen;
};

// Broad phase indexed in 64-pixel world columns. Each bit names a live slot.
constexpr int BUCKET_WIDTH = 64;
constexpr int MIN_BUCKET = -16;
constexpr int BUCKET_COUNT = 176;
constexpr int PROP_STREAM_MARGIN = 176;
constexpr int BRIDGE_BREAK_TICKS = 24;
constexpr float LONG_BRIDGE_GRAVITY = 180.0f;
constexpr int LONG_BRIDGE_SMOKE_TICKS = 6;
constexpr int DOOR_TRIGGER_X = 17;
constexpr int INTRO_BREAK_TICKS = 51; // Godot's 0.85-second intro timer at 60 Hz.
constexpr float INTRO_BREAK_RADIUS = 300.0f;
constexpr int INTRO_GATE_X = 280;
// Start at the outer end of the lower Godot ray and cover both panels.
constexpr Bounds INTRO_GATE_APPROACH = { INTRO_GATE_X - 148.0f, -96.0f,
                                        INTRO_GATE_X + 25.0f, 0.0f };
constexpr int PROP_TEXTURE_COUNT = sizeof(propRects) / sizeof(propRects[0]);

extern bool s_tallClosed, s_tallShown, s_tallSolid;
extern PropAnimId s_tallAnim;
extern int s_tallFrame, s_tallTicks;

extern Prop s_props[MAX_PROPS];
extern PlacementState s_state[PROP_PLACEMENT_COUNT];
extern uint32_t s_buckets[BUCKET_COUNT];
extern int s_introBreakTicks;
extern bool s_beeBridgeFalling;
extern uint32_t s_bridgeRandom;
extern bool s_motorLooping;
extern BossDoorCrossing s_doorCrossing;

inline PropKind kind(const Prop& prop) { return prop.placement->kind; }
inline bool shortBridge(PropKind type) { return type <= PROP_BRIDGE_CENTER; }
inline bool movingDeck(const Prop& prop)
{
	return kind(prop) == PROP_ELEVATOR || (kind(prop) == PROP_BRIDGE_LONG && prop.fallingTicks);
}
inline bool intersectsViewport(const Bounds& view, float x, float y, float width, float height)
{
	return x < view.right && x + width > view.left && y < view.bottom && y + height > view.top;
}
inline int popSlot(uint32_t& mask)
{
	int index = __builtin_ctz(mask);
	mask &= mask - 1;
	return index;
}
template <size_t N>
inline void debris(const int (&sprites)[N], float x, float y)
{
	for (size_t i = 0; i < N; ++i)
		vfxSpawnDebris(sprites[i], x + 4.0f * (int(i) - int(N / 2)), y,
		               i % 2 ? -1 : 1, DEBRIS_PROPS);
}

// Core (props.cpp)
Bounds propBounds(const Prop& prop);
bool solid(const Prop& prop);
uint32_t slotsAt(int x);
uint32_t slotsAcross(float left, float right);
void rebuildBuckets();
bool columnSpan(const Prop& prop, int x, int& top, int& end);
void play(Prop& prop, PropAnimId id);
void advanceAnimation(PropAnimId id, int& frame, int& frameTicks);
void advance(Prop& prop);
void smoke(float x, float y, int flip);
void explosion(float x, float y);
bool overlapsPlayer(const Player& player, const Bounds& box);
bool playerOnDeck(const Player& player, const Bounds& box, float tolerance);

// Per-kind behavior (props_behaviors.cpp)
bool bridgeSupport(const Prop& center, int direction);
void updateBridge(Prop& prop, const Player& player, float dt);
void updateLongBridge(Prop& prop, float dt);
void updateLift(Prop& prop, const Player& player, bool up, bool down, float dt);
void updateDoor(Prop& prop, const Player& player);
void updateDestructible(Prop& prop, float dt);
void updateLeftIntroWall(Prop& prop, const Player& player);
void breakIntroWall(Prop& prop);
void breakStartingProps();

// Ambient effects (props_ambient.cpp)
void resetAmbient();

} // namespace propsys
