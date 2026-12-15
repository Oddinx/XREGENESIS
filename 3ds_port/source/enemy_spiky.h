/* Spiky, shared by every stage.  Rules from Regenesisresources/scripts/Enemies/spiky.gd:
 * rolls at SPEED, bounces off walls (0.2 s cooldown), dies after a 0.5 s dying animation.
 * Callers keep the state in their own enemy struct and pass it by reference.
 */
#pragma once

#include <citro2d.h>

#include "enemy_common.h"

constexpr int ENEMY_SPIKY_HP = 4;
constexpr int ENEMY_SPIKY_DEATH_TICKS = 30;

void enemySpikySpawn(float& x, float& y, bool& grounded, int direction, SpriteAnim& anim);

// rideProps is true when the stage has moving props to stand on.
void enemySpikyUpdate(float& x, float& y, float& vy, bool& grounded, int& direction,
                      int& turnTimer, SpriteAnim& anim, float dt, bool rideProps);

// Switch to the dying animation (the last hit leaves exactly 0 hp).
void enemySpikyBeginDeath(SpriteAnim& anim);

EnemyHurtBox enemySpikyHurtBox(float x, float y);
void enemySpikyDebris(float x, float y);
void enemySpikyDraw(const C2D_Image* images, const SpriteAnim& anim, float x, float y,
                    int direction, const C2D_ImageTint* tint = nullptr);
