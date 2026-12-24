/* X, the shots, the effects, the charge aura, the HUD health bar, and the animation
 * bookkeeping of X.  Owns the X and FX sprite sheets. */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <array>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "boss_fire.h"
#include "boss_intro.h"
#include "boss_desert.h"
#include "boss_train.h"
#include "boss_air.h"
#include "boss_water.h"
#include "boss_space.h"
#include "boss_vile.h"
#include "camera.h"
#include "dialog.h"
#include "desert_cone_data.h"
#include "enemies.h"
#include "fire_entities.h"
#include "fire_progression.h"
#include "game_view.h"
#include "gameplay_anims.h"
#include "intro_progression.h"
#include "lighting.h"
#include "menu.h"
#include "pause_menu.h"
#include "pickups.h"
#include "player.h"
#include "props.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_manager.h"
#include "snow_enemies.h"
#include "boss_snow.h"
#include "snow_gimmicks.h"
#include "desert_enemies.h"
#include "desert_gimmicks.h"
#include "train_gimmicks.h"
#include "air_gimmicks.h"
#include "sigma1_enemies.h"
#include "sigma1_gimmicks.h"
#include "water_gimmicks.h"
#include "space_gimmicks.h"
#include "space_enemies.h"
#include "water_enemies.h"
#include "water_stage.h"
#include "air_enemies.h"
#include "train_enemies.h"
#include "swamp_gimmicks.h"
#include "swamp_enemies.h"
#include "tex_loader.h"
#include "vfx.h"
#include "weapons.h"
#include "fx_anims.h"
#include "x_anims.h"

using namespace gameflow;

