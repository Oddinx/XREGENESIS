#include "water_gimmicks_internal.h"

#include <algorithm>
#include <cmath>

#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "tex_loader.h"

namespace water { namespace gimmicks {
namespace {

using namespace gameview;
constexpr int ART_COUNT = sizeof(artRects) / sizeof(*artRects);
C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[ART_COUNT];

Point rotate(Point p, float angle)
{
	const float c = std::cos(angle), s = std::sin(angle);
	return { c * p.x - s * p.y, s * p.x + c * p.y };
}

Point transform(const Spawn& spawn, Point p)
{
	const Point offset = rotate({ p.x * spawn.scale.x, p.y * spawn.scale.y }, spawn.angle);
	return { spawn.pos.x + offset.x, spawn.pos.y + offset.y };
}

C2D_ImageTint hitTint()
{
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(183, 198, 255, 255), 0.6f);
	return tint;
}

void drawShips(float ox, float oy)
{
	const auto tint = hitTint();
	for (int i = 0; i < SHIPS; ++i)
	{
		const Ship& ship = shipState[i];
		if (!ship.active)
			continue;
		const float x = ships[i].pos.x + ox, y = ship.y + oy;
		drawAnim(ship.anim, x, y, 0, 1, 1, 0, ship.mainFlash ? &tint : nullptr);
		if (ship.sinking)
			continue;
		for (int pipe = 0; pipe < PIPES; ++pipe)
			if (!ship.pipeGone[pipe])
				drawSprite(PIPE_RECT, x + pipes[pipe].pos.x, y + pipes[pipe].pos.y, 0, 1, 1, 0,
				           ship.pipeFlash[pipe] ? &tint : nullptr);
	}
}

void drawRiders(float ox, float oy)
{
	const auto tint = hitTint();
	for (int i = 0; i < RIDERS; ++i)
	{
		const Rider& rider = riderState[i];
		if (rider.gone)
			continue;
		const float x = riders[i].transform.pos.x + ox, y = rider.y + oy;
		drawAnim(rider.brace, x, y);
		if (rider.exploding)
			continue;
		const float cabX = x + rider.x, cabY = y + RIDER_START.y;
		drawAnim(rider.anim, cabX, cabY, 0, 1, 1, 0, rider.flash ? &tint : nullptr);
		if (rider.muzzle.id >= 0)
			drawAnim(rider.muzzle, cabX + (rider.muzzleLeft ? -10 : 10), cabY - 5,
			         0, rider.muzzleLeft ? -0.495f : 0.495f, 0.495f);
	}
}

u32 particleColor(const ParticleColor* ramp, float progress)
{
	const ParticleColor* first = ramp;
	while (progress > first[1].age)
		++first;
	const float t = (progress - first->age) / (first[1].age - first->age);
	u8 c[4];
	for (int i = 0; i < 4; ++i)
		c[i] = std::round(first->rgba[i] + (first[1].rgba[i] - first->rgba[i]) * t);
	return C2D_Color32(c[0], c[1], c[2], c[3]);
}

template <size_t N>
void drawEmitters(const Emitter (&emitters)[N], const int* frames, int frameCount,
                  const ParticleColor* ramp, float ox, float oy)
{
	for (unsigned i = 0; i < N; ++i)
	{
		const Emitter& def = emitters[i];
		const auto& spawn = def.transform;
		const float travel = 0.5f * def.gravity * def.lifetime * def.lifetime;
		const Point end = transform(spawn, { 0, travel });
		if (std::max(spawn.pos.x, end.x) + ox < VIEW_X - 12 || std::min(spawn.pos.x, end.x) + ox > VIEW_RIGHT + 12 ||
		    std::max(spawn.pos.y, end.y) + oy < VIEW_Y - 12 || std::min(spawn.pos.y, end.y) + oy > VIEW_BOTTOM + 12)
			continue;
		const float time = ambientTime * def.speedScale + i * 0.181f;
		for (int p = 0; p < def.count; ++p)
		{
			VfxStreamParticle part;
			if (!vfxSampleStream({ time, time }, def.lifetime, def.count, p, i + 1, part))
				continue;
			const float progress = part.age / def.lifetime;
			const bool bubble = frameCount > 1;
			const float drift = bubble ? part.offsetX * part.age * 5.0f : 0.0f;
			const Point center = transform(spawn, { drift, travel * progress * progress });
			const float scale = def.minScale + (def.maxScale - def.minScale) * (0.5f + 0.5f * part.offsetY);
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, particleColor(ramp, progress), 1.0f);
			const int frame = std::min(static_cast<int>(progress * frameCount), frameCount - 1);
			drawSprite(frames[frame], center.x + ox, center.y + oy, spawn.angle,
			           spawn.scale.x * scale, spawn.scale.y * scale, 0, &tint);
		}
	}
}

} // namespace

bool loaded()
{
	return s_texture.data != nullptr;
}

