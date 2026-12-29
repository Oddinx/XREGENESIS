#include "game_ending.h"

#include <algorithm>
#include <cmath>

#include "achievements.h"
#include "audio.h"
#include "audio_manifest.h"
#include "dialog.h"
#include "game_state.h"
#include "game_view.h"
#include "sigma4_boss_sprite.h"

namespace gameEnding {
namespace {

using namespace gameview;
using namespace sigma4;

struct EndingKey { float time, x, y, ease; };
struct EndingTile { int rect, x, y; };
struct EndingLabel
{
	const EndingKey* keys;
	int count, first, end;
	LocKey key;
	int x, y, width;
	bool center;
	u32 color;
};
struct EndingScrollRow { const char* text; int y; };
struct EndingScrollRange { int first, end; };
struct EndingExplosion { int clip; float x, y; };
struct EndingSoundTimer { int start; float minWait, maxWait; };
struct EndingFrame { int tick, frame; };
struct Point { float x, y; };

template<class T, unsigned N> constexpr int endingCount(const T (&)[N]) { return N; }

#include "game_ending_data.h"

Tex3DS_SubTexture s_rects[endingCount(endingRects)];
BossAtlas s_atlas = { {}, s_rects, endingSteps, endingClips, endingPoses };
SpriteAnim s_valley, s_zero, s_explosions[endingCount(endingExplosions)];
Player s_player;
int s_tick, s_anim, s_frame;
int s_explosionTimers[endingCount(endingExplosionAudio)];
float s_animTime, s_zeroX;
bool s_done, s_notice, s_showZero;

float ease(float t, float curve)
{
	if (curve < 0)
		return t < 0.5f ? std::pow(2 * t, -curve) * 0.5f : 1.0f - std::pow(2 - 2 * t, -curve) * 0.5f;
	if (curve == 0)
		return 0;
	return curve < 1.0f ? 1.0f - std::pow(1.0f - t, 1.0f / curve) : std::pow(t, curve);
}

Point position(const EndingKey* keys, int count, float time)
{
	int index = 0;
	while (index + 1 < count && time >= keys[index + 1].time)
		++index;
	const EndingKey& a = keys[index];
	if (index + 1 == count || time <= a.time)
		return { a.x, a.y };
	const EndingKey& b = keys[index + 1];
	const float t = ease((time - a.time) / (b.time - a.time), a.ease);
	return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
}

template<unsigned N> Point position(const EndingKey (&track)[N], float time)
{
	return position(track, N, time);
}

void drawTile(const EndingTile& item, Point origin, const C2D_ImageTint* tint = nullptr)
{
	const auto image = s_atlas.image(item.rect);
	const float x = std::round(origin.x + item.x), y = std::round(origin.y + item.y);
	if (x + image.subtex->width > VIEW_X && x < VIEW_RIGHT && y + image.subtex->height > VIEW_Y && y < VIEW_BOTTOM)
		C2D_DrawImageAt(image, x, y, 0.0f, tint);
}

void drawCentered(int rect, float x, float y, const C2D_ImageTint* tint = nullptr)
{
	const auto image = s_atlas.image(rect);
	C2D_DrawImageAt(image, std::round(x - image.subtex->width * 0.5f),
	                std::round(y - image.subtex->height * 0.5f), 0.0f, tint);
}

void drawFortress(Point offset, float time)
{
	const Point fortress = position(endingFortress, time);
	const Point center = { offset.x + fortress.x, offset.y + fortress.y };
	drawCentered(endingFortressRect, center.x, center.y);
	if (s_tick < endingBlast)
		for (int i = 0; i < endingCount(endingExplosions); ++i)
			s_atlas.draw(s_explosions[i], center.x + endingExplosions[i].x, center.y + endingExplosions[i].y,
			             false, 0, nullptr, nullptr, 0.0f);
}

void drawBlastLight(Point offset, float time)
{
	const float energy = position(endingBlastLight, time).x;
	if (energy <= 0.0f || !gameState.lightsEnabled)
		return;
	const float w = endingExplosionLightSize[0], h = endingExplosionLightSize[1];
	const float exponent = 1.0f / endingBlastLightPasses;
	const float gain = (std::pow(1.0f + energy, exponent) - 1.0f) /
	                   (std::pow(1.0f + endingBlastLightPeak, exponent) - 1.0f);
	const auto gradient = s_atlas.image(endingBlastLightRect);
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32f(gain, gain, gain, 1.0f), 1.0f);
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_SetTintMode(C2D_TintMult);
	for (int i = 0; i < endingBlastLightPasses; ++i)
		C2D_DrawImageAt(gradient, offset.x + endingExplosionLightPosition[0] - w * 0.5f,
		                offset.y + endingExplosionLightPosition[1] - h * 0.5f, 0.0f, &tint,
		                w / gradient.subtex->width, h / gradient.subtex->height);
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	C2D_SetTintMode(C2D_TintSolid);
}

void drawLocalized(const EndingLabel& label, Point origin, int top, int bottom, float alpha)
{
	const u32 color = (label.color & 0xFFFFFF) | (u32(alpha * (label.color >> 24)) << 24);
	const int x = int(std::round(origin.x)) + label.x;
	const int y = int(std::round(origin.y)) + label.y;
	if (label.key != LocKey::endingScroll)
	{
		if (y + 20 > top && y < bottom)
			dialogDrawParagraph(locGet(label.key), x, y, label.width, 12, 0.2f, color, label.center);
		return;
	}
	const auto range = endingScrollRanges[unsigned(locGetLanguage())];
	for (int i = range.first; i < range.end; ++i)
	{
		const auto& row = endingScrollRows[i];
		if (y + row.y + 10 > top && y + row.y < bottom)
			dialogDrawLabel(row.text, x, y + row.y, 0.2f, color);
	}
}

void drawLabels(Point offset, float time)
{
	const auto anchor = position(endingTextOrigin, time);
	const Point panel = { offset.x + anchor.x, offset.y + anchor.y };
	const int left = std::max(VIEW_X, int(std::round(panel.x)));
	const int top = std::max(VIEW_Y, int(std::round(panel.y)));
	const int right = std::min(VIEW_RIGHT, int(std::round(panel.x + endingCreditsSize[0])));
	const int bottom = std::min(VIEW_BOTTOM, int(std::round(panel.y + endingCreditsSize[1])));
	if (left >= right || top >= bottom)
		return;
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - bottom, TOP_WIDTH - right,
	               TOP_HEIGHT - top, TOP_WIDTH - left);
	for (const auto& label : endingLabels)
	{
		if (time < label.keys[0].time)
			continue;
		const auto pos = position(label.keys, label.count, time);
		const Point origin = { panel.x + pos.x, panel.y + pos.y };
		C2D_ImageTint tint;
		const float alpha = label.key == LocKey::creditsTitle6 ? position(endingThanksAlpha, time).x : 1.0f;
		if (alpha <= 0)
			continue;
		if (locGetLanguage() != LanguageId::EN && label.key != LocKey::Count)
		{
			drawLocalized(label, origin, top, bottom, alpha);
			continue;
		}
		C2D_AlphaImageTint(&tint, alpha);
		for (int i = label.first; i < label.end; ++i)
			drawTile(endingText[i], origin, &tint);
	}
}

