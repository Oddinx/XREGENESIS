#include "achievements_menu.h"

#include <algorithm>

#include "achievements.h"
#include "audio.h"
#include "audio_manifest.h"
#include "dialog.h"
#include "game_view.h"
#include "main_menu_art.h"

namespace achievementsMenu {
namespace {

#include "achievements_menu_data.h"

enum { TITLE, TRACK, THUMB, BADGE, RECT_COUNT };
static_assert(RECT_COUNT == sizeof(achievementMenuRects) / sizeof(*achievementMenuRects), "Each menu sprite has a rectangle");
constexpr int LIST_X = VIEW_X + 24, LIST_Y = VIEW_Y + 42;
constexpr int LIST_HEIGHT = 165, LINE_HEIGHT = 13, ROW_GAP = 2;
constexpr int BAR_X = VIEW_RIGHT - 18, TEXT_WIDTH = BAR_X - LIST_X - 4;
constexpr int SCROLL_PIXELS_PER_SECOND = 250;

Tex3DS_SubTexture s_rects[RECT_COUNT];
sigma4::BossAtlas s_atlas = { {}, s_rects, nullptr, nullptr, nullptr };
struct Row { int y, height, descriptionX; const char* title; const char* description; bool unlocked, wraps; };
Row s_rows[ACHIEVEMENT_COUNT];
int s_scroll60, s_totalHeight, s_fade;
bool s_returning;

void layoutRows()
{
	int y = 0;
	for (int i = 0; i < ACHIEVEMENT_COUNT; ++i)
	{
		const auto id = AchievementId(i);
		const auto& info = achievementsInfo(id);
		const bool unlocked = achievementsIsUnlocked(id);
		const auto* title = locGet(info.title);
		const auto* description = unlocked ? locGet(info.description) : "???";
		const int descriptionX = dialogLabelWidth(title) + dialogLabelWidth(" - ");
		const bool wraps = descriptionX + dialogLabelWidth(description) > TEXT_WIDTH;
		const int height = LINE_HEIGHT * (wraps ? 1 + dialogLabelRows(description, TEXT_WIDTH) : 1);
		s_rows[i] = { y, height, descriptionX, title, description, unlocked, wraps };
		y += height + ROW_GAP;
	}
	s_totalHeight = y;
}

void drawRows(int scroll)
{
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - LIST_Y - LIST_HEIGHT, TOP_WIDTH - BAR_X,
	               TOP_HEIGHT - LIST_Y, TOP_WIDTH - VIEW_X);
	for (int i = 0; i < ACHIEVEMENT_COUNT; ++i)
	{
		const auto& row = s_rows[i];
		const int y = row.y - scroll;
		if (y + row.height <= 0 || y >= LIST_HEIGHT)
			continue;
		const int top = LIST_Y + y;
		const u32 color = row.unlocked ? C2D_Color32(255, 255, 255, 255) : C2D_Color32(116, 116, 116, 255);
		if (row.unlocked)
			C2D_DrawImageAt(s_atlas.image(BADGE), LIST_X - 15, top + 1, 0.2f);
		dialogDrawLabel(row.title, LIST_X, top, 0.3f, color);
		dialogDrawLabel(" - ", LIST_X + dialogLabelWidth(row.title), top, 0.3f, color);
		if (row.wraps)
			dialogDrawParagraph(row.description, LIST_X, top + LINE_HEIGHT, TEXT_WIDTH, LINE_HEIGHT, 0.3f, color);
		else
			dialogDrawLabel(row.description, LIST_X + row.descriptionX, top, 0.3f, color);
	}
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
}

void drawScrollbar(int scroll)
{
	const auto track = s_atlas.image(TRACK), thumb = s_atlas.image(THUMB);
	const int height = LIST_HEIGHT * LIST_HEIGHT / s_totalHeight;
	const int offset = (LIST_HEIGHT - height) * scroll / (s_totalHeight - LIST_HEIGHT);
	C2D_DrawImageAt(track, BAR_X, LIST_Y, 0.2f, nullptr, 1.0f, float(LIST_HEIGHT) / track.subtex->height);
	C2D_DrawImageAt(thumb, BAR_X, LIST_Y + offset, 0.3f, nullptr, 1.0f, float(height) / thumb.subtex->height);
}

} // namespace

bool load()
{
	// BossAtlas loads RGBA5551 textures into linear RAM with nearest filtering.
	if (!s_atlas.load("romfs:/achievements_menu.t3x", achievementMenuRects, RECT_COUNT))
		return false;
	layoutRows();
	s_scroll60 = 0;
	s_fade = 255;
	s_returning = false;
	audioSetBgm(ACHIEVEMENTS_BGM_TRACK);
	return true;
}

void unload()
{
	if (s_atlas.tex.data)
		C3D_FrameSync();
	s_atlas.release();
}

bool update(u32 down, u32 held, int circleY)
{
	if (s_returning)
	{
		s_fade = std::min(255, s_fade + 15);
		return s_fade == 255;
	}
	s_fade = std::max(0, s_fade - 9);
	if (down & KEY_B)
	{
		s_returning = true;
		audioPlaySfx(SFX_TEXT);
	}
	const int digital = bool(held & KEY_DDOWN) - bool(held & KEY_DUP);
	const int direction = digital ? digital : (circleY < -45) - (circleY > 45);
	s_scroll60 = std::max(0, std::min(s_scroll60 + direction * SCROLL_PIXELS_PER_SECOND,
	                                  60 * (s_totalHeight - LIST_HEIGHT)));
	return false;
}

void draw(C3D_RenderTarget* target)
{
	if (!mainMenuArt::beginFrame(target))
		return;
	if (locGetLanguage() == LanguageId::EN)
	{
		const auto title = s_atlas.image(TITLE);
		C2D_DrawImageAt(title, VIEW_CENTER_X - title.subtex->width / 2, VIEW_Y + 13, 0.2f);
	}
	else
		dialogDrawParagraph(locGet(LocKey::achievements), VIEW_X, VIEW_Y + 17, VIEW_WIDTH, LINE_HEIGHT,
		                    0.2f, C2D_Color32(255, 225, 111, 255), true);
	const int scroll = s_scroll60 / 60;
	drawRows(scroll);
	drawScrollbar(scroll);
	mainMenuArt::endFrame(s_fade);
}

} // namespace achievementsMenu
