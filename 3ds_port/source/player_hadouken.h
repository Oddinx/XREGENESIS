#pragma once

#include "player.h"

void playerHadoukenReset();
bool playerUpdateHadouken(Player& player, const PlayerInput& input, float dt, int wasOnGround, float previousFeet);
bool playerHadoukenPodDemo(Player& player, int ticks, const char*& pose);
