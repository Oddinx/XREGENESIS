#pragma once

#include <citro2d.h>

#include "player.h"

namespace snow { namespace enemies {

bool load();
void exit();
C2D_Image image(int rect);
void reset(int checkpoint);
void update(const Player* player, float dt, int checkpoint);
void damagePlayer(Player* player);
void draw(const C2D_Image* gameplayImages, float ox, float oy);

// The Ride Armor X can board: input capture, per-frame sync with X, damage and HUD.
void rideCaptureInput(PlayerInput& input, const Player& player);
void rideUpdate(Player& player);
void rideDamage(Player& player);
bool rideBoarded();
bool rideHidesPlayer(const Player& player);
void rideDrawHud(float viewX, float viewY);

} }