namespace gameview {

/* The texture of the sprite sheet. */
static C3D_Tex s_sheetTexture;
static Tex3DS_Texture s_sheet;
/* The rectangle of every frame inside the texture. */
static Tex3DS_SubTexture s_subTexture[X_FRAME_COUNT];

/* The texture of the shots and of the effects. */
static C3D_Tex s_fxTexture;
static Tex3DS_Texture s_fx;
static C3D_Tex s_swampFxTexture;
static bool s_swampFxLoaded;
static C3D_Tex s_snowFxTexture;
static bool s_snowFxLoaded;
static C3D_Tex s_desertFxTexture;
static bool s_desertFxLoaded;
static C3D_Tex s_trainFxTexture;
static bool s_trainFxLoaded;
static C3D_Tex s_airFxTexture;
static bool s_airFxLoaded;
static C3D_Tex s_waterFxTexture;
static bool s_waterFxLoaded;
static C3D_Tex s_spaceFxTexture;
static bool s_spaceFxLoaded;
/* The rectangle of every frame of the effects inside the texture. */
static Tex3DS_SubTexture s_fxSubTexture[FX_FRAME_COUNT];
/* A linear sampler for the light masks that shares the FX atlas pixels. */
static C3D_Tex s_lightTexture;

C2D_Image radialLight, streetlightBeam, spotlight;


/* The pictures of the aura that surrounds X while his shot is charged.
 * They live in the texture of the effects, the numbers are the names in the
 * table of the animations of the effects. */
static int s_chargeAura1 = -1;
static int s_chargeAura2 = -1;
static int s_chargeAura3 = -1;
/* The aura that is shown at the moment, -1 while the shot is not charged. */
static int s_chargeAuraAnim = -1;
static int s_chargeAuraFrame;
static float s_chargeAuraTimer;

/* Read the sprite sheet from the RomFS. */
static bool loadSheet(void)
{
	s_sheet = texLoadAtlas("romfs:/x_sheet.t3x", s_sheetTexture, TextureMemory::Ram);
	if (!s_sheet)
		return false;
	return true;
}

/* Read the texture of the shots and of the effects from the RomFS. */
static bool loadFxSheet(void)
{
	s_fx = texLoadAtlas("romfs:/fx_sheet.t3x", s_fxTexture, TextureMemory::Ram);
	if (!s_fx)
		return false;
	return true;
}

/* Build the image that shows a single frame of the sheet. */
static C2D_Image frameImage(int index)
{
	const XFrame* frame = &x_frames[index];
	Tex3DS_SubTexture* sub = &s_subTexture[index];

	sub->width  = frame->w;
	sub->height = frame->h;
	sub->left   = (float)frame->x / (float)X_ATLAS_WIDTH;
	sub->right  = (float)(frame->x + frame->w) / (float)X_ATLAS_WIDTH;
	/* The sheet is stored with the first row at the top, the texture counts
	 * its rows from the bottom. */
	sub->top    = 1.0f - (float)frame->y / (float)X_ATLAS_HEIGHT;
	sub->bottom = 1.0f - (float)(frame->y + frame->h) / (float)X_ATLAS_HEIGHT;

	C2D_Image image;
	image.tex = waterstage::playerTexture();
	if (!image.tex)
		image.tex = &s_sheetTexture;
	image.subtex = sub;
	return image;
}

/* The raised arms of a jump frame can extend above the collision box.
 * Clip the overhang where it reaches a solid ceiling over the hitbox. */
static int spriteCeilingClip(const Player* player, int height, int offsetY)
{
	if (player->onGround || (float)(height - offsetY) <= PLAYER_HITBOX_HEIGHT)
		return 0;

	float spriteTop = player->y + (float)offsetY - (float)height;
	int topRow = (int)floorf(spriteTop);
	int bottomRow = (int)ceilf(player->y - PLAYER_HITBOX_HEIGHT) - 1;
	int first = (int)floorf(player->x - PLAYER_HITBOX_WIDTH * 0.5f);
	int last = (int)ceilf(player->x + PLAYER_HITBOX_WIDTH * 0.5f) - 1;
	int clip = 0;
	for (int column = first; column <= last; ++column)
	{
		int row = worldColumnCeiling(column, topRow, bottomRow);
		if (row != STAGE_NO_ROW)
		{
			int rows = (int)ceilf((float)(row + 1) - spriteTop);
			if (rows > clip)
				clip = rows;
		}
	}
	return clip;
}

/* color_swap.gd repaints X in the colours of the weapon he holds.  The 3DS cannot swap a
 * palette while the game runs and the X sheet must not be duplicated, so X is tinted towards
 * the second colour of the palette of the weapon instead (the main colour of the armour). */
static const u32 WEAPON_TINTS[WEAPON_COUNT] = {
	C2D_Color32(255, 255, 255, 255),   /* the buster: X keeps his own colours */
	C2D_Color32(236, 118, 186, 255),   /* air    #ec76ba */
	C2D_Color32(231, 49, 0, 255),      /* fire   #e73100 */
	C2D_Color32(196, 173, 43, 255),    /* train  #c4ad2b */
	C2D_Color32(0, 135, 94, 255),      /* water  #00875e */
	C2D_Color32(107, 157, 255, 255),   /* snow   #6b9dff */
	C2D_Color32(205, 0, 41, 255),      /* desert #cd0029 */
	C2D_Color32(169, 66, 255, 255),    /* space  #a942ff */
	C2D_Color32(139, 187, 0, 255)      /* swamp  #8bbb00 */
};

constexpr float WEAPON_TINT_BLEND = 0.3f;

static void drawPlayerPart(C2D_Image image, const C2D_DrawParams& params, const C2D_ImageTint* tint,
                           const Player* litPlayer, bool idle)
{
	if (litPlayer)
		waterstage::drawLitPlayerPart(image, params, *litPlayer, idle);
	else
		C2D_DrawImage(image, &params, tint);
}

static void drawArmorOverlay(const XBusterOverlay& overlay, int clip, const C2D_DrawParams& base,
                             const C2D_ImageTint* tint, C3D_Tex& texture, const Player* litPlayer,
                             bool idle, int atlasX = 0, int atlasY = 0)
{
	const float dy = overlay.dy2 * 0.5f;
	const int cut = clip > 0 ? (int)fmaxf(0.0f, ceilf(clip - dy)) : 0;
	if (!overlay.w || cut >= overlay.h)
		return;

	const int x = atlasX + overlay.x, y = atlasY + overlay.y;
	const Tex3DS_SubTexture sub = {
		overlay.w, (u16)(overlay.h - cut),
		(float)x / texture.width, 1.0f - (float)(y + cut) / texture.height,
		(float)(x + overlay.w) / texture.width,
		1.0f - (float)(y + overlay.h) / texture.height
	};
	const float facing = base.pos.w < 0.0f ? -1.0f : 1.0f;
	const float centerX = overlay.w * 0.5f, centerY = sub.height * 0.5f;
	C2D_DrawParams params = base;
	params.pos.x = roundf(base.pos.x + facing * (overlay.dx2 * 0.5f - base.center.x + centerX));
	params.pos.y = roundf(base.pos.y - base.center.y - clip + dy + cut + centerY);
	params.pos.w = overlay.w * facing;
	params.pos.h = sub.height;
	params.center = { centerX, centerY };
	drawPlayerPart({ &texture, &sub }, params, tint, litPlayer, idle);
}

/* Draw the current frame of the current animation.
 *
 * The bottom of each cropped frame rests at player->y + frame->offsetY,
 * matching Godot's AtlasTexture.margin and PlayerSprite adjusted_vert_animations.
 * The flip mirrors the sprite horizontally. */
void drawSprite(int animIndex, int frameIndex, const Player* player, u32 lightTint, bool waterLight,
                bool scaledLight)
{
	const XAnim* anim = &x_anims[animIndex];
	int index = anim->frameStart + frameIndex;
	const XFrame* frame = &x_frames[index];

	int clip = spriteCeilingClip(player, frame->h, frame->offsetY);
	float w = (float)frame->w;
	float h = (float)(frame->h - clip);
	C2D_Image image = frameImage(index);
	Tex3DS_SubTexture clipped;
	if (clip > 0)
	{
		clipped = *image.subtex;
		clipped.height -= clip;
		clipped.top -= (float)clip / X_ATLAS_HEIGHT;
		image.subtex = &clipped;
	}

	C2D_DrawParams params;
	/* The middle of the sprite sits over the middle of X. */
	params.pos.x = (float)VIEW_X + player->x - (float)camPixelX;
	/* Match Godot's per-frame vertical anchor relative to player->y. */
	params.pos.y = (float)VIEW_Y + player->y + (float)frame->offsetY - (float)camPixelY - h * 0.5f;
	params.pos.w = w * (float)player->facing;
	params.pos.h = h;
	params.center.x = w * 0.5f;
	params.center.y = h * 0.5f;
	params.depth = 0.0f;
	params.angle = 0.0f;

	C2D_ImageTint tint;
	const C2D_ImageTint* tintPtr = NULL;
	const WeaponId weapon = gameState.currentWeapon;
	const Player* litPlayer = waterLight ? player : nullptr;
	const bool idle = waterLight && strcmp(anim->name, "idle") == 0;
	if (waterLight)
	{
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
	}
	else if (lightTint)
	{
		if (scaledLight)
			lighting::beginWaterScaledTint();
		else
			C2D_Flush();
		C2D_SetTintMode(C2D_TintMult);
		C2D_PlainImageTint(&tint, lightTint, 1.0f);
		tintPtr = &tint;
	}
	else if (gameStateWeaponUsesAmmo(weapon))
	{
		C2D_SetTintMode(C2D_TintSolid);
		C2D_PlainImageTint(&tint, WEAPON_TINTS[weapon], WEAPON_TINT_BLEND);
		tintPtr = &tint;
	}

	drawPlayerPart(image, params, tintPtr, litPlayer, idle);
	// PlayerSprite draws the second Buster upgrade above the first.
	if (gameState.upgradesUnlocked & UPGRADE_BUSTER)
		drawArmorOverlay(x_buster[index], clip, params, tintPtr, *image.tex, litPlayer, idle);
	if (gameState.upgradesUnlocked & UPGRADE_BUSTER2)
		drawArmorOverlay(x_buster2[index], clip, params, tintPtr, *image.tex, litPlayer, idle);
	if (gameState.upgradesUnlocked & UPGRADE_ARM)
	{
		const FxFrame& gloves = fx_frames[FX_AIR_GLOVES_FRAME];
		drawArmorOverlay(x_gloves[index], clip, params, tintPtr, s_airFxTexture, litPlayer, idle, gloves.x, gloves.y);
	}
	if (gameState.upgradesUnlocked & UPGRADE_LEG)
	{
		const FxFrame& boots = fx_frames[FX_WATER_BOOTS_FRAME];
		drawArmorOverlay(x_boots[index], clip, params, tintPtr, s_waterFxTexture, litPlayer, idle, boots.x, boots.y);
	}
	if (gameState.upgradesUnlocked & UPGRADE_CHEST2)
	{
		const FxFrame& chest2 = fx_frames[FX_SPACE_CHEST2_FRAME];
		drawArmorOverlay(x_chest2[index], clip, params, tintPtr, s_spaceFxTexture, litPlayer, idle, chest2.x, chest2.y);
	}
	if (waterLight || scaledLight)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
	else if (lightTint)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

/* Build the image that shows a single frame of the sheet of the effects. */
static C2D_Image fxFrameImage(int index)
{
	const FxFrame* frame = &fx_frames[index];
	Tex3DS_SubTexture* sub = &s_fxSubTexture[index];
	static const struct { int first, width, height; C3D_Tex* texture; } atlases[] = {
		{ FX_SPACE_FIRST_FRAME, FX_SPACE_ATLAS_WIDTH, FX_SPACE_ATLAS_HEIGHT, &s_spaceFxTexture },
		{ FX_WATER_FIRST_FRAME, FX_WATER_ATLAS_WIDTH, FX_WATER_ATLAS_HEIGHT, &s_waterFxTexture },
		{ FX_AIR_FIRST_FRAME, FX_AIR_ATLAS_SIZE, FX_AIR_ATLAS_SIZE, &s_airFxTexture },
		{ FX_TRAIN_FIRST_FRAME, FX_TRAIN_ATLAS_SIZE, FX_TRAIN_ATLAS_SIZE, &s_trainFxTexture },
		{ FX_DESERT_FIRST_FRAME, FX_DESERT_ATLAS_SIZE, FX_DESERT_ATLAS_SIZE, &s_desertFxTexture },
		{ FX_SNOW_FIRST_FRAME, FX_SNOW_ATLAS_SIZE, FX_SNOW_ATLAS_SIZE, &s_snowFxTexture },
		{ FX_SWAMP_FIRST_FRAME, FX_SWAMP_ATLAS_SIZE, FX_SWAMP_ATLAS_SIZE, &s_swampFxTexture },
		{ 0, FX_ATLAS_WIDTH, FX_ATLAS_HEIGHT, &s_fxTexture },
	};
	int atlas = 0;
	while (index < atlases[atlas].first)
		++atlas;
	const float width = atlases[atlas].width;
	const float height = atlases[atlas].height;

	sub->width  = frame->w;
	sub->height = frame->h;
	sub->left   = (float)frame->x / width;
	sub->right  = (float)(frame->x + frame->w) / width;
	/* The sheet is stored with the first row at the top, the texture counts
	 * its rows from the bottom. */
	sub->top    = 1.0f - (float)frame->y / height;
	sub->bottom = 1.0f - (float)(frame->y + frame->h) / height;

	C2D_Image image;
	image.tex = atlases[atlas].texture;
	image.subtex = sub;
	return image;
}

/* Draw a frame of the sheet of the effects.
 *
 * The picture of a shot or of an effect is put in the middle of the place it
 * belongs to, so the shot and the effect are seen where they are.  The flip
 * mirrors the picture and the alpha lets the effects fade out. */
static void drawEffect(int animIndex, int frameIndex, int flip, float px,
                       float py, float alpha, float angle = 0.0f, float width = 0.0f)
{
	const FxAnim* anim = NULL;
	const FxFrame* frame;
	float w;
	float h;
	C2D_DrawParams params;
	C2D_ImageTint tint;

	if (animIndex < 0 || animIndex >= FX_ANIM_COUNT)
		return;
	anim = &fx_anims[animIndex];
	if (frameIndex < 0 || frameIndex >= anim->frameCount)
		return;

	frame = &fx_frames[anim->frameStart + frameIndex];
	w = width > 0.0f ? width : (float)frame->w;
	h = (float)frame->h;

	params.pos.x = (float)VIEW_X + px - (float)camPixelX;
	params.pos.y = (float)VIEW_Y + py - (float)camPixelY;
	params.pos.w = w * (float)(flip ? -1 : 1);
	params.pos.h = h;
	params.center.x = w * 0.5f;
	params.center.y = h * 0.5f;
	params.depth = 0.0f;
	params.angle = angle;

	C2D_AlphaImageTint(&tint, alpha);
	C2D_DrawImage(fxFrameImage(anim->frameStart + frameIndex), &params, &tint);
}

static void drawDesertConeFlash(float x, float y, float age, bool left)
{
	// Godot starts the flash animation with a transparent frame.
	const int frame = (int)(age * DESERT_FLASH_FPS) - 1;
	constexpr int frames = sizeof(desertConeFlashFrames) / sizeof(*desertConeFlashFrames);
	const bool flash = frame >= 0 && frame < frames;
	const bool glow = gameState.lightsEnabled && radialLight.subtex && age < 2.0f * DESERT_SPRAY_TIME;
	if (!flash && !glow)
		return;

	C2D_Flush();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	if (glow)
	{
		// Multiply the light by the world colour so the sky stays dark.
		constexpr float radius = DESERT_SHOT_LIGHT_RADIUS;
		const float strength = 1.0f - age / (2.0f * DESERT_SPRAY_TIME);
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32((u8)(210 * strength), (u8)(209 * strength),
		                                    (u8)(191 * strength), 255), 1.0f);
		C2D_SetTintMode(C2D_TintMult);
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ONE, GPU_ZERO, GPU_ONE);
		C2D_DrawImageAt(radialLight, x - radius, y - radius, 0.0f, &tint,
		                2.0f * radius / radialLight.subtex->width, 2.0f * radius / radialLight.subtex->height);
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}
	if (flash)
	{
		const DesertConeFlashFrame& step = desertConeFlashFrames[frame];
		const float angle = left ? DESERT_FLASH_LEFT : DESERT_FLASH_RIGHT;
		const float c = cosf(angle), s = sinf(angle);
		const float cx = roundf(x + DESERT_FLASH_X + c * step.cx - s * step.cy);
		const float cy = roundf(y + DESERT_FLASH_Y + s * step.cx + c * step.cy);
		const C2D_Image image = fxFrameImage(step.image);
		const float w = image.subtex->width, h = image.subtex->height;
		const C2D_DrawParams params = { { cx, cy, w, h }, { w * 0.5f, h * 0.5f }, 0.0f, angle };
		C3D_BlendingColor(C2D_Color32(224, 224, 224, 255));
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_CONSTANT_COLOR, GPU_ONE_MINUS_SRC_COLOR,
		               GPU_ZERO, GPU_ONE);
		C2D_DrawImage(image, &params, nullptr);
		C2D_Flush();
	}
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
}

