/* Fire boss drawing: atlas, boss, shots, babies, rising lava, the health bar and the warning. */
#include <math.h>

#include "boss_death.h"
#include "boss_fire.h"
#include "boss_fire_internal.h"
#include "tex_loader.h"

namespace fireBoss {

namespace {

constexpr int RECT_COUNT = sizeof(fireBossRects) / sizeof(fireBossRects[0]);
C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[RECT_COUNT];

void drawRect(int rect, float cx, float cy, bool mirror, const C2D_ImageTint* tint, float angle)
{
	const Tex3DS_SubTexture* sub = &s_subtextures[rect];
	const float w = sub->width, h = sub->height;
	C2D_DrawParams params;
	params.pos.x = floorf(cx);
	params.pos.y = floorf(cy);
	params.pos.w = mirror ? -w : w;
	params.pos.h = h;
	params.center.x = w * 0.5f;
	params.center.y = h * 0.5f;
	params.depth = 0.0f;
	params.angle = angle;
	C2D_DrawImage({ &s_texture, sub }, &params, tint);
}

int s_anim;

void drawTrail(const Trail& t, float ox, float oy)
{
	const Tex3DS_SubTexture& full = s_subtextures[FB_TRAIL_RECT];
	const float age = 1.0f - (float)t.life / (float)t.maxLife;
	const int cell = (int)(age * t.spin * 4.0f) & 3;
	const float du = (full.right - full.left) * 0.5f, dv = (full.bottom - full.top) * 0.5f;
	Tex3DS_SubTexture part = full;
	part.width = full.width / 2;
	part.height = full.height / 2;
	part.left = full.left + du * (float)(cell & 1);
	part.right = part.left + du;
	part.top = full.top + dv * (float)(cell >> 1);
	part.bottom = part.top + dv;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, age < 0.79f ? 1.0f : (1.0f - age) / 0.21f);
	C2D_DrawParams params;
	params.pos.x = floorf(t.x + ox);
	params.pos.y = floorf(t.y + oy);
	params.pos.w = (float)part.width;
	params.pos.h = (float)part.height;
	params.center.x = part.width * 0.5f;
	params.center.y = part.height * 0.5f;
	params.depth = 0.0f;
	params.angle = t.angle;
	C2D_DrawImage({ &s_texture, &part }, &params, &tint);
}


void drawLava(float ox, float oy)
{
	++s_anim;
	if (!s_lava.active)
		return;
	const float baseX = MIDDLE_X - 3.0f + ox;
	const float baseY = FB_SPAWN_Y + lavaOffsetY() + oy;
	for (const FireBossLavaCell& cell : fireBossLavaCells)
	{
		const float x = baseX + cell.x * (float)FB_LAVA_TILE + FB_LAVA_TILE * 0.5f;
		const float y = baseY + cell.y * (float)FB_LAVA_TILE + FB_LAVA_TILE * 0.5f;
		if (x < -32.0f || x > 420.0f || y < -32.0f || y > 260.0f)
			continue;
		drawRect(fireBossLavaFrames[cell.first + (s_anim / cell.ticks) % cell.count], x, y, false,
		         nullptr, 0.0f);
	}
}

} // namespace

