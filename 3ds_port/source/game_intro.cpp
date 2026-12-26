#include "game_intro.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "audio_manifest.h"
#include "boot_log.h"
#include "game_view.h"
#include "sigma4_boss_sprite.h"

namespace gameIntro {
namespace {

using namespace sigma4;

struct IntroView { int x, y, left, top, right, bottom, width; };
struct IntroKey { float time, value; };
struct IntroImage { int rect, x, y; };
struct LogoFrame { C2D_Image image; int x, y; };
struct IntroColorKey { float time, r, g, b, a; };
struct IntroParticleLayer
{
	const int* rects;
	int rectCount;
	const IntroColorKey* colors;
	int colorCount, count;
	float x, y, extentX, extentY, gravity, minScale, maxScale, lifetime, start, stop, animSpeed;
};

#include "game_intro_data.h"

static_assert(TOP_HEIGHT == introScreenHeight && BOTTOM_WIDTH == introScreenHeight,
              "The exported scroll crosses one native screen height");
constexpr IntroView SINGLE_VIEW = { VIEW_X, VIEW_Y, VIEW_X, VIEW_Y, VIEW_RIGHT, VIEW_BOTTOM, TOP_WIDTH };
constexpr IntroView UPPER_VIEW = { VIEW_X, VIEW_Y, VIEW_X, VIEW_Y, VIEW_RIGHT, TOP_HEIGHT, TOP_WIDTH };
constexpr IntroView LOWER_VIEW = { (BOTTOM_HEIGHT - VIEW_WIDTH) / 2, VIEW_Y - TOP_HEIGHT,
                                   0, 0, BOTTOM_HEIGHT, BOTTOM_WIDTH - VIEW_Y, BOTTOM_HEIGHT };

template<class T, unsigned N> constexpr unsigned countOf(const T (&)[N]) { return N; }

Tex3DS_SubTexture s_rects[countOf(introRects)];
BossAtlas s_atlas = { {}, s_rects, introSteps, introClips, introPoses };
C3D_RenderTarget* s_bottom;
SpriteAnim s_capcom, s_justin;
float s_time, s_exitTime, s_exitGain, s_exitLength;
float s_glitchNext, s_glitchEnd, s_glitchLength;
float s_masterVolume, s_soundEnd, s_musicGain;
u32 s_random;
bool s_audio, s_exiting, s_capcomDone, s_justinDone;

// SoundManager's slow music fade runs in decibels.
constexpr float MUSIC_FADE_OUT = 12.0f;
constexpr float DSP_TAIL = 2 * STEP_TIME;

float scrollExtension() { return s_bottom ? introDualScrollSeconds : 0.0f; }

void loadBottomTarget()
{
	bootLog("game_intro: bottom target allocation begin, vram_free=%lu",
	        static_cast<unsigned long>(vramSpaceFree()));
	s_bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
	bootLog("game_intro: C2D_CreateScreenTarget(bottom) ok=%d", s_bottom != nullptr);
}

float lerp(float a, float b, float t)
{
	return a + (b - a) * t;
}

template<unsigned N>
float sample(const IntroKey (&keys)[N], float time, bool smooth = false)
{
	for (unsigned i = 1; i < N; ++i)
	{
		if (time >= keys[i].time)
			continue;
		const auto& a = keys[i - 1];
		const auto& b = keys[i];
		const float t = std::max(0.0f, time - a.time) / (b.time - a.time);
		return lerp(a.value, b.value, smooth ? t * t * (3.0f - 2.0f * t) : t);
	}
	return keys[N - 1].value;
}

float randomRange(float low, float high)
{
	s_random ^= s_random << 13;
	s_random ^= s_random >> 17;
	s_random ^= s_random << 5;
	return lerp(low, high, float(s_random >> 16) * (1.0f / 65535.0f));
}

void setGain(float gain)
{
	if (s_audio && s_musicGain != gain)
		ndspSetMasterVol(s_masterVolume * gain);
	s_musicGain = gain;
}

void playSfx(SfxId id, float duration)
{
	audioPlaySfx(id);
	if (s_audio)
		s_soundEnd = std::max(s_soundEnd, s_time + duration + DSP_TAIL);
}

void startExit(bool skipped)
{
	s_exiting = true;
	s_exitGain = s_musicGain;
	// Give any recent one-shot time to drain under black before restoring the master volume.
	s_exitLength = std::max(skipped ? introCovered : introRevealStart, s_soundEnd - s_time);
}

void updateGlitch()
{
	if (s_time >= s_glitchNext)
	{
		if (s_time >= introGlitchStart && s_time < introGlitchStop + scrollExtension())
		{
			s_glitchEnd = s_time + s_glitchLength;
			s_glitchNext = s_time + randomRange(0.5f, 7.0f);
			playSfx(SFX_CLICK, introClickTail);
		}
		else
			s_glitchNext = s_time + introGlitchInterval;
	}
	if (s_glitchEnd > 0 && s_time >= s_glitchEnd)
	{
		s_glitchEnd = 0;
		s_glitchLength = randomRange(0.05f, 0.5f);
	}
}

void advanceLogo(SpriteAnim& logo, bool& done, float previous, float start)
{
	if (done || s_time < start)
		return;
	constexpr float ticksPerSecond = BOSS_ANIM_TICK / STEP_TIME;
	const int ticks = std::round((s_time - std::max(previous, start)) * ticksPerSecond);
	done = animAdvance(logo, introClips, introSteps, ticks);
}

void sceneScissor(int left, int top, int right, int bottom, int width)
{
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - bottom, width - right,
	               TOP_HEIGHT - top, width - left);
}

void sceneScissor(const IntroView& view)
{
	sceneScissor(view.left, view.top, view.right, view.bottom, view.width);
}

LogoFrame logoFrame(const SpriteAnim& anim)
{
	const BossPose& pose = introPoses[anim.id];
	const BossStep& step = introSteps[s_atlas.step(anim)];
	const auto image = s_atlas.image(step.rect);
	return { image, int(std::round(VIEW_X + pose.x + pose.offsetX + (step.centerX2 - image.subtex->width) * 0.5f)),
	                int(std::round(VIEW_Y + pose.y + pose.offsetY + (step.centerY2 - image.subtex->height) * 0.5f)) };
}

void drawJustinLight(const LogoFrame& logo, float alpha, const IntroView& view)
{
	const BossPose& pose = introPoses[INTRO_JUSTIN_DEFAULT];
	const auto light = s_atlas.image(introLightRect);
	const int x = std::round(VIEW_X + pose.x + sample(introLightX, s_time));
	const int y = std::round(VIEW_Y + pose.y + sample(introLightY, s_time));
	const int halfWidth = light.subtex->width / 2, halfHeight = light.subtex->height / 2;
	const int right = logo.x + logo.image.subtex->width;
	if (x + halfWidth <= logo.x || x - halfWidth >= right)
		return;

	sceneScissor(logo.x, logo.y, right, logo.y + logo.image.subtex->height, view.width);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32f(alpha, alpha, alpha, 1), 1);
	C2D_DrawImageAt(light, x - halfWidth, y - halfHeight, 0.21f, &tint);
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	sceneScissor(view);
}

