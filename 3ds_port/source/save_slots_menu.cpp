#include "save_slots_menu.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "audio.h"
#include "dialog.h"
#include "game_state.h"
#include "game_view.h"
#include "sigma4_boss_sprite.h"

namespace saveSlotsMenu {
namespace {

using namespace sigma4;

struct SlotPoint { int x, y; };
struct SlotImage { int rect, x, y; };
struct SlotGlyph { int rect, x, y, advance; };
enum class LabelAlign { Left, Center, Right };
struct SlotLabel { int first, count; LocKey key; int x, y, width; LabelAlign align; u32 color; };
struct SlotEmitter { int x, y; float extent, gravity, lifetime; };
struct SlotMask { int x, y, w, h; };

#include "save_slots_menu_data.h"

template<class T, unsigned N> constexpr unsigned countOf(const T (&)[N]) { return N; }
static_assert(countOf(slotNames) == GAME_SAVE_SLOT_COUNT, "Save slots match SaveLoad");
static_assert(countOf(slotDifficultyNames) == unsigned(GameDifficulty::Count), "Difficulty list matches saves");
static_assert(countOf(slotModeNames) == unsigned(GameMode::Count), "Game mode list matches saves");

struct SlotEntry
{
	GameSlotStatus status;
	GameSlotSummary summary;
	char numbers[5][24];
};
enum class Screen { Slots, Difficulty, Mode };
enum class Reset { Off, Offered, Confirm };
enum class Error { None, Read, Write, Reset };

Tex3DS_SubTexture s_rects[countOf(slotRects)];
BossAtlas s_atlas = { {}, s_rects, slotSteps, slotClips, nullptr };
SlotEntry s_slots[GAME_SAVE_SLOT_COUNT];
Screen s_screen;
Reset s_reset;
Error s_error;
GameDifficulty s_difficulty;
GameMode s_mode;
SpriteAnim s_box, s_arrow, s_x, s_zero;
int s_slot, s_fade, s_ticks;
bool s_leaving, s_continuing;

constexpr int FADE_STEP = 15;
constexpr int FADE_IN_STEP = 9; // TransitionScreen reveals the menu over about half a second.
constexpr float QUARTER_TURN = 1.57079633f;

int cycle(int current, int direction, int count)
{
	return (current + direction + count) % count;
}

void refreshSlot(int slot)
{
	auto& entry = s_slots[slot - 1];
	entry.status = gameStateReadSlot(slot, entry.summary);
	const auto& save = entry.summary;
	const int items[] = { save.etanks, save.chips, save.hearts, save.upgrades };
	const int limits[] = { 4, 160, 8, 8 };
	std::snprintf(entry.numbers[0], sizeof(entry.numbers[0]), "%d%%", save.completePercent);
	for (unsigned i = 0; i < countOf(items); ++i)
		std::snprintf(entry.numbers[i + 1], sizeof(entry.numbers[i + 1]), "%d/%d", items[i], limits[i]);
}

void playBox()
{
	s_box = { SLOT_BOX, 0, 0, false };
}

void updatePreview()
{
	const bool pvp = s_mode == GameMode::Pvp;
	animPlay(s_x, pvp ? SLOT_X_SHOOT : SLOT_X_RUN);
	const int zero = pvp ? SLOT_ZERO_SHOOT : (s_mode == GameMode::Coop ? SLOT_ZERO_RUN_SHOOT : SLOT_ZERO_RUN);
	animPlay(s_zero, zero);
}

void confirmSlot()
{
	const auto& selected = s_slots[s_slot - 1];
	if (s_reset == Reset::Offered)
	{
		s_reset = Reset::Confirm;
		audioPlaySfx(SFX_TEXT);
		return;
	}
	if (s_reset == Reset::Confirm)
	{
		const bool removed = gameStateDeleteSlot(s_slot);
		refreshSlot(s_slot);
		s_reset = Reset::Off;
		s_error = removed ? Error::None : Error::Reset;
		audioPlaySfx(removed ? SFX_MENU_CONFIRM : SFX_MENU_DENY);
		return;
	}
	if (selected.status == GameSlotStatus::Empty)
	{
		s_screen = Screen::Difficulty;
		s_difficulty = GameDifficulty::Normal;
	}
	else if (selected.status == GameSlotStatus::Saved && !gameModePlayable(selected.summary.gameMode))
	{
		audioPlaySfx(SFX_MENU_DENY);
		return;
	}
	else if (gameStateLoadSlot(s_slot))
	{
		s_continuing = true;
		s_leaving = true;
	}
	else
	{
		refreshSlot(s_slot);
		s_error = Error::Read;
		audioPlaySfx(SFX_MENU_DENY);
		return;
	}
	audioPlaySfx(SFX_EXTRA_LIFE);
}

void confirm()
{
	s_error = Error::None;
	switch (s_screen)
	{
		case Screen::Slots:
			confirmSlot();
			break;
		case Screen::Difficulty:
			s_screen = Screen::Mode;
			s_mode = GameMode::Standard;
			updatePreview();
			audioPlaySfx(SFX_EXTRA_LIFE);
			break;
		case Screen::Mode:
			if (!gameModePlayable(s_mode))
				audioPlaySfx(SFX_MENU_DENY);
			else if (gameStateCreateSlot(s_slot, s_difficulty, s_mode))
			{
				s_leaving = true;
				audioPlaySfx(SFX_EXTRA_LIFE);
			}
			else
			{
				s_error = Error::Write;
				refreshSlot(s_slot);
				audioPlaySfx(SFX_MENU_DENY);
			}
			break;
	}
}

void navigate(int dx, int dy)
{
	if (s_screen == Screen::Slots)
	{
		if (dy)
		{
			s_slot = cycle(s_slot - 1, dy, GAME_SAVE_SLOT_COUNT) + 1;
			s_reset = Reset::Off;
		}
		else if (dx && s_slots[s_slot - 1].status != GameSlotStatus::Empty)
		{
			s_reset = s_reset == Reset::Off ? Reset::Offered : Reset::Off;
			s_error = Error::None;
			audioPlaySfx(SFX_TEXT);
			return;
		}
		else
			return;
	}
	else if (s_screen == Screen::Difficulty && dy)
		s_difficulty = GameDifficulty(cycle(int(s_difficulty), dy, int(GameDifficulty::Count)));
	else if (s_screen == Screen::Mode && dx)
	{
		s_mode = GameMode(cycle(int(s_mode), dx, int(GameMode::Count)));
		updatePreview();
	}
	else
		return;
	playBox();
	s_error = Error::None;
	audioPlaySfx(SFX_MENU_CURSOR);
}

void drawImage(const SlotImage& item, float depth)
{
	C2D_DrawImageAt(s_atlas.image(item.rect), VIEW_X + item.x, VIEW_Y + item.y, depth);
}

void drawLabel(const SlotLabel& label, int stride = 11, int lift = 0)
{
	if (locGetLanguage() != LanguageId::EN)
	{
		const char* text = locGet(label.key);
		const int x = VIEW_X + label.x;
		const int y = VIEW_Y + label.y - lift;
		if (label.align == LabelAlign::Right)
			dialogDrawLabel(text, x + label.width - dialogLabelWidth(text), y, 0.5f, label.color);
		else
			dialogDrawParagraph(text, x, y, label.width, stride, 0.5f, label.color, label.align == LabelAlign::Center);
		return;
	}
	for (int i = 0; i < label.count; ++i)
		drawImage(slotTextLines[label.first + i], 0.5f);
}

void drawNumber(const SlotEntry& entry, int index)
{
	const auto* glyphs = index ? slotItemGlyphs : slotPercentGlyphs;
	const auto& origin = slotNumbers[index];
	int x = origin.x;
	for (const char* c = entry.numbers[index]; *c; ++c)
	{
		const auto& glyph = glyphs[*c == '/' ? 10 : (*c == '%' ? 11 : *c - '0')];
		drawImage({ glyph.rect, x + glyph.x, origin.y + glyph.y }, 0.5f);
		x += glyph.advance;
	}
}

void drawSprite(const SpriteAnim& anim, SlotPoint origin, float depth, float angle = 0,
                bool flipX = false, bool flipY = false)
{
	const auto& step = slotSteps[s_atlas.step(anim)];
	if (step.rect < 0)
		return;
	const auto image = s_atlas.image(step.rect);
	const float w = image.subtex->width, h = image.subtex->height;
	const float dx = step.centerX2 * (flipX ? -0.5f : 0.5f);
	const float dy = step.centerY2 * (flipY ? -0.5f : 0.5f);
	const C2D_DrawParams params = {
		{ VIEW_X + origin.x + std::round(dx - w * 0.5f) + w * 0.5f,
		  VIEW_Y + origin.y + std::round(dy - h * 0.5f) + h * 0.5f, flipX ? -w : w, flipY ? -h : h },
		{ w * 0.5f, h * 0.5f }, depth, angle,
	};
	C2D_DrawImage(image, &params);
}

void drawParticles()
{
	C2D_SetTintMode(C2D_TintMult);
	constexpr int amount = 8;
	const VfxStream stream = { s_ticks * STEP_TIME, s_ticks * STEP_TIME };
	for (unsigned i = 0; i < countOf(slotEmitters); ++i)
	{
		const auto& emitter = slotEmitters[i];
		for (int j = 0; j < amount; ++j)
		{
			VfxStreamParticle particle;
			if (!vfxSampleStream(stream, emitter.lifetime, amount, j, 0x15A3u + i, particle, 0.5f))
				continue;
			const auto image = s_atlas.image(slotParticleRect);
			const float alpha = 1.0f - particle.age / emitter.lifetime;
			const float x = emitter.x + particle.offsetX * emitter.extent - image.subtex->width * 0.5f;
			const float y = emitter.y + 0.5f * emitter.gravity * particle.age * particle.age
			              - image.subtex->height * 0.5f;
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, C2D_Color32f(0.25f, 0.65f, 0.84f, alpha), 1);
			C2D_DrawImageAt(image, VIEW_X + std::round(x), VIEW_Y + std::round(y), 0.0f, &tint);
		}
	}
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
	for (const auto& mask : slotMasks)
		C2D_DrawRectSolid(VIEW_X + mask.x, VIEW_Y + mask.y, 0.05f, mask.w, mask.h, COLOUR_BLACK);
}

void drawSlot()
{
	const auto& entry = s_slots[s_slot - 1];
	const auto& save = entry.summary;
	drawLabel(slotTitleSlots);
	drawLabel(s_reset == Reset::Confirm ? slotResetConfirm :
	          (s_reset == Reset::Offered ? slotReset : slotNames[s_slot - 1]));
	drawImage(slotItemsBox, 0.2f);
	if (entry.status == GameSlotStatus::Saved)
	{
		drawLabel(slotCompletion);
		drawLabel(slotDifficulty);
		drawLabel(slotDifficultyValues[int(save.difficulty)]);
		drawLabel(slotType);
		drawLabel(slotModeValues[int(save.gameMode)]);
		if (!gameModePlayable(save.gameMode))
			drawLabel(slotLocked);
	}
	else if (entry.status == GameSlotStatus::Empty)
	{
		drawLabel(slotNoFile);
		drawLabel(slotNewGame);
	}
	if (entry.status != GameSlotStatus::Unreadable)
		for (unsigned i = 0; i < countOf(slotNumbers); ++i)
			drawNumber(entry, i);
}

void drawMode()
{
	drawLabel(slotTitleMode);
	drawLabel(slotModeNames[int(s_mode)]);
	drawLabel(slotModeDescriptions[int(s_mode)]);
	if (s_mode == GameMode::Standard)
	{
		drawSprite(s_x, { slotModeCenter.x, slotX.y }, 0.3f);
		return;
	}
	drawSprite(s_x, slotX, 0.3f);
	const bool pvp = s_mode == GameMode::Pvp;
	drawSprite(s_zero, { pvp ? slotModeCenter.x + 39 : slotZero.x, slotZero.y }, 0.3f, 0, pvp);
	if (s_mode == GameMode::Coop || pvp)
	{
		drawImage(slotOneUp, 0.4f);
		drawImage(slotTwoUp, 0.4f);
	}
	if (!gameModePlayable(s_mode))
		drawLabel(slotLocked);
}

void drawScreen()
{
	if (gameStateOptions().environmentParticles)
		drawParticles();
	drawImage(slotTitleBox, 0.1f);
	drawImage(slotInfoBox, 0.1f);
	drawSprite(s_box, slotBox, 0.2f);
	if (s_screen != Screen::Mode)
	{
		drawSprite(s_arrow, slotArrowDown, 0.3f);
		drawSprite(s_arrow, slotArrowUp, 0.3f, 0, false, true);
	}
	if (s_screen == Screen::Mode ||
	    (s_screen == Screen::Slots && s_slots[s_slot - 1].status != GameSlotStatus::Empty))
	{
		drawSprite(s_arrow, slotArrowLeft, 0.3f, QUARTER_TURN);
		drawSprite(s_arrow, slotArrowRight, 0.3f, QUARTER_TURN, false, true);
	}
	if (s_screen == Screen::Slots)
		drawSlot();
	else if (s_screen == Screen::Difficulty)
	{
		drawLabel(slotTitleDifficulty);
		drawLabel(slotDifficultyNames[int(s_difficulty)]);
		drawLabel(slotDifficultyHeadings[int(s_difficulty)]);
		const bool extraFont = locUsesExtraFont();
		drawLabel(slotDifficultyDescriptions[int(s_difficulty)], extraFont ? 10 : 8, extraFont ? 4 : 0);
		if (s_difficulty != GameDifficulty::Normal)
			drawLabel(slotDifficultyNotice);
	}
	else
		drawMode();
	if (s_error == Error::Read || (s_screen == Screen::Slots &&
	                              s_slots[s_slot - 1].status == GameSlotStatus::Unreadable))
		drawLabel(slotReadError);
	if (s_error == Error::Write)
		drawLabel(slotWriteError);
	if (s_error == Error::Reset)
		drawLabel(slotResetError);
}

} // namespace

