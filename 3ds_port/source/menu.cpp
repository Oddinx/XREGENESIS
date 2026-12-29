#include <citro2d.h>
#include <cmath>
#include <string.h>

#include "audio.h"
#include "game_state.h"
#include "menu.h"
#include "menu_data.h"
#include "stage_select.h"
#include "tex_loader.h"

bool menuLegacyStageSelect = false;

namespace {

constexpr int FADE_STEP = 16;
constexpr float CX = MENU_SCREEN_W / 2.0f;
constexpr float CY = MENU_SCREEN_H / 2.0f;
constexpr int CENTER_CELL = 0;
constexpr int AIR_CELL = 1 + MAV_AIR;
constexpr int WATER_CELL = 1 + MAV_WATER;
constexpr int SPACE_CELL = 1 + MAV_SPACE;
constexpr int FIRE_CELL = 2;
constexpr int TRAIN_CELL = 1 + MAV_TRAIN;
constexpr int SWAMP_CELL = 1 + MAV_SWAMP;
constexpr int SNOW_CELL = 1 + MAV_SNOW;
constexpr int DESERT_CELL = 1 + MAV_DESERT;
constexpr int SIGMA1_CELL = 1 + MENU_BOSS_COUNT;
constexpr int SIGMA2_CELL = 2 + MENU_BOSS_COUNT;
constexpr int SIGMA3_CELL = 3 + MENU_BOSS_COUNT;
constexpr int SIGMA4_CELL = 4 + MENU_BOSS_COUNT;
constexpr int CELL_COUNT = 5 + MENU_BOSS_COUNT;

struct Cell { int x, y; const char* name; };

constexpr Cell CELLS[CELL_COUNT] = {
	{ 0, -8, "INTRO STAGE" },
	{ MENU_BOSS_SLOTS[0].x, MENU_BOSS_SLOTS[0].y, "AIR MAVERICK" },
	{ MENU_BOSS_SLOTS[1].x, MENU_BOSS_SLOTS[1].y, "FIRE MAVERICK" },
	{ MENU_BOSS_SLOTS[2].x, MENU_BOSS_SLOTS[2].y, "TRAIN MAVERICK" },
	{ MENU_BOSS_SLOTS[3].x, MENU_BOSS_SLOTS[3].y, "WATER MAVERICK" },
	{ MENU_BOSS_SLOTS[4].x, MENU_BOSS_SLOTS[4].y, "SNOW MAVERICK" },
	{ MENU_BOSS_SLOTS[5].x, MENU_BOSS_SLOTS[5].y, "DESERT MAVERICK" },
	{ MENU_BOSS_SLOTS[6].x, MENU_BOSS_SLOTS[6].y, "SPACE MAVERICK" },
	{ MENU_BOSS_SLOTS[7].x, MENU_BOSS_SLOTS[7].y, "SWAMP MAVERICK" },
	{ -168, -2, "SIGMA FORTRESS 1" },
	{ 168, -28, "SIGMA FORTRESS 2" },
	{ 168, 28, "SIGMA FORTRESS 3" },
	{ -168, 54, "SIGMA FORTRESS 4" },
};

C3D_Tex s_texture;
bool s_loaded;
Tex3DS_SubTexture s_sub[MENU_RECT_COUNT];
C2D_TextBuf s_textBuf;
C2D_Text s_textStart, s_textSelect, s_textHint, s_textSoon, s_textBack, s_textDefeated, s_textSigmaBadge, s_textSigma2Badge, s_textSigma3Badge, s_textSigma4Badge, s_textSigma2Ready, s_textSigma3Ready, s_textNames[CELL_COUNT];

MenuScreen s_screen = MENU_TITLE;
int s_titleItem, s_cell, s_ticks;
int s_fade = 255;          // black overlay alpha
bool s_fadingOut;
MenuEvent s_pending;

C2D_Image image(int id) { return { &s_texture, &s_sub[id] }; }

void draw(int id, float x, float y)
{
	C2D_DrawImageAt(image(id), std::round(x), std::round(y), 0.5f, nullptr);
}

void drawRect(float x, float y, float w, float h, u32 color)
{
	C2D_DrawRectSolid(x, y, 0.5f, w, h, color);
}

void drawText(const C2D_Text& text, float x, float y, float scale, u32 color, bool center)
{
	C2D_DrawText(&text, C2D_WithColor | C2D_AtBaseline | (center ? C2D_AlignCenter : 0),
	             x, y, 0.5f, scale, scale, color);
}

void parse(C2D_Text& text, const char* string)
{
	C2D_TextParse(&text, s_textBuf, string);
	C2D_TextOptimize(&text);
}

// Directional move on the 2D layout: nearest cell lying in the pressed direction.
int moveCell(int from, int dx, int dy)
{
	int best = from;
	int bestScore = 1 << 30;
	for (int i = 0; i < CELL_COUNT; ++i)
	{
		if (i == from)
			continue;
		const int rx = CELLS[i].x - CELLS[from].x;
		const int ry = CELLS[i].y - CELLS[from].y;
		const int along = rx * dx + ry * dy;
		if (along <= 0)
			continue;
		const int across = dx ? ry : rx;
		const int score = along * along + 3 * across * across;
		if (score < bestScore)
		{
			bestScore = score;
			best = i;
		}
	}
	return best;
}

}

