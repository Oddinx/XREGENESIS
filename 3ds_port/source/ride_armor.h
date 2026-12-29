#pragma once

#include <citro2d.h>

#include "player.h"

namespace rideArmor {

constexpr int PUNCH_HIT_WORDS = 3;
constexpr int PILOT_LAYERS = 5;

struct Cel { int rect, centerX2, centerY2; };
struct StageHooks
{
	bool (*doorActive)(int* direction, bool* walking);
	void (*damage)(Player*);
	void (*punch)(float left, float top, float right, float bottom, uint32_t* hits, int damage);
	C2D_Image (*litFrame)(int step, bool flip);
	bool (*touchesLethalTerrain)(float x, float feetY, float radius, float height);
};

void bindStage(const StageHooks* hooks);
bool canBoard(const Player& player, bool overlaps, bool& showHint, bool allowWalking = false);
void drawCel(C2D_Image image, const Cel& cel, float x, float y, bool flip,
             const C2D_ImageTint* tint = nullptr);
void drawPilot(const Cel (&layers)[PILOT_LAYERS], C2D_Image (*image)(int), float x, float y,
               bool flip, const C2D_ImageTint* tint);

}

namespace snow::enemies {

void rideReset();

}