void drawLabelsAndLogos(const IntroView& view)
{
	const float inspired = sample(introInspiredAlpha, s_time);
	const float fan = sample(introFanAlpha, s_time);
	const float justin = fan * sample(introJustinAlpha, s_time);
	const float capcom = sample(introCapcomAlpha, s_time);
	C2D_ImageTint tint;
	if (inspired > 0)
	{
		const auto& item = introInspiredLabel[0];
		C2D_PlainImageTint(&tint, C2D_Color32f(1, 1, 1, inspired), 1);
		C2D_DrawImageAt(s_atlas.image(item.rect), VIEW_X + item.x, VIEW_Y + item.y, 0.1f, &tint);
	}
	if (fan > 0)
	{
		const auto visible = unsigned(sample(introFanReveal, s_time) * countOf(introFanLabel));
		C2D_PlainImageTint(&tint, C2D_Color32f(1, 1, 1, fan), 1);
		for (unsigned i = 0; i < visible; ++i)
		{
			const auto& item = introFanLabel[i];
			if (item.rect >= 0)
				C2D_DrawImageAt(s_atlas.image(item.rect), VIEW_X + item.x, VIEW_Y + item.y, 0.1f, &tint);
		}
	}
	if (justin > 0)
	{
		const auto frame = logoFrame(s_justin);
		C2D_PlainImageTint(&tint, C2D_Color32f(1, 1, 1, justin), 1);
		C2D_DrawImageAt(frame.image, frame.x, frame.y, 0.2f, &tint);
		drawJustinLight(frame, justin, view);
	}
	if (capcom > 0)
	{
		const auto frame = logoFrame(s_capcom);
		const float light = sample(introCapcomColor, s_time);
		C2D_PlainImageTint(&tint, C2D_Color32f(light, light, light, capcom), 1);
		C2D_DrawImageAt(frame.image, frame.x, frame.y, 0.1f, &tint);
	}
}