static void drawDesertCone(const PlayerShot& shot)
{
	const float x = VIEW_X + shot.x - camPixelX;
	const float y = VIEW_Y + shot.y - camPixelY;
	const float age = shot.landTimer;
	const bool left = shot.direction < 0;
	drawDesertConeFlash(x, y, age, left);

	constexpr int emitters = sizeof(desertConeEmitters) / sizeof(*desertConeEmitters);
	constexpr int headings = sizeof(desertConeHeadings) / sizeof(*desertConeHeadings);
	C2D_SetTintMode(C2D_TintMult);
	for (int layer = 0; layer < emitters; ++layer)
	{
		const DesertConeEmitter& emitter = desertConeEmitters[layer];
		const VfxStream stream = { emitter.preprocess + age * emitter.speedScale,
		                           emitter.preprocess + fminf(age, DESERT_SPRAY_TIME) * emitter.speedScale };
		if (stream.time - stream.lastEmission >= emitter.lifetime)
			continue;
		const C2D_Image image = fxFrameImage(emitter.image);
		const u32 seed = (u32)shot.bornFrame * 73856093u + emitter.image;
		for (int i = 0; i < emitter.count; ++i)
		{
			VfxStreamParticle grain;
			if (!vfxSampleStream(stream, emitter.lifetime, emitter.count, i, seed, grain))
				continue;
			const u8* rgba = desertConeRamps[layer][left][(int)(grain.age * (63.0f / emitter.lifetime) + 0.5f)];
			if (!rgba[3])
				continue;
			const auto& direction = desertConeHeadings[(int)((grain.offsetX + 1.0f) * (headings * 0.5f))];
			const float variation = (grain.offsetY + 1.0f) * 0.5f;
			const float distance = grain.age * (emitter.minSpeed + (emitter.maxSpeed - emitter.minSpeed) * variation);
			const float elapsed = fminf(age, grain.age / emitter.speedScale);
			const float px = x + shot.direction * direction.x * distance - shot.vx * elapsed;
			const float py = y + direction.y * distance - shot.vy * elapsed;
			const float scale = emitter.minScale + (emitter.maxScale - emitter.minScale) * variation;
			// Approximate the shot's SelfLight on the grains as they leave its radius.
			const float falloff = fmaxf(0.0f, 1.0f - distance / DESERT_SHOT_LIGHT_RADIUS);
			const float brightness = gameState.lightsEnabled ? 1.0f + 1.4f * falloff * falloff : 1.0f;
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, C2D_Color32((u8)fminf(255, rgba[0] * brightness),
			                                    (u8)fminf(255, rgba[1] * brightness),
			                                    (u8)fminf(255, rgba[2] * brightness), rgba[3]), 1.0f);
			C2D_DrawImageAt(image, roundf(px - 0.5f * image.subtex->width * scale),
			                roundf(py - 0.5f * image.subtex->height * scale), 0.0f, &tint, scale, scale);
		}
	}
	C2D_SetTintMode(C2D_TintSolid);
}

