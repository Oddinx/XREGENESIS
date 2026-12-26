#pragma once

#include <citro2d.h>

#include "tex_loader.h"
#include "weapons.h"

namespace air::boss {

struct RematchArena
{
	float spawnX, spawnY, floorY;
	int bgmTrack;
};

bool load(TextureMemory memory = TextureMemory::Ram);
void exit();
void reset();
void startRematch(const RematchArena& arena);
void clearRematch();
bool rematchSpawned();
bool rematchStartedDying();
bool rematchFinished();
void overrideInput(PlayerInput& input, const Player& player);
bool locksControls();
bool freezesWorld();
bool warningActive();
bool newWeaponObtain();
void update(Player& player, int checkpoint, float dt, bool worldFrozen);
void updateDialogue();
void damagePlayer(Player& player);
void pushPlayer(Player& player, float dt);

void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
void hit(int index, int damage, WeaponId weapon);

C2D_Image image(int rect);
void draw(float ox, float oy);
void drawHud(float viewX, float viewY, float viewWidth, float viewHeight);

} // namespace air::boss
