#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace desert::boss {

struct RematchArena
{
	float spawnX, spawnY;
	int bgmTrack;
	void (*onCrush)();
};

bool load();
void exit();
void reset();
void startRematch(const RematchArena& arena);
void clearRematch();
bool active();
bool warningActive();
bool rematchStartedDying();
bool rematchFinished();
void update(Player& player, int checkpoint, float dt, bool worldFrozen);
void updateDialogue();
void overrideInput(PlayerInput& input, const Player& player);
bool locksControls();
bool freezesWorld();
bool usesArenaHud();
void damagePlayer(Player& player);
// desert_level.gd sets new_weapon_obtain when the WARNING starts; reserved for Phase 4 reward screen.
bool newWeaponObtain();

void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
void hit(int index, int damage, WeaponId weapon);

C2D_Image image(int rect);
void draw(float offsetX, float offsetY);
void drawBlastEffects(float offsetX, float offsetY);
void drawShotLights(float offsetX, float offsetY);
void drawLowHealthPulse(float viewX, float viewY, float viewWidth, float viewHeight);
void drawHud(float viewX, float viewY, float viewWidth, float viewHeight);

} // namespace desert::boss
