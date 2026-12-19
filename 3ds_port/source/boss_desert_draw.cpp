#include "boss_desert.h"
#include "boss_hit_fx.h"
#include "boss_desert_internal.h"

#include <math.h>

#include "boss_death.h"
#include "boss_hud.h"
#include "dialog.h"
#include "game_state.h"
#include "game_view.h"
#include "tex_loader.h"

namespace desert::boss {
namespace {

constexpr int RECT_COUNT = sizeof(desertBossRects) / sizeof(desertBossRects[0]);
constexpr float BLAST_RIGHT_ANGLE = -2.0071286f; // -115 degrees (desert_boss_shot_flash.gd)
constexpr int VIGNETTE_COLUMNS = 8, VIGNETTE_ROWS = 6;

C3D_Tex texture;
Tex3DS_SubTexture rects[RECT_COUNT];
float vignette[VIGNETTE_ROWS + 1][VIGNETTE_COLUMNS + 1];

void sampleVignette()
{
	// low_health_overlay.gd uses the fourth-power distance from the center.
	for (int row = 0; row <= VIGNETTE_ROWS; ++row)
	{
		for (int col = 0; col <= VIGNETTE_COLUMNS; ++col)
		{
			const float x = 2.0f * col / VIGNETTE_COLUMNS - 1.0f;
			const float y = 2.0f * row / VIGNETTE_ROWS - 1.0f;
			const float distance = sqrtf(sqrtf(x * x * x * x + y * y * y * y));
			const float t = fminf(1.0f, fmaxf(0.0f, (distance - 0.2f) / 0.8f));
			const float edge = t * t * (3.0f - 2.0f * t);
			vignette[row][col] = edge * edge;
		}
	}
}

void drawCentered(C2D_Image image, float x, float y, bool mirror, const C2D_ImageTint* tint,
                  float angle, float scale, float depth)
{
	const float w = image.subtex->width * scale, h = image.subtex->height * scale;
	const C2D_DrawParams params = { { x, y, mirror ? -w : w, h }, { w * 0.5f, h * 0.5f }, depth, angle };
	C2D_DrawImage(image, &params, tint);
}

void drawBlastSand(float ox, float oy)
{
	const Encounter& b = subterra;
	if (b.blastDir == 0)
		return;
	constexpr int lastColor = sizeof(desertBlastRamp) / sizeof(*desertBlastRamp) - 1;
	C2D_SetTintMode(C2D_TintMult);
	for (const DesertBlastEmitter& emitter : desertBlastEmitters)
	{
		const VfxStream stream = { emitter.preprocess + b.blastSand.time * emitter.speedScale,
		                           emitter.preprocess + b.blastSand.lastEmission * emitter.speedScale };
		if (stream.time - stream.lastEmission >= emitter.lifetime)
			continue;
		const float x = b.blastX + ox + b.blastDir * emitter.originX;
		const float y = b.blastY + oy + (b.blastDir > 0 ? emitter.rightY : emitter.leftY);
		const C2D_Image sprite = bossImage(emitter.rect);
		for (int i = 0; i < emitter.count; ++i)
		{
			VfxStreamParticle sample;
			if (!vfxSampleStream(stream, emitter.lifetime, emitter.count, i, b.blastSeed + emitter.rect, sample))
				continue;
			const u8* rgba = desertBlastRamp[(int)(sample.age * (lastColor / emitter.lifetime) + 0.5f)];
			if (rgba[3] == 0)
				continue;
			const float variation = 0.5f + sample.offsetY * 0.5f;
			constexpr int headingCount = sizeof(emitter.headings) / sizeof(*emitter.headings);
			const DesertBlastHeading& heading = emitter.headings[(int)((sample.offsetX + 1.0f) * (headingCount * 0.5f))];
			const float distance = sample.age * (emitter.minSpeed + variation * (emitter.maxSpeed - emitter.minSpeed));
			const float px = roundf(x + b.blastDir * heading.x * distance);
			const float py = roundf(y + heading.y * distance);
			const float scale = emitter.minScale + variation * (emitter.maxScale - emitter.minScale);
			const float margin = sprite.subtex->width * scale * 0.5f;
			if (px + margin <= VIEW_X || px - margin >= VIEW_RIGHT || py + margin <= VIEW_Y || py - margin >= VIEW_BOTTOM)
				continue;
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, C2D_Color32(rgba[0], rgba[1], rgba[2], rgba[3]), 1.0f);
			drawCentered(sprite, px, py, false, &tint, 0.0f, scale, 0.0f);
		}
	}
	C2D_SetTintMode(C2D_TintSolid);
}

bossHud::WarningFrame warningFrame(int frame)
{
	const DesertBossStep& step = desertBossSteps[desertBossAnims[DSB_WARNING].start + frame];
	if (step.rect < 0)
		return {};
	return { bossImage(step.rect), step.centerX2, step.centerY2 };
}

} // namespace

