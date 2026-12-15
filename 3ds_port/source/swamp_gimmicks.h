#pragma once

#include <citro2d.h>

#include "player.h"

struct BusterSweep;

namespace swamp { namespace gimmicks {

bool load();
void exit();
void reset();
void stepBodies(Player& player, float dt);
void stepEffects(Player& player, float dt);
float horizontalScale(const Player& player);
void adjustFall(Player& player, float dt, bool wasOnGround);

void trace(BusterSweep& sweep);
int hp(int index);
void hit(int index, int damage);

void drawBack(float ox, float oy);
void drawBoxes(float ox, float oy);
void drawAcid(float ox, float oy);
void drawWater(float ox, float oy);
C2D_Image image(int rect);

} } // namespace swamp::gimmicks
