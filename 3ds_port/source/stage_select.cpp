#include "stage_select.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "game_state.h"
#include "game_view.h"
#include "loc.h"
#include "sigma4_boss_sprite.h"

namespace stageSelect {
namespace {
using namespace gameview;

struct Point { int x, y; };
struct Animation { int first, count, fps; };
struct GlyphSpan { u16 first, count; };
struct GlyphPlacement { u16 rect; s8 x, y; };
#include "stage_select_data.h"

Tex3DS_SubTexture s_sub[sizeof(RECTS) / sizeof(*RECTS)];
sigma4::BossAtlas s_atlas = { {}, s_sub, nullptr, nullptr, nullptr, false };
MenuEvent s_pending;
int s_slot, s_ticks, s_fade, s_highlightTick;
bool s_fortress;

constexpr MenuEvent STAGES[] = { MENU_EVENT_NONE, MENU_EVENT_LAUNCH_AIR, MENU_EVENT_LAUNCH_FIRE,
	MENU_EVENT_NONE, MENU_EVENT_LAUNCH_TRAIN, MENU_EVENT_LAUNCH_WATER, MENU_EVENT_OPEN_OPTIONS,
	MENU_EVENT_LAUNCH_SNOW, MENU_EVENT_LAUNCH_DESERT, MENU_EVENT_NONE, MENU_EVENT_LAUNCH_SPACE,
	MENU_EVENT_LAUNCH_SWAMP };
constexpr MenuEvent FORTRESS_STAGES[] = { MENU_EVENT_LAUNCH_SIGMA1, MENU_EVENT_LAUNCH_SIGMA2,
	MENU_EVENT_LAUNCH_SIGMA3, MENU_EVENT_LAUNCH_SIGMA4 };
constexpr int DESCRIPTIONS[] = { -1, InfoAir, InfoFire, -1, InfoTrain, InfoWater, -1,
	InfoSnow, InfoDesert, -1, InfoSpace, InfoSwamp };
static_assert(sizeof(INFO_SPANS) / sizeof(*INFO_SPANS) == unsigned(LanguageId::Count));
static_assert(sizeof(COMPLETED) / sizeof(*COMPLETED) == MAV_COUNT);

int fortressIndex()
{
	return gameStateSigma3Complete() ? 3 : gameStateSigma2Complete() ? 2 : gameStateSigma1Complete() ? 1 : 0;
}

void sprite(int index, Point pos, float depth, float alpha = 1.0f)
{
	const auto& rect = RECTS[index];
	C2D_ImageTint tint;
	if (alpha < 1.0f)
		C2D_AlphaImageTint(&tint, alpha);
	C2D_DrawImageAt(s_atlas.image(index), VIEW_CENTER_X + pos.x - rect.w / 2,
	                VIEW_CENTER_Y + pos.y - rect.h / 2, depth, alpha < 1.0f ? &tint : nullptr);
}

int frame(const Animation& anim)
{
	return anim.first + (s_ticks * anim.fps / 60) % anim.count;
}

void drawRegion(int index, int x, int y, int left, int top, int width, int height, float depth)
{
	C2D_Image image = s_atlas.image(index);
	const auto& full = *image.subtex;
	const float du = (full.right - full.left) / full.width;
	const float dv = (full.bottom - full.top) / full.height;
	const Tex3DS_SubTexture region = { u16(width), u16(height),
		full.left + du * left, full.top + dv * top,
		full.left + du * (left + width), full.top + dv * (top + height) };
	image.subtex = &region;
	C2D_DrawImageAt(image, x, y, depth);
}

void drawBackground()
{
	const int tile = BackgroundTile0 + (s_ticks * BACKGROUND_FPS / 60) % BACKGROUND_CELS;
	const auto& rect = RECTS[tile];
	const float angle = s_ticks * (BACKGROUND_SPEED / 60.0f);
	const int ox = int(std::round(std::cos(angle) * BACKGROUND_RADIUS));
	const int oy = int(std::round(std::sin(angle) * BACKGROUND_RADIUS));
	const int firstX = VIEW_X + (VIEW_WIDTH / 2 - rect.w / 2 + ox) % rect.w - rect.w;
	const int firstY = VIEW_Y + (VIEW_HEIGHT / 2 - rect.h / 2 + oy) % rect.h - rect.h;
	for (int y = firstY; y < VIEW_BOTTOM; y += rect.h)
	{
		const int top = std::max(y, VIEW_Y);
		const int bottom = std::min(y + rect.h, VIEW_BOTTOM);
		if (top >= bottom)
			continue;
		for (int x = firstX; x < VIEW_RIGHT; x += rect.w)
		{
			const int left = std::max(x, VIEW_X);
			const int right = std::min(x + rect.w, VIEW_RIGHT);
			if (left < right)
				drawRegion(tile, left, top, left - x, top - y, right - left, bottom - top, 0.08f);
		}
	}
	sprite(Backdrop, {0,0}, 0.1f);
}

void drawDescription(int info)
{
	const GlyphSpan span = INFO_SPANS[unsigned(locGetLanguage())][info];
	const int visible = std::min<int>(span.count, (s_ticks - s_highlightTick) * INFO_CPS / 60);
	for (int i = 0; i < visible; ++i)
	{
		const GlyphPlacement& glyph = INFO_GLYPHS[span.first + i];
		if (glyph.rect)
			C2D_DrawImageAt(s_atlas.image(glyph.rect - 1),
			                VIEW_CENTER_X + glyph.x, VIEW_CENTER_Y + glyph.y, 0.28f);
	}
}

void number(int value, Point center)
{
	const int digits = value >= 100 ? 3 : value >= 10 ? 2 : 1;
	center.x += (digits - 1) * 3;
	do
	{
		sprite(Digit0 + value % 10, center, 0.45f);
		center.x -= 6;
		value /= 10;
	} while (value > 0);
}
} // namespace

bool load() { return s_atlas.load("romfs:/stage_select.t3x", RECTS, sizeof(s_sub) / sizeof(*s_sub)); }
bool loaded() { return s_atlas.tex.data != nullptr; }
void unload() { s_atlas.release(); }

void open()
{
	s_pending = MENU_EVENT_NONE;
	s_slot = s_ticks = s_highlightTick = 0;
	s_fade = 255;
	s_fortress = true;
	for (int boss = 0; boss < MAV_COUNT; ++boss)
		s_fortress &= gameStateBossDefeated(boss);
	audioSetBgm(5);
}

MenuEvent update(u32 down, int dx, int dy)
{
	++s_ticks;
	if (s_pending != MENU_EVENT_NONE)
	{
		s_fade = std::min(255, s_fade + 16);
		return s_fade == 255 ? s_pending : MENU_EVENT_NONE;
	}
	s_fade = std::max(0, s_fade - 16);
	if (s_fade > 128)
		return MENU_EVENT_NONE;
	if (!dx)
		dx = bool(down & KEY_RIGHT) - bool(down & KEY_LEFT);
	if (!dy)
		dy = bool(down & KEY_DOWN) - bool(down & KEY_UP);
	if (dx || dy)
	{
		const int direction = dx ? (dx < 0 ? 0 : 1) : (dy < 0 ? 2 : 3);
		const int next = MOVES[s_fortress][direction][s_slot];
		if (next != s_slot)
		{
			audioPlaySfx(SFX_MENU_CURSOR);
			s_highlightTick = s_ticks;
		}
		s_slot = next;
	}
	if (down & KEY_B)
		s_pending = MENU_EVENT_OPEN_TITLE;
	else if (down & (KEY_A | KEY_START))
		s_pending = s_slot == 12 ? FORTRESS_STAGES[fortressIndex()] : STAGES[s_slot];
	if (s_pending != MENU_EVENT_NONE)
		audioPlaySfx(s_pending == MENU_EVENT_OPEN_TITLE ? SFX_MENU_CURSOR : SFX_MENU_CONFIRM);
	return MENU_EVENT_NONE;
}

void draw()
{
	drawBackground();
	if (s_fortress)
	{
		const int slide = std::max(0, std::min(60, s_ticks - 30));
		const int pulse = s_ticks % 180;
		const int cel = pulse < 140 ? 0 : std::min(8, 1 + (pulse - 140) / 5);
		sprite(Fortress0 + cel, {-111 - 48 * slide / 60, -2}, 0.15f);
	}
	sprite(Board, {0,0}, 0.2f);
	sprite(frame(MAP), MAP_POS, 0.21f);
	for (int i = 0; i < MAV_COUNT; ++i)
	{
		const bool defeated = gameStateBossDefeated(i);
		sprite(defeated ? frame(COMPLETED[i]) : Portrait0 + i, PORTRAITS[i], 0.23f);
		if (defeated)
			sprite(frame(NOISE), NOISE_POS[i], 0.24f, NOISE_ALPHA[i]);
	}
	if (s_slot == 12)
		sprite(FortressInfo, {0,-2}, 0.25f);
	if (PINS[s_slot].x < 400)
		sprite(Pin0 + (s_ticks / 6) % 6, PINS[s_slot], 0.27f);
	const int info = s_slot == 12 ? InfoFortress1 + fortressIndex() : DESCRIPTIONS[s_slot];
	if (info >= 0)
		drawDescription(info);
	sprite(ScreenEdge, EDGE_POS, 0.29f, EDGE_ALPHA);
	sprite(Frame, {0,-2}, 0.3f);
	sprite(frame(SCREEN_FX), SCREEN_POS, 0.32f, SCREEN_ALPHA);
	sprite((s_slot == 12 ? FortressCursor0 : Cursor0) + (s_ticks / 5) % 5, SLOTS[s_slot], 0.5f);
	int hearts = 0;
	for (int i = 0; i < MAV_COUNT; ++i)
		hearts += gameStateHasHeart(i);
	number(hearts, {-108,-66});
	number(gameStateEtankCount(), {108,-64});
	number(gameStateChipsAvailable(), {-109,83});
	if (s_fade)
		C2D_DrawRectSolid(0, 0, 0.9f, 400, 240, C2D_Color32(0,0,0,s_fade));
}
}
