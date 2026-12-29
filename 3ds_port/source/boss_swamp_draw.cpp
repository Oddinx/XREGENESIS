#include "boss_swamp.h"
#include "boss_swamp_internal.h"

#include <math.h>
#include <initializer_list>

#include "boss_death.h"
#include "boss_hit_fx.h"
#include "boss_hud.h"
#include "game_state.h"
#include "game_view.h"
#include "tex_loader.h"

namespace swamp::boss {
namespace {

constexpr int RECT_COUNT = sizeof(swampBossRects) / sizeof(swampBossRects[0]);
C3D_Tex bodyTexture, beamTexture;
Tex3DS_SubTexture rects[RECT_COUNT];

C3D_Tex& textureFor(int rect)
{
	return rect < SWAMP_BOSS_BEAM_RECT_START ? bodyTexture : beamTexture;
}

} // namespace

C2D_Image bossImage(int rect)
{
	return { &textureFor(rect), &rects[rect] };
}

namespace {

void drawCentered(C2D_Image image, float x, float y, bool mirror, const C2D_ImageTint* tint,
                  float angle, float scale, float depth)
{
	const float w = image.subtex->width * scale, h = image.subtex->height * scale;
	// Citro2D mirrors a negative width around a positive center, as in the player renderer.
	const C2D_DrawParams params = { { x, y, mirror ? -w : w, h }, { w * 0.5f, h * 0.5f }, depth, angle };
	C2D_DrawImage(image, &params, tint);
}

void drawBeamFrame(const SpriteAnim& anim, float x, float y, bool mirror)
{
	const SwampBossStep& step = swampBossSteps[swampBossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const SwampBossBeamFrame& frame = swampBossBeamFrames[step.rect];
	const float sign = mirror ? -1.0f : 1.0f;
	for (int i = frame.start; i < frame.start + frame.count; ++i)
	{
		const SwampBossBeamLayer& layer = swampBossBeamLayers[i];
		const C2D_Image sprite = bossImage(layer.rect);
		const float halfWidth = sprite.subtex->width * 0.5f;
		const float halfHeight = sprite.subtex->height * 0.5f;
		const float cx = roundf(x + (step.centerX2 + layer.centerX2) * sign * 0.5f - halfWidth) + halfWidth;
		const float cy = roundf(y + (step.centerY2 + layer.centerY2) * 0.5f - halfHeight) + halfHeight;
		if (cx + halfWidth < VIEW_X || cx - halfWidth >= VIEW_RIGHT)
			continue;
		C2D_ImageTint tint;
		C2D_AlphaImageTint(&tint, layer.opacity / 255.0f);
		drawCentered(sprite, cx, cy, mirror, &tint, 0.0f, 1.0f, 0.0f);
	}
}

void drawBeam(float ox, float oy)
{
	if (bog.action != Action::LaserPrep && bog.action != Action::LaserFire && bog.action != Action::LaserEnd)
		return;
	const bool right = bog.direction > 0;
	const float x = bog.x + ox + (right ? 220.0f : -210.0f);
	const float y = bog.y + oy - 25.0f;
	constexpr float LEFT_PARTS[] = { -302.0f, -507.0f, -712.0f };
	constexpr float RIGHT_PARTS[] = { 710.5f, 505.5f, 300.5f };
	for (int i = 0; i < 3; ++i)
		drawBeamFrame(bog.beamPart, x + (right ? RIGHT_PARTS[i] : LEFT_PARTS[i]), y, false);
	drawBeamFrame(bog.beam, x, y, right);
}

void drawGlowEllipse(float x, float y, float rx, float ry, u32 color, bool& additive)
{
	if (x + rx < VIEW_X || x - rx >= VIEW_RIGHT || y + ry < VIEW_Y || y - ry >= VIEW_BOTTOM)
		return;
	if (!additive)
	{
		C2D_Flush();
		C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
		               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
		additive = true;
	}
	const C2D_Image light = gameview::radialLight;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color, 1.0f);
	C2D_DrawImageAt(light, roundf(x - rx), roundf(y - ry), 0.0f, &tint,
	                2.0f * rx / light.subtex->width, 2.0f * ry / light.subtex->height);
}

void drawGlow(float x, float y, float radius, u32 color, bool& additive)
{
	drawGlowEllipse(x, y, radius, radius, color, additive);
}

void drawGlows(float ox, float oy)
{
	if (!gameState.lightsEnabled)
		return;
	bool additive = false;
	if (bog.action == Action::LaserFire)
	{
		// LaserMain/LaserLightBack (swamp_boss.tscn: color 255,241,165, energy 0.5 along beam)
		const float beamMidX = bog.x + bog.direction * 220.0f + ox;
		drawGlowEllipse(beamMidX, bog.y - 19.0f + oy, 320.0f, 68.0f,
		                C2D_Color32(255, 241, 165, 86), additive);
		constexpr float RADIUS = 42.0f; // Bog's 64 px round gradient at scale 1.3 (energy 2.71 + ambient).
		drawGlow(bog.x + bog.direction * 22.0f + ox, bog.y - 17.0f + oy,
		         RADIUS, C2D_Color32(255, 228, 173, 145), additive);
	}
	if (bog.phase == Phase::Fight || bog.phase == Phase::Dying)
	{
		constexpr float COPTER_RADIUS = 4.8f; // CopterShot's 64 px GlowLight at scale 0.15.
		for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
		{
			const Shot& shot = enemyShotAt(i);
			if (!shot.active)
				continue;
			if (shot.kind == SHOT_SWAMP_COPTER_BOMB)
			{
				const float energy = copterGlowEnergy(shot);
				if (energy > 0.0f)
					drawGlow(shot.x + ox, shot.y + oy, COPTER_RADIUS,
					         C2D_Color32(255, 0, 0, (u8)(255.0f * energy + 0.5f)), additive);
			}
			else if (shot.kind == SHOT_SWAMP_HOMING && !shot.hit)
			{
				// swamp_boss_shot.tscn: BackLight (252,186,107, scale 0.6 on 256px) + SelfLight (1.1).
				drawGlow(shot.x + ox, shot.y + oy, 52.0f, C2D_Color32(252, 186, 107, 82), additive);
			}
			else if (shot.kind == SHOT_SWAMP_PARACHUTE)
			{
				// parachute_bomb.tscn: SelfLight/WorldLight at (-1, 8).
				drawGlow(shot.x - 1.0f + ox, shot.y + 8.0f + oy, 12.0f,
				         C2D_Color32(255, 235, 190, 42), additive);
			}
		}
	}
	if (!additive)
		return;
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

} // namespace

bool load(TextureMemory memory)
{
	if (!texLoad("romfs:/boss_swamp.t3x", bodyTexture, memory) ||
	    !texLoad("romfs:/boss_swamp_beam.t3x", beamTexture, TextureMemory::Ram))
		return false;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const SwampBossRect& r = swampBossRects[i];
		const C3D_Tex& tex = textureFor(i);
		rects[i] = { (u16)r.w, (u16)r.h, (float)r.x / tex.width, 1.0f - (float)r.y / tex.height,
		             (float)(r.x + r.w) / tex.width, 1.0f - (float)(r.y + r.h) / tex.height };
	}
	return true;
}

void exit()
{
	clearShots(false);
	enemyShotsBindExtra(SHOT_SWAMP_PARACHUTE, nullptr, 0);
	bog = {};
	for (C3D_Tex* tex : { &bodyTexture, &beamTexture })
	{
		if (tex->data)
			C3D_TexDelete(tex);
		*tex = {};
	}
}

void drawSprite(const SpriteAnim& anim, float x, float y, bool mirror,
                const C2D_ImageTint* tint, float angle, float scale, float depth)
{
	const SwampBossStep& step = swampBossSteps[swampBossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = bossImage(step.rect);
	const float sign = mirror ? -1.0f : 1.0f;
	const float w = sprite.subtex->width * scale;
	const float h = sprite.subtex->height * scale;
	const float dx = step.centerX2 * sign * scale * 0.5f;
	const float dy = step.centerY2 * scale * 0.5f;
	const float c = angle != 0.0f ? cosf(angle) : 1.0f;
	const float s = angle != 0.0f ? sinf(angle) : 0.0f;
	const float left = roundf(x + dx * c - dy * s);
	const float top = roundf(y + dx * s + dy * c);
	if (left + w < 0.0f || left - w > 400.0f || top + h < 0.0f || top - h > 240.0f)
		return;
	drawCentered(sprite, left, top, mirror, tint, angle, scale, depth);
}

void draw(float ox, float oy)
{
	if (bog.phase < Phase::Appear || bog.phase == Phase::Exit || bossDeathSpriteHidden())
		return;
	C2D_ImageTint tint;
	const C2D_ImageTint* use = nullptr;
	if (bog.phase == Phase::Dying)
		use = bossDeathSpriteTint(tint) ? &tint : nullptr;
	else if (bog.phase == Phase::Fight && bog.hp > 0)
		use = bossHitTint(tint, bog.invuln, INVULN_TICKS, C2D_Color32(163, 184, 255, 255), bog.weakness);
	const float x = bog.x + ox, y = bog.y + oy - 24.0f;
	drawSprite(bog.body, x, y, bog.direction > 0, use);
}

void drawForeground(float ox, float oy)
{
	if (bog.phase < Phase::Appear || bog.phase == Phase::Exit || bossDeathSpriteHidden())
		return;
	// LaserMain is at z=6, ahead of both Bog (4) and Zero (5).
	drawBeam(ox, oy);
	drawGlows(ox, oy);
	if (bog.phase == Phase::Dialogue && dialogSpeakerTalking(DLG_BOG))
		drawSprite(bog.mouth, bog.x + ox - 24.0f, bog.y + oy - 16.0f);
	if (bog.flashActive)
	{
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(251, 196, 180, 169), 0.5f);
		drawSprite(bog.flash, bog.flashX + ox, bog.flashY + oy, false, &tint, 0.0f, 0.495f);
	}
}

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (bog.phase == Phase::Warning)
		bossHud::drawWarning(bog.ticks, viewX, viewY, viewWidth, viewHeight);
	if (bog.phase < Phase::Intro || bog.phase == Phase::Exit || bossDeathFinished())
		return;
	const int shown = bog.phase == Phase::Intro ? bog.bar : bog.hp;
	bossHud::drawBar(shown, viewX, viewY, viewWidth,
	                 bossImage(SB_BAR_RECT), bossImage(SB_PIP_RECT), bossImage(SB_PIP2_RECT));
}

} // namespace swamp::boss