bool menuLoaded() { return s_loaded || stageSelect::loaded(); }

bool menuLoad()
{
	if (!menuLegacyStageSelect)
		return stageSelect::loaded() || stageSelect::load();
	if (s_loaded)
		return true;
	if (!texLoad("romfs:/ui_menu.t3x", s_texture, TextureMemory::Vram))
		return false;
	s_loaded = true;
	for (int i = 0; i < MENU_RECT_COUNT; ++i)
	{
		const MenuRect& r = MENU_RECTS[i];
		s_sub[i] = {
			(u16)r.w, (u16)r.h,
			(float)r.x / MENU_ATLAS_SIZE, 1.0f - (float)r.y / MENU_ATLAS_SIZE,
			(float)(r.x + r.w) / MENU_ATLAS_SIZE, 1.0f - (float)(r.y + r.h) / MENU_ATLAS_SIZE
		};
	}
	s_textBuf = C2D_TextBufNew(1024);
	if (s_textBuf)
	{
		parse(s_textStart, "GAME START");
		parse(s_textSelect, "STAGE SELECT");
		parse(s_textHint, "A / START: CONFIRM");
		parse(s_textSoon, "COMING SOON");
		parse(s_textBack, "B: BACK");
		parse(s_textDefeated, "DEFEATED");
		parse(s_textSigmaBadge, "SIGMA 1");
		parse(s_textSigma2Badge, "SIGMA 2");
		parse(s_textSigma3Badge, "SIGMA 3");
		parse(s_textSigma4Badge, "SIGMA 4");
		parse(s_textSigma2Ready, "CLEARED - SIGMA 2 READY");
		parse(s_textSigma3Ready, "CLEARED - SIGMA 3 READY");
		for (int i = 0; i < CELL_COUNT; ++i)
			parse(s_textNames[i], CELLS[i].name);
	}
	return true;
}

void menuUnload()
{
	stageSelect::unload();
	if (s_textBuf)
	{
		C2D_TextBufDelete(s_textBuf);
		s_textBuf = nullptr;
	}
	if (s_loaded)
	{
		C3D_TexDelete(&s_texture);
		s_loaded = false;
	}
}

void menuShow(MenuScreen screen)
{
	if (stageSelect::loaded())
	{
		stageSelect::open();
		return;
	}
	s_screen = screen;
	s_ticks = 0;
	s_fade = 255;
	s_fadingOut = false;
	s_pending = MENU_EVENT_NONE;
	if (screen == MENU_TITLE)
		s_titleItem = 0;
	else
		s_cell = CENTER_CELL;
	audioSetBgm(screen == MENU_TITLE ? 4 : 5);
}

