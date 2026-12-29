#include "main_menu.h"
#include "results_menu.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "game_state.h"
#include "game_view.h"
#include "loc.h"
#include "main_menu_art.h"

namespace {

using namespace mainMenuArt;
using mainMenu::Event;

Tex3DS_SubTexture s_rects[countOf(mainMenuRects)];
sigma4::BossAtlas s_atlas = { {}, s_rects, titleSteps, titleClips, titlePoses };
SpriteAnim s_xLogo, s_regenesis, s_cursor, s_shot;
bool s_continuing;
int s_tick, s_row, s_fade;
int s_confirmAge, s_shotTravelTicks, s_armorShooting;
Event s_pending;

constexpr int FADE_IN_STEP = 9;
constexpr int FADE_OUT_STEP = 15;
constexpr Event ROW_EVENTS[] = { Event::Play, Event::Options, Event::Achievements, Event::Quit };
static_assert(countOf(ROW_EVENTS) == countOf(titleCursorOffsets), "Title rows match the cursor");
static_assert(countOf(ROW_EVENTS) + 1 == countOf(titleChoices[0]), "Start and Continue share a title row");
static_assert(countOf(titleChoices) == int(LanguageId::Count), "Each language has title labels");

template<int N> float sample(const float (&values)[N], int first)
{
	const int frame = std::min(N - 1, std::max(0, s_tick - first));
	return values[frame];
}

float sampleBar(const TitleBarKey& key, float time)
{
	const float t = std::min(1.0f, std::max(0.0f, (time - key.start) / (key.end - key.start)));
	return key.from + (key.to - key.from) * t;
}

void drawBars(float time)
{
	if (time < titleBars[0].start || time >= titleBars[0].stop + titleBars[0].lifetime)
		return;
	const C2D_Image texture = image(titleBarRect);
	// Match the peak brightness of the bars in the PC capture.
	constexpr float OPACITY = 0.65f;
	C2D_SetTintMode(C2D_TintMult);
	for (const auto& bar : titleBars)
	{
		if (time < bar.start || time >= bar.stop + bar.lifetime)
			continue;
		const VfxStream stream = { time - bar.start, bar.stop - bar.start };
		const float scaleMin = sampleBar(bar.scaleMin, time);
		const float scaleMax = sampleBar(bar.scaleMax, time);
		for (int i = 0; i < bar.amount; ++i)
		{
			VfxStreamParticle particle;
			if (!vfxSampleStream(stream, bar.lifetime, bar.amount, i, u32(bar.x.to), particle))
				continue;
			const float phase = particle.age / bar.lifetime;
			const float light = std::min(phase / bar.fadePeak, (1.0f - phase) / (1.0f - bar.fadePeak));
			const float scale = scaleMin + (scaleMax - scaleMin) * (particle.offsetY + 1.0f) * 0.5f;
			const float x = sampleBar(bar.x, time - particle.age) + 0.5f * bar.gravity * particle.age * particle.age;
			const float left = VIEW_X + x - texture.subtex->width * scale * 0.5f;
			const float top = VIEW_Y + bar.y - texture.subtex->height * scale * 0.5f;
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, C2D_Color32f(light, light, light, light * OPACITY), 1);
			C2D_DrawImageAt(texture, std::round(left), std::round(top), 0.02f, &tint, scale, scale);
		}
	}
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
}

void drawFlash()
{
	const float alpha = sample(titleFlashAlpha, titleFlashAlphaStart);
	if (alpha <= 0)
		return;
	const auto& flash = titleXFlash[0];
	const auto texture = image(flash.rect);
	const float scale = sample(titleFlashScale, titleFlashScaleStart);
	const float w = texture.subtex->width, h = texture.subtex->height;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	C2D_DrawImageAt(texture, std::round(VIEW_X + flash.x + w * (1.0f - scale) * 0.5f),
	                std::round(VIEW_Y + flash.y + h * (1.0f - scale) * 0.5f), 0.2f, &tint, scale, scale);
}

void drawLogos()
{
	if (s_tick >= titleTrailStart)
	{
		const int frame = std::min(countOf(titleTrail) - 1, s_tick - titleTrailStart);
		for (const auto& trail : titleTrail[frame])
			if (trail.alpha)
				mainMenuArt::draw({ titleLogoRect, trail.x, trail.y }, 0.1f, trail.alpha);
	}
	if (s_tick >= titleRegenesisTick)
	{
		s_atlas.draw(s_xLogo, VIEW_X, VIEW_Y, false, 0, nullptr, nullptr, 0.18f);
		s_atlas.draw(s_regenesis, VIEW_X, VIEW_Y, false, 0, nullptr, nullptr, 0.3f);
	}
	else if (s_tick >= titleHitTick)
		mainMenuArt::draw(titleXStill[0], 0.17f);
	drawFlash();
}

