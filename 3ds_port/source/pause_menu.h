/* The pause menu: its options, its pre-parsed texts and its drawing. */
#pragma once

#include <citro2d.h>

#include "stage_flow.h"

namespace pausemenu {

enum PauseOption
{
	PAUSE_RESUME,
	PAUSE_RESTART_CHECKPOINT,
	PAUSE_WARP,
	PAUSE_RESTART_STAGE,
	PAUSE_INVINCIBLE,
	PAUSE_ALL_WEAPONS,
	PAUSE_ZERO_SWAP,
	PAUSE_CHIPS,
	PAUSE_HADOUKEN_POD,
	PAUSE_LIGHTS,
	PAUSE_LEGACY_STAGE_SELECT,
	PAUSE_STAGE_SELECT,
	PAUSE_EXIT,
	PAUSE_OPTION_COUNT
};

struct PauseText
{
	C2D_Text title;
	C2D_Text options[PAUSE_OPTION_COUNT];
	C2D_Text warps[gameflow::WARP_COUNT];
	C2D_Text invincible[2];  /* OFF, ON: debug toggles, see game_state.h */
	C2D_Text allWeapons[2];
	C2D_Text zeroSwap[3]; /* OFF, ON for this session, unlocked in the slot */
	C2D_Text legacyStageSelect[2];
	C2D_Text chips[2];
	C2D_Text hadoukenPod[2];
	C2D_Text lights[2];
	C2D_Text controls;
};

C2D_TextBuf loadPauseText(PauseText& text);
void drawPauseMenu(const PauseText& text, int selection, int warp);

} // namespace pausemenu
