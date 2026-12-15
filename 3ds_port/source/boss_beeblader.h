#pragma once

#include <citro2d.h>
#include "game_state.h"
#include "player.h"

struct BusterSweep;

bool beeBladerLoad();
void beeBladerExit();
void beeBladerReset(bool pastEncounter);
void beeBladerUpdate(Player& player, float dt);
void beeBladerDamagePlayer(Player& player);
bool beeBladerLocksControls();
float beeBladerLimitPlayerX(const Player& player, float nextX);

void beeBladerTraceBuster(BusterSweep& sweep);
int beeBladerBusterHp();
void beeBladerApplyBuster(int damage, WeaponId weapon);

C2D_Image beeBladerImage(int rect);
void beeBladerDraw(float offsetX, float offsetY);
void beeBladerDrawBrokenBridge(float x, float y);
