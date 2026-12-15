/* Ambient prop effects: vent steam, background bees, spinning and swinging lamps, rail glows. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "boss_beeblader_data.h"
#include "camera.h"
#include "fire_entities.h"
#include "intro_props.h"
#include "pickups.h"
#include "props.h"
#include "props_internal.h"
#include "stage.h"
#include "vfx.h"
#include "weapons.h"

using namespace propsys;

namespace {

struct SteamPlayback
{
	int untilPuff, waitTicks, frame, ticksLeft;
};

struct BackgroundBeePlayback
{
	float x;
	int frame, frameTicks;
};

constexpr int STEAM_VENT_COUNT = sizeof(steamVents) / sizeof(steamVents[0]);
constexpr int BACKGROUND_BEE_COUNT = sizeof(backgroundBees) / sizeof(backgroundBees[0]);
constexpr float PI = 3.14159265f;
constexpr float SPIN_SPEED = 1.5f; // spinning_light.gd, radians per second
constexpr float LAMP_CONE_SIZE = 220.0f; // 1100 px mask at Godot texture_scale 0.2
constexpr float LAMP_CONE_OFFSET = 122.76f;
// pipe_smoke.tscn starts at 2 seconds, and pipe_smoke.gd picks later waits.
constexpr int STEAM_INITIAL_INTERVAL = 120;
constexpr int STEAM_MIN_INTERVAL = 60;
constexpr int STEAM_MAX_INTERVAL = 240;
// The medium_smoke sprite is centered 11 pixels above the emitter.
constexpr float STEAM_CENTER_Y = -11.0f;

SteamPlayback s_steam[STEAM_VENT_COUNT];
uint32_t s_steamRandom = 0x61B68279u;
BackgroundBeePlayback s_backgroundBees[BACKGROUND_BEE_COUNT];
float s_spinAngle, s_swingAngle;
int s_swingFrame, s_swingTicks;

Bounds ambientViewport()
{
	return { float(cameraLeft()), float(cameraTop()),
	         float(cameraRight()), float(cameraBottom()) };
}

struct AmbientView
{
	Bounds bounds;
	float offsetX, offsetY;
};

void drawAmbientImage(const AmbientView& view, C2D_Image image, float x, float y,
                      float width, float height, float angle = 0.0f,
                      const C2D_ImageTint* tint = nullptr)
{
	float rx = width * 0.5f;
	float ry = height * 0.5f;
	if (angle != 0.0f)
	{
		const float c = fabsf(cosf(angle));
		const float s = fabsf(sinf(angle));
		rx = (width * c + height * s) * 0.5f;
		ry = (width * s + height * c) * 0.5f;
	}
	if (!intersectsViewport(view.bounds, x - rx, y - ry, 2.0f * rx, 2.0f * ry))
		return;
	const float sx = width / image.subtex->width;
	const float sy = height / image.subtex->height;
	if (angle == 0.0f)
		C2D_DrawImageAt(image, x + view.offsetX - rx, y + view.offsetY - ry, 0.0f, tint, sx, sy);
	else
		C2D_DrawImageAtRotated(image, x + view.offsetX, y + view.offsetY, 0.0f, angle, tint, sx, sy);
}


} // namespace

void propsys::resetAmbient()
{
	for (SteamPlayback& puff : s_steam)
		puff = { STEAM_INITIAL_INTERVAL, STEAM_INITIAL_INTERVAL, 0, 0 };
	for (int i = 0; i < BACKGROUND_BEE_COUNT; ++i)
		s_backgroundBees[i] = { backgroundBees[i].x, 0, backgroundBees[i].startTicks };
	s_spinAngle = s_swingAngle = 0.0f;
	s_swingFrame = s_swingTicks = 0;
}

void propsUpdateAmbient(const Player& player, float dt)
{
	// intro_level.gd tests the Godot player origin, 19 px left of the port's center.
	const float godotX = player.x - 19.0f;
	if (player.hp > 0 && godotX > 900.0f && godotX < 7200.0f)
	{
		for (int i = 0; i < BACKGROUND_BEE_COUNT; ++i)
			s_backgroundBees[i].x -= backgroundBees[i].speed * dt;
		if (s_backgroundBees[0].x < 300.0f)
		{
			const float resetX = godotX < 3600.0f ? 4600.0f : 7600.0f;
			for (int i = 0; i < BACKGROUND_BEE_COUNT; ++i)
				s_backgroundBees[i].x = resetX + backgroundBees[i].resetOffset;
		}
	}
	for (int i = 0; i < BACKGROUND_BEE_COUNT; ++i)
	{
		BackgroundBeePlayback& bee = s_backgroundBees[i];
		advanceAnimation(backgroundBees[i].anim, bee.frame, bee.frameTicks);
	}

	s_spinAngle += SPIN_SPEED * dt;
	if (s_spinAngle >= 2.0f * PI)
		s_spinAngle -= 2.0f * PI;
	advanceAnimation(PROP_SWINGING_LAMP, s_swingFrame, s_swingTicks);
	// The fixture head and cone follow the angles keyed to the hanger frames.
	static constexpr int swingDegrees[] = { 0, 3, 6, 9, 6, 3, 0, -3, -6, -9, -6, -3 };
	static_assert(propAnims[PROP_SWINGING_LAMP].count == sizeof(swingDegrees) / sizeof(swingDegrees[0]));
	const float swingTarget = swingDegrees[s_swingFrame] * (PI / 180.0f);
	s_swingAngle += (swingTarget - s_swingAngle) * 0.1f;

	const Bounds view = ambientViewport();
	const PropAnim& anim = propAnims[PROP_VENT_STEAM];
	for (int i = 0; i < STEAM_VENT_COUNT; ++i)
	{
		SteamPlayback& puff = s_steam[i];
		if (puff.ticksLeft > 0 && --puff.ticksLeft == 0 && ++puff.frame < anim.count)
		{
			const PropFrame& step = propFrames[anim.start + puff.frame];
			// Godot frees the puff when it reaches its final empty frame.
			if (step.rect >= 0)
				puff.ticksLeft = step.ticks;
		}
		if (--puff.untilPuff > 0)
			continue;
		// Godot's repeating Timer reloads before the timeout handler changes its wait.
		puff.untilPuff = puff.waitTicks;
		s_steamRandom = s_steamRandom * 1664525u + 1013904223u;
		puff.waitTicks = STEAM_MIN_INTERVAL +
		                 (s_steamRandom >> 16) % (STEAM_MAX_INTERVAL - STEAM_MIN_INTERVAL + 1);
		const SteamVent& vent = steamVents[i];
		if (intersectsViewport(view, vent.left, vent.top, vent.width, vent.height))
		{
			puff.frame = 0;
			puff.ticksLeft = propFrames[anim.start].ticks;
		}
	}
}

void propsDrawAmbient(float offsetX, float offsetY)
{
	const Bounds view = ambientViewport();
	const PropAnim& anim = propAnims[PROP_VENT_STEAM];
	for (int i = 0; i < STEAM_VENT_COUNT; ++i)
	{
		const SteamPlayback& puff = s_steam[i];
		if (puff.ticksLeft <= 0)
			continue;
		const SteamVent& vent = steamVents[i];
		const PropFrame& step = propFrames[anim.start + puff.frame];
		const PropRect& rect = propRects[step.rect];
		// The source frames move the plume upward inside the sprite.
		const float x = vent.x + (step.centerX2 - rect.w) * 0.5f;
		const float y = vent.y + STEAM_CENTER_Y + (step.centerY2 - rect.h) * 0.5f;
		if (intersectsViewport(view, x, y, rect.w, rect.h))
			C2D_DrawImageAt(propsImage(step.rect), x + offsetX, y + offsetY, 0.0f);
	}
}

void propsDrawBackgroundBees(float offsetX, float offsetY, C2D_Image beam)
{
	const AmbientView view = { ambientViewport(), offsetX, offsetY };
	for (int i : backgroundBeeDrawOrder)
	{
		const BackgroundBee& bee = backgroundBees[i];
		const BackgroundBeePlayback& playback = s_backgroundBees[i];
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(255, 239, 58, int(255 * bee.beamOpacity)), 1.0f);
		// The shared spotlight uses Rect2(0, 20, 137, 152) of spotLight.png.
		// Account for that crop inside the original centered 153x172 beam.
		drawAmbientImage(view, beam, playback.x + bee.beamX - 8.0f * bee.beamScale,
		                 bee.y + bee.beamY + 10.0f * bee.beamScale,
		                 beam.subtex->width * bee.beamScale,
		                 beam.subtex->height * bee.beamScale, 0.0f, &tint);
		const PropFrame& step = propFrames[propAnims[bee.anim].start + playback.frame];
		const C2D_Image image = propsImage(step.rect);
		drawAmbientImage(view, image, playback.x + step.centerX2 * 0.5f,
		                 bee.y + step.centerY2 * 0.5f, image.subtex->width, image.subtex->height);
	}
}

void propsDrawSpinningLamps(float offsetX, float offsetY, C2D_Image cone)
{
	const AmbientView view = { ambientViewport(), offsetX, offsetY };
	const C2D_Image fixture = propsImage(PROP_SPINNING_LAMP_IMAGE);
	const float c = cosf(s_spinAngle);
	const float s = sinf(s_spinAngle);
	const float leftConeX = -10.0f + LAMP_CONE_OFFSET;
	const float rightConeX = 11.0f - LAMP_CONE_OFFSET;
	for (const SpinningLamp& lamp : spinningLamps)
	{
		constexpr float extent = 270.0f; // Offset cone plus its rotated square.
		if (!intersectsViewport(view.bounds, lamp.x - extent, lamp.y - extent, 2 * extent, 2 * extent))
			continue;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(255, 246, 225, int(5.0f + lamp.energy * 16.0f)), 1.0f);
		drawAmbientImage(view, cone, lamp.x + leftConeX * c, lamp.y + leftConeX * s,
		                 LAMP_CONE_SIZE, LAMP_CONE_SIZE, s_spinAngle - PI * 0.5f, &tint);
		drawAmbientImage(view, cone, lamp.x + rightConeX * c + s, lamp.y + rightConeX * s - c,
		                 LAMP_CONE_SIZE, LAMP_CONE_SIZE, s_spinAngle + PI * 0.5f, &tint);
		drawAmbientImage(view, fixture, lamp.x, lamp.y, fixture.subtex->width,
		                 fixture.subtex->height, s_spinAngle);
	}
}

void propsDrawSwingingLamps(float offsetX, float offsetY, C2D_Image cone)
{
	const AmbientView view = { ambientViewport(), offsetX, offsetY };
	const PropFrame& step = propFrames[propAnims[PROP_SWINGING_LAMP].start + s_swingFrame];
	const C2D_Image hanger = propsImage(step.rect);
	const C2D_Image head = propsImage(PROP_SWINGING_LAMP_HEAD);
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(255, 246, 225, 18), 1.0f);
	for (const SwingingLamp& lamp : swingingLamps)
	{
		constexpr float extent = 285.0f;
		if (!intersectsViewport(view.bounds, lamp.x - extent, lamp.y - extent, 2 * extent, 2 * extent))
			continue;
		const float c = cosf(lamp.angle);
		const float s = sinf(lamp.angle);
		const float angle = lamp.angle + s_swingAngle;
		drawAmbientImage(view, cone,
		                 lamp.x - 5.0f * s - LAMP_CONE_OFFSET * sinf(angle),
		                 lamp.y + 5.0f * c + LAMP_CONE_OFFSET * cosf(angle),
		                 LAMP_CONE_SIZE, LAMP_CONE_SIZE, angle, &tint);
		const float dx = step.centerX2 * 0.5f;
		const float dy = step.centerY2 * 0.5f;
		drawAmbientImage(view, hanger, lamp.x + dx * c - dy * s, lamp.y + dx * s + dy * c,
		                 hanger.subtex->width, hanger.subtex->height, lamp.angle);
		drawAmbientImage(view, head, lamp.x + c - 21.0f * s, lamp.y + s + 21.0f * c,
		                 head.subtex->width, head.subtex->height, angle);
	}
}

void propsDrawRailGlows(float offsetX, float offsetY, C2D_Image radial)
{
	const AmbientView view = { ambientViewport(), offsetX, offsetY };
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(240, 128, 70, 68), 1.0f);
	for (const RailGlow& glow : railGlows)
		drawAmbientImage(view, radial, glow.x, glow.y, 2.0f * glow.radiusX, 2.0f * glow.radiusY,
		                 0.0f, &tint);
}
