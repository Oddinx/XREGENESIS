#include "results_menu.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "achievements.h"
#include "audio.h"
#include "game_state.h"
#include "game_view.h"
#include "loc.h"
#include "sigma4_boss_sprite.h"

namespace {

using namespace gameview;
using namespace sigma4;

struct ResultsImage { int rect, x, y; };
struct ResultsPoint { int x, y; };
struct ResultsGlyph { int rect, x, y, advance; };
struct ResultsGoal { int time, enemies, damage; };

constexpr int RESULT_ROWS = 6;
constexpr int COUNT_ROWS = 4;
struct LocalizedResults
{
	ResultsImage title;
	ResultsImage stages[STAGE_SIGMA4];
	ResultsImage labels[RESULT_ROWS + 2];
	ResultsImage codeNames[6];
	ResultsImage selected[2];
	ResultsImage unselected[2];
	ResultsImage saveStatus[2];
};

#include "results_menu_data.h"

constexpr int FADE_TICKS = 12;
constexpr int ALL_RANKS_DELAY_TICKS = 8 * 60 + 30; // results_menu.gd waits 8.5 s.
constexpr int WEAPON_OBTAIN_TRACK = 10;
static_assert(STAGE_SIGMA4 == sizeof(resultsGoals) / sizeof(resultsGoals[0]), "Each results stage has scoring goals");
static_assert(unsigned(LanguageId::Count) == sizeof(resultsLocalized) / sizeof(resultsLocalized[0]),
              "Each language has results artwork");

Tex3DS_SubTexture s_resultsSub[sizeof(resultsRects) / sizeof(resultsRects[0])];
Tex3DS_SubTexture s_indicatorSub[sizeof(saveIconRects) / sizeof(saveIconRects[0])];
BossAtlas s_atlas = { {}, s_resultsSub, resultsArrowSteps, resultsArrowClips, resultsArrowPoses };
BossAtlas s_indicatorAtlas = { {}, s_indicatorSub, saveIconSteps, saveIconClips, saveIconPoses };

StageId s_stage;
SpriteAnim s_arrow, s_indicatorAnim;
resultsMenu::Event s_leaving;
uint32_t s_ticket, s_saveRevision, s_ticks;
int s_fade, s_rank;
bool s_retry, s_saveFailed, s_iconPlaying;
char s_points[RESULT_ROWS][16], s_counts[COUNT_ROWS][16];

void drawImage(ResultsImage sprite, float depth, bool centered = false, const C2D_ImageTint* tint = nullptr)
{
	const auto image = s_atlas.image(sprite.rect);
	const int x = VIEW_CENTER_X + sprite.x - (centered ? image.subtex->width / 2 : 0);
	const int y = VIEW_CENTER_Y + sprite.y - (centered ? image.subtex->height / 2 : 0);
	C2D_DrawImageAt(image, x, y, depth, tint);
}

void drawNumber(const char* text, ResultsPoint origin)
{
	for (; *text; ++text)
	{
		const int glyphIndex = *text == 'p' ? 11 : *text == ':' ? 10 : *text - '0';
		const auto& glyph = resultsGlyphs[glyphIndex];
		drawImage({ glyph.rect, origin.x + glyph.x, origin.y + glyph.y }, 0.3f);
		origin.x += glyph.advance;
	}
}

void drawLabels(const LocalizedResults& art)
{
	drawImage(art.title, 0.2f);
	drawImage(art.stages[s_stage], 0.3f);
	for (const auto& label : art.labels)
		drawImage(label, 0.3f);
	drawImage(art.codeNames[s_rank], 0.3f);
	if (s_ticket || (s_saveFailed && !s_retry))
		drawImage(art.saveStatus[!s_ticket], 0.3f);
	else
		drawImage(s_retry ? art.unselected[0] : art.selected[0], 0.3f);
	drawImage(s_retry ? art.selected[1] : art.unselected[1], 0.3f);
}

int points(float fraction)
{
	return std::lround(20.0f * std::max(0.0f, std::min(fraction, 1.0f)));
}

void calculateResults(const StageRunStats& stats)
{
	const auto& goal = resultsGoals[s_stage];
	const int scores[RESULT_ROWS] = {
		20, points(2.0f - stats.seconds / goal.time),
		points(float(stats.enemies) / goal.enemies),
		points((4.0f * goal.damage - stats.damage) / (3.0f * goal.damage)),
		points(1.0f - stats.retries / 4.0f),
		0
	};
	int total = 0;
	for (int i = 0; i < RESULT_ROWS - 1; ++i)
	{
		total += scores[i];
		std::snprintf(s_points[i], sizeof(s_points[i]), "%dp", scores[i]);
	}
	std::snprintf(s_points[RESULT_ROWS - 1], sizeof(s_points[0]), "%dp", total);
	constexpr int thresholds[] = { 95, 85, 75, 65, 55 };
	s_rank = 0;
	for (const int threshold : thresholds)
		s_rank += total <= threshold;

	const int seconds = std::min(int(stats.seconds), 59999);
	std::snprintf(s_counts[0], sizeof(s_counts[0]), "%02d:%02d", seconds / 60, seconds % 60);
	std::snprintf(s_counts[1], sizeof(s_counts[1]), "%d", stats.enemies);
	std::snprintf(s_counts[2], sizeof(s_counts[2]), "%d", stats.damage);
	std::snprintf(s_counts[3], sizeof(s_counts[3]), "%d", stats.retries);
}

void drawBackground()
{
	const auto repeat = resultsParallax[0];
	const auto speed = resultsParallax[1];
	const int x = int(s_ticks / (60 / speed.x) % repeat.x);
	const int y = -int(s_ticks / (60 / -speed.y) % repeat.y);
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(resultsBackgroundTint[0], resultsBackgroundTint[1],
	                                     resultsBackgroundTint[2], 255), 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	for (int row = y - repeat.y; row < VIEW_HEIGHT / 2 + repeat.y / 2; row += repeat.y)
		for (int col = x - 2 * repeat.x; col < VIEW_WIDTH / 2 + repeat.x / 2; col += repeat.x)
			drawImage({ resultsBackground[0].rect, col, row }, 0.0f, true, &tint);
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
}

} // namespace

