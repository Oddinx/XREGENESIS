#pragma once

#include <citro2d.h>
#include "game_state.h"
#include "player.h"

struct BusterSweep;

bool vileLoad();
void vileExit();
void vileReset();
void vileOverrideInput(PlayerInput& input, const Player& player);
bool vileLocksControls();
void vileLimitPlayer(Player& player);
void vileUpdate(Player& player, float dt);
void vileDamagePlayer(Player& player);
bool vileStageClear();
// Closing scene pose of X: 0 none, 1 kneelDown, 2 kneeling, 3 kneelUp, 4 teleportOut, 5 gone.
int vileOutroPose();

void vileTraceBuster(BusterSweep& sweep);
int vileBusterHp();
void vileApplyBuster(int damage, WeaponId weapon);

void vileDraw(float offsetX, float offsetY);
void vileDrawHud(float viewX, float viewY, float viewWidth);
void vileDrawOverlay(float viewX, float viewY, float viewWidth, float viewHeight);
