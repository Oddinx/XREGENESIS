#pragma once

#include <citro2d.h>

#include "enemy_shot.h"
#include "enemy_types.h"
#include "player.h"

struct EnemyShotView
{
	float x, y;
	bool missile;
	bool impact;
};

void enemiesReset(bool startInIntroRoom);
void enemiesUpdate(const Player* player, float dt);
void enemiesDamagePlayer(Player* player);
int enemiesActiveCount();
bool enemiesShotAt(int index, EnemyShotView& view);

void enemiesDraw(const C2D_Image* images, float offsetX, float offsetY);
