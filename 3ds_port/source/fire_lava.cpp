/* Fire Stage FlowingWallLava furnace windows. */
#include <math.h>

#include "fire_entity_internal.h"
#include "game_view.h"

// FlowingWallLava furnace windows (z = -2 / -1, drawn behind Back tiles so the 4 corner brackets frame them).
namespace
{

u32 hashU32(u32 x)
{
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}

float hash01(u32 x)
{
	return (float)(hashU32(x) & 0xFFFFu) / 65536.0f;
}

// Exact roundGradient.png radial profile sampled every 2 px from r=0..32.
constexpr float ROUND_GRAD[17] = {
	1.000f, 0.961f, 0.906f, 0.839f, 0.769f, 0.690f, 0.608f, 0.522f,
	0.435f, 0.349f, 0.271f, 0.192f, 0.125f, 0.067f, 0.020f, 0.000f, 0.000f
};

float sampleRoundGrad(float dist)
{
	if (dist >= 30.0f)
		return 0.0f;
	float f = dist * 0.5f;
	int idx = (int)f;
	float t = f - (float)idx;
	return ROUND_GRAD[idx] * (1.0f - t) + ROUND_GRAD[idx + 1] * t;
}

struct FlowLayer
{
	int rectIdx;
	int count;
	float lifetime;
	float speedScale;
	float gravity;
	float maxScale;
	float yOff;
	float maxR; // original sprite channel maxima (textures are normalized to 255)
	float maxG;
	float maxB;
	bool closeGrad;
};

constexpr FlowLayer LAYERS[3] = {
	{ 0, 60, 3.5f, 0.5f, 10.0f, 2.0f, -1.0f, 132.0f,  24.0f,  8.0f, false },
	{ 1, 20, 2.2f, 0.4f, 25.0f, 1.0f, -2.0f, 222.0f, 107.0f, 41.0f, false },
	{ 2, 15, 1.8f, 0.4f, 40.0f, 1.0f, -1.0f, 222.0f, 147.0f,  0.0f, true  },
};

struct Rgb
{
	float r, g, b;
};

Rgb lerpRgb(Rgb a, Rgb b, float t)
{
	return { a.r + t * (b.r - a.r), a.g + t * (b.g - a.g), a.b + t * (b.b - a.b) };
}

// Exact Godot Gradient_7ohpl (Far/Mid) & Gradient_mj3r6 (Close), midpoint 0.4974.
Rgb gradientColor(float u, bool close)
{
	const Rgb start = { 0.8970f, 0.2555f, 0.2476f };
	const Rgb end = { 0.9132f, 0.7660f, 0.2660f };
	const Rgb mid = close ? Rgb{ 0.8440f, 0.6499f, 0.2189f } : Rgb{ 0.6576f, 0.2444f, 0.2289f };
	if (u < 0.4974f)
		return lerpRgb(start, mid, u / 0.4974f);
	return lerpRgb(mid, end, (u - 0.4974f) / (1.0f - 0.4974f));
}

void drawParticle(const FlowLayer& fl, C2D_Image img, const FeRectF& r, u32 layerSalt,
                  float tCur, int p, float emitX, float cx, float cy, float ox, float oy)
{
	float phase = (float)p / (float)fl.count;
	float tRaw = tCur + phase * fl.lifetime;
	u32 cycle = (u32)floorf(tRaw / fl.lifetime);
	float age = tRaw - (float)cycle * fl.lifetime;
	float u = age / fl.lifetime;

	u32 h0 = hashU32(hashU32(layerSalt + (u32)p * 0xc2b2ae3du) ^ ((cycle + 1u) * 0x27d4eb2fu));
	float rx = (hash01(h0) * 2.0f - 1.0f) * 24.0f;
	float ry = (hash01(h0 ^ 0x1b873593u) * 2.0f - 1.0f);
	float sc = fl.maxScale > 1.0f ? (1.0f + hash01(h0 ^ 0x5bd1e995u) * (fl.maxScale - 1.0f)) : 1.0f;
	float px = emitX + rx;
	float py = (r.top + fl.yOff + ry) + 0.5f * fl.gravity * age * age;
	float iw = img.subtex->width * sc;
	float ih = img.subtex->height * sc;
	if (py - ih * 0.5f > r.bottom + 2.0f)
		return;

	// FlowingParticleLava has light_mask = 260 (unaffected by AmbientLight layer 1);
	// SmallLight (range_item_cull_mask 256, energy 2.0) adds 2.0 * roundGradient(dist).
	float dx = px - cx;
	float dy = py - cy;
	float light = 1.0f + 2.0f * sampleRoundGrad(sqrtf(dx * dx + dy * dy));

	const Rgb c = gradientColor(u, fl.closeGrad);
	u8 ur = (u8)fminf(255.0f, c.r * light * fl.maxR);
	u8 ug = (u8)fminf(255.0f, c.g * light * fl.maxG);
	u8 ub = (u8)fminf(255.0f, c.b * light * fl.maxB);
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(ur, ug, ub, 255), 1.0f);
	C2D_DrawImageAt(img, roundf(px + ox - iw * 0.5f), roundf(py + oy - ih * 0.5f), 0.0f, &tint, sc, sc);
}

