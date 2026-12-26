#pragma once

#include "sigma4_boss_sprite.h"

namespace sigma4 {
namespace sigma {

constexpr int MAX_HP = 64;
bool load();
void exit();
void reset();
void spawn(bool showDialog);
void startFight();
void update(Player& player, float dt, bool worldFrozen);
bool barFilling();
void setHudHp(int shownHp);
bool deathDone();
bool dying();
float damageSourceX();
bool capsuleTouchesPlayer(const Player& player, float x, float y, float radius, float halfSpine);
C2D_Image debrisImage(int rect);
void trace(BusterSweep& sweep);
int hp(int slot);
int shotDamage(int slot, const PlayerShot& shot);
void hit(int slot, int damage, WeaponId weapon);
void damagePlayer(Player& player);
void draw(float ox, float oy);
void drawHud(int shownHp, float x, float y, float width);
void submitLights();

} // namespace sigma

} // namespace sigma4
