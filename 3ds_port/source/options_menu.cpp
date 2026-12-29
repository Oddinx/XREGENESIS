#include "options_menu.h"

#include <algorithm>

#include "audio.h"
#include "game_state.h"
#include "game_view.h"
#include "loc.h"
#include "main_menu_art.h"

namespace optionsMenu {
namespace {

using namespace mainMenuArt;

constexpr bool GameOptions::*VIDEO_OPTIONS[] = {
	&GameOptions::environmentParticles, &GameOptions::lights,
	&GameOptions::displayFps, &GameOptions::lowHealthPulse,
};
enum Category { Video, Language, Saves, Exit, CategoryCount };
constexpr int VIDEO_ROW_COUNT = countOf(optionVideoY);
static_assert(VIDEO_ROW_COUNT == countOf(VIDEO_OPTIONS) + 1, "Video rows include Exit");
static_assert(countOf(optionCategories[0]) == CategoryCount && countOf(optionVideoRows[0]) == VIDEO_ROW_COUNT,
              "Options artwork matches the selector");
static_assert(countOf(optionCategories) == int(LanguageId::Count) && countOf(optionVideoRows) == int(LanguageId::Count) &&
              countOf(optionLanguageValues) == int(LanguageId::Count) && countOf(optionSaveNotice) == int(LanguageId::Count),
              "Each language has artwork for Options");
constexpr int FADE_IN_STEP = 9;
constexpr int FADE_OUT_STEP = 15;

GameOptions s_initial, s_options;
LanguageId s_initialLanguage;
int s_row, s_fade, s_ticks;
bool s_onVideo, s_saveFailed;
Event s_pending, s_failedDestination;

void close(Event destination)
{
	bool changed = false;
	for (const auto setting : VIDEO_OPTIONS)
		changed |= s_initial.*setting != s_options.*setting;
	const bool visualsSaved = !changed || gameStateSaveOptions(s_options);
	if (visualsSaved)
		s_initial = s_options;
	const bool languageSaved = locGetLanguage() == s_initialLanguage || gameStateSaveLanguage();
	if (languageSaved)
		s_initialLanguage = locGetLanguage();
	if (!visualsSaved || !languageSaved)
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
		case Video:
			s_onVideo = true;
			s_row = 0;
			audioPlaySfx(SFX_TEXT);
			break;
		case Saves:
			close(Event::Slots);
			break;
		case Exit:
			close(Event::Main);
			break;
	}
}

void changeLanguage(int direction)
{
	const int count = int(LanguageId::Count);
	int next = int(locGetLanguage());
	for (int i = 0; i < count; ++i)
	{
		next = (next + direction + count) % count;
		if (locSetLanguage(LanguageId(next)))
		{
			audioPlaySfx(i ? SFX_MENU_DENY : SFX_TEXT);
			return;
		}
	}
}

void drawOption(const MenuImage& art, u32 color)
{
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color, 1.0f);
	C2D_DrawImageAt(mainMenuArt::image(art.rect), VIEW_X + art.x, VIEW_Y + art.y, 0.3f, &tint);
}

} // namespace

void open()
{
	s_initial = s_options = gameStateOptions();
	s_initialLanguage = locGetLanguage();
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
		{
			locSetLanguage(s_initialLanguage);
			s_options = s_initial;
			s_pending = Event::Main;
		}
		else if (down & (KEY_A | KEY_START))
			close(s_failedDestination);
		return Event::None;
	}
	const int horizontal = dx ? dx : bool(down & KEY_DRIGHT) - bool(down & KEY_DLEFT);
	const bool confirm = down & (KEY_A | KEY_START);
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
	else if (!s_onVideo && s_row == Language && (horizontal || confirm))
		changeLanguage(horizontal < 0 ? -1 : 1);
	else if (confirm || (s_onVideo && s_row < countOf(VIDEO_OPTIONS) && horizontal))
		select();
	else
	{
		if (!dy)
			dy = bool(down & KEY_DDOWN) - bool(down & KEY_DUP);
		if (dy)
		{
			const int count = s_onVideo ? VIDEO_ROW_COUNT : CategoryCount;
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
	const unsigned language = unsigned(locGetLanguage());
	const MenuImage* rows = s_onVideo ? optionVideoRows[language] : optionCategories[language];
	const int count = s_onVideo ? VIDEO_ROW_COUNT : CategoryCount;
	C2D_SetTintMode(C2D_TintMult);
	for (int i = 0; i < count; ++i)
	{
		const bool selected = i == s_row;
		drawOption(rows[i], selected ? C2D_Color32(255, 255, 255, 255) : optionBlue);
		if (!s_onVideo && i == Language)
			drawOption(optionLanguageValues[language], selected ? C2D_Color32(251, 209, 78, 255) : optionBlue);
		if (s_onVideo && i < countOf(VIDEO_OPTIONS))
		{
			const int index = (s_options.*VIDEO_OPTIONS[i] ? 2 : 0) + selected;
			mainMenuArt::draw({ optionsCheckboxes[index], optionsCheckboxX - 4, optionVideoY[i] + 2 }, 0.3f);
		}
	}
	if (s_saveFailed)
		for (const auto& line : optionSaveNotice[language])
			mainMenuArt::draw(line, 0.4f);
	C2D_SetTintMode(C2D_TintSolid);
	endFrame(s_fade);
}

} // namespace optionsMenu