bool load()
{
	if (s_atlas.tex.data)
		return true;
	if (!s_atlas.load("romfs:/save_slots_menu.t3x", slotRects, countOf(slotRects)))
		return false;
	for (int slot = 1; slot <= GAME_SAVE_SLOT_COUNT; ++slot)
		refreshSlot(slot);
	const int active = gameStateActiveSlot();
	s_slot = active ? active : 1;
	s_fade = 255;
	s_ticks = 0;
	s_leaving = false;
	s_continuing = false;
	s_screen = Screen::Slots;
	s_reset = Reset::Off;
	s_error = Error::None;
	playBox();
	s_arrow = { SLOT_ARROW, 0, 0, false };
	s_x = s_zero = { -1, 0, 0, false };
	audioSetBgm(-1); // Godot starts MainMenuSong on the title's first animation key.
	return true;
}

void unload()
{
	if (!s_atlas.tex.data)
		return;
	C3D_FrameSync();
	s_atlas.release();
}

void update(u32 down, int dx, int dy)
{
	++s_ticks;
	s_atlas.advance(s_box);
	s_atlas.advance(s_arrow);
	if (s_screen == Screen::Mode)
	{
		s_atlas.advance(s_x);
		s_atlas.advance(s_zero);
	}
	if (s_leaving)
	{
		s_fade = std::min(255, s_fade + FADE_STEP);
		return;
	}
	s_fade = std::max(0, s_fade - FADE_IN_STEP);
	if (s_fade > 128)
		return;

	if (down & KEY_B)
	{
		if (s_screen == Screen::Slots && s_reset == Reset::Off)
		{
			if (gameStateActiveSlot())
			{
				s_continuing = true;
				s_leaving = true;
				audioPlaySfx(SFX_TEXT);
			}
			return;
		}
		if (s_screen == Screen::Mode)
			s_screen = Screen::Difficulty;
		else
			s_screen = Screen::Slots;
		s_reset = Reset::Off;
		s_error = Error::None;
		audioPlaySfx(SFX_TEXT);
	}
	else if (down & (KEY_A | KEY_START))
		confirm();
	else
	{
		if (!dx)
			dx = (bool(down & KEY_DRIGHT) - bool(down & KEY_DLEFT));
		if (!dy)
			dy = (bool(down & KEY_DDOWN) - bool(down & KEY_DUP));
		navigate(dx, dy);
	}
}

bool draw(C3D_RenderTarget* target)
{
	if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW))
		return false;
	C2D_TargetClear(target, COLOUR_BLACK);
	C2D_Prepare();
	C2D_SceneBegin(target);
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	drawScreen();
	if (s_fade)
		C2D_DrawRectSolid(VIEW_X, VIEW_Y, 0.9f, VIEW_WIDTH, VIEW_HEIGHT, C2D_Color32(0, 0, 0, s_fade));
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_FrameEnd(0);
	return true;
}

bool finished() { return s_leaving && s_fade == 255; }
bool continuing() { return s_continuing; }

} // namespace saveSlotsMenu