/* Draw the shots of the buster and of the special weapons. */
void drawShots(void)
{
	int i;

	for (i = 0; i < MAX_PLAYER_SHOTS; ++i)
	{
		const PlayerShot* shot = weaponsShotAt(i);
		if (!shot)
			continue;
		float angle = shot->deflected ?
		              atan2f(shot->flip ? -shot->vy : shot->vy, fabsf(shot->vx)) : shot->angle;
		if (shot->kind == SHOT_DESERT && shot->flying)
		{
			drawDesertCone(*shot);
			continue;
		}
		if (shot->kind == SHOT_SPACE_SHIELD && shot->flying && !shot->hit)
		{
			const C2D_Image ring = fxFrameImage(fx_anims[shot->fallAnim].frameStart);
			const float rw = (float)ring.subtex->width, rh = (float)ring.subtex->height;
			const C2D_DrawParams rp = {
				{ (float)VIEW_X + shot->x - (float)camPixelX,
				  (float)VIEW_Y + shot->y - (float)camPixelY, rw, rh },
				{ rw * 0.5f, rh * 0.5f }, 0.0f, shot->angle
			};
			C2D_ImageTint ringTint;
			C2D_Flush();
			C2D_SetTintMode(C2D_TintMult);
			C2D_PlainImageTint(&ringTint, C2D_Color32(255, 80, 146, 121), 1.0f);
			C2D_DrawImage(ring, &rp, &ringTint);
			C2D_Flush();
			C2D_SetTintMode(C2D_TintSolid);
			drawEffect(shot->anim, shot->frame, shot->flip, shot->x, shot->y + shot->drawOffsetY, 0.796f, 0.0f);
			drawEffect(shot->fallAnim, 0, true, shot->x, shot->y, 0.663f, -shot->angle * (9.0f / 5.0f));
			continue;
		}
		drawEffect(shot->anim, shot->frame, shot->flip, shot->x, shot->y + shot->drawOffsetY,
		           1.0f - shot->fade, angle);
		if (shot->kind == SHOT_CHARGE_BEAM && shot->flying)
		{
			// Stretch the one-pixel strips from BlastBeam instead of storing a 633 px frame.
			constexpr float BEAM_WIDTH = 633.0f;
			drawEffect(shot->flyAnim, shot->iteration, shot->flip,
			           shot->x + shot->direction * (BEAM_WIDTH * 0.5f - 6.0f), shot->y,
			           shot->spawnedNext ? 0.45f : 1.0f, 0.0f, BEAM_WIDTH);
		}
		if (shot->kind == SHOT_DESERT_CHARGED && shot->hit)
		{
			for (int k = 0; k < 4; ++k)
				drawEffect(shot->fallAnim, shot->frame, false, shot->x, shot->y,
				           0.34f, (float)k * 1.5707963f);
		}
		if (shot->kind == SHOT_SWAMP_SHIELD && shot->flying && !shot->hit)
			drawEffect(shot->fallAnim, shot->frame, shot->flip, shot->x, shot->y,
			           1.0f, shot->angle * (8.0f / 6.0f));
	}
}

