#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace water { namespace gimmicks {

bool load();
void exit();
void reset(const Player& player, bool finalCheckpoint);
void update(const Player& player, bool worldFrozen, bool finalCheckpoint);
void updateShots(const Player*, float dt, int);
void damagePlayer(Player* player);

// SignalBus.free_ship and SignalBus.explode_spikes.
void freeShip();
void explodeSpikes(const Player& player);

void trace(BusterSweep& sweep);
bool hitShipWithTelly(BusterSweep& sweep, int damage);
float sinkingHullPush(float x, float y, float radius);
bool circleTouchesStaticSpikes(float x, float y, float radius);
int hp(int index);
bool hit(int index, int damage);

void draw(float ox, float oy);
void drawBubbles(float ox, float oy);
void submitLights();
C2D_Image debrisImage(int rect);

} }