bool drawLoad()
{
	if (!texLoad("romfs:/boss_fire.t3x", s_texture, TextureMemory::Vram))
		return false;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const FireBossRect& r = fireBossRects[i];
		s_subtextures[i] = {
			(u16)r.w, (u16)r.h,
			(float)r.x / FB_ATLAS_SIZE, 1.0f - (float)r.y / FB_ATLAS_SIZE,
			(float)(r.x + r.w) / FB_ATLAS_SIZE, 1.0f - (float)(r.y + r.h) / FB_ATLAS_SIZE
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

void drawFrame(int id, int frame, float cx, float cy, bool mirror, const C2D_ImageTint* tint,
               float angle)
{
	const FireBossFrame& step = fireBossFrames[fireBossClips[id].start + frame];
	if (step.rect < 0)
		return;
	const float offsetX = mirror ? -step.centerX2 : step.centerX2;
	drawRect(step.rect, cx + offsetX * 0.5f + s_subtextures[step.rect].width * 0.0f,
	         cy + step.centerY2 * 0.5f, mirror, tint, angle);
}

} // namespace fireBoss

using namespace fireBoss;

C2D_Image fireBossImage(int rect)
{
	return { &s_texture, &s_subtextures[rect] };
}

void fireBossDraw(float ox, float oy)
{
	if (s_b.visible && s_b.phase != Phase::Dormant && s_b.phase != Phase::RunIn &&
	    s_b.phase != Phase::Warning && s_b.phase != Phase::Done)
	{
		C2D_ImageTint tint;
		const C2D_ImageTint* use = nullptr;
		if (s_b.phase == Phase::Dying && bossDeathSpriteTint(tint))
			use = &tint;
		else if (s_b.flash > 0)
		{
			C2D_PlainImageTint(&tint, C2D_Color32(205, 235, 255, 255), 0.62f);
			use = &tint;
		}
		else if (s_b.invuln > 0 && (s_b.invuln / 3) % 2 == 0)
		{
			C2D_AlphaImageTint(&tint, 0.55f);
			use = &tint;
		}
		drawFrame(s_b.anim, s_b.pb.frame, s_b.x + ox, s_b.y - 26.0f + oy, s_b.flip, use);
		if (s_b.phase == Phase::Dialogue && s_b.talking)
		{
			const float mx = s_b.flip ? 11.0f : -11.0f;
			drawFrame(FB_MOUTH, s_b.mouthPb.frame, s_b.x + mx + ox, s_b.y - 28.0f + oy, s_b.flip);
		}
	}
	for (const Baby& b : s_babies)
		if (b.active)
			drawFrame(b.walking ? FB_BABY_WALK : FB_BABY_SPAWN, b.pb.frame, b.x + ox,
			          b.y - 16.0f + oy, b.dir > 0);
	for (const Blast& bl : s_blasts)
		if (bl.life > 0)
			drawFrame(FB_BLAST, bl.pb.frame, bl.x + ox, bl.y + oy, bl.dir > 0);
	for (const Shot& s : s_shots)
	{
		if (s.life <= 0)
			continue;
		const int id = s.state == 0 ? FB_SHOT_START : s.state == 2 ? FB_SHOT_HIT : FB_SHOT;
		const float angle = atan2f(s.vy, s.vx);
		drawFrame(id, s.pb.frame, s.x + ox, s.y + oy, false, nullptr, angle);
	}
	for (const Trail& t : s_trails)
		if (t.life > 0)
			drawTrail(t, ox, oy);
	C2D_ImageTint flashTint;
	C2D_AlphaImageTint(&flashTint, 0.56f);
	for (const Flash& f : s_flashes)
		if (f.active)
			drawFrame(FB_SHOT_FLASH, f.pb.frame, f.x + ox, f.y + oy, false, &flashTint);
}

void fireBossDrawForeground(float ox, float oy)
{
	drawLava(ox, oy);
	for (const Spark& s : s_sparks)
		if (s.life > 0)
			drawRect(FB_PARTICLE_RECTS[s.kind], s.x + ox, s.y + oy, false, nullptr, 0.0f);
}

void fireBossDrawHud(float viewX, float viewY, float viewWidth)
{
	int shown = s_b.hp;
	if (s_b.phase == Phase::Intro || s_b.phase == Phase::Dialogue || s_b.phase == Phase::Appear)
		shown = s_b.barShown;
	else if (s_b.phase != Phase::Fight && s_b.phase != Phase::Dying)
		return;
	if (shown > MAX_HP)
		shown = MAX_HP;
	if (shown <= 0 && s_b.phase != Phase::Fight && s_b.phase != Phase::Dying)
		return;
	const Tex3DS_SubTexture* bar = &s_subtextures[FB_BAR_RECT];
	const float x = viewX + viewWidth - bar->width - 3.0f, y = viewY + 41.0f;
	C2D_DrawImageAt({ &s_texture, bar }, x, y, 0.2f);
	C2D_DrawRectSolid(x + 10.0f, y + 2.0f, 0.2f, 8.0f, 66.0f, C2D_Color32(24, 24, 24, 255));
	const int low = shown < 32 ? shown : 32;
	for (int i = 0; i < low; ++i)
		C2D_DrawImageAt({ &s_texture, &s_subtextures[FB_PIP_RECT] }, x + 10.0f,
		                y + 64.0f - 2.0f * (float)i, 0.2f);
	for (int i = 0; i < shown - 32; ++i)
		C2D_DrawImageAt({ &s_texture, &s_subtextures[FB_PIP2_RECT] }, x + 10.0f,
		                y + 64.0f - 2.0f * (float)i, 0.2f);
}

void fireBossDrawOverlay(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (s_b.phase != Phase::Warning)
		return;
	static const float keys[][2] = { { 0.0f, 0.86f }, { 0.2f, 0.86f }, { 0.9f, 0.20f },
	                                 { 1.5667f, 0.86f }, { 2.3f, 0.20f }, { 3.0f, 0.86f }, { 3.8f, 0.0f } };
	const float t = s_b.phaseTicks / 60.0f;
	float alpha = 0.0f;
	for (int i = 0; i < 6; ++i)
		if (t >= keys[i][0] && t < keys[i + 1][0])
			alpha = keys[i][1] + (keys[i + 1][1] - keys[i][1]) * (t - keys[i][0]) /
			        (keys[i + 1][0] - keys[i][0]);
	int frame = s_b.phaseTicks * 13 / 60;
	if (frame > 6)
		frame = 6;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	if (frame < 1)
		return;
	const Tex3DS_SubTexture& full = s_subtextures[FB_WARNING_RECT];
	const float w = (float)FB_WARNING_WIDTHS[frame - 1];
	Tex3DS_SubTexture part = full;
	part.width = (u16)w;
	part.right = full.left + (full.right - full.left) * w / full.width;
	C2D_DrawImageAt({ &s_texture, &part }, floorf(viewX + (viewWidth - full.width) * 0.5f),
	                floorf(viewY + (viewHeight - full.height) * 0.5f), 0.3f, &tint, 1.0f, 1.0f);
}

void fireBossDrawLights(float ox, float oy, C2D_Image radialLight)
{
	if (s_b.phase != Phase::Fight)
		return;
	auto glowColor = [&](float wx, float wy, float rx, float ry, u32 color)
	{
		const float sx = wx + ox, sy = wy + oy;
		if (sx + rx < -8.0f || sx - rx > 408.0f || sy + ry < -8.0f || sy - ry > 248.0f)
			return;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, color, 1.0f);
		C2D_DrawImageAt(radialLight, sx - rx, sy - ry, 0.0f, &tint,
		                2.0f * rx / radialLight.subtex->width, 2.0f * ry / radialLight.subtex->height);
	};
	auto glow = [&](float wx, float wy, float rx, float ry, float energy)
	{
		glowColor(wx, wy, rx, ry, C2D_Color32(255, 150, 70, (u8)(energy * 44.0f)));
	};
	const float body = s_b.y - 26.0f;
	if (s_b.action == Action::Dashing && s_b.dashDir != 0 && s_b.visible)
		glow(s_b.x + 6.0f * s_b.dashDir, body + 7.0f, 48.0f, 48.0f, 2.0f);
	if (s_b.action == Action::FireBlast && s_b.anim == FB_SUMMON_BLAST && s_b.visible)
		glow(s_b.x, body + 22.0f, 48.0f, 48.0f, 1.52f);
	if (s_b.action == Action::RisingLava && s_b.partT > 0)
		glow(lavaMouthX(), lavaMouthY() + 12.0f + 88.0f, 64.0f, 128.0f, 2.0f);
	// FireBlast WorldLight (253,102,79, scale 1x0.2, texture_scale 1.4) + SelfLight center contrast.
	for (const Blast& bl : s_blasts)
	{
		if (bl.life <= 0)
			continue;
		glowColor(bl.x, bl.y, 180.0f, 38.0f, C2D_Color32(253, 102, 79, 130));
		glowColor(bl.x, bl.y, 140.0f, 22.0f, C2D_Color32(255, 220, 140, 95));
	}
	// FireBossShot & FireBossShotFlash warm WorldLight halos.
	for (const Shot& s : s_shots)
	{
		if (s.life <= 0 || s.state == 2)
			continue;
		const bool bright = s.pb.frame == 0;
		const float r = bright ? 46.0f : 28.0f;
		glowColor(s.x, s.y + 1.0f, r, r, C2D_Color32(255, 142, 105, bright ? 58 : 32));
	}
	for (const Flash& f : s_flashes)
		if (f.active)
			glowColor(f.x, f.y, 52.0f, 52.0f, C2D_Color32(255, 180, 130, 50));
}
