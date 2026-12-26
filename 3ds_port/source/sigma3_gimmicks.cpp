#include "sigma3_gimmicks.h"

#include <cmath>

#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "sigma3_gimmicks_internal.h"
#include "sigma3_internal.h"
#include "sigma3_lights.h"
#include "sigma3_progression.h"
#include "sigma3_tile_animations.h"
#include "stage.h"
#include "tex_loader.h"

namespace sigma3 { namespace gimmicks {
namespace {

constexpr int ART_COUNT = sizeof(artRects) / sizeof(*artRects);
constexpr unsigned TERRAIN_RECEIVER_MASK =
	sigma3TerrainMasks[0] | sigma3TerrainMasks[1] | sigma3TerrainMasks[2] |
	sigma3TerrainMasks[3] | sigma3TerrainMasks[4] | sigma3TerrainMasks[5] |
	SIGMA3_PLAYER_SELF_LIGHT.mask;

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[ART_COUNT];
bool s_loaded;

SpriteAnim s_largeBoxAnim;
SpriteAnim s_thinPlatformAnim;
SpriteAnim s_warningAnim;
SpriteAnim s_elevatorLightAnims[ELEVATOR_LIGHT_COUNT];

C2D_Image image(int rect)
{
	return rect >= 0 && rect < ART_COUNT ? C2D_Image{ &s_texture, &s_subtextures[rect] } : C2D_Image{};
}

int animRect(const SpriteAnim& anim)
{
	return animSteps[anims[anim.id].start + anim.frame].rect;
}

void drawCentered(int rect, float x, float y, const C2D_ImageTint* tint = nullptr)
{
	if (rect < 0)
		return;
	const C2D_Image sprite = image(rect);
	const float w = sprite.subtex->width, h = sprite.subtex->height;
	const float left = roundf(x - w * 0.5f), top = roundf(y - h * 0.5f);
	if (left < VIEW_RIGHT && left + w > VIEW_X && top < VIEW_BOTTOM && top + h > VIEW_Y)
		C2D_DrawImageAt(sprite, left, top, 0.0f, tint);
}

C2D_ImageTint plainTint(const unsigned char (&rgba)[4])
{
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(rgba[0], rgba[1], rgba[2], rgba[3]), 1.0f);
	return tint;
}

void drawThinPlatforms(float ox, float oy)
{
	const bool lit = gameState.lightsEnabled;
	const int bodyRect = lit ? thinPlatformLitRects[s_thinPlatformAnim.frame] : animRect(s_thinPlatformAnim);
	for (int i = 0; i < THIN_PLATFORM_COUNT; ++i)
	{
		const float x = thinPlatformSpawns[i].pos.x;
		const float y = thinPlatforms[i].y;
		if (!enemyNearView(x, y + 12.0f, 80.0f))
			continue;
		drawCentered(bodyRect, x + ox, y + oy);
		const int jetRect = animRect(thinPlatforms[i].jet);
		if (jetRect >= 0)
			drawCentered(jetRect, x + THIN_PLATFORM_JET_OFFSET.x + ox, y + THIN_PLATFORM_JET_OFFSET.y + oy);
	}
}

u32 elevatorBackTint(float x, float y)
{
	const auto beam = lighting::waterBeamColor(x, y, 4u); // ElevatorLarge/Back light_mask.
	const float ambient = ambientGain();
	return scaledLightTint(ambient + beam.rgb[0], ambient + beam.rgb[1], ambient + beam.rgb[2]);
}

void drawLitElevatorBack(float x, float y, float ox, float oy)
{
	const C2D_Image back = image(elevatorBackRects[0]);
	const auto& uv = *back.subtex;
	const float left = roundf(x + ox - uv.width * 0.5f);
	const float top = roundf(y + oy - uv.height * 0.5f);
	const float du = (uv.right - uv.left) / uv.width, dv = (uv.top - uv.bottom) / uv.height;
	constexpr int columns = 16, rows = 3;
	int xs[columns + 1], ys[rows + 1];
	u32 colors[rows + 1][columns + 1];
	for (int i = 0; i <= columns; ++i)
		xs[i] = i * uv.width / columns;
	for (int j = 0; j <= rows; ++j)
	{
		ys[j] = j * uv.height / rows;
		for (int i = 0; i <= columns; ++i)
			colors[j][i] = elevatorBackTint(left + xs[i] - ox, top + ys[j] - oy);
	}
	for (int j = 0; j < rows; ++j)
		for (int i = 0; i < columns; ++i)
		{
			const Tex3DS_SubTexture part = {
				static_cast<u16>(xs[i + 1] - xs[i]), static_cast<u16>(ys[j + 1] - ys[j]),
				uv.left + xs[i] * du, uv.top - ys[j] * dv,
				uv.left + xs[i + 1] * du, uv.top - ys[j + 1] * dv,
			};
			C2D_ImageTint tint;
			C2D_SetImageTint(&tint, C2D_TopLeft, colors[j][i], 1.0f);
			C2D_SetImageTint(&tint, C2D_TopRight, colors[j][i + 1], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotLeft, colors[j + 1][i], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotRight, colors[j + 1][i + 1], 1.0f);
			C2D_DrawImageAt({ back.tex, &part }, left + xs[i], top + ys[j], 0.0f, &tint);
		}
}

void drawElevatorBack(float ox, float oy)
{
	const bool lit = gameState.lightsEnabled;
	for (int i = 0; i < ELEVATOR_COUNT; ++i)
	{
		const ElevatorSpawn& s = elevatorSpawns[i];
		const float x = s.pos.x;
		const float y = elevators[i].y;
		if (!enemyNearView(x, y + s.backOffset.y, 200.0f))
			continue;
		const bool receivesFightLights = lit && elevators[i].complete;
		if (receivesFightLights)
		{
			lighting::beginWaterScaledTint();
			C2D_SetTintMode(C2D_TintMult);
			drawLitElevatorBack(x + s.backOffset.x, y + s.backOffset.y, ox, oy);
		}
		else
			drawCentered(elevatorBackRects[lit ? 1 : 0], x + s.backOffset.x + ox, y + s.backOffset.y + oy);
		for (int k = 0; k < ELEVATOR_LIGHT_COUNT; ++k)
		{
			const Point& off = elevatorLights[k].offset;
			const float lightX = x + off.x, lightY = y + off.y;
			C2D_ImageTint tint;
			if (receivesFightLights)
				C2D_PlainImageTint(&tint, elevatorBackTint(lightX, lightY), 1.0f);
			drawCentered(animRect(s_elevatorLightAnims[k]), lightX + ox, lightY + oy,
			             receivesFightLights ? &tint : nullptr);
		}
		if (receivesFightLights)
		{
			lighting::endWaterScaledTint();
			C2D_SetTintMode(C2D_TintSolid);
		}
	}
}

void drawElevatorDeck(float ox, float oy)
{
	const bool lit = gameState.lightsEnabled;
	for (int i = 0; i < ELEVATOR_COUNT; ++i)
	{
		const ElevatorSpawn& s = elevatorSpawns[i];
		const Elevator& elev = elevators[i];
		const float cx = s.pos.x + s.artOffset.x;
		const float cy = elev.y + s.artOffset.y;
		if (!enemyNearView(cx, cy, 200.0f))
			continue;
		const int rect = lit
			? (elev.anim.id == ELEVATOR_MOVING ? elevatorMovingLitRects[elev.anim.frame]
			                                   : elevatorIdleLitRects[elev.anim.frame])
			: animRect(elev.anim);
		drawCentered(rect, cx + ox, cy + oy);
	}
}

void drawFallPlatforms(float ox, float oy)
{
	const bool lit = lighting::waterLightsActive();
	const float ambient = ambientGain();
	if (lit)
	{
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
	}
	for (int i = 0; i < FALL_PLATFORM_COUNT; ++i)
	{
		const FallPlatform& platform = fallPlatforms[i];
		if (platform.mode == FallMode::Fallen)
			continue;
		const float wx = fallPlatformSpawns[i].x, wy = platform.y;
		if (!enemyNearView(wx, wy + 8.0f, 48.0f))
			continue;
		if (lit)
		{
			const auto beam = lighting::waterBeamColor(wx, wy, 1u);
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, scaledLightTint(ambient + beam.rgb[0], ambient + beam.rgb[1],
			                                          ambient + beam.rgb[2]), 1.0f);
			drawCentered(FALL_PLATFORM_RECT, wx + ox, wy + oy, &tint);
			drawCentered(animRect(platform.fan), wx + FALL_FAN_OFFSET.x + ox, wy + FALL_FAN_OFFSET.y + oy, &tint);
		}
		else
		{
			drawCentered(FALL_PLATFORM_RECT, wx + ox, wy + oy);
			drawCentered(animRect(platform.fan), wx + FALL_FAN_OFFSET.x + ox, wy + FALL_FAN_OFFSET.y + oy);
		}
	}
	if (lit)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

void drawBoxes(float ox, float oy)
{
	const bool lit = gameState.lightsEnabled;
	const int largeFrame = lit ? largeBoxLitRects[s_largeBoxAnim.frame] : animRect(s_largeBoxAnim);
	const int largeHit = largeBoxHitRects[s_largeBoxAnim.frame];
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		const Box& box = boxes[i];
		if (box.gone || !enemyNearView(box.pos.x, box.pos.y, 36.0f))
			continue;
		const bool flash = box.flash > 0 || box.fuse > 0;
		const int rect = i < SMALL_BOX_COUNT
			? boxRects[flash ? 2 : (lit ? 1 : 0)]
			: (flash ? largeHit : largeFrame);
		drawCentered(rect, box.pos.x + ox, box.pos.y + oy);
	}
}

} // namespace

