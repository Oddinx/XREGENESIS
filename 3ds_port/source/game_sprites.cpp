/* X, the shots, the effects, the charge aura, the HUD health bar, and the animation
 * bookkeeping of X.  Owns the X and FX sprite sheets. */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <algorithm>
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
#include "boss_velguarder.h"
#include "boss_water.h"
#include "boss_space.h"
#include "boss_sigma1.h"
#include "boss_sigma2.h"
#include "boss_sigma.h"
#include "boss_vile.h"
#include "camera.h"
#include "dialog.h"
#include "desert_cone_data.h"
#include "desert_burst_data.h"
#include "enemies.h"
#include "fire_entities.h"
#include "fire_progression.h"
#include "game_state.h"
#include "game_view.h"
#include "gameplay_anims.h"
#include "intro_progression.h"
#include "lighting.h"
#include "menu.h"
#include "pause_menu.h"
#include "pickups.h"
#include "player.h"
#include "player_afterimage.h"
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
#include "sigma2_enemies.h"
#include "sigma2_gimmicks.h"
#include "sigma3_enemies.h"
#include "sigma3_gimmicks.h"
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
#include "zero_fx.h"
#include "player_zero_sprites.h"
#include "x_armor_data.h"
#include "x_weapon_palette.h"

using namespace gameflow;

