#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace space::boss {

struct RematchArena
{
	float spawnX, spawnY;
	float floorY, ceilingY;
	float wallLeft, wallRight;
	int bgmTrack;
};

bool load();
void exit();
void reset();
void startRematch(const RematchArena& arena);
void clearRematch();
bool active();
bool rematchStartedDying();
bool rematchFinished();
void overrideInput(PlayerInput& input, const Player& player);
bool locksControls();
bool warningActive();
bool freezesWorld();
bool newWeaponObtain();
void update(Player& player, int checkpoint, float dt, bool worldFrozen);
void damagePlayer(Player& player);
C2D_Image image(int rect);
void draw(float offsetX, float offsetY);
void drawFlashes(float offsetX, float offsetY);
void drawHud(float x, float y, float width, float height);
void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
void hit(int index, int damage, WeaponId weapon);

} // namespace space::boss
