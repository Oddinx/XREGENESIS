#pragma once

#include "player.h"

bool playerUpdatePunch(Player& player, const PlayerInput& input, float dt, int wasOnGround, float previousFeet);
bool playerPunchPodDemo(Player& player, int ticks, const char*& pose);
