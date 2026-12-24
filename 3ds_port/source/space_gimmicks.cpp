#include "space_gimmicks.h"

#include <cmath>

#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "space_gimmicks_internal.h"
#include "space_internal.h"
#include "space_lights.h"
#include "space_progression.h"
#include "space_sprite_lighting.h"
#include "space_stage.h"
#include "stage.h"
#include "tex_loader.h"
#include "water_lit_sprite.h"

namespace space { namespace gimmicks {
namespace {

constexpr int ART_COUNT = sizeof(artRects) / sizeof(*artRects);
constexpr unsigned RECEIVER_MASK = spaceTerrainMasks[0] | spaceTerrainMasks[1] | spaceTerrainMasks[2] |
                                   SPACE_PLAYER_SELF_LIGHT.mask;
constexpr float PI = 3.14159265f;
// A rotating 220 px beam can reach almost 290 px from the fixture.
constexpr float MOTION_CULL = 300.0f;
constexpr float SWING_DEGREES[] = { 0, 3, 6, 9, 6, 3, 0, -3, -6, -9, -6, -3 };

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[ART_COUNT];
bool s_loaded;
SpriteAnim s_boxArt, s_shockArt, s_sparkle, s_sparkle2;
Swing s_swings[SWING_COUNT];
float s_spins[SPIN_COUNT];

void advance(SpriteAnim& anim)
{
	animAdvance(anim, anims, animSteps, ART_TICKS_PER_FRAME);
}

Point rotate(Point p, float angle)
{
	const float s = sinf(angle), c = cosf(angle);
	return { p.x * c - p.y * s, p.x * s + p.y * c };
}

void sprite(int rect, float x, float y, float angle = 0.0f, const C2D_ImageTint* tint = nullptr)
{
	if (rect >= 0)
		C2D_DrawImageAtRotated({ &s_texture, &s_subtextures[rect] }, roundf(x), roundf(y), 0.0f, angle, tint);
}

void sprite(const SpriteAnim& anim, float x, float y, float angle = 0.0f, const C2D_ImageTint* tint = nullptr)
{
	const auto& step = animSteps[anims[anim.id].start + anim.frame];
	const Point offset = rotate({ step.offsetX2 * 0.5f, step.offsetY2 * 0.5f }, angle);
	sprite(step.rect, x + offset.x, y + offset.y, angle, tint);
}

void drawFloor(int clip, Point pos, float ox, float oy)
{
	const auto& step = animSteps[anims[clip].start];
	if (step.rect < 0)
		return;
	const auto& uv = s_subtextures[step.rect];
	const float x = pos.x + step.offsetX2 * 0.5f, y = pos.y + step.offsetY2 * 0.5f;
	const int left = int(roundf(x)) - uv.width / 2, top = int(roundf(y)) - uv.height / 2;
	using namespace gameview;
	const int viewRight = camPixelX + VIEW_WIDTH;
	if (left >= viewRight || left + uv.width <= camPixelX ||
	    top >= camPixelY + VIEW_HEIGHT || top + uv.height <= camPixelY)
		return;
	if (!lighting::waterLightsActive())
	{
		sprite(step.rect, x + ox, y + oy);
		return;
	}

	// Both floor sprites occupy four tiles of the Mid layer's lighting grid.
	constexpr C2D_Corner corners[] = { C2D_TopLeft, C2D_TopRight, C2D_BotLeft, C2D_BotRight };
	const float du = (uv.right - uv.left) / uv.width;
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	for (int offset = 0; offset < uv.width; offset += STAGE_TILE_SIZE)
	{
		const int tileLeft = left + offset;
		if (tileLeft >= viewRight || tileLeft + STAGE_TILE_SIZE <= camPixelX)
			continue;
		u32 light[4];
		terrainLightTile(SPACE_MID_LAYER, tileLeft / STAGE_TILE_SIZE, top / STAGE_TILE_SIZE, light);
		C2D_ImageTint tint;
		for (int i = 0; i < 4; ++i)
			C2D_SetImageTint(&tint, corners[i], C2D_Color32(light[i] >> 16, (light[i] >> 8) & 255,
			                                              light[i] & 255, 255), 1.0f);
		const Tex3DS_SubTexture tile = { STAGE_TILE_SIZE, uv.height, uv.left + offset * du, uv.top,
		                                uv.left + (offset + STAGE_TILE_SIZE) * du, uv.bottom };
		C2D_DrawImageAt({ &s_texture, &tile }, tileLeft + ox, top + oy, 0.0f, &tint);
	}
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

u32 liftLightTint(float x, float y, float liftX, float liftY)
{
	const LampLight& self = liftSelfLights[0];
	constexpr int size = LIGHT_PROFILE_SIZE;
	const float u = size * 0.5f * (1.0f + (x - liftX - self.pivot.x) / self.radius.x);
	const float v = size * 0.5f * (1.0f + (y - liftY - self.pivot.y) / self.radius.y);
	const float strength = u >= 0.0f && u < size && v >= 0.0f && v < size
	                       ? lightProfiles[self.profile][int(v) * size + int(u)] / 255.0f : 0.0f;
	const auto beam = lighting::waterBeamColor(x, y, self.mask);
	const float ambient = ambientGain();
	return scaledLightTint(ambient + self.rgb[0] * strength + beam.rgb[0],
	                       ambient + self.rgb[1] * strength + beam.rgb[1],
	                       ambient + self.rgb[2] * strength + beam.rgb[2]);
}

void drawLift(const Elevator& lift, float x, float ox, float oy)
{
	const float centerX = x + LIFT_ART_OFFSET.x, centerY = lift.y + LIFT_ART_OFFSET.y;
	if (!lighting::waterLightsActive())
	{
		sprite(lift.anim, centerX + ox, centerY + oy);
		return;
	}
	const auto& step = animSteps[anims[lift.anim.id].start + lift.anim.frame];
	if (step.rect < 0)
		return;
	const auto& uv = s_subtextures[step.rect];
	const float left = roundf(centerX + ox + step.offsetX2 * 0.5f) - uv.width * 0.5f;
	const float top = roundf(centerY + oy + step.offsetY2 * 0.5f) - uv.height * 0.5f;
	const int edge[] = { 0, uv.width / 2, uv.width };
	const float du = (uv.right - uv.left) / uv.width;
	u32 upper[3], lower[3];
	for (int i = 0; i < 3; ++i)
	{
		const float worldX = left + edge[i] - ox;
		upper[i] = liftLightTint(worldX, top - oy, x, lift.y);
		lower[i] = liftLightTint(worldX, top + uv.height - oy, x, lift.y);
	}
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	for (int i = 0; i < 2; ++i)
	{
		const Tex3DS_SubTexture slice = { static_cast<u16>(edge[i + 1] - edge[i]), uv.height,
			uv.left + edge[i] * du, uv.top, uv.left + edge[i + 1] * du, uv.bottom };
		C2D_ImageTint tint;
		C2D_SetImageTint(&tint, C2D_TopLeft, upper[i], 1.0f);
		C2D_SetImageTint(&tint, C2D_TopRight, upper[i + 1], 1.0f);
		C2D_SetImageTint(&tint, C2D_BotLeft, lower[i], 1.0f);
		C2D_SetImageTint(&tint, C2D_BotRight, lower[i + 1], 1.0f);
		C2D_DrawImageAt({ &s_texture, &slice }, left + edge[i], top, 0.0f, &tint);
	}
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

template <typename Sample>
void drawLitProp(int rect, float x, float y, float ox, float oy, unsigned mask, float ambient, Sample sample)
{
	if (!lighting::waterLightsActive())
	{
		sprite(rect, x + ox, y + oy);
		return;
	}
	const auto& uv = s_subtextures[rect];
	const C2D_DrawParams params = {{ roundf(x + ox) - uv.width * 0.5f,
	                                roundf(y + oy) - uv.height * 0.5f,
	                                float(uv.width), float(uv.height) }, {}, 0.0f, 0.0f};
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	waterstage::drawLitSprite<6>({ &s_texture, &uv }, params, [&](float sx, float sy) {
		const float wx = sx - ox, wy = sy - oy;
		auto color = lighting::waterBeamColor(wx, wy, mask);
		sample(color, wx - x, wy - y);
		return spriteLightTint(color, ambient);
	});
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

void drawBox(const Box& box, float x, float ox, float oy)
{
	const auto& step = animSteps[anims[LARGE_BOX].start + s_boxArt.frame];
	const int rect = box.flash ? boxHitRects[s_boxArt.frame] : step.rect;
	drawLitProp(rect, x, box.y, ox, oy, SPACE_BOX_LIGHT_MASK, ambientGain(),
	            [](lighting::BeamColor& color, float dx, float dy) {
		for (const auto& light : spaceBoxLights)
			addSpriteLight(color, light, dx, dy, SPACE_BOX_LIGHT_MASK);
	});
}

void submit(const LampLight& light, Point origin, float rotation, float pivotRotation)
{
	const unsigned mask = light.mask & RECEIVER_MASK;
	if (!mask)
		return;
	const Point pivot = rotate(light.pivot, pivotRotation);
	const float angle = light.angle + rotation;
	const Point center = rotate(light.offset, angle);
	const float x = origin.x + pivot.x + center.x, y = origin.y + pivot.y + center.y;
	const float reach = fabsf(light.radius.x) + fabsf(light.radius.y);
	if (enemyNearView(x, y, reach))
		lighting::addWaterLight(x, y, light.radius.x, light.radius.y, angle, light.rgb, mask,
		                       lightProfiles[light.profile], LIGHT_PROFILE_SIZE, LIGHT_PROFILE_SIZE);
}

} // namespace

bool loaded()
{
	return s_loaded;
}

bool load()
{
	if (!texLoad("romfs:/space_gimmicks.t3x", s_texture, TextureMemory::Ram))
		return false;
	s_loaded = true;
	if (s_texture.width != ART_WIDTH || s_texture.height != ART_HEIGHT)
	{
		exit();
		return false;
	}
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const auto& r = artRects[i];
		s_subtextures[i] = { static_cast<u16>(r.w), static_cast<u16>(r.h),
		                     float(r.x) / ART_WIDTH, 1.0f - float(r.y) / ART_HEIGHT,
		                     float(r.x + r.w) / ART_WIDTH, 1.0f - float(r.y + r.h) / ART_HEIGHT };
	}
	return true;
}

void exit()
{
	if (!s_loaded)
		return;
	unbindCollision();
	C3D_TexDelete(&s_texture);
	s_loaded = false;
}

C2D_Image debrisImage(int rect)
{
	return s_loaded && rect >= 0 && rect < ART_COUNT ? C2D_Image{ &s_texture, &s_subtextures[rect] } : C2D_Image{};
}

void resetArt()
{
	s_boxArt = { LARGE_BOX, 0, LARGE_BOX_START, false };
	s_shockArt = { SHOCK, 0, SHOCK_START, false };
	s_sparkle = { SPARKLE, 0, SPARKLE_START, false };
	s_sparkle2 = { SPARKLE, 0, SPARKLE_2_START, false };
	for (int i = 0; i < SWING_COUNT; ++i)
		s_swings[i] = { { swingSpawns[i].anim, 0, swingSpawns[i].ticks, false }, 0 };
	for (float& angle : s_spins)
		angle = 0;
}

void stepArt()
{
	advance(s_boxArt);
	advance(s_shockArt);
	advance(s_sparkle);
	advance(s_sparkle2);
	for (int i = 0; i < LIFT_COUNT; ++i)
	{
		Elevator& lift = elevators[i];
		if (enemyNearView(elevatorSpawns[i].pos.x, lift.y, 80.0f))
		{
			advance(lift.anim);
			if (lift.touching && !lift.hintShown)
				advance(lift.hint);
		}
	}
	for (int i = 0; i < SWING_COUNT; ++i)
	{
		const Point pos = swingSpawns[i].pos;
		if (!enemyNearView(pos.x, pos.y, MOTION_CULL))
			continue;
		Swing& swing = s_swings[i];
		advance(swing.anim);
		const float target = SWING_DEGREES[swing.anim.frame] * (PI / 180.0f);
		swing.angle += (target - swing.angle) * 0.1f;
	}
	for (int i = 0; i < SPIN_COUNT; ++i)
	{
		const Point pos = spinSpawns[i];
		if (!enemyNearView(pos.x, pos.y, MOTION_CULL))
			continue;
		s_spins[i] += SPIN_SPEED * STEP_TIME;
		if (s_spins[i] >= 2.0f * PI)
			s_spins[i] -= 2.0f * PI;
	}
}

void draw(float ox, float oy)
{
	if (!loaded())
		return;
	for (int i = 0; i < LIFT_COUNT; ++i)
	{
		const Elevator& lift = elevators[i];
		const float x = elevatorSpawns[i].pos.x;
		if (!enemyNearView(x, lift.y, 80))
			continue;
		drawLift(lift, x, ox, oy);
		if (elevatorSpawns[i].hint && lift.touching && !lift.hintShown)
			sprite(lift.hint, x + ox + LIFT_HINT_OFFSET.x, lift.y + oy + LIFT_HINT_OFFSET.y);
	}
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		const Box& box = boxes[i];
		const float x = boxSpawns[i].pos.x;
		if (!box.gone && enemyNearView(x, box.y, 36))
			drawBox(box, x, ox, oy);
	}
	for (int i = 0; i < WALL_COUNT; ++i)
	{
		const Point pos = wallSpawns[i].pos;
		if (wallHp[i] > 0 && enemyNearView(pos.x, pos.y, 32))
			drawLitProp(animSteps[anims[WALL].start].rect, pos.x, pos.y, ox, oy,
			            WALL_LIGHT_MASK, terrainAmbientGain(), [](lighting::BeamColor&, float, float) {});
	}
	for (int i = 0; i < FLOOR_COUNT; ++i)
		drawFloor(brokenFloors[i] ? FLOOR_BROKEN : FLOOR, floorSpawns[i].pos, ox, oy);
	for (int i = 0; i < GLASS_COUNT; ++i)
	{
		const Point pos = glassSpawns[i].pos;
		if (brokenGlass[i] || !enemyNearView(pos.x, pos.y, 32))
			continue;
		sprite(GLASS_RECT, pos.x + ox + GLASS_OFFSET.x, pos.y + oy + GLASS_OFFSET.y);
		sprite(s_sparkle, pos.x + ox + SPARKLE_OFFSET.x, pos.y + oy + SPARKLE_OFFSET.y);
		sprite(s_sparkle2, pos.x + ox + SPARKLE_2_OFFSET.x, pos.y + oy + SPARKLE_2_OFFSET.y);
	}
	for (const ShockSpawn& shock : shockSpawns)
		if (enemyNearView(shock.pos.x, shock.pos.y, 66))
			sprite(s_shockArt, shock.pos.x + ox, shock.pos.y + oy, shock.angle);
}

void drawLamps(float ox, float oy)
{
	if (!loaded())
		return;
	const bool lit = gameState.lightsEnabled;
	C2D_ImageTint ambient;
	if (lit)
	{
		const float gain = terrainAmbientGain();
		const u8 shade = static_cast<u8>(fmaxf(0.0f, gain) * 255.0f + 0.5f);
		C2D_Flush();
		C2D_SetTintMode(C2D_TintMult);
		C2D_PlainImageTint(&ambient, C2D_Color32(shade, shade, shade, 255), 1.0f);
	}
	const auto* tint = lit ? &ambient : nullptr;
	for (int i = 0; i < SWING_COUNT; ++i)
	{
		const Point pos = swingSpawns[i].pos;
		if (enemyNearView(pos.x, pos.y, 36))
		{
			sprite(s_swings[i].anim, pos.x + ox, pos.y + oy, 0.0f, tint);
			sprite(SWING_BULB_RECT, pos.x + ox + SWING_BULB_OFFSET.x, pos.y + oy + SWING_BULB_OFFSET.y,
			       s_swings[i].angle, tint);
		}
	}
	for (int i = 0; i < SPIN_COUNT; ++i)
	{
		const Point pos = spinSpawns[i];
		if (enemyNearView(pos.x, pos.y, 36))
			sprite(SPIN_BODY_RECT, pos.x + ox + SPIN_BODY_OFFSET.x, pos.y + oy + SPIN_BODY_OFFSET.y, s_spins[i], tint);
	}
	if (lit)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

void submitLights()
{
	if (!loaded() || !lighting::waterLightsActive())
		return;
	for (int i = 0; i < SWING_COUNT; ++i)
		if (enemyNearView(swingSpawns[i].pos.x, swingSpawns[i].pos.y, MOTION_CULL))
		{
			submit(swingLights[0], swingSpawns[i].pos, s_swings[i].angle, 0.0f);
			submit(swingLights[1], swingSpawns[i].pos, 0.0f, 0.0f);
		}
	for (int i = 0; i < SPIN_COUNT; ++i)
		if (enemyNearView(spinSpawns[i].x, spinSpawns[i].y, MOTION_CULL))
			for (const LampLight& light : spinLights)
				submit(light, spinSpawns[i], s_spins[i], s_spins[i]);
}

} }
