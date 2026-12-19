#pragma once

#include <citro2d.h>

#include "player.h"

namespace desert { namespace enemies {

bool load();
void exit();
C2D_Image image(int rect);
void reset(int checkpoint);
void update(const Player* player, float dt, int checkpoint);
void damagePlayer(Player* player);
void draw(const C2D_Image* gameplayImages, float ox, float oy, u8 terrainBrightness);

} }