void drawScroll(const IntroView& view)
{
	const float x = sample(introScrollX, s_time);
	const float y = s_bottom ? sample(introDualScrollY, s_time) : sample(introScrollY, s_time);
	const bool glitch = s_glitchEnd > s_time;
	const float flicker = glitch ? 1.0f + 0.15f * std::sin(s_time * 8.0f) : 1.0f;
	const float trigger = glitch ? std::sin(s_time * 50.0f) * 43758.5453f : 0;
	const bool tear = trigger - std::floor(trigger) >= 0.5f;
	for (const auto& row : introScrollLines)
	{
		const auto image = s_atlas.image(row.rect);
		const int top = view.y + int(std::round(y + row.y));
		if (top >= view.bottom || top + image.subtex->height <= view.top)
			continue;
		float shift = 0;
		C2D_ImageTint tint;
		if (glitch)
		{
			// Sample the Godot wave per text row. Keep the bitmap glyphs pixel-aligned.
			shift = std::sin(row.y * 0.014f + s_time * 2.0f);
			if (tear)
				shift += std::sin(row.y * 0.07f + s_time * 20.0f) * 10.0f;
			C2D_PlainImageTint(&tint, C2D_Color32f(0, flicker * 0.44f, flicker * 0.56f, 1), 1);
		}
		C2D_DrawImageAt(image, view.x + std::round(x + row.x + shift), top, 0.3f, glitch ? &tint : nullptr);
	}
}

u32 particleColor(const IntroParticleLayer& layer, float phase)
{
	int i = 1;
	while (i < layer.colorCount - 1 && phase >= layer.colors[i].time)
		++i;
	const auto& a = layer.colors[i - 1];
	const auto& b = layer.colors[i];
	const float t = std::min(1.0f, std::max(0.0f, (phase - a.time) / (b.time - a.time)));
	return C2D_Color32f(lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t), lerp(a.a, b.a, t));
}

void drawParticles(const IntroView& view, unsigned index, float depth)
{
	const auto& layer = introParticleLayers[index];
	const VfxStream stream = { s_time - layer.start, layer.stop + scrollExtension() - layer.start };
	if (stream.time < 0 || stream.time > stream.lastEmission + layer.lifetime)
		return;
	// Rising particles originate under the shared canvas. Scanner streaks
	// span its height so each one has a single location across the panels.
	const float extraHeight = s_bottom ? introScreenHeight : 0;
	const float emitterY = layer.y + (index == 3 ? extraHeight * 0.5f : extraHeight);
	const float extentY = layer.extentY + (index == 3 ? extraHeight * 0.5f : 0);
	for (int i = 0; i < layer.count; ++i)
	{
		VfxStreamParticle particle;
		if (!vfxSampleStream(stream, layer.lifetime, layer.count, i, 0x5BC713u + index, particle, 0.5f))
			continue;
		const float phase = particle.age / layer.lifetime;
		const float scale = lerp(layer.minScale, layer.maxScale, (particle.offsetY + 1.0f) * 0.5f);
		// In the original CurveTexture the animation stays near frame zero
		// through the visible part of the bubble's rise.
		const float anim = layer.animSpeed > 0 ? phase * layer.animSpeed * sample(introBubbleCurve, phase, true) : 0;
		const int frame = std::min(layer.rectCount - 1, int(anim * layer.rectCount));
		const auto image = s_atlas.image(layer.rects[frame]);
		const float x = layer.x + particle.offsetX * layer.extentX;
		const float y = emitterY + particle.offsetY * extentY
		              + 0.5f * layer.gravity * particle.age * particle.age;
		const float width = image.subtex->width * scale;
		const float height = image.subtex->height * scale;
		const int left = view.x + int(std::round(x - width * 0.5f));
		const int top = view.y + int(std::round(y - height * 0.5f));
		if (top >= view.bottom || top + height <= view.top || left >= view.right || left + width <= view.left)
			continue;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, particleColor(layer, phase), 1);
		C2D_DrawImageAt(image, left, top, depth, &tint, scale, scale);
	}
}

void drawScanlines(const IntroView& view)
{
	const auto& layer = introParticleLayers[3];
	if (s_time < layer.start || s_time > layer.stop + scrollExtension() + layer.lifetime)
		return;
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ZERO, GPU_ONE);
	drawParticles(view, 3, 0.4f);
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

