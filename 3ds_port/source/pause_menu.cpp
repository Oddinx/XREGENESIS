/* The pause menu: its options, its pre-parsed texts and its drawing. */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <array>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "boss_intro.h"
#include "boss_vile.h"
#include "camera.h"
#include "dialog.h"
#include "enemies.h"
#include "fire_entities.h"
#include "fire_progression.h"
#include "game_state.h"
#include "game_view.h"
#include "gameplay_anims.h"
#include "intro_progression.h"
#include "menu.h"
#include "pause_menu.h"
#include "pickups.h"
#include "player.h"
#include "props.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_manager.h"
#include "vfx.h"
#include "weapons.h"
#include "menu.h"

using namespace gameview;
using namespace gameflow;

namespace pausemenu {

/* Fit the options between the title and the separator line, 146 px apart. */
static constexpr float ROW_PITCH = 146.0f / PAUSE_OPTION_COUNT;
static constexpr float ROW_BASELINE = 10.0f;

C2D_TextBuf loadPauseText(PauseText& text)
{
	static const char* const labels[PAUSE_OPTION_COUNT] = {
		"RESUME", "RESTART CHECKPOINT", "WARP", "RESTART STAGE", "INVINCIBLE", "ALL WEAPONS",
		"ZERO SWAP", "CHIPS", "HADOUKEN POD", "LIGHTS", "LEGACY STAGE SELECT", "STAGE SELECT", "EXIT TO HBL"
	};
	// Parse the static labels once using the shared system font.
	constexpr int WARP_LABEL_LENGTH = 40;
	C2D_TextBuf buffer = C2D_TextBufNew(512 + WARP_COUNT * WARP_LABEL_LENGTH);
	if (!buffer)
		return nullptr;
	C2D_TextParse(&text.title, buffer, "PAUSED");
	for (int i = 0; i < PAUSE_OPTION_COUNT; ++i)
		C2D_TextParse(&text.options[i], buffer, labels[i]);
	static char labelsWarp[WARP_COUNT][WARP_LABEL_LENGTH];
	for (int i = 0; i < WARP_COUNT; ++i)
	{
		snprintf(labelsWarp[i], sizeof(labelsWarp[i]), "WARP: < %s >",
		         warpTargetByGlobalIndex(i).name);
		C2D_TextParse(&text.warps[i], buffer, labelsWarp[i]);
	}
	C2D_TextParse(&text.invincible[0], buffer, "INVINCIBLE: < OFF >");
	C2D_TextParse(&text.invincible[1], buffer, "INVINCIBLE: < ON >");
	C2D_TextParse(&text.allWeapons[0], buffer, "ALL WEAPONS: < OFF >");
	C2D_TextParse(&text.allWeapons[1], buffer, "ALL WEAPONS: < ON >");
	C2D_TextParse(&text.zeroSwap[0], buffer, "ZERO SWAP: < OFF >");
	C2D_TextParse(&text.zeroSwap[1], buffer, "ZERO SWAP: < ON >");
	C2D_TextParse(&text.zeroSwap[2], buffer, "ZERO SWAP: UNLOCKED");
	C2D_TextParse(&text.chips[0], buffer, "CHIPS: < REAL >");
	C2D_TextParse(&text.chips[1], buffer, "CHIPS: < ALL >");
	C2D_TextParse(&text.hadoukenPod[0], buffer, "HADOUKEN POD: < OFF >");
	C2D_TextParse(&text.hadoukenPod[1], buffer, "HADOUKEN POD: < ON >");
	C2D_TextParse(&text.lights[0], buffer, "LIGHTS: < OFF >");
	C2D_TextParse(&text.lights[1], buffer, "LIGHTS: < ON >");
	C2D_TextParse(&text.legacyStageSelect[0], buffer, "LEGACY STAGE SELECT: < OFF >");
	C2D_TextParse(&text.legacyStageSelect[1], buffer, "LEGACY STAGE SELECT: < ON >");
	C2D_TextParse(&text.controls, buffer, "UP/DOWN MOVE  LEFT/RIGHT CHANGE  A SELECT");
	return buffer;
}

void drawPauseMenu(const PauseText& text, int selection, int warp)
{
	const float left = VIEW_CENTER_X - 110.0f;
	const float top = VIEW_CENTER_Y - 104.0f;
	const float width = 220.0f;
	const float height = 208.0f;
	const float depth = 0.3f;
	const u32 cyan = C2D_Color32(114, 222, 255, 255);
	const u32 white = C2D_Color32(235, 243, 255, 255);
	const u32 muted = C2D_Color32(168, 193, 219, 255);

	drawRect(VIEW_X + 1, VIEW_Y + 1, VIEW_WIDTH - 2, VIEW_HEIGHT - 2,
	         C2D_Color32(3, 8, 17, 162), depth);
	drawRect(left, top, width, height, C2D_Color32(72, 121, 162, 255), depth);
	drawRect(left + 1, top + 1, width - 2, height - 2, C2D_Color32(9, 21, 39, 250), depth);
	drawRect(left + 1, top + 1, width - 2, 2, cyan, depth);
	const float rowTop = top + 34;
	drawRect(left + 8, rowTop + ROW_PITCH * selection, width - 16, ROW_PITCH - 2,
	         C2D_Color32(27, 64, 97, 255), depth);
	drawRect(left + 8, rowTop + ROW_PITCH * selection, 2, ROW_PITCH - 2, cyan, depth);
	drawRect(left + 12, top + 180, width - 24, 1, C2D_Color32(72, 121, 162, 255), depth);

	const u32 baseline = C2D_WithColor | C2D_AtBaseline;
	C2D_DrawText(&text.title, baseline | C2D_AlignCenter, VIEW_CENTER_X, top + 27,
	             depth, 0.7f, 0.7f, cyan);
	for (int i = 0; i < PAUSE_OPTION_COUNT; ++i)
	{
		const C2D_Text* label = &text.options[i];
		switch (i)
		{
			case PAUSE_WARP: label = &text.warps[warpBase() + warp]; break;
			case PAUSE_INVINCIBLE: label = &text.invincible[gameState.debugInvincible]; break;
			case PAUSE_ALL_WEAPONS: label = &text.allWeapons[gameState.debugAllWeapons]; break;
			case PAUSE_ZERO_SWAP: label = &text.zeroSwap[gameStateZeroUnlocked() ? 2 : int(gameState.debugZeroSwap)]; break;
			case PAUSE_CHIPS: label = &text.chips[gameState.debugAllChips]; break;
			case PAUSE_HADOUKEN_POD: label = &text.hadoukenPod[gameStateDebugHadoukenPod]; break;
			case PAUSE_LIGHTS: label = &text.lights[gameState.lightsEnabled]; break;
			case PAUSE_LEGACY_STAGE_SELECT: label = &text.legacyStageSelect[menuLegacyStageSelect]; break;
			default: break;
		}
		C2D_DrawText(label, baseline, left + 21, rowTop + ROW_BASELINE + ROW_PITCH * i,
		             depth, 0.46f, 0.46f, i == selection ? white : muted);
	}
	C2D_DrawText(&text.controls, baseline | C2D_AlignCenter, VIEW_CENTER_X, top + 198,
	             depth, 0.38f, 0.38f, muted);
}

} // namespace pausemenu
