/* Shared boss death sequence (Godot BossBase + BossDeathFx + BossDeathWhite).
 * Reusable across all stage bosses (Mavericks, mid-bosses, Sigma) without per-boss duplication. */
#pragma once

#include <citro2d.h>

struct BossDeathPresentation
{
	int whiteFullTick, whiteReleaseTick, whiteClearTick;
	void (*drawRays)(float x, float y, int tick);
};

void bossDeathReset();
void bossDeathStart(float centerX, float centerY, int dyingTicks = 330, int hitstopTicks = 48,
                    bool whiteFade = true, bool radialFx = true, bool playOutro = true,
                    bool genericEffects = true, const BossDeathPresentation* presentation = nullptr);
void bossDeathSetCenter(float centerX, float centerY);
void bossDeathStartExitTeleport(bool keepDeathPresentation = false);

bool bossDeathActive();
bool bossDeathHitstop();
bool bossDeathFinished();
int bossDeathElapsedTicks(); // Negative during hitstop.
bool bossDeathSpriteHidden();
bool bossDeathSpriteTint(C2D_ImageTint& outTint);
const char* bossDeathPlayerAnim();
bool bossDeathPlayerHidden();
bool bossDeathStageClear();

void bossDeathUpdate(float dt, float playerX, float playerY);
void bossDeathDrawBackdrop(float viewX, float viewY, float viewWidth, float viewHeight);
void bossDeathDraw(float offsetX, float offsetY);
void bossDeathDrawLights(float offsetX, float offsetY, C2D_Image radialLight);