static void drawParticle(const Vfx& particle, float lifeRatio)
{
	const float x = floorf(particle.x) - camPixelX;
	const float y = floorf(particle.y) - camPixelY;
	if (x < 0.0f || x >= VIEW_WIDTH || y < 0.0f || y >= VIEW_HEIGHT)
		return;
	u32 color = 0;
	for (int shift = 0; shift < 32; shift += 8)
	{
		const int a = (particle.initialColor >> shift) & 255;
		const int b = (particle.finalColor >> shift) & 255;
		color |= (u32)(b + (a - b) * lifeRatio + 0.5f) << shift;
	}
	C2D_DrawRectSolid(VIEW_X + x, VIEW_Y + y, 0.0f, 1.0f, 1.0f, color);
}

/* Draw the effects of the movement and of the shots. */
void drawEffects(void)
{
	int i;

	for (i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* vfx = vfxAt(i);
		float alpha;
		if (!vfx || vfxIsDust(vfx->anim))
			continue;

		/* the effect fades out while it dies */
		alpha = 1.0f;
		if (vfx->lifeTotal > 0.0f && vfx->life < vfx->lifeTotal)
		{
			alpha = vfx->life / vfx->lifeTotal;
			if (alpha > 1.0f)
				alpha = 1.0f;
			if (alpha < 0.0f)
				alpha = 0.0f;
		}
		if (vfx->anim == VFX_PARTICLE)
			drawParticle(*vfx, alpha);
		else
			drawEffect(vfx->anim, vfx->frame, vfx->flip, vfx->x, vfx->y, alpha);
	}

	for (int i = 0; i < MAX_DEBRIS; ++i)
	{
		const Debris* chunk = vfxDebrisAt(i);
		if (!chunk)
			continue;

		C2D_Image image;
		switch (chunk->sheet)
		{
			case DEBRIS_PROPS: image = propsImage(chunk->rect); break;
			case DEBRIS_BEE_BLADER: image = beeBladerImage(chunk->rect); break;
			case DEBRIS_INTRO_BOSS: image = introBossImage(chunk->rect); break;
			case DEBRIS_FIRE_ENTITIES: image = feImage(chunk->rect); break;
			case DEBRIS_FIRE_BOSS: image = fireBossImage(chunk->rect); break;
			case DEBRIS_SWAMP_GIMMICKS: image = swamp::gimmicks::image(chunk->rect); break;
			case DEBRIS_SWAMP_ENEMIES: image = swamp::enemies::image(chunk->rect); break;
			case DEBRIS_SNOW_GIMMICKS: image = snow::gimmicks::image(chunk->rect); break;
			case DEBRIS_DESERT_GIMMICKS: image = desert::gimmicks::image(chunk->rect); break;
			case DEBRIS_DESERT_ENEMIES: image = desert::enemies::image(chunk->rect); break;
			case DEBRIS_SNOW_ENEMIES: image = snow::enemies::image(chunk->rect); break;
			case DEBRIS_SNOW_BOSS: image = snow::boss::image(chunk->rect); break;
			case DEBRIS_TRAIN_GIMMICKS: image = train::gimmicks::debrisImage(chunk->rect); break;
			case DEBRIS_TRAIN_ENEMIES: image = train::enemies::image(chunk->rect); break;
			case DEBRIS_TRAIN_BOSS: image = train::boss::image(chunk->rect); break;
			case DEBRIS_AIR_GIMMICKS: image = air::gimmicks::debrisImage(chunk->rect); break;
			case DEBRIS_WATER_GIMMICKS: image = water::gimmicks::debrisImage(chunk->rect); break;
			case DEBRIS_SPACE_GIMMICKS: image = space::gimmicks::debrisImage(chunk->rect); break;
			case DEBRIS_SIGMA1_GIMMICKS: image = sigma1::gimmicks::debrisImage(chunk->rect); break;
			case DEBRIS_SIGMA1_ENEMIES: image = sigma1::enemies::debrisImage(chunk->rect); break;
			case DEBRIS_SPACE_ENEMIES: image = space::enemies::debrisImage(chunk->rect); break;
			case DEBRIS_SPACE_BOSS: image = space::boss::image(chunk->rect); break;
			case DEBRIS_WATER_ENEMIES: image = water::enemies::debrisImage(chunk->rect); break;
			case DEBRIS_WATER_BOSS: image = water::boss::image(chunk->rect); break;
			case DEBRIS_AIR_ENEMIES: image = air::enemies::image(chunk->rect); break;
			case DEBRIS_AIR_BOSS: image = air::boss::image(chunk->rect); break;
			case DEBRIS_DESERT_BOSS: image = desert::boss::image(chunk->rect); break;
			default: image = gameplayImages[chunk->rect]; break;
		}
		if (!image.tex || !image.subtex)
			continue;
		float w = image.subtex->width;
		float h = image.subtex->height;
		float x = floorf(chunk->x - w * 0.5f) - camPixelX;
		float y = floorf(chunk->y - h * 0.5f) - camPixelY;
		if (x + w <= 0.0f || x >= VIEW_WIDTH || y + h <= 0.0f || y >= VIEW_HEIGHT)
			continue;

		// Match Godot broken_part.gd: modTimer (0.05 s = 3 ticks) cycles 3 frames at 0.3 alpha, 1 frame at 0.9 alpha.
		int ageTicks = (int)roundf((2.0f - chunk->life) * 60.0f);
		float alpha = (ageTicks % 4 == 3) ? 0.9f : 0.3f;
		C2D_ImageTint tint;
		if (isFire() && chunk->sheet == DEBRIS_GAMEPLAY)
			C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, (u8)roundf(alpha * 255.0f)), 0.45f);
		else
			C2D_AlphaImageTint(&tint, alpha);
		C2D_DrawImageAt(image, VIEW_X + x, VIEW_Y + y, 0.0f, &tint);
	}
}