void drawChoices()
{
	if (s_tick < titleRedTick)
		return;
	const int alpha = 255 * std::min(40, s_tick - titleRedTick) / 40;
	const int cursorY = titleCursor.y + titleCursorOffsets[s_row];
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, float(alpha) / 255.0f);
	SpriteAnim cursor = s_cursor;
	const bool zero = gameStateIsZeroActive();
	if (zero)
		cursor.id = s_cursor.id == TITLE_CURSOR_SHOOT ? TITLE_ZERO_CURSOR_SHOOT : TITLE_ZERO_CURSOR_IDLE;
	const auto& step = titleSteps[s_atlas.step(cursor)];
	const auto& pose = titlePoses[cursor.id];
	const C2D_Image sprite = s_atlas.image(step.rect);
	const float x = VIEW_X + titleCursor.x + pose.x + (step.centerX2 - sprite.subtex->width) * 0.5f;
	const float y = VIEW_Y + cursorY + pose.y + (step.centerY2 - sprite.subtex->height) * 0.5f;
	C2D_DrawImageAt(sprite, std::round(x), std::round(y), 0.4f, &tint);
	if (!zero && s_continuing && gameState.upgradesUnlocked)
	{
		const int anim = s_cursor.id == TITLE_CURSOR_SHOOT ? s_armorShooting : gameview::idleAnimation;
		gameview::drawXArmorAt(anim, s_cursor.frame, std::round(x), std::round(y), 0.41f, &tint);
	}
	const auto& choices = titleChoices[unsigned(locGetLanguage())];
	for (int row = 0; row < countOf(ROW_EVENTS); ++row)
	{
		if (row == s_row && s_confirmAge >= titleShotImpactTick)
			continue;
		const int choice = row == 0 ? int(s_continuing) : row + 1;
		const auto& art = choices[choice];
		const bool selected = row == s_row;
		mainMenuArt::draw(selected ? art.active : art.normal, 0.4f, selected ? alpha : alpha * 3 / 8);
	}
	if (s_confirmAge >= 0)
	{
		const float shotX = VIEW_X + titleCursor.x + titleShotOffset.x + s_shotTravelTicks * titleShotSpeed * STEP_TIME;
		const float shotY = VIEW_Y + cursorY + titleShotOffset.y;
		s_atlas.draw(s_shot, shotX, shotY, false, 0.0f, nullptr, nullptr, 0.45f);
	}
}

void advanceConfirmation()
{
	++s_confirmAge;
	s_atlas.advance(s_shot);
	if (s_shot.id == TITLE_SHOT_DEFAULT)
		++s_shotTravelTicks;
	else if (s_shot.frame == titleShotLaunchFrame)
		animPlay(s_shot, TITLE_SHOT_DEFAULT);
}

} // namespace

namespace mainMenuArt {

bool beginFrame(C3D_RenderTarget* target)
{
	if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW))
		return false;
	C2D_TargetClear(target, COLOUR_BLACK);
	C2D_Prepare();
	C2D_SceneBegin(target);
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	return true;
}

void endFrame(int fade)
{
	if (fade > 0)
		C2D_DrawRectSolid(VIEW_X, VIEW_Y, 0.9f, VIEW_WIDTH, VIEW_HEIGHT, C2D_Color32(0, 0, 0, fade));
	saveIndicator::draw();
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_FrameEnd(0);
}

C2D_Image image(int rect) { return s_atlas.image(rect); }

void draw(const MenuImage& art, float depth, int alpha)
{
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, float(alpha) / 255.0f);
	C2D_DrawImageAt(image(art.rect), VIEW_X + art.x, VIEW_Y + art.y, depth, &tint);
}

void drawDust(const MenuDust& emitter, float time, u32 seed, u32 color)
{
	const VfxStream stream = { time, time };
	const C2D_Image texture = image(menuDustRect);
	for (int i = 0; i < emitter.amount; ++i)
	{
		VfxStreamParticle particle;
		if (!vfxSampleStream(stream, emitter.lifetime, emitter.amount, i, seed, particle, 0.5f))
			continue;
		const float phase = particle.age / emitter.lifetime;
		const float x = emitter.x + particle.offsetX * emitter.extent - texture.subtex->width * 0.5f;
		const float y = emitter.y + emitter.gravity * particle.age * particle.age * 0.5f;
		C2D_ImageTint tint;
		const u32 alpha = u32(float(color >> 24) * (1.0f - phase) * phase * 4.0f);
		C2D_PlainImageTint(&tint, (color & 0x00ffffffu) | (alpha << 24), 1.0f);
		C2D_DrawImageAt(texture, VIEW_X + std::round(x), VIEW_Y + std::round(y), 0.04f, &tint);
	}
}

} // namespace mainMenuArt