C2D_Image bossImage(int rect)
{
	return { &texture, &rects[rect] };
}

C2D_Image image(int rect)
{
	return bossImage(rect);
}

bool load()
{
	// Loaded in RAM (not VRAM) to protect the Old 3DS 6 MB VRAM ceiling.
	if (!texLoad("romfs:/boss_desert.t3x", texture, TextureMemory::Ram))
		return false;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const DesertBossRect& r = desertBossRects[i];
		rects[i] = { (u16)r.w, (u16)r.h, (float)r.x / texture.width, 1.0f - (float)r.y / texture.height,
		             (float)(r.x + r.w) / texture.width, 1.0f - (float)(r.y + r.h) / texture.height };
	}
	sampleVignette();
	return true;
}

void exit()
{
	clearShots(false);
	enemyShotsBindExtra(SHOT_DESERT_TAIL, nullptr, 0);
	resetBabies();
	subterra = {};
	if (texture.data)
		C3D_TexDelete(&texture);
	texture = {};
}

namespace {

void drawFrame(const DesertBossStep& step, float x, float y, bool mirror,
               const C2D_ImageTint* tint, float angle = 0.0f, float scale = 1.0f, float depth = 0.0f)
{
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

void drawBaby(const Baby& baby, float ox, float oy)
{
	const bool mirrored = baby.direction < 0;
	const int frame = desertBossAnims[baby.anim.id].start + baby.anim.frame;
	DesertBossStep step = desertBossSteps[frame];
	if (gameState.lightsEnabled)
		step.rect = desertBabyLitRects[frame - DSB_BABY_FIRST_STEP][mirrored];

	C2D_ImageTint tint;
	const bool hitFlash = baby.invuln > 0 && (baby.invuln / 2) % 2 == 0;
	if (hitFlash)
		C2D_PlainImageTint(&tint, C2D_Color32(255, 235, 195, 255), 0.60f);
	drawFrame(step, baby.x + ox, baby.y + oy + DSB_BABY_SPRITE_Y, mirrored, hitFlash ? &tint : nullptr);
}

} // namespace

void drawSprite(const SpriteAnim& anim, float x, float y, bool mirror,
                const C2D_ImageTint* tint, float angle, float scale, float depth)
{
	const DesertBossStep& step = desertBossSteps[desertBossAnims[anim.id].start + anim.frame];
	drawFrame(step, x, y, mirror, tint, angle, scale, depth);
}

void draw(float ox, float oy)
{
	if (subterra.phase < Phase::Appear || subterra.phase == Phase::Exit || bossDeathSpriteHidden())
		return;

	for (const Baby& baby : subterra.babies)
	{
		if (baby.active)
			drawBaby(baby, ox, oy);
	}

	C2D_ImageTint tint;
	const C2D_ImageTint* use = nullptr;
	if (subterra.phase == Phase::Dying)
		use = bossDeathSpriteTint(tint) ? &tint : nullptr;
	else if (subterra.phase == Phase::Fight && subterra.hp > 0)
		use = bossHitTint(tint, subterra.invuln, INVULN_TICKS, C2D_Color32(182, 170, 255, 255), subterra.weakness);

	// desert_boss.tscn: AnimatedSprite2D position = (0, -34)
	const float x = subterra.x + ox;
	const float y = subterra.y + oy - 34.0f;
	drawSprite(subterra.body, x, y, subterra.direction > 0, use);

	if (subterra.phase == Phase::Dialogue && dialogSpeakerTalking(DLG_SUBTERRA))
		drawSprite(subterra.mouth, x - 16.0f, y + 16.0f);

	if (subterra.flashActive)
	{
		C2D_PlainImageTint(&tint, subterra.flashBig ? C2D_Color32(33, 215, 0, 255) :
		                                           C2D_Color32(255, 73, 82, 255), 1.0f);
		C2D_SetTintMode(C2D_TintMult);
		drawSprite(subterra.flash, subterra.flashX + ox, subterra.flashY + oy, false, &tint, 0.0f, 0.495f);
		C2D_SetTintMode(C2D_TintSolid);
	}
}

static void drawBlastFlash(float ox, float oy)
{
	const Encounter& b = subterra;
	if (!b.blastFlashActive)
		return;
	const float angle = b.blastDir > 0 ? BLAST_RIGHT_ANGLE : 0.0f;
	const float c = cosf(angle), s = sinf(angle);
	const float x = b.blastX + DSB_BLAST_FLASH_X + ox + DSB_BLAST_FLASH_OFFSET_X * c - DSB_BLAST_FLASH_OFFSET_Y * s;
	const float y = b.blastY + DSB_BLAST_FLASH_Y + oy + DSB_BLAST_FLASH_OFFSET_X * s + DSB_BLAST_FLASH_OFFSET_Y * c;

	// The flash's RGB channels supply per-pixel opacity in the RGBA5551 atlas.
	C2D_Flush();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C3D_BlendingColor(C2D_Color32(DSB_BLAST_FLASH_GRAY, DSB_BLAST_FLASH_GRAY, DSB_BLAST_FLASH_GRAY, 255));
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_CONSTANT_COLOR, GPU_ONE_MINUS_SRC_COLOR,
	               GPU_ZERO, GPU_ONE);
	drawSprite(b.blastFlash, x, y, false, nullptr, angle);
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
}

