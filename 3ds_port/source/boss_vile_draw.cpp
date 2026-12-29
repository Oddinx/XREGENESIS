/* Vile boss drawing: atlas, sprite, health bar and warning banner. */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "audio.h"
#include "boss_vile.h"
#include "boss_hud.h"
#include "boss_hit_fx.h"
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
		if (s_v.phase == Phase::Fight && s_v.hp > 0)
			use = bossHitTint(tint, s_v.invuln, INVULN_TICKS, C2D_Color32(120, 140, 255, 255));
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

void vileDrawWarning(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (s_warn < WARNING_TICKS)
		bossHud::drawWarning(s_warn, viewX, viewY, viewWidth, viewHeight);
}
