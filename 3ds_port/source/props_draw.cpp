/* Prop drawing: decorations, destructibles, bridges, the lift and the doors. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "camera.h"
#include "fire_entities.h"
#include "game_state.h"
#include "game_view.h"
#include "intro_props.h"
#include "lighting.h"
#include "lighting_data.h"
#include "pickups.h"
#include "props.h"
#include "props_internal.h"
#include "stage.h"
#include "vfx.h"
#include "weapons.h"

using namespace propsys;

namespace {

void drawSprite(int index, float x, float y, bool flip, const C2D_ImageTint* tint,
                bool flipY = false)
{
	if (index < 0)
		return;
	C2D_Image image = propsImage(index);
	C2D_DrawImageAt(image, roundf(x) - image.subtex->width * 0.5f,
	                roundf(y) - image.subtex->height * 0.5f, 0.0f, tint,
	                flip ? -1.0f : 1.0f, flipY ? -1.0f : 1.0f);
}

void drawAnim(PropAnimId id, int frame, float x, float y, const C2D_ImageTint* tint = nullptr)
{
	const PropFrame& step = propFrames[propAnims[id].start + frame];
	drawSprite(step.rect, x + step.centerX2 * 0.5f, y + step.centerY2 * 0.5f, false, tint);
}

} // namespace

void propsDrawWakeLight(float offsetX, float offsetY, int elapsed)
{
	for (const WakeLightPatch& patch : wakeLightPatches)
		C2D_DrawImageAt(propsImage(patch.rect), patch.x + offsetX, patch.y + offsetY, 0.11f);
	C2D_ImageTint tint;
	const float blend = fminf(1.0f, elapsed / float(PROP_WAKE_LIGHT_RAMP_TICKS));
	C2D_AlphaImageTint(&tint, blend);
	for (const WakeLightPatch& patch : wakeLightPatchesLifted)
		C2D_DrawImageAt(propsImage(patch.rect), patch.x + offsetX, patch.y + offsetY, 0.11f, &tint);
}

void propsDraw(float offsetX, float offsetY)
{
	// Godot's Back2 decorations sit over the stage tiles and behind the actors.
	constexpr unsigned backMask = lightdata::INTRO_DECORATION_MASK;
	const bool litDecorations = gameState.lightsEnabled && lighting::hasWaterLight(backMask);
	if (litDecorations)
	{
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
	}
	for (const PropDecoration& prop : propDecorations)
	{
		const int rect = gameState.lightsEnabled && prop.litRect >= 0 ? prop.litRect : prop.rect;
		C2D_Image image = propsImage(rect);
		if (prop.x + image.subtex->width <= cameraLeft() || prop.x >= cameraRight() ||
		    prop.y + image.subtex->height <= cameraTop() || prop.y >= cameraBottom())
			continue;
		C2D_ImageTint tint;
		if (litDecorations)
		{
			constexpr C2D_Corner corners[] = { C2D_TopLeft, C2D_TopRight, C2D_BotLeft, C2D_BotRight };
			for (int i = 0; i < 4; ++i)
			{
				const float x = prop.x + (i % 2) * image.subtex->width;
				const float y = prop.y + (i / 2) * image.subtex->height;
				const auto beam = lighting::waterBeamColor(x, y, backMask);
				C2D_SetImageTint(&tint, corners[i], gameview::introProjectileTint(0xFFFFFFFF, beam), 1.0f);
			}
		}
		C2D_DrawImageAt(image, prop.x + offsetX, prop.y + offsetY, 0.0f, litDecorations ? &tint : nullptr);
	}
	if (litDecorations)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}

	C2D_ImageTint flash;
	C2D_PlainImageTint(&flash, C2D_Color32(255, 255, 255, 255), 1.0f);
	for (const Prop& prop : s_props)
	{
		if (!prop.placement)
			continue;
		Bounds box = propBounds(prop);
		if (box.right < cameraLeft() - 32 || box.left > cameraRight() + 32 ||
		    box.bottom < cameraTop() - 32 || box.top > cameraBottom() + 32)
			continue;
		float x = prop.placement->x + offsetX;
		float y = prop.y + offsetY;
		const C2D_ImageTint* tint = prop.flash > 0 && (prop.flash / 2) % 2 == 0 ? &flash : nullptr;
		PropKind type = kind(prop);
		const float bridgeX = prop.placement->x, bridgeY = prop.y;
		switch (type)
		{
			case PROP_BRIDGE_LEFT:
			case PROP_BRIDGE_RIGHT:
			{
				bool left = type == PROP_BRIDGE_LEFT;
				bool broken = prop.timer > 0 || prop.fallingTicks > 0;
				float dx = broken ? (left ? -10.0f : -4.0f) : -7.0f;
				gameview::drawIntroBridgePiece(propsImage(broken ? PROP_BRIDGE_BROKEN : PROP_BRIDGE_SIDE),
				                              bridgeX + dx, bridgeY - (broken ? 4.0f : 0.0f), left);
				break;
			}
			case PROP_BRIDGE_CENTER:
				if (prop.timer || prop.fallingTicks)
					gameview::drawIntroBridgePiece(propsImage(PROP_BRIDGE_BROKEN), bridgeX, bridgeY, false);
				else
				{
					bool left = bridgeSupport(prop, -1);
					bool right = bridgeSupport(prop, 1);
					if (left == right)
						gameview::drawIntroBridgePiece(propsImage(PROP_BRIDGE_FULL), bridgeX, bridgeY, false);
					else
						gameview::drawIntroBridgePiece(propsImage(PROP_BRIDGE_HALF), bridgeX - 2.0f, bridgeY, left);
				}
				break;
			case PROP_BRIDGE_LONG:
			{
				const auto anim = prop.fallingTicks ? PROP_LONG_BROKEN : PROP_LONG_INTACT;
				const PropFrame& frame = propFrames[propAnims[anim].start];
				gameview::drawIntroBridgePiece(propsImage(frame.rect), bridgeX + frame.centerX2 * 0.5f,
				                              bridgeY + frame.centerY2 * 0.5f, false);
				break;
			}
			case PROP_ELEVATOR:
			{
				const auto anim = gameState.lightsEnabled
				                ? (prop.anim == PROP_LIFT_MOVING ? PROP_LIFT_MOVING_LIT : PROP_LIFT_IDLE_LIT)
				                : prop.anim;
				drawAnim(anim, prop.frame, x, y + 5.0f);
				if (prop.placement->hint && !prop.saved->hintSeen)
				{
					PropAnimId hint = prop.saved->upper ? PROP_LIFT_DOWN : PROP_LIFT_UP;
					drawAnim(hint, (prop.age / 12) % propAnims[hint].count, x, y - 60.0f);
				}
				break;
			}
			case PROP_CAR: drawSprite(PROP_CAR_IMAGE, x, y, false, tint); break;
			case PROP_BOX:
				drawSprite(prop.flash ? PROP_BOX_HIT_IMAGE : PROP_BOX_IMAGE, x, y, false, nullptr);
				break;
			case PROP_LARGE_BOX:
				drawAnim(prop.flash ? PROP_LARGE_BOX_HIT : prop.anim, prop.frame, x, y);
				break;
			case PROP_SERVER_RACK: drawAnim(prop.anim, prop.frame, x, y + 0.25f, tint); break;
			case PROP_INTRO_WALL:
				drawSprite(gameState.lightsEnabled ? PROP_WALL_LIT_IMAGE : PROP_WALL_IMAGE,
				           x, y, prop.placement->reversed, tint,
				           prop.placement->reversed);
				break;
			case PROP_DOOR:
			case PROP_TALL_DOOR:
				break;
		}
	}
}

void propsDrawDoors(float offsetX, float offsetY)
{
	for (const Prop& prop : s_props)
	{
		if (!prop.placement)
			continue;
		const float x = prop.placement->x + offsetX;
		const float y = prop.y + offsetY;
		if (kind(prop) == PROP_DOOR)
			drawAnim(prop.anim, prop.frame, x, y);
		else if (kind(prop) == PROP_TALL_DOOR && s_tallShown)
			drawAnim(s_tallAnim, s_tallFrame, x, y);
	}
}