namespace gameview {

/* The texture of the sprite sheet. */
static C3D_Tex s_sheetTexture;
static C3D_Tex s_armorTexture;
static C3D_Tex s_weaponBody, s_weaponArmor;
static WeaponId s_paletteWeapon = WEAPON_BUSTER;
static bool s_paletteWater;
static bool s_paletteIntro;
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
static C3D_Tex s_hadoukenFxTexture;
static bool s_hadoukenFxLoaded;
static C3D_Tex s_underwaterFireFxTexture;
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
static int s_deathOrb = -1;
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

static_assert(sizeof(xWeaponColors) / sizeof(*xWeaponColors) == WEAPON_COUNT - 1,
              "Weapon palettes follow WeaponId after Buster");
static_assert(sizeof(xShadowTints) / sizeof(*xShadowTints) == WEAPON_COUNT,
              "Shadow tints follow WeaponId");

template<unsigned N>
static void applyPalette(C3D_Tex& texture, const XPaletteRun (&runs)[N], const u16* colors)
{
	auto* texels = static_cast<u16*>(texture.data);
	for (const auto& run : runs)
		for (unsigned i = 0; i < run.count; ++i)
			texels[run.offset + i] = colors[run.color];
	C3D_TexFlush(&texture);
}

static u16 introDisplayTexel(u16 texel)
{
	const unsigned r = texel >> 11, g = (texel >> 6) & 31, b = (texel >> 1) & 31;
	const unsigned y = (54 * r + 183 * g + 19 * b + 128) >> 8;
	const unsigned gain = introXDisplayGains[y];
	return u16(((r * gain + 128) >> 8) << 11 | ((g * gain + 128) >> 8) << 6 |
	           ((b * gain + 128) >> 8) << 1 | (texel & 1));
}

void copyIntroPlayerPalette(C3D_Tex& target, const C3D_Tex& source)
{
	const auto* in = static_cast<const u16*>(source.data);
	auto* out = static_cast<u16*>(target.data);
	std::transform(in, in + source.size / sizeof(u16), out, introDisplayTexel);
	C3D_TexFlush(&target);
}

static void copyPlayerPalette(C3D_Tex& target, const C3D_Tex& source, bool intro)
{
	if (intro)
		copyIntroPlayerPalette(target, source);
	else
	{
		memcpy(target.data, source.data, source.size);
		C3D_TexFlush(&target);
	}
}

// Called after FrameBegin synchronizes the previous frame.
static C3D_Tex* selectWeaponPalette(C2D_Image& body, WeaponId weapon, bool waterPalette, bool introPalette)
{
	const bool ammo = gameStateWeaponUsesAmmo(weapon);
	if (!ammo && !introPalette)
		return &s_armorTexture;
	if (!ammo)
		weapon = WEAPON_BUSTER;

	const bool weaponChanged = s_paletteWeapon != weapon;
	const bool restore = weaponChanged && !ammo;
	const bool armorChanged = s_paletteIntro != introPalette;
	const bool bodyChanged = armorChanged || s_paletteWater != waterPalette;
	if (bodyChanged || restore)
		copyPlayerPalette(s_weaponBody, *body.tex, introPalette);
	if (armorChanged || restore)
		copyPlayerPalette(s_weaponArmor, s_armorTexture, introPalette);
	if (ammo && (weaponChanged || bodyChanged))
	{
		const u16* colors = xWeaponColors[weapon - 1];
		u16 introColors[sizeof(xWeaponColors[0]) / sizeof(xWeaponColors[0][0])];
		if (introPalette)
		{
			std::transform(colors, colors + sizeof(introColors) / sizeof(introColors[0]), introColors,
			               introDisplayTexel);
			colors = introColors;
		}
		applyPalette(s_weaponBody, xBodyPaletteRuns, colors + (waterPalette ? 7 : 0));
		if (weaponChanged || armorChanged)
			applyPalette(s_weaponArmor, xArmorPaletteRuns, colors);
	}
	s_paletteWater = waterPalette;
	s_paletteIntro = introPalette;
	s_paletteWeapon = weapon;
	body.tex = &s_weaponBody;
	return &s_weaponArmor;
}

void prepareIntroPlayerPalette()
{
	// Fill the existing palette work textures before the first Intro frame.
	C3D_FrameSync();
	C2D_Image body = { &s_sheetTexture, nullptr };
	selectWeaponPalette(body, WEAPON_BUSTER, false, true);
}

static void drawPlayerPart(C2D_Image image, const C2D_DrawParams& params, const C2D_ImageTint* tint,
                           const Player* litPlayer, bool idle)
{
	if (litPlayer)
		waterstage::drawLitPlayerPart(image, params, *litPlayer, idle);
	else
		C2D_DrawImage(image, &params, tint);
}

static void drawArmorOverlay(const XArmorCel& cel, C3D_Tex* texture, bool waterPalette, int clip,
                             const C2D_DrawParams& base, const C2D_ImageTint* tint,
                             const Player* litPlayer, bool idle)
{
	const auto& rect = xArmorRects[waterPalette ? cel.waterRect : cel.rect];
	const float dy = cel.dy2 * 0.5f;
	const int cut = clip > 0 ? (int)fmaxf(0.0f, ceilf(clip - dy)) : 0;
	if (cut >= rect.h)
		return;

	const Tex3DS_SubTexture sub = {
		rect.w, (u16)(rect.h - cut),
		float(rect.x) / X_ARMOR_ATLAS_SIZE, 1.0f - float(rect.y + cut) / X_ARMOR_ATLAS_SIZE,
		float(rect.x + rect.w) / X_ARMOR_ATLAS_SIZE, 1.0f - float(rect.y + rect.h) / X_ARMOR_ATLAS_SIZE
	};
	const float facing = base.pos.w < 0.0f ? -1.0f : 1.0f;
	const float centerX = rect.w * 0.5f, centerY = sub.height * 0.5f;
	C2D_DrawParams params = base;
	params.pos.x = base.pos.x + facing * (cel.dx2 * 0.5f - base.center.x + centerX);
	params.pos.y = base.pos.y - base.center.y - clip + dy + cut + centerY;
	params.pos.w = rect.w * facing;
	params.pos.h = sub.height;
	params.center = { centerX, centerY };
	drawPlayerPart({ texture, &sub }, params, tint, litPlayer, idle);
}

static void drawPlayerArmor(int index, uint32_t upgrades, C3D_Tex* texture, bool waterPalette, int clip,
                            const C2D_DrawParams& params, const C2D_ImageTint* tint,
                            const Player* litPlayer, bool idle)
{
	for (unsigned i = 0; i < sizeof(xArmorLayers) / sizeof(*xArmorLayers); ++i)
	{
		const auto& cel = xArmorCels[index][i];
		if ((upgrades & xArmorLayers[i].upgrade) && cel.rect)
			drawArmorOverlay(cel, texture, waterPalette, clip, params, tint, litPlayer, idle);
	}
}

void drawXArmorAt(int animIndex, int frameIndex, float x, float y, float depth, const C2D_ImageTint* tint)
{
	const int index = x_anims[animIndex].frameStart + frameIndex;
	const float w = x_frames[index].w, h = x_frames[index].h;
	const C2D_DrawParams params = { { x, y, w, h }, { 0.0f, 0.0f }, depth, 0.0f };
	drawPlayerArmor(index, gameState.upgradesUnlocked, &s_armorTexture, false, 0, params, tint, nullptr, false);
}

static C2D_DrawParams playerDrawParams(const XFrame& frame, float x, float y, int facing, int clip)
{
	const float w = frame.w, h = frame.h - clip;
	// Match the centered Godot frame pivot for X and its armor layers.
	return { { VIEW_X + roundf(x) - camPixelX,
	           VIEW_Y + roundf(y) + frame.offsetY - camPixelY - h * 0.5f, w * facing, h },
	         { w * 0.5f, h * 0.5f }, 0.0f, 0.0f };
}

void drawPlayerAfterimages()
{
	const auto& afterimages = playerAfterimages();
	if (!afterimages[0].alpha)
		return;
	C2D_SetTintMode(C2D_TintSolid);
	for (const auto& ghost : afterimages)
	{
		const int index = x_anims[ghost.animation].frameStart + ghost.frame;
		const auto params = playerDrawParams(x_frames[index], ghost.x, ghost.y, ghost.facing, 0);
		C2D_Image body = frameImage(index);
		body.tex = &s_sheetTexture;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, xShadowTints[ghost.weapon] | (u32(ghost.alpha) << 24), 1.0f);
		C2D_DrawImage(body, &params, &tint);
		drawPlayerArmor(index, ghost.upgrades, &s_armorTexture, false, 0, params, &tint, nullptr, false);
	}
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
	C2D_Image image = frameImage(index);
	const bool waterPalette = image.tex != &s_sheetTexture;
	const bool introPalette = lightTint && stageManagerCurrent() == STAGE_INTRO;
	C3D_Tex* armorTexture = selectWeaponPalette(image, gameState.currentWeapon, waterPalette, introPalette);
	Tex3DS_SubTexture clipped;
	if (clip > 0)
	{
		clipped = *image.subtex;
		clipped.height -= clip;
		clipped.top -= (float)clip / X_ATLAS_HEIGHT;
		image.subtex = &clipped;
	}