/* Is X showing one of the pictures of the air?  The original game moves the
 * aura of the charge six pixels up while one of them is shown, see
 * _jump_adjustment() in player_sprite.gd. */
static int showsAirPicture(const char* animName)
{
	return strcmp(animName, "jump") == 0 ||
	       strcmp(animName, "jumpWhileShooting") == 0 ||
	       strcmp(animName, "fall") == 0 ||
	       strcmp(animName, "fallWhileShooting") == 0 ||
	       strcmp(animName, "inAirJump") == 0 ||
	       strcmp(animName, "inAirJumpWhileShooting") == 0;
}

/* Let the aura of the charge run on.
 *
 * The level one aura is shown while the shot is charged to the first level
 * and the level two aura from the second level on, exactly like the
 * ChargingAnimation of the original game, which plays "lvl1" and then
 * "lvl2".  The picture restarts when the level changes. */
void updateChargeAura(float dt)
{
	int level = weaponsChargeLevel();
	int wanted = -1;

	if (level == 3)
		wanted = s_chargeAura3;
	else if (level == 2)
		wanted = s_chargeAura2;
	else if (level == 1)
		wanted = s_chargeAura1;

	if (wanted != s_chargeAuraAnim)
	{
		s_chargeAuraAnim = wanted;
		s_chargeAuraFrame = 0;
		s_chargeAuraTimer = 0.0f;
	}

	if (s_chargeAuraAnim >= 0)
		vfxAdvance(s_chargeAuraAnim, &s_chargeAuraFrame, &s_chargeAuraTimer, dt);
}

