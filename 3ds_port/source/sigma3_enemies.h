#pragma once

#include <citro2d.h>

#include "player.h"

namespace sigma3 { namespace enemies {

bool load();
void exit();
void reset(int checkpoint);
void update(const Player* player, float dt, int checkpoint);
void damagePlayer(Player* player);
void submitLights();
void draw(const C2D_Image* gameplayImages, float ox, float oy);
C2D_Image debrisImage(int rect);

} } // namespace sigma3::enemies
