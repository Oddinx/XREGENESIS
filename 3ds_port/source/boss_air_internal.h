#pragma once

#include "air_boss_data.h"
#include "boss_air.h"
#include "enemy_shot.h"

namespace air::boss {

enum class Phase { Dormant, RunIn, Warning, Arrival, Dialogue, Intro, Fight, Dying, Exit };
enum class Action { Idle, HighSwing, LowSwing, StartSpin, Spin, EndSpin, StartJump, Rise, IdleInAir,
                    Land, StartFly, WaitForFly, Fly };
enum class Beam { None, Landing, Flying };

constexpr int MAX_HP = 64;
constexpr int INVULN_TICKS = 60;
constexpr int BEAM_VISIBLE_TICK = 2;
constexpr int BEAM_HIDDEN_TICK = 22;

struct Encounter
{
	Phase phase;
	Action action, previous;
	Beam beam;
	RematchArena arena;
	int ticks, actionTicks, beamTicks, hp, bar, invuln, direction, turnTicks, spinCooldown, windDirection;
	int contactCooldown, smokeAnim;
	float x, y, vy, flyStartX;
	bool grounded, flyingHurtbox, weakness, newWeapon, dialogSeen, rematch;
	SpriteAnim body, mouth;
};

extern Encounter boss;

inline bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, airBossAnims, airBossSteps, AB_TICK_UNITS);
}

void bindShots();
void clearShots();
void swordSwing(bool high);
void landAttack(const Player& player);
bool windActive();

void drawFrame(const SpriteAnim& anim, const AirBossPose& pose, float x, float y, bool flip,
               const C2D_ImageTint* tint = nullptr, float depth = 0.0f);

} // namespace air::boss
