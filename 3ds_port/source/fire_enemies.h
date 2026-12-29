#pragma once

#include <citro2d.h>

#include "player.h"

struct FeBarSolid
{
	float x;
	float left, top, right, bottom;
};

void feEnemiesReset();
void feEnemiesUpdate(const Player& player, float dt, int activeCheckpoint, float focusX, float focusY);
int feEnemiesBarSolids(FeBarSolid* out, int maxOut);
void feEnemiesDamagePlayer(Player* player);

// Crushes every enemy overlapping the rectangle (moving walls).
void feEnemiesKillInRect(float left, float top, float right, float bottom);

void feEnemiesDraw(const C2D_Image* images, float ox, float oy);
void feEnemiesSubmitLights();
void feEnemiesDrawFlames(float ox, float oy);