void updatePlayerSprite()
{
	if (s_tick < endingPlayerIdle)
	{
		for (const auto& key : endingPlayerTeleport)
			if (key.tick <= s_tick)
				s_frame = key.frame;
		s_player.x = endingPlayerFeet[0] + ending_teleportIn_x[s_frame];
		return;
	}
	const bool kneeling = s_tick >= endingKneel;
	const char* pose = kneeling ? "kneelDown" : "idle";
	advanceAnimation(animIndexOf(pose), 1000.0f / 60.0f, s_anim, s_frame, s_animTime);
	s_player.x = endingPlayerFeet[0] + (kneeling ? ending_kneelDown_x[s_frame] : ending_idle_x[s_frame]);
}

void updateExplosionAudio()
{
	const Point camera = position(endingCamera, s_tick / 60.0f);
	// Godot positions the three players at the fortress on scene entry.
	const float distance = std::hypot(endingFortress[0].x - camera.x, endingFortress[0].y - camera.y);
	for (int i = 0; i < endingCount(endingExplosionAudio); ++i)
	{
		int& ticks = s_explosionTimers[i];
		if (ticks == 0 || --ticks != 0)
			continue;
		playSigmaExplosionSound(i, sigmaExplosionGain(i, distance));
		// _stop_explosion_sfx makes the active timers one-shot. Their next timeout still plays.
		if (s_tick < endingBlast)
		{
			const auto& timer = endingExplosionAudio[i];
			ticks = std::max(1, int(std::ceil(60.0f * bossRandom(timer.minWait, timer.maxWait))));
		}
	}
}

} // namespace