bool load()
{
	if (!texLoad("romfs:/water_gimmicks.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const auto& r = artRects[i];
		if (r.x + r.w > s_texture.width || r.y + r.h > s_texture.height)
			return false;
		s_subtextures[i] = { static_cast<u16>(r.w), static_cast<u16>(r.h),
		                     float(r.x) / s_texture.width, 1.0f - float(r.y) / s_texture.height,
		                     float(r.x + r.w) / s_texture.width, 1.0f - float(r.y + r.h) / s_texture.height };
	}
	return true;
}

void exit()
{
	if (!loaded())
		return;
	unbind();
	C3D_TexDelete(&s_texture);
	s_texture = {};
}

C2D_Image debrisImage(int rect)
{
	return loaded() && rect >= 0 && rect < ART_COUNT ? C2D_Image{ &s_texture, &s_subtextures[rect] } : C2D_Image{};
}

void drawSprite(int rect, float x, float y, float angle, float scaleX, float scaleY,
                float depth, const C2D_ImageTint* tint)
{
	if (rect < 0)
		return;
	const auto& sub = s_subtextures[rect];
	const float w = sub.width * std::abs(scaleX) * 0.5f, h = sub.height * std::abs(scaleY) * 0.5f;
	const float reachX = angle ? w + h : w, reachY = angle ? w + h : h;
	if (x + reachX <= VIEW_X || x - reachX >= VIEW_RIGHT || y + reachY <= VIEW_Y || y - reachY >= VIEW_BOTTOM)
		return;
	const C2D_Image image = { &s_texture, &sub };
	if (angle == 0 && scaleX == 1 && scaleY == 1)
		C2D_DrawImageAt(image, std::round(x - w), std::round(y - h), depth, tint);
	else
		C2D_DrawImageAtRotated(image, std::round(x), std::round(y), depth, angle, tint, scaleX, scaleY);
}

void drawAnim(const SpriteAnim& anim, float x, float y, float angle, float scaleX, float scaleY,
              float depth, const C2D_ImageTint* tint)
{
	const auto& frame = animSteps[anims[anim.id].start + anim.frame];
	drawSprite(frame.rect, x + frame.offsetX2 * 0.5f, y + frame.offsetY2 * 0.5f,
	           angle, scaleX, scaleY, depth, tint);
}

void draw(float ox, float oy)
{
	if (!loaded())
		return;
	drawEarth(ox, oy);
	for (int i = 0; i < SPIKES; ++i)
		if (spikeState[i].mode != SpikeMode::Gone)
			drawSprite(SPIKE_RECT, spikes[i].pos.x + ox, spikes[i].pos.y + oy,
			           spikes[i].angle, spikes[i].scale.x, spikes[i].scale.y);
	drawShips(ox, oy);
	drawRiders(ox, oy);
	drawShots(ox, oy);
	for (int i = 0; i < LAMPS; ++i)
	{
		const auto& lamp = lamps[i];
		const auto& spawn = lamp.transform;
		if ((!lamp.bodyVisible && !lamp.headVisible) || !enemyNearView(spawn.pos.x, spawn.pos.y, 48))
			continue;
		const Point head = transform(spawn, LAMP_HEAD);
		if (lamp.bodyVisible)
			drawAnim(lampState[i].anim, spawn.pos.x + ox, spawn.pos.y + oy, spawn.angle, spawn.scale.x, spawn.scale.y);
		if (lamp.headVisible)
			drawSprite(LAMP_HEAD_RECT, head.x + ox, head.y + oy, spawn.angle + lampState[i].angle,
			           spawn.scale.x, spawn.scale.y);
	}
	C2D_SetTintMode(C2D_TintMult);
	drawEmitters(drips, dripsFrames, sizeof(dripsFrames) / sizeof(*dripsFrames), dripsRamp, ox, oy);
	C2D_SetTintMode(C2D_TintSolid);
}

void drawBubbles(float ox, float oy)
{
	if (!loaded())
		return;
	C2D_SetTintMode(C2D_TintMult);
	drawEmitters(bubbles, bubblesFrames, sizeof(bubblesFrames) / sizeof(*bubblesFrames), bubblesRamp, ox, oy);
	C2D_SetTintMode(C2D_TintSolid);
}

void submitLights()
{
	if (!loaded() || !lighting::waterLightsActive())
		return;
	for (int i = 0; i < LAMPS; ++i)
	{
		const auto& lamp = lamps[i];
		const auto& spawn = lamp.transform;
		const Point offset = rotate(lamp.offset, lampState[i].angle);
		const Point center = transform(spawn, { lamp.source.x + offset.x, lamp.source.y + offset.y });
		lighting::addWaterLight(center.x, center.y, lamp.radius.x * std::abs(spawn.scale.x),
		                       lamp.radius.y * std::abs(spawn.scale.y), spawn.angle + lampState[i].angle,
		                       lamp.rgb, lamp.mask, lampGradient, LAMP_GRADIENT_WIDTH, LAMP_GRADIENT_HEIGHT);
	}
}

} }
