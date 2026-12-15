/* Vile boss drawing: atlas, sprite, the health bar, the warning banner and the clear overlay. */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "audio.h"
#include "boss_vile.h"
#include "boss_vile_data.h"
#include "camera.h"
#include "dialog.h"
#include "props.h"
#include "stage.h"
#include "tex_loader.h"
#include "vfx.h"
#include "vile_dialog.h"
#include "weapons.h"
#include "boss_vile_internal.h"

namespace vile {

namespace {

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(vileRects) / sizeof(vileRects[0])];
C2D_TextBuf s_textBuf;
C2D_Text s_textClear, s_textVile, s_textZero, s_textPrompt;

} // namespace

bool drawLoad()
{
	if (!texLoad("romfs:/boss_vile.t3x", s_texture, TextureMemory::Vram))
		return false;
	for (unsigned i = 0; i < sizeof(vileRects) / sizeof(vileRects[0]); ++i)
	{
		const VileRect& rect = vileRects[i];
		s_subtextures[i] = {
			(u16)rect.w, (u16)rect.h,
			(float)rect.x / VILE_ATLAS_SIZE, 1.0f - (float)rect.y / VILE_ATLAS_SIZE,
			(float)(rect.x + rect.w) / VILE_ATLAS_SIZE, 1.0f - (float)(rect.y + rect.h) / VILE_ATLAS_SIZE
		};
	}
	s_textBuf = C2D_TextBufNew(160);
	if (!s_textBuf)
		return false;
	C2D_TextParse(&s_textClear, s_textBuf, "STAGE CLEAR");
	C2D_TextParse(&s_textVile, s_textBuf, "VILE RETREATS");
	C2D_TextParse(&s_textZero, s_textBuf, "ZERO RESCUES X");
	C2D_TextParse(&s_textPrompt, s_textBuf, "A RESTART STAGE   START MENU");
	return true;
}

void drawFree()
{
	if (s_textBuf)
	{
		C2D_TextBufDelete(s_textBuf);
		s_textBuf = nullptr;
	}
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
}

void drawFrame(VileAnim id, int frame, float cx, float cy, bool mirror,
               const C2D_ImageTint* tint, float angle)
{
	const VileFrame& step = vileFrames[vileClips[id].start + frame];
	if (step.rect < 0)
		return;
	const Tex3DS_SubTexture* sub = &s_subtextures[step.rect];
	const float w = sub->width, h = sub->height;
	const float offsetX = mirror ? -step.centerX2 : step.centerX2;
	C2D_DrawParams params;
	params.pos.x = floorf(cx + offsetX * 0.5f);
	params.pos.y = floorf(cy + step.centerY2 * 0.5f);
	params.pos.w = mirror ? -w : w;
	params.pos.h = h;
	params.center.x = w * 0.5f;
	params.center.y = h * 0.5f;
	params.depth = 0.0f;
	params.angle = angle;
	C2D_DrawImage({ &s_texture, sub }, &params, tint);
}

} // namespace vile

using namespace vile;

void vileDraw(float offsetX, float offsetY)
{
	if (s_v.visible)
	{
		C2D_ImageTint tint;
		const C2D_ImageTint* use = nullptr;
		if (s_v.flash > 0)
		{
			C2D_PlainImageTint(&tint, C2D_Color32(120, 140, 255, 255), 0.60f);
			use = &tint;
		}
		else if (s_v.invuln > 0 && (s_v.invuln / 3) % 2 == 0)
		{
			C2D_AlphaImageTint(&tint, 0.55f);
			use = &tint;
		}
		drawFrame(s_v.animId, s_v.anim.frame, s_v.x + (s_v.dir == 1 ? 12.0f : -12.0f) + offsetX,
		          s_v.y + offsetY, s_v.dir == -1, use);
	}
	for (const Shot& shot : s_shots)
	{
		if (shot.life > 0)
			drawFrame(VILE_SHOT, s_shotAnim.frame, shot.x + offsetX, shot.y + offsetY, false,
			          nullptr, shot.angle);
	}
}