bool load(bool showZero)
{
	if (!s_atlas.load("romfs:/game_ending.t3x", endingRects, endingCount(endingRects)))
		return false;
	s_tick = s_frame = 0;
	for (int i = 0; i < endingCount(endingExplosionAudio); ++i)
		s_explosionTimers[i] = endingExplosionAudio[i].start;
	s_animTime = 0;
	s_anim = animIndexOf("teleportIn");
	s_done = s_notice = false;
	s_showZero = showZero;
	s_player = {};
	s_player.x = endingPlayerFeet[0];
	s_player.y = endingPlayerFeet[1];
	s_player.facing = -1;
	s_player.onGround = true;
	s_zeroX = endingPlayerSpriteZeroPosition[0];
	s_zero = { ENDING_ZERO_RUN, 0, 0, false };
	animPlay(s_valley, ENDING_VALLEY_DEFAULT);
	for (int i = 0; i < endingCount(endingExplosions); ++i)
	{
		animPlay(s_explosions[i], endingExplosions[i].clip);
		for (int tick = 0; tick < i * 7; ++tick)
			s_atlas.advance(s_explosions[i]);
	}
	return true;
}

void unload() { s_atlas.release(); }
bool finished() { return s_done; }

void update(u32 down, u32 held)
{
	if (s_notice)
	{
		dialogInput(down);
		dialogUpdate();
		s_done = dialogFinished();
		return;
	}
	const int steps = held & (KEY_B | KEY_Y) ? 6 : 1;
	for (int step = 0; step < steps; ++step)
	{
		++s_tick;
		if (s_tick == endingMusic)
			audioSetBgm(CREDITS_BGM_TRACK);
		else if (s_tick == endingMusicOut)
			audioSetBgm(-1);
		else if (s_tick == endingBlast)
		{
			achievementsUnlock(AchievementId::Sigma);
			const float time = s_tick / 60.0f;
			const Point fortress = position(endingFortress, time);
			const Point camera = position(endingCamera, time);
			const float distance = std::hypot(fortress.x - camera.x, fortress.y - camera.y);
			// bigExplosionSFX in sound_manager.tscn.
			audioPlaySfxAtVolume(SFX_ENDING_FORTRESS_BLAST,
			                     std::pow(std::max(0.0f, 1.0f - distance / 600.0f), 0.10153162f));
		}
		else if (s_tick == endingPurist && !gameStateHasArmorOrTanks())
			achievementsUnlock(AchievementId::Purist);
		if (s_tick >= endingPlayerReveal)
			updatePlayerSprite();
		if (s_showZero && s_tick >= endingZeroRun)
		{
			if (s_zeroX > endingZeroMovement[0])
				s_zeroX = std::max(endingZeroMovement[0], s_zeroX - endingZeroMovement[1] / 60.0f);
			else if (s_zero.id == ENDING_ZERO_RUN)
				animPlay(s_zero, ENDING_ZERO_START_STOP_RUN);
			else if (s_zero.id == ENDING_ZERO_START_STOP_RUN && s_zero.frame == 0)
				animPlay(s_zero, ENDING_ZERO_IDLE);
			s_atlas.advance(s_zero);
		}
		s_atlas.advance(s_valley);
		for (SpriteAnim& explosion : s_explosions)
			if (s_tick < endingBlast && s_atlas.advance(explosion))
				explosion = { explosion.id, 0, 0, false };
		if (s_tick == endingFinish)
		{
			s_done = s_showZero;
			if (!s_done)
			{
				s_notice = true;
				dialogStart(endingZeroDialog, endingCount(endingZeroDialog));
			}
			break;
		}
	}
	// Fast-forward changes the AnimationPlayer timeline. Godot's SFX timers still use real frames.
	updateExplosionAudio();
}

