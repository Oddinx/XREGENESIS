#pragma once

#include <stdint.h>
#include <citro2d.h>

#include "collision_rect.h"
#include "player.h"

struct DialogLine;

struct UpgradePodDialog
{
	const DialogLine* lines;
	int count;
};

template <int N>
constexpr UpgradePodDialog upgradePodDialog(const DialogLine (&lines)[N])
{
	return { lines, N };
}

struct UpgradePodDef
{
	float x, y;
	bool mirrored;
	uint32_t upgrade;
	int cost;
	UpgradePodDialog intro, locked, unlocked;
	float installOffsetX;
	const char* installingAnim;
	const char* installedAnim;
	void (*onPaidInstall)();  // Optional chip settlement after a regular purchase.
	bool (*updateDemo)(Player&, int ticks, const char*& pose);
};

// Bind only when loading a stage. The definition must outlive the stage.
bool upgradePodLoad(const UpgradePodDef& def);
void upgradePodExit();
void upgradePodReset();
void upgradePodSetActive(bool active, bool freeInstall);
bool upgradePodActive();

// True for frames owned by the pod, including the frame that returns control.
bool upgradePodUpdate(Player& player, bool canTrigger, int playerFrame);
const char* upgradePodPlayerAnim();
constexpr int UPGRADE_POD_SOLID_COUNT = 2;
bool upgradePodSolids(collision::Rect (&rects)[UPGRADE_POD_SOLID_COUNT]);
using UpgradePodShellDraw = void (*)(C2D_Image, const C2D_DrawParams&, int glowFrame);
void upgradePodDraw(float ox, float oy, UpgradePodShellDraw drawShell = nullptr);
void upgradePodDrawEffects(float ox, float oy);