/* Draw the aura that surrounds X while his shot is charged.
 *
 * The original game hangs the aura on the sprite of X at (-1, 10), which
 * puts its middle one pixel beside the middle of X and 16 pixels above his
 * feet.  It is drawn in front of X, the node of the original carries a
 * z_index above the one of the sprite of X. */

void drawChargeAura(const Player* player, const char* animName)
{
	float y;

	if (s_chargeAuraAnim < 0)
		return;

	y = player->y - 16.0f;
	if (showsAirPicture(animName))
		y -= 2.0f;

	drawEffect(s_chargeAuraAnim, s_chargeAuraFrame, 0, player->x - 1.0f, y,
	           1.0f);
}

/* ------------------------------------------------------------------ */
/* Animation                                                          */
/* ------------------------------------------------------------------ */

/* Look up an animation by name, -1 when there is no such animation. */
int findAnimation(const char* name)
{
	int i;
	for (i = 0; i < X_ANIM_COUNT; ++i)
	{
		if (strcmp(x_anims[i].name, name) == 0)
			return i;
	}
	return -1;
}

/* The animation that is used when there is no other one. */
int idleAnimation = 0;

/* Look up an animation by name and fall back on the idle animation, so a
 * missing animation never stops the game. */
int animIndexOf(const char* name)
{
	int index = findAnimation(name);
	if (index < 0)
		index = idleAnimation;
	return index;
}

/* Write the name of the group an animation belongs to into ``out``.
 *
 * The original game keeps the frame of an animation when X starts or stops
 * shooting in the middle of it (last_anim_frame in player_sprite.gd): the
 * picture of the state and the picture of the state while shooting belong to
 * the same group, and so do the two pictures of the start of the dash, which
 * are called startDashing and startDashWhileShooting.  Everything else starts
 * again at its first frame. */
static void animGroup(const char* name, char* out, size_t size)
{
	static const char suffix[] = "WhileShooting";
	size_t length = strlen(name);
	size_t suffixLength = sizeof(suffix) - 1;

	if (length > suffixLength &&
	    strcmp(name + length - suffixLength, suffix) == 0)
		length -= suffixLength;

	if (length >= size)
		length = size - 1;
	memcpy(out, name, length);
	out[length] = '\0';

	if (strcmp(out, "startDash") == 0)
	{
		/* the two pictures of the start of the dash share their frames */
		strncpy(out, "startDashing", size - 1);
		out[size - 1] = '\0';
	}
}

/* Do the two animations belong to the same group, so that the frame of the
 * one may go on in the other? */
