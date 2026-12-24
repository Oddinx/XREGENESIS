#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace collision { struct Rect; }

namespace space { namespace gimmicks {

bool load();
void exit();
void reset(const Player& player);
void readElevatorInput(const Player& player, const PlayerInput& input);
bool locksControls();
void update(Player& player, bool worldFrozen, bool controlsLocked);
void damagePlayer(Player* player);

void trace(BusterSweep& sweep);
int hp(int index);
bool hit(int index, int damage, WeaponId weapon);

// Breaks floors hit by X's downward kick or Zero's downward saber.
void breakKickableFloors(const collision::Rect& attack);
void shatterGlassSpikes(const collision::Rect& armorBody);

void draw(float ox, float oy);
void drawLamps(float ox, float oy);
void submitLights();
C2D_Image debrisImage(int rect);

} }