bool loaded()
{
	return s_loaded;
}

bool load()
{
	if (!texLoad("romfs:/sigma3_gimmicks.t3x", s_texture, TextureMemory::Ram))
		return false;
	s_loaded = true;
	if (s_texture.width != ART_WIDTH || s_texture.height != ART_HEIGHT)
	{
		exit();
		return false;
	}
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const ArtRect& r = artRects[i];
		s_subtextures[i] = {
			static_cast<u16>(r.w), static_cast<u16>(r.h),
			float(r.x) / ART_WIDTH, 1.0f - float(r.y) / ART_HEIGHT,
			float(r.x + r.w) / ART_WIDTH, 1.0f - float(r.y + r.h) / ART_HEIGHT,
		};
	}
	return true;
}

void exit()
{
	if (!s_loaded)
		return;
	unbindCollision();
	C3D_TexDelete(&s_texture);
	s_texture = {};
	s_loaded = false;
}

C2D_Image debrisImage(int rect)
{
	return s_loaded && rect >= 0 && rect < ART_COUNT ? image(rect) : C2D_Image{};
}

void resetArt()
{
	s_largeBoxAnim = { LARGE_BOX_ANIM, 0, LARGE_BOX_START, false };
	s_thinPlatformAnim = { THIN_PLATFORM_BODY_ANIM, 0, THIN_PLATFORM_START, false };
	s_warningAnim = { FALL_WARNING_ANIM, 0, 0, false };
	for (int i = 0; i < ELEVATOR_LIGHT_COUNT; ++i)
		s_elevatorLightAnims[i] = { ELEVATOR_LIGHT_ANIM, 0, elevatorLights[i].startTicks, false };
}