namespace mainMenu {

bool load(bool continuing)
{
	if (!s_atlas.tex.data && !s_atlas.load("romfs:/main_menu.t3x", mainMenuRects, countOf(mainMenuRects)))
		return false;
	if (!gameStateZeroAvailable())
		gameStateSelectCharacter(false);
	s_continuing = continuing;
	s_tick = s_row = 0;
	s_fade = 255;
	s_pending = Event::None;
	s_confirmAge = -1;
	s_armorShooting = gameview::animIndexOf("shooting");
	s_xLogo = { TITLE_X_LOGO_DEFAULT, 0, 0, false };
	s_regenesis = { TITLE_REGENESIS_INTRO, 0, 0, false };
	s_cursor = { TITLE_CURSOR_IDLE, 0, 0, false };
	audioSetBgm(4); // MainMenuSong starts at the first key of the Godot title.
	return true;
}

void resume()
{
	s_pending = Event::None;
	s_confirmAge = -1;
	s_fade = 255;
	s_tick = std::max(s_tick, titleSkipTick);
	animPlay(s_cursor, TITLE_CURSOR_IDLE);
	audioSetBgm(4);
}

void unload()
{
	if (!s_atlas.tex.data)
		return;
	C3D_FrameSync();
	s_atlas.release();
}

Event update(u32 down, int dy)
{
	++s_tick;
	s_atlas.advance(s_xLogo);
	s_atlas.advance(s_cursor);
	if (s_tick >= titleRegenesisTick && s_atlas.advance(s_regenesis))
		animPlay(s_regenesis, TITLE_REGENESIS_DEFAULT);
	if (s_pending != Event::None)
	{
		if (s_confirmAge >= 0)
		{
			advanceConfirmation();
			if (s_confirmAge < titleConfirmDelay)
				return Event::None;
		}
		s_fade = std::min(255, s_fade + FADE_OUT_STEP);
		return s_fade == 255 ? s_pending : Event::None;
	}

	s_fade = std::max(0, s_fade - FADE_IN_STEP);
	if (s_tick == titleHitTick)
		audioPlaySfx(SFX_MENU_CONFIRM);
	if (down & KEY_B)
	{
		s_pending = Event::Slots;
		audioPlaySfx(SFX_TEXT);
	}
	else if ((down & KEY_SELECT) && s_tick >= titleRegenesisTick && gameStateZeroAvailable())
	{
		gameStateSelectCharacter(!gameStateIsZeroActive());
		audioPlaySfx(SFX_MENU_CURSOR);
	}
	else if (down & (KEY_A | KEY_START))
	{
		if (s_tick < titleSkipTick)
			s_tick = titleSkipTick;
		else
		{
			s_pending = ROW_EVENTS[s_row];
			animPlay(s_cursor, TITLE_CURSOR_SHOOT);
			s_shot = { TITLE_SHOT_STARTING_SHOT, 0, 0, false };
			s_confirmAge = s_shotTravelTicks = 0;
			audioPlaySfx(SFX_CHARGE_FULL);
		}
	}
	else if (s_tick >= titleRegenesisTick)
	{
		if (!dy)
			dy = bool(down & KEY_DDOWN) - bool(down & KEY_DUP);
		if (dy)
		{
			s_row = (s_row + dy + countOf(ROW_EVENTS)) % countOf(ROW_EVENTS);
			audioPlaySfx(SFX_MENU_CURSOR);
		}
	}
	return Event::None;
}

void draw(C3D_RenderTarget* target)
{
	if (!beginFrame(target))
		return;
	if (gameStateOptions().environmentParticles)
	{
		const float time = s_tick * STEP_TIME;
		drawBars(time);
		if (s_tick >= titleRedTick)
		{
			// Lightweight sprite passes for the red material behind the logo.
			constexpr MenuDust red[] = { { 193, 70, 105, 14, 3, 7 }, { 189, 107, 146, -12, 6, 10 } };
			drawDust(red[0], time - titleRedTick * STEP_TIME, 0xAF861u, C2D_Color32(100, 17, 18, 140));
			drawDust(red[1], time - titleRedTick * STEP_TIME, 0xAE12u, C2D_Color32(65, 13, 18, 127));
		}
	}
	drawLogos();
	drawChoices();
	endFrame(s_fade);
}

} // namespace mainMenu
