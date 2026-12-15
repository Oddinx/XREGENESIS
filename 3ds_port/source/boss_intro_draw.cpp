/* Intro boss drawing: atlas, the boss and its parts, trucks, the health bar and the overlay. */
#include <math.h>
#include <stdint.h>

#include "audio.h"
#include "boss_intro.h"
#include "boss_intro_data.h"
#include "boss_intro_internal.h"
#include "camera.h"
#include "props.h"
#include "stage.h"
#include "tex_loader.h"
#include "vfx.h"
#include "weapons.h"

namespace introboss {

namespace {

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(introBossRects) / sizeof(introBossRects[0])];

} // namespace

bool drawLoad()
{
	if (!texLoad("romfs:/boss_intro.t3x", s_texture, TextureMemory::Vram))
		return false;
	for (unsigned i = 0; i < sizeof(introBossRects) / sizeof(introBossRects[0]); ++i)
	{
		const IntroBossRect& rect = introBossRects[i];
		s_subtextures[i] = {
			(u16)rect.w, (u16)rect.h,
			(float)rect.x / IB_ATLAS_SIZE, 1.0f - (float)rect.y / IB_ATLAS_SIZE,
			(float)(rect.x + rect.w) / IB_ATLAS_SIZE, 1.0f - (float)(rect.y + rect.h) / IB_ATLAS_SIZE
		};
	}
	return true;
}

void drawFree()
{
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
}

void drawFrame(IntroBossAnim id, int frame, float cx, float cy, const C2D_ImageTint* tint)
{
	const IntroBossFrame& step = introBossFrames[introBossClips[id].start + frame];
	if (step.rect < 0)
		return;
	const Tex3DS_SubTexture* sub = &s_subtextures[step.rect];
	C2D_DrawImageAt({ &s_texture, sub }, floorf(cx + step.centerX2 * 0.5f - sub->width * 0.5f),
	                floorf(cy + step.centerY2 * 0.5f - sub->height * 0.5f), 0.0f, tint);
}

const C2D_ImageTint* flashTint(C2D_ImageTint& tint, u32 color)
{
	C2D_PlainImageTint(&tint, color, 0.60f);
	return &tint;
}

} // namespace introboss

using namespace introboss;

C2D_Image introBossImage(int rect)
{
	return { &s_texture, &s_subtextures[rect] };
}

void introBossDraw(float offsetX, float offsetY)
{
	if (s_b.phase == Phase::Fight || s_b.phase == Phase::Dying)
	{
		const float x = s_b.x + offsetX, y = s_b.y + offsetY;
		if (x + 120.0f < 0.0f || x - 220.0f > 400.0f + 16.0f || y + 40.0f < 0.0f || y - 420.0f > 240.0f + 24.0f)
		{
			s_b.culled = true;
			goto projectiles;
		}
		s_b.culled = false;
		const bool hurt = s_b.invuln > 0;
		C2D_ImageTint bodyTint, orbTint, gun0Tint, gun1Tint, blackTint;
		const C2D_ImageTint* body = hurt ? flashTint(bodyTint, C2D_Color32(255, 235, 200, 255)) : nullptr;
		const C2D_ImageTint* orb = hurt ? flashTint(orbTint, C2D_Color32(255, 110, 255, 255)) : nullptr;
		const C2D_ImageTint* gun0 = s_b.gunFlash[0] > 0 ? flashTint(gun0Tint, C2D_Color32(80, 80, 255, 255)) : body;
		const C2D_ImageTint* gun1 = s_b.gunFlash[1] > 0 ? flashTint(gun1Tint, C2D_Color32(80, 80, 255, 255)) : body;
		const C2D_ImageTint* mainTint = body;
		if (s_b.bodyBlack)
		{
			C2D_PlainImageTint(&blackTint, C2D_Color32(0, 0, 0, 255), 0.9f);
			mainTint = &blackTint;
		}
		if (s_b.showWheels)
			drawFrame(s_b.dir == 1 ? IB_WHEELS_BWD : IB_WHEELS_FWD, s_b.wheels.frame,
			          x + 29.0f, y - 15.0f, nullptr);
		drawFrame(IB_BODY, 0, x, y - 102.0f, mainTint);
		if (s_b.showBigGun)
			drawFrame(IB_BIGGUN, s_b.bigGun.frame, x - 20.0f, y - 184.0f, body);
		for (int i = 0; i < 2; ++i)
		{
			if (!s_b.showGun[i])
				continue;
			drawFrame(s_b.gunDead[i] ? IB_GUN_DEAD : IB_GUN, s_b.gunDead[i] ? 0 : s_b.gun[i].frame,
			          x - 71.0f + 8.0f * i, y - 19.0f - 32.0f * i, i == 0 ? gun0 : gun1);
		}
		if (s_b.showOrb)
			drawFrame(IB_ORB, s_b.orb.frame, x - 29.0f, y - 110.0f, orb);
		if (s_b.showFace)
			drawFrame(IB_FACE, s_b.face.frame, x - 45.0f, y - 121.0f, body);
		if (hurt && s_b.phase == Phase::Fight)
		{
			C2D_ImageTint sparks;
			C2D_AlphaImageTint(&sparks, 0.6f);
			drawFrame(IB_SPARKS, s_b.sparks.frame, x - 28.0f, y - 117.0f, &sparks);
		}
	}
projectiles:
	for (const Truck& truck : s_trucks)
		if (truck.life > 0)
		{
			C2D_ImageTint tint;
			drawFrame(IB_TRUCK, truck.variant, truck.x + offsetX, truck.y + offsetY,
			          truck.flash > 0 ? flashTint(tint, C2D_Color32(80, 80, 255, 255)) : nullptr);
		}
	for (const Shot& shot : s_shots)
		if (shot.life > 0)
			drawFrame(IB_SHOT, s_shotAnim.frame, shot.x + offsetX, shot.y + offsetY, nullptr);
	for (const BigShot& shot : s_big)
		if (shot.life > 0)
			drawFrame(IB_BIGSHOT, shot.anim.frame, shot.x + offsetX, shot.y + offsetY, nullptr);
}