void drawLayer(const FlowLayer& fl, int w, int l, const FeRectF& r, float simSec, float ox, float oy)
{
	const float emitX = r.left + 27.0f;
	const float cx = (r.left + r.right) * 0.5f;
	const float cy = (r.top + r.bottom) * 0.5f;
	C2D_Image img = fireEntity::image(feFlowLavaRects[fl.rectIdx]);
	// Godot preprocess = 1.5s, uniform emission phase = p / count, drawn oldest-to-newest (DRAW_ORDER_LIFETIME).
	const float tCur = simSec * fl.speedScale + 1.5f;
	const int step = (int)floorf((tCur / fl.lifetime) * (float)fl.count);
	const int pOldest = fl.count - 1 - (step % fl.count);
	const u32 layerSalt = (u32)w * 0x9e3779b1u + (u32)l * 0x85ebca77u;

	for (int k = 0; k < fl.count; ++k)
	{
		int p = pOldest - k;
		if (p < 0)
			p += fl.count;
		drawParticle(fl, img, r, layerSalt, tCur, p, emitX, cx, cy, ox, oy);
	}
}

} // namespace

void feDrawFlowLava(float ox, float oy)
{
	if (!fireEntity::s_loaded)
		return;
	constexpr int FLOW_COUNT = (int)(sizeof(feFlowLava) / sizeof(feFlowLava[0]));
	const float visualSeconds = gameview::fireBgTicks * STEP_TIME;
	bool drewAny = false;

	for (int w = 0; w < FLOW_COUNT; ++w)
	{
		const FeRectF& r = feFlowLava[w];
		if (!fireEntity::inView(r.left, r.top, r.right, r.bottom, 8.0f))
			continue;
		const float sx = r.left + ox;
		const float sy = r.top + oy;
		const float sw = r.right - r.left;
		const float sh = r.bottom - r.top;
		if (drewAny)
		{
			C2D_Flush();
			C2D_SetTintMode(C2D_TintSolid);
			drewAny = false;
		}
		// ColorRect (0.353, 0.080, 0.015, light_mask 1) under AmbientLight 0.5x -> deep dark molten shadow.
		C2D_DrawRectSolid(floorf(sx), floorf(sy), 0.0f, ceilf(sw), ceilf(sh),
		                  C2D_Color32(45, 10, 2, 255));

		C2D_Flush();
		C2D_SetTintMode(C2D_TintMult);
		drewAny = true;

		for (int l = 0; l < 3; ++l)
			drawLayer(LAYERS[l], w, l, r, visualSeconds, ox, oy);
	}
	if (drewAny)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}
}
