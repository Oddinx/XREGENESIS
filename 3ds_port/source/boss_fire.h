#pragma once

#include <citro2d.h>
#include "game_state.h"
#include "player.h"
#include "tex_loader.h"

struct BusterSweep;

struct FireBossRematchArena
{
	float spawnX, spawnY;
	float minPlayerX;
	int bgmTrack;
};

bool fireBossLoad(TextureMemory memory = TextureMemory::Vram);
void fireBossExit();
void fireBossReset();
void fireBossStartRematch(const FireBossRematchArena& arena);
void fireBossClearRematch();
bool fireBossWarningActive();
bool fireBossFreezesWorld();
bool fireBossRematchStartedDying();
bool fireBossRematchFinished();
void fireBossUpdate(Player& player, float dt, int activeCheckpoint, bool worldFrozen = false);
void fireBossDamagePlayer(Player& player);
bool fireBossLocksControls();
void fireBossOverrideInput(PlayerInput& input, const Player& player);
void fireBossLimitPlayer(Player& player);
bool fireBossStageClear();

void fireBossTraceBuster(BusterSweep& sweep);
int fireBossBusterHp(int index);
void fireBossApplyBuster(int index, int damage, WeaponId weapon);

void fireBossDraw(float offsetX, float offsetY);
void fireBossDrawForeground(float offsetX, float offsetY);
void fireBossDrawHud(float viewX, float viewY, float viewWidth);
void fireBossDrawLights(float offsetX, float offsetY, C2D_Image radialLight);
void fireBossDrawOverlay(float viewX, float viewY, float viewWidth, float viewHeight);
C2D_Image fireBossImage(int rect);
