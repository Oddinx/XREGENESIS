#include "boss_swamp.h"
#include "boss_swamp_internal.h"

#include <math.h>
#include <initializer_list>

#include "boss_death.h"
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

void drawGlow(float x, float y, float radius, u32 color, bool& additive)
{
	if (x + radius < VIEW_X || x - radius >= VIEW_RIGHT || y + radius < VIEW_Y || y - radius >= VIEW_BOTTOM)
		return;
	if (!additive)
	{
		C2D_Flush();
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
		additive = true;
	}
	const C2D_Image light = gameview::radialLight;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color, 1.0f);
	C2D_DrawImageAt(light, roundf(x - radius), roundf(y - radius), 0.0f, &tint,
	                2.0f * radius / light.subtex->width, 2.0f * radius / light.subtex->height);
}

void drawGlows(float ox, float oy)
{
	bool additive = false;
	if (bog.action == Action::LaserFire)
	{
		constexpr float RADIUS = 42.0f; // Bog's 64 px round gradient at scale 1.3.
		drawGlow(bog.x + bog.direction * 22.0f + ox, bog.y - 17.0f + oy,
		         RADIUS, C2D_Color32(255, 228, 173, 88), additive);
	}
	if (bog.phase == Phase::Fight || bog.phase == Phase::Dying)
	{
		constexpr float RADIUS = 4.8f; // CopterShot's 64 px GlowLight at scale 0.15.
		for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
		{
			const Shot& shot = enemyShotAt(i);
			if (!shot.active || shot.kind != SHOT_SWAMP_COPTER_BOMB)
				continue;
			const float energy = copterGlowEnergy(shot);
			if (energy > 0.0f)
				drawGlow(shot.x + ox, shot.y + oy, RADIUS,
				         C2D_Color32(255, 0, 0, (u8)(255.0f * energy + 0.5f)), additive);
		}
	}
	if (!additive)
		return;
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

void drawWarning(float x, float y, float width, float height)
{
	// warning_label.tscn drives both sprites with AnimationPlayer keyframes.
	constexpr int KEYS[] = { 0, 12, 54, 94, 138, 180, 228 };
	constexpr float ALPHA[] = { 0.86f, 0.86f, 0.20f, 0.86f, 0.20f, 0.86f, 0.0f };
	constexpr float SHADOW_ALPHA[] = { 0.72f, 0.72f, 0.39f, 0.72f, 0.39f, 0.72f, 0.0f };
	constexpr int FRAME_KEYS[] = { 0, 2, 4, 6, 8, 10, 12, 197, 200, 202, 204, 206, 208 };
	if (bog.ticks >= KEYS[6])
		return;
	int key = 0;
	while (bog.ticks >= KEYS[key + 1])
		++key;
	const float t = (float)(bog.ticks - KEYS[key]) / (KEYS[key + 1] - KEYS[key]);
	const float alpha = ALPHA[key] + (ALPHA[key + 1] - ALPHA[key]) * t;
	const float shadowAlpha = SHADOW_ALPHA[key] + (SHADOW_ALPHA[key + 1] - SHADOW_ALPHA[key]) * t;
	int frame = 0;
	while (frame < 12 && bog.ticks >= FRAME_KEYS[frame + 1])
		++frame;
	const int shadow = bog.ticks >= 14 ? 6 : bog.ticks >= 4 ? (bog.ticks - 2) / 2 : 0;
	const float cx = x + width * 0.5f + 1.0f;
	const float cy = y + height * 0.5f - 5.0f;
	// Approximate the original stage-wide red modulation with a translucent tint.
	C2D_DrawRectSolid(x, y, 0.3f, width, height, C2D_Color32(140, 12, 12, (u8)(alpha * 49.0f)));
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, (u8)(shadowAlpha * 255.0f)), 1.0f);
	drawSprite({ SB_WARNING, shadow, 0 }, cx + 1.0f, cy + 1.0f, false, &tint, 0.0f, 1.0f, 0.31f);
	C2D_AlphaImageTint(&tint, alpha);
	drawSprite({ SB_WARNING, frame <= 6 ? frame : 12 - frame, 0 }, cx, cy, false, &tint, 0.0f, 1.0f, 0.32f);
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/boss_swamp.t3x", bodyTexture, TextureMemory::Vram) ||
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
	clearTitle();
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
	drawBeam(ox, oy);
	C2D_ImageTint tint;
	const C2D_ImageTint* use = nullptr;
	if (bog.phase == Phase::Dying && bossDeathSpriteTint(tint))
		use = &tint;
	else if (bog.invuln > 0 && (bog.weakness ? (bog.invuln / 5) % 2 == 0 : bog.invuln > 48))
	{
		C2D_PlainImageTint(&tint, C2D_Color32(163, 184, 255, 255), 0.60f);
		use = &tint;
	}
	else if (bog.invuln > 0 && (bog.invuln / 3) % 2 == 0)
	{
		C2D_AlphaImageTint(&tint, 0.55f);
		use = &tint;
	}
	const float x = bog.x + ox, y = bog.y + oy - 24.0f;
	drawSprite(bog.body, x, y, bog.direction > 0, use);
	drawGlows(ox, oy);
	if (bog.phase == Phase::Dialogue && dialogSpeakerTalking(DLG_BOG))
		drawSprite(bog.mouth, x - 24.0f, y + 8.0f);
	if (bog.flashActive)
	{
		C2D_PlainImageTint(&tint, C2D_Color32(251, 196, 180, 169), 0.5f);
		drawSprite(bog.flash, bog.flashX + ox, bog.flashY + oy, false, &tint, 0.0f, 0.495f);
	}
}

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (titleActive())
	{
		drawTitle(viewX, viewY, viewWidth, viewHeight);
		return;
	}
	if (bog.phase == Phase::Warning)
		drawWarning(viewX, viewY, viewWidth, viewHeight);
	if (bog.phase < Phase::Intro || bog.phase == Phase::Exit || bossDeathFinished())
		return;
	const int shown = bog.phase == Phase::Intro ? bog.bar : bog.hp;
	const C2D_Image bar = bossImage(SB_BAR_RECT);
	const float x = viewX + viewWidth - bar.subtex->width - 3.0f;
	const float y = viewY + 41.0f;
	C2D_DrawImageAt(bar, x, y, 0.2f);
	C2D_DrawRectSolid(x + 10.0f, y + 2.0f, 0.2f, 8.0f, 66.0f, C2D_Color32(24, 24, 24, 255));
	for (int i = 0; i < shown && i < 32; ++i)
		C2D_DrawImageAt(bossImage(SB_PIP_RECT), x + 10.0f, y + 64.0f - 2.0f * i, 0.2f);
	for (int i = 32; i < shown; ++i)
		C2D_DrawImageAt(bossImage(SB_PIP2_RECT), x + 10.0f, y + 64.0f - 2.0f * (i - 32), 0.2f);
}

} // namespace swamp::boss