namespace resultsMenu {

bool load(StageId stage)
{
	if (stage < STAGE_INTRO || stage >= STAGE_SIGMA4 ||
	    !s_atlas.load("romfs:/results_menu.t3x", resultsRects, sizeof(resultsRects) / sizeof(resultsRects[0])))
		return false;
	s_stage = stage;
	s_arrow = {};
	s_ticks = s_ticket = 0;
	s_fade = FADE_TICKS;
	s_retry = s_saveFailed = false;
	s_leaving = Event::None;
	calculateResults(gameStateStageStats());
	if (s_rank == 0)
		achievementsAwardStageRank(stage);
	audioSetBgm(WEAPON_OBTAIN_TRACK);
	return true;
}

void unload()
{
	if (s_atlas.tex.data)
		C3D_FrameSync();
	s_atlas.release();
}

Event update(u32 down, int verticalMove)
{
	++s_ticks;
	if (s_rank == 0 && s_ticks == ALL_RANKS_DELAY_TICKS)
		achievementsCheckAllRanks();
	s_atlas.advance(s_arrow);
	if (s_leaving != Event::None)
		return ++s_fade >= FADE_TICKS ? s_leaving : Event::None;
	if (s_fade > 0)
	{
		--s_fade;
		return Event::None;
	}
	if (s_ticket)
	{
		switch (gameStateSaveStatus(s_ticket))
		{
			case GameSaveStatus::Pending: return Event::None;
			case GameSaveStatus::Saved:
				gameStateAcceptStageClear(s_stage);
				s_leaving = Event::Saved;
				break;
			case GameSaveStatus::Failed: s_saveFailed = true; break;
		}
		s_ticket = 0;
		return Event::None;
	}
	if (verticalMove || (down & (KEY_DUP | KEY_DDOWN)))
	{
		s_retry = !s_retry;
		audioPlaySfx(SFX_TEXT);
	}
	else if (down & (KEY_A | KEY_B))
	{
		audioPlaySfx(SFX_MENU_CONFIRM);
		s_saveFailed = false;
		if (s_retry)
		{
			gameState.lives = std::max(gameState.lives, GAME_LIVES_START);
			s_leaving = Event::Retry;
		}
		else
		{
			s_ticket = gameStateSaveStageClear(s_stage);
			s_saveFailed = !s_ticket;
		}
	}
	return Event::None;
}

void draw(C3D_RenderTarget* target)
{
	if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW))
		return;
	C2D_TargetClear(target, C2D_Color32(0, 0, 0, 255));
	C2D_Prepare();
	C2D_SceneBegin(target);
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	drawBackground();
	drawImage(resultsFrame[0], 0.1f, true);
	drawLabels(resultsLocalized[unsigned(locGetLanguage())]);
	for (int i = 0; i < RESULT_ROWS; ++i)
		drawNumber(s_points[i], resultsPointOrigins[i]);
	for (int i = 0; i < COUNT_ROWS; ++i)
		drawNumber(s_counts[i], resultsCountOrigins[i]);
	drawImage(resultsRanks[s_rank], 0.3f);
	const int arrowY = VIEW_CENTER_Y + (s_retry ? 13 : 0);
	s_atlas.draw(s_arrow, VIEW_CENTER_X, arrowY, false, 0.0f, nullptr, nullptr, 0.3f);
	s_atlas.draw(s_arrow, VIEW_CENTER_X + resultsRightArrow[0].x - resultsArrowPoses[0].x, arrowY,
	             true, 0.0f, nullptr, nullptr, 0.3f);
	if (s_fade)
		C2D_DrawRectSolid(VIEW_X, VIEW_Y, 0.9f, VIEW_WIDTH, VIEW_HEIGHT,
		                  C2D_Color32(0, 0, 0, 255 * s_fade / FADE_TICKS));
	saveIndicator::draw();
	achievementsDrawPopup();
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_FrameEnd(0);
}

} // namespace resultsMenu

namespace saveIndicator {

bool load()
{
	return s_indicatorAtlas.load("romfs:/save_icon.t3x", saveIconRects, sizeof(saveIconRects) / sizeof(saveIconRects[0]));
}

void unload() { s_indicatorAtlas.release(); }

void update()
{
	const uint32_t revision = gameStateSaveRevision();
	if (s_saveRevision != revision)
	{
		s_saveRevision = revision;
		s_indicatorAnim = {};
		s_iconPlaying = true;
	}
	else if (s_iconPlaying && s_indicatorAtlas.advance(s_indicatorAnim))
		s_iconPlaying = false;
}

void draw()
{
	if (s_iconPlaying && s_indicatorAtlas.tex.data)
		s_indicatorAtlas.draw(s_indicatorAnim, VIEW_X, VIEW_Y, false, 0.0f, nullptr, nullptr, 0.95f);
}

} // namespace saveIndicator
