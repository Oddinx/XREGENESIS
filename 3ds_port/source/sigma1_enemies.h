#pragma once

#include <citro2d.h>

#include "collision_rect.h"
#include "player.h"

namespace sigma1::enemies {

bool load();
void exit();
void reset(int checkpoint);
void update(const Player* player, float dt, int checkpoint);
void damagePlayer(Player* player);
void overrideInput(PlayerInput& input, const Player& player);
void postPlayer(Player& player);
bool rideBoarded();
bool rideHidesPlayer(const Player& player);
void rideDrawHud(float viewX, float viewY);
void submitLights();
void draw(const C2D_Image* gameplayImages, float ox, float oy);
void drawFlames(float ox, float oy);
C2D_Image debrisImage(int rect);
void appendPlatformSolids(collision::Rect* out, int& count, int capacity, const collision::Rect& vicinity);

} // namespace sigma1::enemies
