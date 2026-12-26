#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace collision { struct Rect; }

namespace sigma2 { namespace gimmicks {

bool load();
void exit();
void reset(const Player& player);
void update(Player& player, bool worldFrozen, bool controlsLocked);
void damagePlayer(Player* player);

void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
bool hit(int index, int damage, WeaponId weapon);
void breakKickableFloors(const collision::Rect& attack);

void submitLights();
void drawBack(float ox, float oy);
void draw(float ox, float oy);
C2D_Image debrisImage(int rect);

} } // namespace sigma2::gimmicks