void draw(C3D_RenderTarget* target)
{
	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	C2D_TargetClear(target, COLOUR_BLACK);
	C2D_Prepare();
	C2D_SceneBegin(target);
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	const float time = s_tick / 60.0f;
	const Point camera = position(endingCamera, time);
	camPixelX = int(std::round(camera.x)) - VIEW_WIDTH / 2;
	camPixelY = int(std::round(camera.y)) - VIEW_HEIGHT / 2;
	const Point offset = { float(VIEW_X - camPixelX), float(VIEW_Y - camPixelY) };
	for (const auto& tile : endingSky)
		drawTile(tile, offset);
	drawFortress(offset, time);
	drawBlastLight(offset, time);
	for (const auto& tile : endingMountains)
		drawTile(tile, offset);
	const Point farShift = position(endingFarMountainShift, time);
	const Point nearShift = position(endingNearMountainShift, time);
	for (const auto& tile : endingMountains2)
		drawTile(tile, { offset.x, offset.y + farShift.y - endingFarMountainShift[0].y });
	for (const auto& tile : endingMountains3)
		drawTile(tile, { offset.x, offset.y + nearShift.y - endingNearMountainShift[0].y });
	const Point valley = position(endingValley, time);
	const float shade = position(endingValleyTint, time).x;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32f(shade, shade, shade, 1.0f), 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	s_atlas.draw(s_valley, valley.x + offset.x - endingPoses[ENDING_VALLEY_DEFAULT].x,
	             valley.y + offset.y - endingPoses[ENDING_VALLEY_DEFAULT].y, false, 0, &tint, nullptr, 0.0f);
	const float groundShade = position(endingGroundShade, time).x;
	C2D_PlainImageTint(&tint, C2D_Color32f(groundShade, groundShade, groundShade, 1.0f), 1.0f);
	for (const auto& tile : endingGround)
		drawTile(tile, offset, &tint);
	const float hillShade = position(endingHillShade, time).x;
	C2D_PlainImageTint(&tint, C2D_Color32f(hillShade, hillShade, hillShade, 1.0f), 1.0f);
	drawCentered(endingLeftHillRect, endingLeftHillPosition[0] + offset.x, endingLeftHillPosition[1] + offset.y, &tint);
	C2D_SetTintMode(C2D_TintSolid);
	if (s_tick >= endingBeamStart && s_tick < endingBeamEnd)
	{
		const Point beam = position(endingTeleport, time);
		drawCentered(endingTeleportRect, offset.x + beam.x, offset.y + beam.y);
	}
	if (s_tick >= endingPlayerReveal)
		drawSprite(s_anim, s_frame, &s_player, 0, false);
	if (s_showZero && s_tick >= endingZeroRun)
		s_atlas.draw(s_zero, offset.x + s_zeroX, offset.y + endingPlayerSpriteZeroPosition[1], true,
		             0, nullptr, nullptr, 0.0f);
	drawLabels(offset, time);
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	dialogDraw(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	achievementsDrawPopup();
	C2D_Flush();
	C3D_FrameEnd(0);
}

} // namespace gameEnding
