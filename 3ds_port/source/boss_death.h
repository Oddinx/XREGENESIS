/* Shared boss death sequence (Godot BossBase + BossDeathFx + BossDeathWhite).
 * Reusable across all stage bosses (Mavericks, mid-bosses, Sigma) without per-boss duplication. */
#pragma once

#include <citro2d.h>

void bossDeathReset();
void bossDeathStart(float centerX, float centerY, int dyingTicks = 330, int hitstopTicks = 48,
                    bool whiteFade = true, bool radialFx = true, bool playOutro = true);
void bossDeathStartExitTeleport();

bool bossDeathActive();
bool bossDeathHitstop();
bool bossDeathFinished();
bool bossDeathSpriteHidden();
bool bossDeathSpriteTint(C2D_ImageTint& outTint);
const char* bossDeathPlayerAnim();
bool bossDeathPlayerHidden();
bool bossDeathStageClear();

void bossDeathUpdate(float dt, float playerX, float playerY);
void bossDeathDrawBackdrop(float viewX, float viewY, float viewWidth, float viewHeight);
void bossDeathDraw(float offsetX, float offsetY);
void bossDeathDrawLights(float offsetX, float offsetY, C2D_Image radialLight);
