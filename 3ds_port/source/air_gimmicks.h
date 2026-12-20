#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace air { namespace gimmicks {

bool load();
void exit();
void reset(const Player& player);
void update(Player& player, bool worldFrozen, bool controlsLocked);
void advanceAmbientRotors(float dt);
void damagePlayer(Player* player);

// Queue the Air boss's drop_platforms signal for the next live frame.
void dropPlatforms();

void trace(BusterSweep& sweep);
int hp(int index);
bool hit(int index, int damage, WeaponId weapon);

void draw(float offsetX, float offsetY, const Player& player);
void drawSmallRotors(float offsetX, float offsetY);
void drawWarnings(float offsetX, float offsetY);
void drawWindTurbines(float x, float y, float repeatX);
C2D_Image debrisImage(int rect);

} } // namespace air::gimmicks