static int sameAnimGroup(const char* from, const char* to)
{
	char groupFrom[40];
	char groupTo[40];

	animGroup(from, groupFrom, sizeof(groupFrom));
	animGroup(to, groupTo, sizeof(groupTo));
	return strcmp(groupFrom, groupTo) == 0;
}

void advanceAnimation(int wanted, float elapsed, int& animIndex,
                             int& frameIndex, float& frameTimer)
{
	frameTimer += elapsed;
	/* Keep the animation frame when only the shooting pose changes. */
	if (wanted != animIndex)
	{
		int keep = sameAnimGroup(x_anims[animIndex].name, x_anims[wanted].name);
		animIndex = wanted;
		if (keep)
		{
			int last = (int)x_anims[animIndex].frameCount - 1;
			if (frameIndex > last)
				frameIndex = last;
		}
		else
		{
			frameIndex = 0;
			frameTimer = 0.0f;
		}
	}

	const XAnim& anim = x_anims[animIndex];
	for (;;)
	{
		const XFrame& frame = x_frames[anim.frameStart + frameIndex];
		float duration = (float)frame.durationMs;
		if (frameTimer < duration)
			break;
		frameTimer -= duration;

		if (frameIndex + 1 < anim.frameCount)
			++frameIndex;
		else if (anim.loop)
			frameIndex = 0;
		else
		{
			frameTimer = 0.0f;
			break;
		}
	}
}

bool spritesLoad()
{
	if (!loadSheet())
		return false;
	if (!loadFxSheet())
		return false;
	s_swampFxLoaded = texLoad("romfs:/swamp_weapon_fx.t3x", s_swampFxTexture, TextureMemory::Ram);
	if (!s_swampFxLoaded)
		return false;
	s_snowFxLoaded = texLoad("romfs:/snow_weapon_fx.t3x", s_snowFxTexture, TextureMemory::Ram);
	if (!s_snowFxLoaded)
		return false;
	s_desertFxLoaded = texLoad("romfs:/desert_weapon_fx.t3x", s_desertFxTexture, TextureMemory::Ram);
	if (!s_desertFxLoaded)
		return false;
	s_trainFxLoaded = texLoad("romfs:/train_weapon_fx.t3x", s_trainFxTexture, TextureMemory::Ram);
	if (!s_trainFxLoaded)
		return false;
	s_airFxLoaded = texLoad("romfs:/air_weapon_fx.t3x", s_airFxTexture, TextureMemory::Ram);
	if (!s_airFxLoaded)
		return false;
	s_waterFxLoaded = texLoad("romfs:/water_weapon_fx.t3x", s_waterFxTexture, TextureMemory::Ram);
	if (!s_waterFxLoaded)
		return false;
	s_spaceFxLoaded = texLoad("romfs:/space_weapon_fx.t3x", s_spaceFxTexture, TextureMemory::Ram);
	if (!s_spaceFxLoaded)
		return false;
	s_lightTexture = s_fxTexture;
	C3D_TexSetFilter(&s_lightTexture, GPU_LINEAR, GPU_LINEAR);
	radialLight = fxFrameImage(FX_LIGHT_RADIAL_FRAME);
	radialLight.tex = &s_lightTexture;
	streetlightBeam = fxFrameImage(FX_STREETLIGHT_BEAM_FRAME);
	streetlightBeam.tex = &s_lightTexture;
	spotlight = fxFrameImage(FX_SPOTLIGHT_FRAME);
	spotlight.tex = &s_lightTexture;
	return true;
}

void spritesFree()
{
	if (s_spaceFxLoaded)
		C3D_TexDelete(&s_spaceFxTexture);
	s_spaceFxLoaded = false;
	if (s_waterFxLoaded)
		C3D_TexDelete(&s_waterFxTexture);
	s_waterFxLoaded = false;
	if (s_airFxLoaded)
		C3D_TexDelete(&s_airFxTexture);
	s_airFxLoaded = false;
	if (s_trainFxLoaded)
		C3D_TexDelete(&s_trainFxTexture);
	s_trainFxLoaded = false;
	if (s_desertFxLoaded)
		C3D_TexDelete(&s_desertFxTexture);
	s_desertFxLoaded = false;
	if (s_snowFxLoaded)
		C3D_TexDelete(&s_snowFxTexture);
	s_snowFxLoaded = false;
	if (s_swampFxLoaded)
		C3D_TexDelete(&s_swampFxTexture);
	s_swampFxLoaded = false;
	Tex3DS_TextureFree(s_fx);
	Tex3DS_TextureFree(s_sheet);
	C3D_TexDelete(&s_fxTexture);
	C3D_TexDelete(&s_sheetTexture);
}

/* The pictures of the aura of the charge and the idle animation are looked up once. */
void initAnimations()
{
	s_chargeAura1 = vfxFindAnim("chargeAura1");
	s_chargeAura2 = vfxFindAnim("chargeAura2");
	s_chargeAura3 = vfxFindAnim("chargeAura3");
	idleAnimation = findAnimation("idle");
	if (idleAnimation < 0)
		idleAnimation = 0;
}

} // namespace gameview