void stepArt()
{
	animAdvance(s_largeBoxAnim, anims, animSteps);
	animAdvance(s_thinPlatformAnim, anims, animSteps);
	animAdvance(s_warningAnim, anims, animSteps);
	for (int i = 0; i < ELEVATOR_COUNT; ++i)
	{
		Elevator& elev = elevators[i];
		if (!enemyNearView(elevatorSpawns[i].pos.x, elev.y, 200.0f))
			continue;
		animAdvance(elev.anim, anims, animSteps);
		for (SpriteAnim& light : s_elevatorLightAnims)
			animAdvance(light, anims, animSteps);
	}
}

void submitLights()
{
	if (!s_loaded || !lighting::waterLightsActive())
		return;
	constexpr int gradSize = SIGMA3_LIGHT_GRADIENT_SIZE;

	for (int i = 0; i < THIN_PLATFORM_COUNT; ++i)
	{
		const float px = thinPlatformSpawns[i].pos.x;
		const float py = thinPlatforms[i].y;
		for (const MovingLight& light : thinPlatformLights)
		{
			const unsigned mask = light.mask & TERRAIN_RECEIVER_MASK;
			if (!mask)
				continue;
			const float x = px + light.offset.x, y = py + light.offset.y;
			if (enemyNearView(x, y, light.radius.x + light.radius.y))
				lighting::addWaterLight(x, y, light.radius.x, light.radius.y, 0.0f,
				                        light.rgb, mask, sigma3LightSamples[0], gradSize, gradSize);
		}
	}

	for (int i = 0; i < ELEVATOR_COUNT; ++i)
	{
		const MovingLight& bl = elevatorSpawns[i].backLight;
		const unsigned mask = bl.mask & TERRAIN_RECEIVER_MASK;
		if (!mask)
			continue;
		const float x = elevatorSpawns[i].pos.x + bl.offset.x;
		const float y = elevators[i].y + bl.offset.y;
		if (enemyNearView(x, y, bl.radius.x + bl.radius.y))
			lighting::addWaterLight(x, y, bl.radius.x, bl.radius.y, 0.0f,
			                        bl.rgb, mask, sigma3LightSamples[0], gradSize, gradSize);
	}
}

