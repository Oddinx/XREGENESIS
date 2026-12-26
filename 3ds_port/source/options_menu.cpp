#include "options_menu.h"

#include <algorithm>

#include "audio.h"
#include "game_state.h"
#include "game_view.h"
#include "main_menu_art.h"

namespace optionsMenu {
namespace {

using namespace mainMenuArt;

constexpr bool GameOptions::*VIDEO_OPTIONS[] = {
	&GameOptions::environmentParticles, &GameOptions::lights,
	&GameOptions::displayFps, &GameOptions::lowHealthPulse,
};
static_assert(countOf(optionVideoRows) == countOf(VIDEO_OPTIONS) + 1, "Video rows include Exit");
static_assert(countOf(optionCategories) == 3, "Options lists Video, Save Management and Exit");
constexpr int FADE_IN_STEP = 9;
constexpr int FADE_OUT_STEP = 15;

GameOptions s_initial, s_options;
int s_row, s_fade, s_ticks;
bool s_onVideo, s_saveFailed;
Event s_pending, s_failedDestination;

void close(Event destination)
{
	bool changed = false;
	for (const auto setting : VIDEO_OPTIONS)
		changed |= s_initial.*setting != s_options.*setting;
	if (changed && !gameStateSaveOptions(s_options))
	{
		s_saveFailed = true;
		s_failedDestination = destination;
		audioPlaySfx(SFX_MENU_DENY);
		return;
	}
	s_saveFailed = false;
	s_pending = destination;
	audioPlaySfx(SFX_TEXT);
}

void select()
{
	if (s_onVideo)
	{
		if (s_row < countOf(VIDEO_OPTIONS))
			s_options.*VIDEO_OPTIONS[s_row] = !(s_options.*VIDEO_OPTIONS[s_row]);
		else
		{
			s_onVideo = false;
			s_row = 0;
		}
		audioPlaySfx(SFX_TEXT);
		return;
	}
	switch (s_row)
	{
		case 0:
			s_onVideo = true;
			s_row = 0;
			audioPlaySfx(SFX_TEXT);
			break;
		case 1:
			close(Event::Slots);
			break;
		case 2:
			close(Event::Main);
			break;
	}
}

} // namespace

void open()
{
	s_initial = s_options = gameStateOptions();
	s_row = s_ticks = 0;
	s_onVideo = s_saveFailed = false;
	s_fade = 255;
	s_pending = Event::None;
	audioSetBgm(-1);
}

Event update(u32 down, int dx, int dy)
{
	++s_ticks;
	if (s_pending != Event::None)
	{
		s_fade = std::min(255, s_fade + FADE_OUT_STEP);
		return s_fade == 255 ? s_pending : Event::None;
	}
	s_fade = std::max(0, s_fade - FADE_IN_STEP);
	if (s_fade > 128)
		return Event::None;

	if (s_saveFailed)
	{
		if (down & KEY_B)
			s_pending = Event::Main;
		else if (down & (KEY_A | KEY_START))
			close(s_failedDestination);
		return Event::None;
	}
	if (down & KEY_B)
	{
		if (s_onVideo)
		{
			s_onVideo = false;
			s_row = 0;
			audioPlaySfx(SFX_TEXT);
		}
		else
			close(Event::Main);
	}
	else if ((down & (KEY_A | KEY_START)) ||
	         (s_onVideo && s_row < countOf(VIDEO_OPTIONS) && (dx || (down & (KEY_DLEFT | KEY_DRIGHT)))))
		select();
	else
	{
		if (!dy)
			dy = bool(down & KEY_DDOWN) - bool(down & KEY_DUP);
		if (dy)
		{
			const int count = s_onVideo ? countOf(optionVideoRows) : countOf(optionCategories);
			s_row = (s_row + dy + count) % count;
			audioPlaySfx(SFX_MENU_CURSOR);
		}
	}
	return Event::None;
}

void draw(C3D_RenderTarget* target)
{
	if (!beginFrame(target))
		return;
	if (s_options.environmentParticles)
		for (const auto& emitter : optionDust)
			drawDust(emitter, s_ticks * STEP_TIME, u32(emitter.x), C2D_Color32(102, 155, 188, 155));
	mainMenuArt::draw(optionsTitle[0], 0.2f);
	const auto* rows = s_onVideo ? optionVideoRows : optionCategories;
	const int count = s_onVideo ? countOf(optionVideoRows) : countOf(optionCategories);
	for (int i = 0; i < count; ++i)
	{
		const bool selected = i == s_row;
		mainMenuArt::draw(selected ? rows[i].active : rows[i].normal, 0.3f);
		if (s_onVideo && i < countOf(VIDEO_OPTIONS))
		{
			const int index = (s_options.*VIDEO_OPTIONS[i] ? 2 : 0) + selected;
			mainMenuArt::draw({ optionsCheckboxes[index], optionsCheckboxX - 4, rows[i].y + 2 }, 0.3f);
		}
	}
	if (s_saveFailed)
		mainMenuArt::draw(optionSaveFailed[0], 0.4f);
	endFrame(s_fade);
}

} // namespace optionsMenu