void drawPanel(C3D_RenderTarget* target, const IntroView& view, bool logos, float fade)
{
	C2D_TargetClear(target, COLOUR_BLACK);
	C2D_SceneBegin(target);
	sceneScissor(view);
	C2D_SetTintMode(C2D_TintMult);
	drawParticles(view, 0, 0.0f);
	drawParticles(view, 1, 0.0f);
	drawParticles(view, 2, 0.05f);
	if (logos)
		drawLabelsAndLogos(view);
	drawScroll(view);
	drawScanlines(view);
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
	if (fade > 0.0f)
	{
		C2D_DrawRectSolid(view.left, view.top, 0.5f, view.right - view.left, view.bottom - view.top,
		                  C2D_Color32f(0, 0, 0, fade));
		C2D_Flush();
	}
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
}

} // namespace

bool load()
{
	if (s_atlas.tex.data)
		return true;
	if (!s_atlas.load("romfs:/game_intro.t3x", introRects, countOf(introRects)))
		return false;
	loadBottomTarget();

	s_capcom = { INTRO_CAPCOM_DEFAULT, 0, 0, false };
	s_justin = { INTRO_JUSTIN_DEFAULT, 0, 0, false };
	s_capcomDone = s_justinDone = false;
	s_time = s_exitTime = s_soundEnd = s_glitchEnd = 0;
	s_exitGain = s_musicGain = 1;
	s_glitchNext = introGlitchInterval;
	s_glitchLength = introGlitchDuration;
	s_random = u32(svcGetSystemTick()) | 1u;
	s_exiting = false;
	s_audio = audioIsEnabled();
	if (s_audio)
		s_masterVolume = ndspGetMasterVol();
	return true;
}

void unload()
{
	if (!s_atlas.tex.data)
		return;
	if (s_audio)
	{
		audioSetBgm(-1);
		ndspSetMasterVol(s_masterVolume);
		s_audio = false;
	}
	C3D_FrameSync();
	if (s_bottom)
	{
		C3D_RenderTargetDetachOutput(s_bottom);
		C3D_RenderTargetDelete(s_bottom);
		s_bottom = nullptr;
	}
	s_atlas.release();
}

void update(u32 down, float dt)
{
	if (!s_exiting && (down & (KEY_START | KEY_A)))
		startExit(true);
	if (s_exiting)
	{
		s_exitTime += dt;
		setGain(s_exitGain * std::max(0.0f, 1.0f - s_exitTime / introFadeDuration));
		return;
	}

	const float previous = s_time;
	s_time += dt;
	const auto crossed = [previous](float at) { return previous < at && s_time >= at; };
	if (crossed(introJustinPlay))
		playSfx(SFX_SHINE, introShineTail);
	if (crossed(introCapcomSong))
		audioSetBgm(CAPCOM_BGM_TRACK);
	if (crossed(introDialogSong))
		audioSetBgm(INTRO_DIALOG_BGM_TRACK);
	if (crossed(introDataSound))
		playSfx(SFX_INTRO_DATA_SCREEN, introDataTail);

	const float musicFade = introMusicFade + scrollExtension();
	if (s_time >= musicFade)
		setGain(std::pow(10.0f, -4.0f * (s_time - musicFade) / MUSIC_FADE_OUT));

	advanceLogo(s_justin, s_justinDone, previous, introJustinPlay);
	advanceLogo(s_capcom, s_capcomDone, previous, introCapcomPlay);
	updateGlitch();
	if (s_time >= introExit + scrollExtension())
		startExit(false);
}

bool draw(C3D_RenderTarget* target)
{
	const unsigned frame = bootLogFrame();
	if (frame)
		bootLog("frame %u: before C3D_FrameBegin", frame);
	const bool began = C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	if (frame)
		bootLog("frame %u: after C3D_FrameBegin, ok=%d", frame, began);
	if (!began)
		return false;
	C2D_Prepare();
	const float fade = s_exiting ? std::min(1.0f, s_exitTime / introFadeDuration) : 0.0f;
	if (frame)
		bootLog("frame %u: intro top panel begin", frame);
	drawPanel(target, s_bottom ? UPPER_VIEW : SINGLE_VIEW, true, fade);
	if (s_bottom)
	{
		if (frame)
			bootLog("frame %u: intro bottom panel begin", frame);
		drawPanel(s_bottom, LOWER_VIEW, false, fade);
	}
	if (frame)
		bootLog("frame %u: before C3D_FrameEnd", frame);
	C3D_FrameEnd(0);
	if (frame)
		bootLog("frame %u: after C3D_FrameEnd", frame);
	return true;
}

bool finished()
{
	return s_exiting && s_exitTime >= s_exitLength;
}

} // namespace gameIntro
