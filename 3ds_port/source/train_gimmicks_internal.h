#pragma once

#include "collision_rect.h"
#include "enemy_common.h"
#include "vfx.h"

namespace train { namespace gimmicks {

struct Point { float x, y; };
struct ArtRect { int x, y, w, h; };

#include "train_gimmicks_data.h"

constexpr int BOXES = sizeof(boxSpawns) / sizeof(*boxSpawns);
constexpr int LARGES = sizeof(largeBoxSpawns) / sizeof(*largeBoxSpawns);
constexpr int CARS = sizeof(carSpawns) / sizeof(*carSpawns);
constexpr int CANNISTERS = sizeof(cannisterSpawns) / sizeof(*cannisterSpawns);
constexpr int PLATFORMS = sizeof(platformSpawns) / sizeof(*platformSpawns);
constexpr int BODIES = BOXES + LARGES + CARS;
// Buster target indices: boxes, large boxes, cannisters, cars.
constexpr int LARGE_TARGET = BOXES, CANNISTER_TARGET = BOXES + LARGES, CAR_TARGET = CANNISTER_TARGET + CANNISTERS;
constexpr int TARGETS = CAR_TARGET + CARS;
static_assert(TARGETS <= 32 * DESERT_SHOT_HIT_WORDS, "Train target indices fit in the shot hit words");

struct Body { Point pos; float vy; int hp, flash, phase, timer, smoke; bool dying, gone; };
struct Cannister { int hp, flash, count, timer; bool dying, hidden, gone; };
struct Platform { Point pos; float fall, fanSpeed, fanPhase; int timer; bool falling, dying, gone; };

extern Body bodies[BODIES];
extern Cannister cannisters[CANNISTERS];
extern Platform platforms[PLATFORMS];
extern int tick;

enum Kind { BOX, LARGE, CAR };
inline int kindOf(int body) { return body < BOXES ? BOX : body < BOXES + LARGES ? LARGE : CAR; }

collision::Rect hurtBox(int body);
bool loaded();

} } // namespace train::gimmicks
