#pragma once

#include <citro2d.h>

#include "game_state.h"
#include "player.h"

struct BusterSweep;

namespace snow { namespace gimmicks {

bool load();
void exit();
void reset(int checkpoint);
void update(const Player& player, int checkpoint);
void damagePlayer(Player* player);

void trace(BusterSweep& sweep);
int hp(int index);
void hit(int index, int damage, WeaponId weapon);

void drawBack(float ox, float oy);
void draw(float ox, float oy);
C2D_Image image(int rect);

} } // namespace snow::gimmicks
