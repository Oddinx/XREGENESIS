#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace sigma3 { namespace gimmicks {

bool load();
void exit();
void reset(const Player& player);
void update(Player& player, bool worldFrozen);
void damagePlayer(Player* player);

// SignalBus hooks for Phase 3 bosses (WaterBoss/TrainBoss explode_spikes, AirBoss drop_platforms).
void explodeSpikes(const Player& player);
void dropPlatforms();

void trace(BusterSweep& sweep);
int hp(int index);
bool hit(int index, int damage, WeaponId weapon);

void submitLights();
void drawBack(float ox, float oy);
void drawElevatorRain(float ox, float oy);
void draw(float ox, float oy);
void drawPipeSmoke(float ox, float oy);
void drawWarnings(float ox, float oy);
C2D_Image debrisImage(int rect);

} } // namespace sigma3::gimmicks