	const auto params = playerDrawParams(*frame, player->x, player->y, player->facing, clip);

	C2D_ImageTint tint;
	const C2D_ImageTint* tintPtr = NULL;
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
	drawPlayerPart(image, params, tintPtr, litPlayer, idle);
	drawPlayerArmor(index, gameState.upgradesUnlocked, armorTexture, waterPalette, clip, params, tintPtr, litPlayer, idle);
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
		{ FX_UNDERWATER_FIRE_FIRST_FRAME, FX_UNDERWATER_FIRE_ATLAS_SIZE, FX_UNDERWATER_FIRE_ATLAS_SIZE, &s_underwaterFireFxTexture },
		{ FX_HADOUKEN_FIRST_FRAME, FX_HADOUKEN_ATLAS_WIDTH, FX_HADOUKEN_ATLAS_HEIGHT, &s_hadoukenFxTexture },
		{ FX_SPACE_FIRST_FRAME, FX_SPACE_ATLAS_WIDTH, FX_SPACE_ATLAS_HEIGHT, &s_spaceFxTexture },
		{ FX_WATER_FIRST_FRAME, FX_WATER_ATLAS_WIDTH, FX_WATER_ATLAS_HEIGHT, &s_waterFxTexture },
		{ FX_AIR_FIRST_FRAME, FX_AIR_ATLAS_SIZE, FX_AIR_ATLAS_SIZE, &s_airFxTexture },
		{ FX_TRAIN_FIRST_FRAME, FX_TRAIN_ATLAS_SIZE, FX_TRAIN_ATLAS_SIZE, &s_trainFxTexture },
		{ FX_DESERT_FIRST_FRAME, FX_DESERT_ATLAS_WIDTH, FX_DESERT_ATLAS_HEIGHT, &s_desertFxTexture },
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
                       float py, float alpha, float angle = 0.0f)
{
	if (zeroFx::owns(animIndex))
	{
		zeroFx::draw(animIndex, frameIndex, VIEW_X + px - camPixelX, VIEW_Y + py - camPixelY,
		             flip != 0, alpha, angle);
		return;
	}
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
	w = (float)frame->w;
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

void drawPlayerDeath(const Player& player)
{
	// player_dying.tscn: eight paths per wave, rotating at two radians per second.
	static constexpr float paths[][2] = {
		{ 375, -4 }, { 0, -375 }, { -375, 0 }, { 0, 375 },
		{ 278, -305 }, { 258, 242 }, { -285, 245 }, { -294, -294 },
	};
	const float x = player.x + 25.0f - PLAYER_GODOT_X_OFFSET;
	const float y = player.y - 25.0f;
	const int burstTicks = PLAYER_DEATH_TICKS - PLAYER_DEATH_POSE_TICKS - player.deathTimer;
	for (int wave = 0; wave < 4; ++wave)
	{
		const int ticks = burstTicks - 12 * wave;
		if (ticks < 0 || ticks >= 118)
			continue;
		const float time = ticks * STEP_TIME;
		const float alpha = 1.0f - ticks / 118.0f;
		const float cosSpin = cosf(2.0f * time), sinSpin = sinf(2.0f * time);
		const int frame = ticks < 12 ? ticks / 4 : 4;
		for (const auto& path : paths)
		{
			const float dx = (path[0] * cosSpin - path[1] * sinSpin) * time * 0.5f;
			const float dy = (path[0] * sinSpin + path[1] * cosSpin) * time * 0.5f;
			const float screenX = VIEW_X + x + dx - camPixelX;
			const float screenY = VIEW_Y + y + dy - camPixelY;
			if (screenX < VIEW_X - 20 || screenX > VIEW_X + VIEW_WIDTH + 20 ||
			    screenY < VIEW_Y - 20 || screenY > VIEW_Y + VIEW_HEIGHT + 20)
				continue;
			if (ticks >= 4)
			{
				const u32 trail = C2D_Color32(142, 211, 243, (u8)(130.0f * alpha));
				C2D_DrawRectSolid(screenX - dx / ticks * 2, screenY - dy / ticks * 2,
				                  0.0f, 2.0f, 2.0f, trail);
			}
			drawEffect(s_deathOrb, frame, 0, x + dx, y + dy, alpha, (2.0f - 3.14159265f) * time);
		}
	}
}

static void drawSandFlash(const DesertConeFlashFrame& step, float x, float y, float angle)
{
	const float c = cosf(angle), s = sinf(angle);
	const C2D_Image image = fxFrameImage(step.image);
	const float w = image.subtex->width, h = image.subtex->height;
	const C2D_DrawParams params = {
		{ roundf(x + c * step.cx - s * step.cy), roundf(y + s * step.cx + c * step.cy), w, h },
		{ w * 0.5f, h * 0.5f }, 0.0f, angle
	};
	C2D_DrawImage(image, &params, nullptr);
}

void drawSandSpreaderFlashes()
{
	// The four flash sprites have z_index 10 in Godot, above terrain and grains.
	constexpr int coneFrames = sizeof(desertConeFlashFrames) / sizeof(*desertConeFlashFrames);
	constexpr int burstFrames = sizeof(desertBurstFrames) / sizeof(*desertBurstFrames);
	bool drawing = false;
	for (int i = 0; i < MAX_PLAYER_SHOTS; ++i)
	{
		const PlayerShot* shot = weaponsShotAt(i);
		if (!shot || shot->weapon != WEAPON_DESERT)
			continue;
		const bool charged = shot->kind == SHOT_DESERT_CHARGED;
		if (charged ? !shot->hit : !shot->flying)
			continue;
		// Both animations start with a transparent frame.
		const int frame = (int)(shot->landTimer * (charged ? DESERT_BURST_FLASH_FPS : DESERT_FLASH_FPS)) - 1;
		if (frame < 0 || frame >= (charged ? burstFrames : coneFrames))
			continue;
		if (!drawing)
		{
			C2D_Flush();
			C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
			C3D_BlendingColor(C2D_Color32(224, 224, 224, 255));
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_CONSTANT_COLOR, GPU_ONE_MINUS_SRC_COLOR,
			               GPU_ZERO, GPU_ONE);
			drawing = true;
		}
		const float x = VIEW_X + shot->x - camPixelX;
		const float y = VIEW_Y + shot->y - camPixelY;
		if (charged)
		{
			for (const auto& placement : desertBurstFlashes)
				drawSandFlash(desertBurstFrames[frame], x + placement.x, y + placement.y, placement.angle);
		}
		else
			drawSandFlash(desertConeFlashFrames[frame], x + DESERT_FLASH_X, y + DESERT_FLASH_Y,
			              shot->direction < 0 ? DESERT_FLASH_LEFT : DESERT_FLASH_RIGHT);
	}
	if (!drawing)
		return;
	C2D_Flush();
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

static void drawDesertBurstGrains(const PlayerShot& shot, float x, float y, int& budget)
{
	constexpr int layers = sizeof(desertBurstEmitters) / sizeof(*desertBurstEmitters);
	constexpr int headings = sizeof(desertBurstHeadings) / sizeof(*desertBurstHeadings);
	C2D_SetTintMode(C2D_TintMult);
	for (int layer = 0; layer < layers && budget > 0; ++layer)
	{
		const auto& emitter = desertBurstEmitters[layer];
		const float time = shot.landTimer * emitter.speedScale;
		if (time >= (1.0f + emitter.emissionSpan) * emitter.lifetime)
			continue;
		const auto image = fxFrameImage(gameState.lightsEnabled ? emitter.litImage : emitter.image);
		const u32 seed = (u32)shot.bornFrame * 73856093u + layer;
		for (int i = 0; i < emitter.count && budget > 0; ++i)
		{
			const float slotTime = i * (emitter.lifetime / emitter.count);
			const float age = time - slotTime * emitter.emissionSpan;
			if (age <= 0.0f || age >= emitter.lifetime)
				continue;
			VfxStreamParticle grain;
			// Read the first emission's stable offsets. Godot compresses the birth times
			// according to explosiveness, with the fine grains all born together.
			if (!vfxSampleStream({ slotTime + age, slotTime + 0.00001f },
			                     emitter.lifetime, emitter.count, i, seed, grain))
				continue;
			const u8* rgba = desertBurstRamps[layer][(int)(age * (63.0f / emitter.lifetime) + 0.5f)];
			if (!rgba[3])
				continue;
			// The simultaneous emission forms a ring. Spread the samples around its
			// circumference and jitter each angle without leaving large empty arcs.
			const int heading = emitter.emissionSpan == 0.0f
			                    ? (i * headings / emitter.count + int(seed % headings) + int(2 * grain.offsetX) + headings) % headings
			                    : int((grain.offsetX + 1.0f) * (headings * 0.5f));
			const auto& direction = desertBurstHeadings[heading];
			const float variation = (grain.offsetY + 1.0f) * 0.5f;
			const float distance = age * (emitter.minSpeed + (emitter.maxSpeed - emitter.minSpeed) * variation);
			const float scale = emitter.minScale + (emitter.maxScale - emitter.minScale) * variation;
			const float left = roundf(x + direction.x * distance - image.subtex->width * scale * 0.5f);
			const float top = roundf(y + direction.y * distance - image.subtex->height * scale * 0.5f);
			if (left >= VIEW_RIGHT || left + image.subtex->width * scale <= VIEW_X ||
			    top >= VIEW_BOTTOM || top + image.subtex->height * scale <= VIEW_Y)
				continue;
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, C2D_Color32(rgba[0], rgba[1], rgba[2], rgba[3]), 1.0f);
			C2D_DrawImageAt(image, left, top, 0.0f, &tint, scale, scale);
			--budget;
		}
	}
	C2D_SetTintMode(C2D_TintSolid);
}

