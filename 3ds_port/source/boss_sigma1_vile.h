#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace sigma1::vileBoss {

bool load();
void exit();
void reset(bool clearDialogSeen = false);
void startEncounter();
void startFlee();

bool active();
bool warningActive();
bool locksControls();
bool freezesWorld();
bool startedDying();
bool deathFinished();
bool fleeFinished();
bool talking();

void update(Player& player, float dt, bool worldFrozen);
void damagePlayer(Player& player);
void draw(float offsetX, float offsetY);
void drawHud(float viewX, float viewY, float viewWidth, float viewHeight);

void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
void hit(int index, int damage, WeaponId weapon);

} // namespace sigma1::vileBoss
