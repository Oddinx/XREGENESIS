#pragma once

#include "sigma4_boss_sprite.h"

namespace sigma4 {
namespace velguarder {

constexpr int COUNT = 2;
constexpr int MAX_HP = 32;
bool load();
void exit();
void reset();
void spawn(float playerX);
void startFight();
void update(const Player& player, float dt);
int deadCount();
void trace(BusterSweep& sweep);
int hp(int slot);
int shotDamage(int slot, const PlayerShot& shot);
void hit(int slot, int damage, WeaponId weapon);
void damagePlayer(Player& player);
void draw(float ox, float oy);
C2D_Image debrisImage(int rect);
void setHudHp(int shownHp);
void drawHud(float x, float y, float width);

} // namespace velguarder

extern BossAtlas velguarderAtlas;

} // namespace sigma4