static void drawDesertCharged(const PlayerShot& shot, float angle, int& grainBudget)
{
	const float x = VIEW_X + shot.x - camPixelX, y = VIEW_Y + shot.y - camPixelY;
	// shotHit has two visible cels before its transparent hold.
	if (!shot.hit || shot.landTimer < 2.0f / 17.0f)
		drawEffect(shot.anim, shot.frame, shot.flip, shot.x, shot.y + shot.drawOffsetY, 1.0f, angle);
	if (shot.hit)
		drawDesertBurstGrains(shot, x, y - 5.0f, grainBudget);
}

static void drawClippedShotImage(C2D_Image image, float cx, float cy, bool flip, float width)
{
	const Tex3DS_SubTexture& source = *image.subtex;
	const float height = source.height;
	if (width <= 0.0f || height <= 0.0f)
		return;
	const float left = cx - width * 0.5f, top = cy - height * 0.5f;
	const float x0 = fmaxf(left, VIEW_X), x1 = fminf(left + width, VIEW_RIGHT);
	const float y0 = fmaxf(top, VIEW_Y), y1 = fminf(top + height, VIEW_BOTTOM);
	if (x0 >= x1 || y0 >= y1)
		return;

	Tex3DS_SubTexture clipped = source;
	if (source.width == 1)
	{
		// The long core is a single atlas column. Sample its center across the beam.
		clipped.left = clipped.right = (source.left + source.right) * 0.5f;
	}
	else
	{
		const float firstU = flip ? source.right : source.left;
		const float lastU = flip ? source.left : source.right;
		clipped.left = firstU + (lastU - firstU) * ((x0 - left) / width);
		clipped.right = firstU + (lastU - firstU) * ((x1 - left) / width);
	}
	clipped.top = source.top + (source.bottom - source.top) * ((y0 - top) / height);
	clipped.bottom = source.top + (source.bottom - source.top) * ((y1 - top) / height);
	const C2D_DrawParams params = { { x0, y0, x1 - x0, y1 - y0 }, { 0.0f, 0.0f }, 0.0f, 0.0f };
	C2D_DrawImage({ image.tex, &clipped }, &params, nullptr);
}