void drawElevatorRain(float ox, float oy)
{
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, SIGMA3_ELEVATOR_RAIN_ALPHA / 255.0f);
	for (int i = 0; i < ELEVATOR_COUNT; ++i)
	{
		const auto& spawn = elevatorSpawns[i];
		const auto& elevator = elevators[i];
		if (spawn.pos.y - elevator.y <= SIGMA3_ELEVATOR_RAIN_TRAVEL)
			continue;
		for (const auto& tile : sigma3ElevatorRainTiles)
		{
			const float x = roundf(spawn.pos.x + tile.x + ox);
			const float y = roundf(elevator.y + tile.y + oy);
			if (x < VIEW_RIGHT && x + STAGE_TILE_SIZE > VIEW_X && y < VIEW_BOTTOM && y + STAGE_TILE_SIZE > VIEW_Y)
				C2D_DrawImageAt(stageTileImage(tile.tile), x, y, 0.0f, &tint);
		}
	}
}

void drawBack(float ox, float oy)
{
	if (!s_loaded)
		return;
	drawThinPlatforms(ox, oy);
	const bool litSpikes = lighting::waterLightsActive();
	C2D_ImageTint spikeTint;
	if (litSpikes)
	{
		const u8 shade = static_cast<u8>(ambientGain() * 255.0f + 0.5f);
		C2D_PlainImageTint(&spikeTint, C2D_Color32(shade, shade, shade, 255), 1.0f);
		C2D_Flush();
		C2D_SetTintMode(C2D_TintMult);
	}
	for (int i = 0; i < EXPLODING_SPIKE_COUNT; ++i)
	{
		if (explodingSpikes[i].mode == SpikeMode::Gone)
			continue;
		const Point& pos = explodingSpikeSpawns[i];
		if (enemyNearView(pos.x, pos.y, 16.0f))
			drawCentered(SPIKE_RECT, pos.x + ox, pos.y + oy, litSpikes ? &spikeTint : nullptr);
	}
	if (litSpikes)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}
	drawElevatorBack(ox, oy);
}

void draw(float ox, float oy)
{
	if (!s_loaded)
		return;
	drawFallPlatforms(ox, oy);
	drawElevatorDeck(ox, oy);
	drawBoxes(ox, oy);
}

void drawPipeSmoke(float ox, float oy)
{
	if (!s_loaded)
		return;
	for (int i = 0; i < PIPE_SMOKE_COUNT; ++i)
	{
		const PipeSmoke& puff = pipeSmokes[i];
		if (!puff.playing)
			continue;
		const int rect = animRect(puff.anim);
		if (rect < 0)
			continue;
		const Point& pos = pipeSmokeSpawns[i];
		if (enemyNearView(pos.x, pos.y + PIPE_SMOKE_OFFSET_Y, 24.0f))
			drawCentered(rect, pos.x + ox, pos.y + PIPE_SMOKE_OFFSET_Y + oy);
	}
}

void drawWarnings(float ox, float oy)
{
	if (!s_loaded)
		return;
	const int rect = animRect(s_warningAnim);
	if (rect < 0)
		return;
	const C2D_ImageTint warnTint = plainTint(WARNING_RGBA);
	const C2D_ImageTint shadowTint = plainTint(WARNING_SHADOW_RGBA);
	C2D_SetTintMode(C2D_TintMult);
	for (const Point& pos : fallWarningSpawns)
	{
		if (!enemyNearView(pos.x, pos.y, 24.0f))
			continue;
		drawCentered(rect, pos.x + WARNING_SHADOW_OFFSET.x + ox, pos.y + WARNING_SHADOW_OFFSET.y + oy, &shadowTint);
		drawCentered(rect, pos.x + ox, pos.y + oy, &warnTint);
	}
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
}

} } // namespace sigma3::gimmicks
