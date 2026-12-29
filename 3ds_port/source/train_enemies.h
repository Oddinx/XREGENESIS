#pragma once

#include <citro2d.h>

#include "player.h"

namespace train::enemies {

bool load();
void exit();
bool loadFortressHeadBangerArt();
void unloadFortressHeadBangerArt();
void reset(int checkpoint);
void update(const Player* player, float dt, int checkpoint);
void damagePlayer(Player* player);
void postPlayer(Player& player);
void overrideInput(PlayerInput& input, const Player& player);
bool rideHidesPlayer(const Player& player);
void rideDrawHud(float viewX, float viewY);
void draw(const C2D_Image* gameplayImages, float ox, float oy);
C2D_Image image(int rect);

}
