#pragma once

#include <citro2d.h>
#include "game_state.h"
#include "player.h"

struct BusterSweep;

bool introBossLoad();
void introBossExit();
void introBossReset(bool past);
void introBossUpdate(Player& player, float dt, int activeCheckpoint);
void introBossDamagePlayer(Player& player);
bool introBossLocksControls();

void introBossTraceBuster(BusterSweep& sweep);
int introBossBusterHp(int slot);
void introBossApplyBuster(int slot, int damage, WeaponId weapon);

bool introBossDebug(char* out, int size);
C2D_Image introBossImage(int rect);
void introBossDraw(float offsetX, float offsetY);
void introBossDrawBackdrop(float viewX, float viewY, float viewWidth, float viewHeight);
void introBossDrawHud(float viewX, float viewY, float viewWidth);
void introBossDrawOverlay(float viewX, float viewY, float viewWidth, float viewHeight);