void vileDrawHud(float viewX, float viewY, float viewWidth)
{
	int shown = s_v.hp;
	if (s_v.phase == Phase::Intro && s_warn >= WARNING_TICKS && s_v.phaseTicks > INTRO_WALK_TICKS)
		shown = (s_v.phaseTicks - INTRO_WALK_TICKS) * MAX_HP / (INTRO_TICKS - INTRO_WALK_TICKS);
	else if (s_v.phase != Phase::Fight)
		return;
	if (shown > MAX_HP)
		shown = MAX_HP;
	static int s_lastShown;
	if (s_v.phase == Phase::Intro && shown > s_lastShown && true)
		audioPlaySfx(SFX_BAR_TICK);
	s_lastShown = shown;
	const Tex3DS_SubTexture* bar = &s_subtextures[VILE_BAR_RECT];
	const float x = viewX + viewWidth - bar->width - 3.0f, y = viewY + 41.0f;
	// Same depth as X's HUD: equal depth passes, so later draws sit over the frame.
	C2D_DrawImageAt({ &s_texture, bar }, x, y, 0.2f);
	C2D_DrawRectSolid(x + 10.0f, y + 2.0f, 0.2f, 8.0f, 66.0f, C2D_Color32(24, 24, 24, 255));
	// 32 pips 2 px apart per layer; the second layer (HP 33..64) is drawn over the first.
	const int low = shown < 32 ? shown : 32;
	for (int i = 0; i < low; ++i)
		C2D_DrawImageAt({ &s_texture, &s_subtextures[VILE_PIP_RECT] }, x + 10.0f,
		                y + 64.0f - 2.0f * (float)i, 0.2f);
	for (int i = 0; i < shown - 32; ++i)
		C2D_DrawImageAt({ &s_texture, &s_subtextures[VILE_PIP2_RECT] }, x + 10.0f,
		                y + 64.0f - 2.0f * (float)i, 0.2f);
}

void vileDrawOverlay(float viewX, float viewY, float viewWidth, float viewHeight)
{
	const float cx = viewX + viewWidth * 0.5f, cy = viewY + viewHeight * 0.5f;
	const u32 baseline = C2D_WithColor | C2D_AtBaseline | C2D_AlignCenter;
	if (s_warn < WARNING_TICKS)
	{
		static const float keys[][2] = { { 0.0f, 0.86f }, { 0.2f, 0.86f }, { 0.9f, 0.20f },
		                                 { 1.5667f, 0.86f }, { 2.3f, 0.20f }, { 3.0f, 0.86f }, { 3.8f, 0.0f } };
		const float t = s_warn / 60.0f;
		float alpha = 0.0f;
		for (int i = 0; i < 6; ++i)
			if (t >= keys[i][0] && t < keys[i + 1][0])
				alpha = keys[i][1] + (keys[i + 1][1] - keys[i][1]) *
				        (t - keys[i][0]) / (keys[i + 1][0] - keys[i][0]);
		// Frame 0 of the clip is the blank frame, so the six letters runs 1..6.
		int frame = s_warn * 13 / 60;
		if (frame > 6)
			frame = 6;
		C2D_ImageTint tint;
		C2D_AlphaImageTint(&tint, alpha);
		drawFrame(VILE_WARNING, frame, viewX + viewWidth * 0.5f, viewY + viewHeight * 0.5f, false, &tint);
		return;
	}
	if (!vileStageClear())
		return;
	C2D_DrawRectSolid(viewX + 1.0f, viewY + 1.0f, 0.25f, viewWidth - 2.0f, viewHeight - 2.0f,
	                  C2D_Color32(3, 8, 17, 170));
	C2D_DrawRectSolid(cx - 120.0f, cy - 40.0f, 0.25f, 240.0f, 80.0f, C2D_Color32(72, 121, 162, 255));
	C2D_DrawRectSolid(cx - 119.0f, cy - 39.0f, 0.25f, 238.0f, 78.0f, C2D_Color32(9, 21, 39, 250));
	C2D_DrawText(&s_textClear, baseline, cx, cy - 8.0f, 0.3f, 0.9f, 0.9f,
	             C2D_Color32(114, 222, 255, 255));
	C2D_DrawText(s_v.loserIsX ? &s_textZero : &s_textVile, baseline, cx, cy + 12.0f, 0.3f, 0.5f, 0.5f,
	             C2D_Color32(235, 243, 255, 255));
	C2D_DrawText(&s_textPrompt, baseline, cx, cy + 32.0f, 0.3f, 0.4f, 0.4f,
	             C2D_Color32(168, 193, 219, 255));
}