void introBossDrawBackdrop(float viewX, float viewY, float viewWidth, float viewHeight)
{
	const int start = PART_STEP_TICKS * 6;
	if (s_b.phase != Phase::Dying || s_b.dyingTicks <= start)
		return;
	const float t = (s_b.dyingTicks - start) / 60.0f;
	float alpha = 0.0f;
	if (t < 1.0f)
		alpha = t;
	else if (t < 4.5333f)
		alpha = 1.0f;
	else if (t < 7.0333f)
		alpha = 1.0f - (t - 4.5333f) / 2.5f;
	if (alpha > 0.0f)
		C2D_DrawRectSolid(viewX, viewY, 0.0f, viewWidth, viewHeight, C2D_Color32(255, 255, 255, (u8)(alpha * 255.0f)));
}

void introBossDrawHud(float viewX, float viewY, float viewWidth)
{
	if (s_b.phase != Phase::Fight && s_b.phase != Phase::Dying)
		return;
	if (s_b.phase == Phase::Fight && s_barFill < ORB_HP * BAR_FILL_STEP)
		++s_barFill;
	int shown = s_b.orbHp;
	const int filled = s_barFill / BAR_FILL_STEP;
	if (filled < shown)
		shown = filled;
	if (shown > s_lastShown && s_b.phase == Phase::Fight)
		audioPlaySfx(SFX_BAR_TICK);
	s_lastShown = shown;
	const Tex3DS_SubTexture* bar = &s_subtextures[IB_BAR_RECT];
	const float x = viewX + viewWidth - bar->width - 3.0f, y = viewY + 41.0f;
	C2D_DrawImageAt({ &s_texture, bar }, x, y, 0.2f);
	C2D_DrawRectSolid(x + 10.0f, y + 2.0f, 0.2f, 8.0f, 66.0f, C2D_Color32(24, 24, 24, 255));
	for (int i = 0; i < shown; ++i)
		C2D_DrawImageAt({ &s_texture, &s_subtextures[IB_PIP_RECT] }, x + 10.0f,
		                y + 64.0f - 2.0f * (float)i, 0.2f);
}

void introBossDrawOverlay(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (s_warn >= WARNING_TICKS)
		return;
	static const float keys[][2] = { { 0.0f, 0.86f }, { 0.2f, 0.86f }, { 0.9f, 0.20f },
	                                 { 1.5667f, 0.86f }, { 2.3f, 0.20f }, { 3.0f, 0.86f }, { 3.8f, 0.0f } };
	const float t = s_warn / 60.0f;
	float alpha = 0.0f;
	for (int i = 0; i < 6; ++i)
		if (t >= keys[i][0] && t < keys[i + 1][0])
			alpha = keys[i][1] + (keys[i + 1][1] - keys[i][1]) *
			        (t - keys[i][0]) / (keys[i + 1][0] - keys[i][0]);
	int frame = s_warn * 13 / 60;
	if (frame > 6)
		frame = 6;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	drawFrame(IB_WARNING, frame, viewX + viewWidth * 0.5f, viewY + viewHeight * 0.5f, &tint);
}