void drawBlastEffects(float ox, float oy)
{
	drawBlastFlash(ox, oy);
	drawBlastSand(ox, oy);
}

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (subterra.phase == Phase::Warning)
		bossHud::drawWarning(subterra.ticks, viewX, viewY, viewWidth, viewHeight, warningFrame);
	if (subterra.phase < Phase::Intro || subterra.phase == Phase::Exit || bossDeathFinished())
		return;
	const int shown = subterra.phase == Phase::Intro ? subterra.bar : subterra.hp;
	const C2D_Image bar = bossImage(DSB_BAR_RECT);
	// HealthBarBoss/Control moves down 105 px in desert_boss.tscn.
	const float x = viewX + roundf(432.4f - 66.0f - bar.subtex->width * 0.5f);
	const float y = viewY + roundf(60.4f + 105.0f - bar.subtex->height * 0.5f);
	bossHud::drawBarAt(shown, x, y, bar, bossImage(DSB_PIP_RECT), bossImage(DSB_PIP2_RECT));
}

void drawLowHealthPulse(float viewX, float viewY, float viewWidth, float viewHeight)
{
	const float alpha = 255.0f * subterra.lowHealthAlpha;
	if (alpha < 1.0f)
		return;
	const float w = viewWidth / VIGNETTE_COLUMNS, h = viewHeight / VIGNETTE_ROWS;
	auto color = [alpha](int row, int col) {
		return C2D_Color32(255, 0, 0, (u8)(alpha * vignette[row][col] + 0.5f));
	};
	for (int row = 0; row < VIGNETTE_ROWS; ++row)
		for (int col = 0; col < VIGNETTE_COLUMNS; ++col)
			C2D_DrawRectangle(viewX + col * w, viewY + row * h, 0.15f, w, h,
			                  color(row, col), color(row, col + 1), color(row + 1, col), color(row + 1, col + 1));
}

} // namespace desert::boss
