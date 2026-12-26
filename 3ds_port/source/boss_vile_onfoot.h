#pragma once

#include <citro2d.h>

#include "tex_loader.h"
#include "weapons.h"

namespace sigma3::vileOnFoot {

bool load(TextureMemory memory = TextureMemory::Ram);
void exit();
void reset(bool clearDialogSeen = false);
void startEncounter(bool showDialog);

bool active();
bool warningActive();
bool locksControls();
bool freezesWorld();
bool startedDying();

void update(Player& player, float dt, bool worldFrozen);
void damagePlayer(Player& player);
void draw(float offsetX, float offsetY);
void drawShots(float offsetX, float offsetY);
void drawEffects(float offsetX, float offsetY);
void submitLights();
void drawHud(float viewX, float viewY, float viewWidth, float viewHeight);

void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
void hit(int index, int damage, WeaponId weapon);

} // namespace sigma3::vileOnFoot
