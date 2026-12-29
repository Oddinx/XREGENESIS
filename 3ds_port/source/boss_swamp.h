#pragma once

#include "tex_loader.h"
#include "weapons.h"

namespace swamp::boss {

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

void trace(BusterSweep& sweep);
void traceBody(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
void hit(int index, int damage, WeaponId weapon);

void draw(float offsetX, float offsetY);
void drawForeground(float offsetX, float offsetY);
void drawHud(float viewX, float viewY, float viewWidth, float viewHeight);

} // namespace swamp::boss