MenuEvent menuUpdate(u32 down, int dx, int dy)
{
	if (stageSelect::loaded())
		return stageSelect::update(down, dx, dy);
	if (!s_loaded)
		return MENU_EVENT_NONE;
	++s_ticks;
	if (s_fadingOut)
	{
		s_fade += FADE_STEP;
		if (s_fade >= 255)
		{
			s_fade = 255;
			s_fadingOut = false;
			return s_pending;
		}
		return MENU_EVENT_NONE;
	}
	if (s_fade > 0)
		s_fade = s_fade > FADE_STEP ? s_fade - FADE_STEP : 0;
	if (s_fade > 128)
		return MENU_EVENT_NONE;

	const bool confirm = (down & (KEY_A | KEY_START)) != 0;
	if (dy == 0)
		dy = ((down & KEY_DDOWN) ? 1 : 0) - ((down & KEY_DUP) ? 1 : 0);
	if (dx == 0)
		dx = ((down & KEY_DRIGHT) ? 1 : 0) - ((down & KEY_DLEFT) ? 1 : 0);

	if (s_screen == MENU_TITLE)
	{
		if (dy)
		{
			s_titleItem = (s_titleItem + 2 + dy) % 2;
			audioPlaySfx(SFX_MENU_CURSOR);
		}
		if (confirm)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_OPEN_SELECT;
			s_fadingOut = true;
		}
		return MENU_EVENT_NONE;
	}

	int next = s_cell;
	if (dx)
		next = moveCell(s_cell, dx, 0);
	if (next == s_cell && dy)
		next = moveCell(s_cell, 0, dy);
	if (next != s_cell)
	{
		s_cell = next;
		audioPlaySfx(SFX_MENU_CURSOR);
	}
	if (down & KEY_B)
	{
		audioPlaySfx(SFX_MENU_CURSOR);
		s_pending = MENU_EVENT_OPEN_TITLE;
		s_fadingOut = true;
	}
	else if (confirm)
	{
		if (s_cell == CENTER_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_INTRO;
			s_fadingOut = true;
		}
		else if (s_cell == AIR_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_AIR;
			s_fadingOut = true;
		}
		else if (s_cell == WATER_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_WATER;
			s_fadingOut = true;
		}
		else if (s_cell == SPACE_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_SPACE;
			s_fadingOut = true;
		}
		else if (s_cell == FIRE_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_FIRE;
			s_fadingOut = true;
		}
		else if (s_cell == SWAMP_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_SWAMP;
			s_fadingOut = true;
		}
		else if (s_cell == SNOW_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_SNOW;
			s_fadingOut = true;
		}
		else if (s_cell == DESERT_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_DESERT;
			s_fadingOut = true;
		}
		else if (s_cell == TRAIN_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_TRAIN;
			s_fadingOut = true;
		}
		else if (s_cell == SIGMA1_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_SIGMA1;
			s_fadingOut = true;
		}
		else if (s_cell == SIGMA2_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_SIGMA2;
			s_fadingOut = true;
		}
		else if (s_cell == SIGMA3_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_SIGMA3;
			s_fadingOut = true;
		}
		else if (s_cell == SIGMA4_CELL)
		{
			audioPlaySfx(SFX_MENU_CONFIRM);
			s_pending = MENU_EVENT_LAUNCH_SIGMA4;
			s_fadingOut = true;
		}
		else
			audioPlaySfx(SFX_MENU_DENY);
	}
	return MENU_EVENT_NONE;
}

