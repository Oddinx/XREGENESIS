#pragma once

#include "enemy_shot.h"

namespace copterBomb {

constexpr float RADIUS = 7.0f;

enum class Ground { TopSurface, SolidBody };

struct Rules
{
	Ground ground;
	bool explodeOnTouch;
	void (*explosion)(float x, float y);
};

void drop(EnemyShotKind kind, float x, float y, float playerX, float playerY);
bool isFalling(const Shot& shot);
void update(Shot& shot, float dt, const Rules& rules);
void touch(Shot& shot, Player* player, float damageSourceX, const Rules& rules);
void detonate(Shot& shot, const Rules& rules);
void draw(const Shot& shot, const C2D_Image* images, float ox, float oy);

}
