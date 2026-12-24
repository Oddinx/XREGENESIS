#pragma once

#include "player.h"

bool playerUpdateKick(Player& player, const PlayerInput& input, float dt, int wasOnGround, float previousFeet);
bool playerKickPodDemo(Player& player, int ticks, const char*& pose);