static void drawBeamCel(int animation, int frame, float x, float y, bool flip, float width = 0.0f)
{
	if (animation < 0 || animation >= FX_ANIM_COUNT)
		return;
	const FxAnim& clip = fx_anims[animation];
	if (frame < 0 || frame >= clip.frameCount)
		return;
	const C2D_Image image = fxFrameImage(clip.frameStart + frame);
	drawClippedShotImage(image, x, y, flip, width > 0.0f ? width : image.subtex->width);
}

static void drawChargeBeam(const PlayerShot& shot)
{
	const float x = VIEW_X + shot.x - camPixelX;
	const float y = VIEW_Y + shot.y - camPixelY;
	const float rootX = x + 3.0f; // AnimatedSprite2D is at (-3, -20).
	const bool left = shot.direction < 0;
	if (shot.flying)
	{
		if (!shot.hit)
		{
			const float barX = rootX + (left ? -617.0f : -13.0f);
			const float x0 = fmaxf(barX, VIEW_X), x1 = fminf(barX + 626.0f, VIEW_RIGHT);
			const float y0 = fmaxf(y - 10.0f, VIEW_Y), y1 = fminf(y + 10.0f, VIEW_BOTTOM);
			if (x0 < x1 && y0 < y1)
				drawRect(x0, y0, x1 - x0, y1 - y0, C2D_Color32(255, 255, 255, 201));
			const C2D_Image tail = fxFrameImage(FX_CHARGE_BEAM_TAIL_FRAME);
			drawClippedShotImage(tail, rootX + (left ? -661.0f : 633.0f), y, left, tail.subtex->width);
		}
		if (shot.flyAnim == shot.fallAnim)
		{
			drawBeamCel(shot.flyAnim, shot.iteration, rootX + shot.direction * 141.0f, y + 1.0f, left);
		}
		else if (!shot.spawnedNext)
		{
			// BlastBeam stretches a one-pixel source strip from its left edge.
			constexpr float width = 633.0f;
			const float beamX = rootX + (left ? -626.0f : -9.0f) + width * 0.5f;
			drawBeamCel(shot.flyAnim, shot.iteration, beamX, y, left, width);
		}
	}
	drawBeamCel(shot.anim, shot.frame, x, y, left);
}

