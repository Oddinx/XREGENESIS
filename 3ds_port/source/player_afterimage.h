#pragma once

#include "game_state.h"

struct Player;

struct PlayerAfterimage
{
	float x, y;
	uint32_t upgrades;
	WeaponId weapon;
	int animation, frame, facing;
	uint8_t alpha;
};

constexpr int PLAYER_AFTERIMAGE_COUNT = 2;
using PlayerAfterimages = PlayerAfterimage[PLAYER_AFTERIMAGE_COUNT];

void playerAfterimagesReset();
void playerAfterimagesUpdate(const Player& player, int animation, int frame, bool allowTrail);
const PlayerAfterimages& playerAfterimages();
