#pragma once

#include <citro2d.h>

#include "tex_loader.h"
#include "weapons.h"

namespace snow::boss {

struct RematchArena
{
	float spawnX, spawnY;
	int bgmTrack;
};

bool load(TextureMemory memory = TextureMemory::Vram);
void exit();
void reset();
void startRematch(const RematchArena& arena);
void clearRematch();
bool warningActive();
bool rematchStartedDying();
bool rematchFinished();
void update(Player& player, int checkpoint, float dt, bool worldFrozen);
void updateDialogue();
void overrideInput(PlayerInput& input, const Player& player);
bool locksControls();
bool freezesWorld();
void damagePlayer(Player& player);
// snow_level.gd sets new_weapon_obtain when the WARNING starts; the reward screen reads it.
bool newWeaponObtain();

void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
void hit(int index, int damage, WeaponId weapon);

C2D_Image image(int rect);
void draw(float offsetX, float offsetY);
void drawLights(float offsetX, float offsetY, C2D_Image radialLight);
void drawHud(float viewX, float viewY, float viewWidth, float viewHeight);

} // namespace snow::boss