/* Draw the shots of the buster and of the special weapons. */
void drawShots(void)
{
	int desertGrainBudget = 300;
	int i;

	for (i = 0; i < MAX_PLAYER_SHOTS; ++i)
	{
		const PlayerShot* shot = weaponsShotAt(i);
		if (!shot)
			continue;
		if (shot->kind == SHOT_CHARGE_BEAM)
		{
			drawChargeBeam(*shot);
			continue;
		}
		if (!shot->zeroBuster &&
		    (shot->kind == SHOT_CHARGE1 || shot->kind == SHOT_CHARGE2))
		{
			const float x = VIEW_X + shot->x - camPixelX;
			const float y = VIEW_Y + shot->y + shot->drawOffsetY - camPixelY;
			if (shot->deflected && shot->flying && shot->anim == shot->flyAnim)
			{
				const int first = shot->kind == SHOT_CHARGE1 ? FX_CHARGE1_REBOUND_FIRST_FRAME
				                                            : FX_CHARGE2_REBOUND_FIRST_FRAME;
				const C2D_Image image = fxFrameImage(first + shot->frame);
				drawClippedShotImage(image, x, y, shot->flip, image.subtex->width);
			}
			else
				drawBeamCel(shot->anim, shot->frame, x, y, shot->flip);
			continue;
		}
		float angle = shot->deflected ?
		              atan2f(shot->flip ? -shot->vy : shot->vy, fabsf(shot->vx)) : shot->angle;
		if (shot->kind == SHOT_DESERT && shot->flying)
		{
			drawDesertCone(*shot);
			continue;
		}
		if (shot->kind == SHOT_DESERT_CHARGED)
		{
			drawDesertCharged(*shot, angle, desertGrainBudget);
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
		int anim = shot->anim;
		if (anim == zeroFx::animation(zeroFx::Fx::ChargeFly) && gameState.lightsEnabled &&
		    (weaponsShotAgeTicks(*shot) & 1))
			anim = zeroFx::animation(zeroFx::Fx::ChargeBright);
		drawEffect(anim, shot->frame, shot->flip, shot->x, shot->y + shot->drawOffsetY,
		           1.0f - shot->fade, angle);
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
			case DEBRIS_SIGMA2_GIMMICKS: image = sigma2::gimmicks::debrisImage(chunk->rect); break;
			case DEBRIS_SIGMA3_GIMMICKS: image = sigma3::gimmicks::debrisImage(chunk->rect); break;
			case DEBRIS_SIGMA3_ENEMIES: image = sigma3::enemies::debrisImage(chunk->rect); break;
			case DEBRIS_VELGUARDER: image = sigma4::velguarder::debrisImage(chunk->rect); break;
			case DEBRIS_SIGMA4_SIGMA: image = sigma4::sigma::debrisImage(chunk->rect); break;
			case DEBRIS_SIGMA2_ENEMIES: image = sigma2::enemies::debrisImage(chunk->rect); break;
			case DEBRIS_SIGMA1_ENEMIES: image = sigma1::enemies::debrisImage(chunk->rect); break;
			case DEBRIS_SPACE_ENEMIES: image = space::enemies::debrisImage(chunk->rect); break;
			case DEBRIS_SPACE_BOSS: image = space::boss::image(chunk->rect); break;
			case DEBRIS_WATER_ENEMIES: image = water::enemies::debrisImage(chunk->rect); break;
			case DEBRIS_WATER_BOSS: image = water::boss::image(chunk->rect); break;
			case DEBRIS_AIR_ENEMIES: image = air::enemies::image(chunk->rect); break;
			case DEBRIS_AIR_BOSS: image = air::boss::image(chunk->rect); break;
			case DEBRIS_DESERT_BOSS: image = desert::boss::image(chunk->rect); break;
			case DEBRIS_SIGMA1_BOSS: image = sigma1::boss::image(chunk->rect); break;
			case DEBRIS_SIGMA2_BOSS: image = sigma2::boss::image(chunk->rect); break;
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

		// Keep the original opacity cycle, with staggered peaks so a burst never dims in unison.
		const int ageTicks = (int)roundf((DEBRIS_LIFETIME - chunk->life) * 60.0f);
		const float alpha = ageTicks >= 3 && (ageTicks + i) % 4 == 3 ? 0.9f : 0.3f;
		C2D_ImageTint tint;
		C2D_AlphaImageTint(&tint, alpha);
		const float depth = chunk->sheet == DEBRIS_VELGUARDER || chunk->sheet == DEBRIS_SIGMA4_SIGMA ? 0.105f : 0.0f;
		C2D_DrawImageAt(image, VIEW_X + x, VIEW_Y + y, depth, &tint);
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
	if (s_chargeAuraAnim < 0)
		return;

	const bool zero = gameStateIsZeroActive();
	// Both characters use these exact SpriteFrames. Zero's node sits 7 px
	// below PlayerSprite and moves 6 px up on the airborne clips.
	float y = player->y + (zero ? zeroSprites::spriteY() + 7.0f : -16.0f);
	if (showsAirPicture(animName))
		y -= zero ? 6.0f : 2.0f;

	drawEffect(s_chargeAuraAnim, s_chargeAuraFrame, 0, player->x - (zero ? 0.0f : 1.0f), y,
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

int animationLastFrame(int animIndex)
{
	return x_anims[animIndex].frameCount - 1;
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
	if (!loadSheet() || !texLoad("romfs:/x_armor.t3x", s_armorTexture, TextureMemory::Ram))
		return false;
	if (!C3D_TexInit(&s_weaponBody, X_ATLAS_WIDTH, X_ATLAS_HEIGHT, GPU_RGBA5551))
		return false;
	if (!C3D_TexInit(&s_weaponArmor, X_ARMOR_ATLAS_SIZE, X_ARMOR_ATLAS_SIZE, GPU_RGBA5551))
	{
		C3D_TexDelete(&s_weaponBody);
		s_weaponBody = {};
		return false;
	}
	C3D_TexSetFilter(&s_weaponBody, GPU_NEAREST, GPU_NEAREST);
	C3D_TexSetFilter(&s_weaponArmor, GPU_NEAREST, GPU_NEAREST);
	memcpy(s_weaponBody.data, s_sheetTexture.data, s_sheetTexture.size);
	memcpy(s_weaponArmor.data, s_armorTexture.data, s_armorTexture.size);
	s_paletteWeapon = WEAPON_BUSTER;
	s_paletteWater = false;
	s_paletteIntro = false;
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
	s_hadoukenFxLoaded = texLoad("romfs:/hadouken_fx.t3x", s_hadoukenFxTexture, TextureMemory::Ram);
	if (!s_hadoukenFxLoaded)
		return false;
	if (!texLoad("romfs:/underwater_fire_fx.t3x", s_underwaterFireFxTexture, TextureMemory::Ram))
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
	if (s_underwaterFireFxTexture.data)
		C3D_TexDelete(&s_underwaterFireFxTexture);
	s_underwaterFireFxTexture = {};
	if (s_hadoukenFxLoaded)
		C3D_TexDelete(&s_hadoukenFxTexture);
	s_hadoukenFxLoaded = false;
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
	if (s_weaponBody.data)
		C3D_TexDelete(&s_weaponBody);
	if (s_weaponArmor.data)
		C3D_TexDelete(&s_weaponArmor);
	s_weaponBody = {};
	s_weaponArmor = {};
	if (s_armorTexture.data)
		C3D_TexDelete(&s_armorTexture);
	s_armorTexture = {};
	C3D_TexDelete(&s_sheetTexture);
}

/* The pictures of the aura of the charge and the idle animation are looked up once. */
void initAnimations()
{
	s_chargeAura1 = vfxFindAnim("chargeAura1");
	s_chargeAura2 = vfxFindAnim("chargeAura2");
	s_chargeAura3 = vfxFindAnim("chargeAura3");
	s_deathOrb = vfxFindAnim("playerDeathOrb");
	idleAnimation = findAnimation("idle");
	if (idleAnimation < 0)
		idleAnimation = 0;
}

} // namespace gameview