void menuDraw()
{
	if (stageSelect::loaded())
	{
		stageSelect::draw();
		return;
	}
	if (!s_loaded)
		return;
	const u32 white = C2D_Color32(235, 243, 255, 255);
	const u32 muted = C2D_Color32(150, 175, 205, 255);
	const u32 yellow = C2D_Color32(255, 220, 80, 255);
	const u32 red = C2D_Color32(255, 96, 80, 255);
	const bool text = s_textBuf != nullptr;

	draw(MENU_RECT_BG, 0, 0);
	if (s_screen == MENU_TITLE)
	{
		draw(MENU_RECT_LOGO, CX - MENU_RECTS[MENU_RECT_LOGO].w / 2.0f, 18);
		draw(MENU_RECT_X_LOGO, CX - MENU_RECTS[MENU_RECT_X_LOGO].w / 2.0f, 86);
		if (text)
		{
			const bool blink = (s_ticks / 20) % 2 == 0;
			drawText(s_textStart, CX, 184, 0.6f, s_titleItem == 0 ? (blink ? yellow : white) : muted, true);
			drawText(s_textSelect, CX, 204, 0.6f, s_titleItem == 1 ? (blink ? yellow : white) : muted, true);
			drawText(s_textHint, CX, 230, 0.4f, muted, true);
		}
	}
	else
	{
		const MenuRect& panel = MENU_RECTS[MENU_RECT_PANEL];
		const float px = CX + MENU_PANEL_X - panel.w / 2.0f;
		const float py = CY + MENU_PANEL_Y - panel.h / 2.0f;
		drawRect(CX - MENU_CENTER_W / 2.0f, CY + MENU_CENTER_Y - MENU_CENTER_H / 2.0f,
		         MENU_CENTER_W, MENU_CENTER_H, C2D_Color32(8, 14, 28, 255));
		draw(MENU_RECT_PANEL, px, py);
		const MenuRect& logo = MENU_RECTS[MENU_RECT_X_LOGO];
		draw(MENU_RECT_X_LOGO, CX - logo.w / 2.0f, CY - 8 - logo.h / 2.0f - 4);
		for (int i = 0; i < MENU_BOSS_COUNT; ++i)
		{
			const float x = CX + MENU_BOSS_SLOTS[i].x - MENU_BOSS_SIZE / 2.0f;
			const float y = CY + MENU_BOSS_SLOTS[i].y - MENU_BOSS_SIZE / 2.0f;
			draw(MENU_RECT_BOSS_AIR + i, x, y);
			// A defeated Maverick (GameState) has his portrait darkened for good.
			drawRect(x, y, MENU_BOSS_SIZE, MENU_BOSS_SIZE,
			         C2D_Color32(0, 0, 0, gameStateBossDefeated(i) ? 200 : 120));
		}
		const float fx = CX + CELLS[SIGMA1_CELL].x;
		const float fy = CY + CELLS[SIGMA1_CELL].y;
		const bool sigma1Done = gameStateSigma1Complete();
		drawRect(fx - 24.0f, fy - 24.0f, 48.0f, 48.0f,
		         sigma1Done ? C2D_Color32(46, 128, 72, 255) : C2D_Color32(90, 26, 44, 255));
		drawRect(fx - 22.0f, fy - 22.0f, 44.0f, 44.0f,
		         sigma1Done ? C2D_Color32(12, 34, 22, 255) : C2D_Color32(22, 10, 26, 255));
		if (text)
			drawText(s_textSigmaBadge, fx, fy + 4.0f, 0.4f, s_cell == SIGMA1_CELL ? yellow : white, true);
		const float fx2 = CX + CELLS[SIGMA2_CELL].x;
		const float fy2 = CY + CELLS[SIGMA2_CELL].y;
		const bool sigma2Done = gameStateSigma2Complete();
		drawRect(fx2 - 24.0f, fy2 - 24.0f, 48.0f, 48.0f,
		         sigma2Done ? C2D_Color32(46, 128, 72, 255) : C2D_Color32(90, 26, 44, 255));
		drawRect(fx2 - 22.0f, fy2 - 22.0f, 44.0f, 44.0f,
		         sigma2Done ? C2D_Color32(12, 34, 22, 255) : C2D_Color32(22, 10, 26, 255));
		if (text)
			drawText(s_textSigma2Badge, fx2, fy2 + 4.0f, 0.4f, s_cell == SIGMA2_CELL ? yellow : white, true);
		const float fx3 = CX + CELLS[SIGMA3_CELL].x;
		const float fy3 = CY + CELLS[SIGMA3_CELL].y;
		const bool sigma3Done = gameStateSigma3Complete();
		drawRect(fx3 - 24.0f, fy3 - 24.0f, 48.0f, 48.0f,
		         sigma3Done ? C2D_Color32(46, 128, 72, 255) : C2D_Color32(90, 26, 44, 255));
		drawRect(fx3 - 22.0f, fy3 - 22.0f, 44.0f, 44.0f,
		         sigma3Done ? C2D_Color32(12, 34, 22, 255) : C2D_Color32(22, 10, 26, 255));
		if (text)
			drawText(s_textSigma3Badge, fx3, fy3 + 4.0f, 0.4f, s_cell == SIGMA3_CELL ? yellow : white, true);
		const float fx4 = CX + CELLS[SIGMA4_CELL].x;
		const float fy4 = CY + CELLS[SIGMA4_CELL].y;
		drawRect(fx4 - 24.0f, fy4 - 24.0f, 48.0f, 48.0f, C2D_Color32(90, 26, 44, 255));
		drawRect(fx4 - 22.0f, fy4 - 22.0f, 44.0f, 44.0f, C2D_Color32(22, 10, 26, 255));
		if (text)
			drawText(s_textSigma4Badge, fx4, fy4 + 4.0f, 0.4f, s_cell == SIGMA4_CELL ? yellow : white, true);
		const float sx = CX + CELLS[s_cell].x;
		const float sy = CY + CELLS[s_cell].y;
		if (s_cell == CENTER_CELL)
		{
			const int pulse = 120 + (s_ticks * 6) % 120;
			const u32 c = C2D_Color32(114, 222, 255, (u8)pulse);
			const float w = 120.0f, h = 80.0f, x = sx - w / 2, y = sy - h / 2 - 4;
			drawRect(x, y, w, 2, c); drawRect(x, y + h - 2, w, 2,
 c);
			drawRect(x, y, 2, h, c); drawRect(x + w - 2, y, 2, h, c);
		}
		else
			draw(MENU_RECT_SEL_0 + (s_ticks / 4) % MENU_SELECTOR_FRAMES,
			     sx - MENU_SELECTOR_SIZE / 2.0f, sy - MENU_SELECTOR_SIZE / 2.0f);
		if (text)
		{
			const bool fortress = s_cell >= SIGMA1_CELL;
			drawText(s_textNames[s_cell], CX, CY + 50, 0.55f,
			         (s_cell == CENTER_CELL || fortress) ? yellow : white, true);
			if (s_cell != CENTER_CELL && s_cell != AIR_CELL && s_cell != WATER_CELL && s_cell != FIRE_CELL && s_cell != TRAIN_CELL &&
			    s_cell != SWAMP_CELL && s_cell != SNOW_CELL && s_cell != DESERT_CELL && s_cell != SPACE_CELL && !fortress)
				drawText(s_textSoon, CX, CY + 62, 0.45f, red, true);
			if (s_cell != CENTER_CELL && !fortress && gameStateBossDefeated(s_cell - 1))
				drawText(s_textDefeated, CX, CY + 62, 0.45f, C2D_Color32(120, 235, 140, 255), true);
			if (s_cell == SIGMA1_CELL && sigma1Done)
				drawText(s_textSigma2Ready, CX, CY + 62, 0.45f, C2D_Color32(120, 235, 140, 255), true);
			if (s_cell == SIGMA2_CELL && sigma2Done)
				drawText(s_textSigma3Ready, CX, CY + 62, 0.45f, C2D_Color32(120, 235, 140, 255), true);
			drawText(s_textBack, 14, 232, 0.4f, muted, false);
		}
	}
	if (s_fade > 0)
		drawRect(0, 0, MENU_SCREEN_W, MENU_SCREEN_H, C2D_Color32(0, 0, 0, (u8)s_fade));
}
