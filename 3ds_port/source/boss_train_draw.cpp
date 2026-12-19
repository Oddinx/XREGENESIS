#include "boss_train.h"
#include "boss_train_internal.h"

#include <math.h>

#include "boss_death.h"
#include "boss_hit_fx.h"
#include "boss_hud.h"
#include "tex_loader.h"

namespace train::boss {
namespace {

constexpr int RECT_COUNT = sizeof(trainBossRects) / sizeof(*trainBossRects);
C3D_Tex texture;
Tex3DS_SubTexture rects[RECT_COUNT];

const TrainBossStep& currentFrame(const SpriteAnim& anim)
{
	return trainBossSteps[trainBossAnims[anim.id].start + anim.frame];
}

bossHud::WarningFrame warningFrame(int frame)
{
	const TrainBossStep& step = trainBossSteps[trainBossAnims[TRB_WARNING].start + frame];
	return step.rect < 0 ? bossHud::WarningFrame{} :
	                      bossHud::WarningFrame{ image(step.rect), step.centerX2, step.centerY2 };
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/boss_train.t3x", texture, TextureMemory::Ram))
		return false;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const TrainBossRect& r = trainBossRects[i];
		rects[i] = { (u16)r.w, (u16)r.h, (float)r.x / texture.width, 1.0f - (float)r.y / texture.height,
		             (float)(r.x + r.w) / texture.width, 1.0f - (float)(r.y + r.h) / texture.height };
	}
	return true;
}

void exit()
{
	clearShots(false);
	clearWalls(false);
	boss = {};
	if (texture.data)
	{
		enemyShotsBindExtra(SHOT_TRAIN_SCRAP, nullptr, 0);
		C3D_TexDelete(&texture);
	}
	texture = {};
}

C2D_Image image(int rect)
{
	return texture.data ? C2D_Image{ &texture, &rects[rect] } : C2D_Image{};
}

void drawSprite(C2D_Image sprite, const TrainBossPose& pose, float x, float y,
                bool flip, const C2D_ImageTint* tint, float angle)
{
	if (!sprite.subtex)
		return;
	const float w = sprite.subtex->width * pose.scale;
	const float h = sprite.subtex->height * pose.scale;
	x = roundf(x + pose.x + pose.offsetX * pose.scale);
	y = roundf(y + pose.y + pose.offsetY * pose.scale);
	if (x + w < 0.0f || x - w > 400.0f || y + h < 0.0f || y - h > 240.0f)
		return;
	const C2D_DrawParams params = {
		{ x, y, (pose.flip != flip) ? -w : w, h }, { w * 0.5f, h * 0.5f }, 0.0f, angle
	};
	C2D_DrawImage(sprite, &params, tint);
}

void drawFrame(const SpriteAnim& anim, const TrainBossPose& pose, float x, float y,
               bool flip, const C2D_ImageTint* tint, float angle)
{
	const TrainBossStep& step = currentFrame(anim);
	if (step.rect < 0)
		return;
	// Cropping transparent pixels shifts the center relative to the Godot pivot.
	const float dx = step.centerX2 * pose.scale * (pose.flip != flip ? -0.5f : 0.5f);
	const float dy = step.centerY2 * pose.scale * 0.5f;
	const float c = angle == 0.0f ? 1.0f : cosf(angle);
	const float s = angle == 0.0f ? 0.0f : sinf(angle);
	drawSprite(image(step.rect), pose, x + dx * c - dy * s, y + dx * s + dy * c, flip, tint, angle);
}

void draw(float ox, float oy)
{
	if (boss.phase < Phase::Appear || boss.phase == Phase::Exit || bossDeathSpriteHidden())
		return;
	drawWalls(ox, oy);

	C2D_ImageTint tint;
	const C2D_ImageTint* use = nullptr;
	if (boss.phase == Phase::Dying)
		use = bossDeathSpriteTint(tint) ? &tint : nullptr;
	else if (boss.phase == Phase::Fight)
		use = bossHitTint(tint, boss.invuln, INVULN_TICKS, C2D_Color32(182, 170, 255, 255), boss.weakness);

	TrainBossPose bodyPose = TRB_BODY_POSE;
	bodyPose.x = boss.spriteX;
	bodyPose.flip = boss.direction > 0;
	drawFrame(boss.body, bodyPose, boss.x + ox, boss.y + oy, false, use);
	if (boss.phase == Phase::Dialogue && dialogSpeakerTalking(DLG_RAIL_RACCOON))
		drawFrame(boss.mouth, TRB_MOUTH_POSE, boss.x + bodyPose.x + ox, boss.y + bodyPose.y + oy, false);
	if (boss.flashOn)
	{
		C2D_PlainImageTint(&tint, C2D_Color32(249, 244, 253, 169), 1.0f);
		C2D_SetTintMode(C2D_TintMult);
		drawFrame(boss.flash, TRB_FLASH_POSE, boss.flashX + ox, boss.flashY + oy, false, &tint);
		C2D_SetTintMode(C2D_TintSolid);
	}
}

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (!texture.data)
		return;
	if (boss.phase == Phase::Warning)
		bossHud::drawWarning(boss.ticks, viewX, viewY, viewWidth, viewHeight, warningFrame);
	if (boss.phase < Phase::Intro || boss.phase == Phase::Exit)
		return;
	const int shown = boss.phase == Phase::Intro ? boss.bar : boss.hp;
	bossHud::drawBar(shown, viewX, viewY, viewWidth,
	                 image(TRB_BAR_RECT), image(TRB_PIP_RECT), image(TRB_PIP2_RECT));
}

} // namespace train::boss
