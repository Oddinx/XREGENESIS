#pragma once

#include <citro2d.h>

#include "player.h"

namespace air::enemies {

bool load();
void exit();
void reset(int checkpoint, const Player& player);
void update(const Player* player, float dt, int checkpoint);
void damagePlayer(Player* player);
void draw(const C2D_Image* gameplayImages, float ox, float oy);
C2D_Image image(int rect);

}
