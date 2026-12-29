#include "player_zero_sprites.h"

#include <cassert>
#include <cmath>
#include <cstring>

#include "enemy_common.h"
#include "game_view.h"
#include "lighting.h"
#include "tex_loader.h"
#include "weapons_zero.h"

namespace zeroSprites {
namespace {

struct ZeroRect { int x, y, w, h; };
struct ZeroStep { int rect, ticks, x2, y2; };
struct ZeroShadow { int rect, x2, y2; };
struct ZeroClip { int start, count, loop; };
struct SaberLightCel { bool enabled; int x, y; };
#include "zero_data.h"

constexpr bool atlasDimension(int size)
{
	return size > 0 && size <= 1024 && (size & (size - 1)) == 0;
}

static_assert(atlasDimension(ZERO_ATLAS_WIDTH) && atlasDimension(ZERO_ATLAS_HEIGHT),
              "Zero atlas dimensions must be powers of two up to 1024");
static_assert(atlasDimension(ZERO_CHARGE_WIDTH) && atlasDimension(ZERO_CHARGE_HEIGHT),
              "Zero charging atlas dimensions must be powers of two up to 1024");
static_assert(sizeof(zeroChargeCels) / sizeof(*zeroChargeCels) == sizeof(zeroSteps) / sizeof(*zeroSteps),
              "Every Zero sprite step needs a palette entry");

C3D_Tex s_texture, s_chargeTexture;
C3D_Tex s_introTexture, s_introChargeTexture;
Tex3DS_SubTexture s_rects[sizeof(zeroRects) / sizeof(*zeroRects)];
Tex3DS_SubTexture s_chargeRects[sizeof(zeroChargeRects) / sizeof(*zeroChargeRects)];
SpriteAnim s_anim;
const char* s_pose;
struct ShadowOffset { float x, y; };
ShadowOffset s_near, s_far;

int findClip(const char* pose)
{
	for (unsigned i = 0; i < sizeof(zeroClipNames) / sizeof(*zeroClipNames); ++i)
		if (std::strcmp(pose, zeroClipNames[i]) == 0)
			return i;
	return 0; // idle, for poses specific to X's scripted sequences.
}

bool isFallClip(int clip)
{
	return clip == ZERO_FALL_CLIP || clip == ZERO_FALL_SHOOT_CLIP;
}

void followVelocity(ShadowOffset& offset, const Player& player, float divisor)
{
	offset.x += 0.3f * (std::round(-player.vx / divisor) - offset.x);
	offset.y += 0.3f * (std::round(-player.vy / divisor) - offset.y);
}

template<class Cel>
void drawCel(const Cel& cel, C2D_Image image, float x, float y, int facing, const C2D_ImageTint* tint)
{
	const auto& sub = *image.subtex;
	const float halfW = sub.width * 0.5f;
	const float halfH = sub.height * 0.5f;
	const C2D_DrawParams params = {
		{ std::round(x + facing * cel.x2 * 0.5f - halfW) + halfW,
		  std::round(y + cel.y2 * 0.5f - halfH) + halfH, facing * float(sub.width), float(sub.height) },
		{ halfW, halfH }, 0.0f, 0.0f,
	};
	C2D_DrawImage(image, &params, tint);
}

C2D_Image spriteImage(int rect, int chargeRect, bool intro = false)
{
	if (chargeRect >= 0)
		return { intro ? &s_introChargeTexture : &s_chargeTexture, &s_chargeRects[chargeRect] };
	return { intro ? &s_introTexture : &s_texture, &s_rects[rect] };
}

bool hasTrail(const Player& player)
{
	return player.hp > 0 && (player.dashing || player.dashJump) && !player.wallSliding;
}

template<unsigned N>
bool loadAtlas(const char* path, C3D_Tex& texture, const ZeroRect (&rects)[N],
               Tex3DS_SubTexture (&subs)[N], int width, int height)
{
	if (!texLoad(path, texture, TextureMemory::Ram))
		return false;
	const bool valid = texture.width == width && texture.height == height &&
	                   texture.fmt == GPU_RGBA5551 && texture.maxLevel == 0;
	assert(valid);
	if (!valid)
		return false;
	for (unsigned i = 0; i < N; ++i)
	{
		const ZeroRect& r = rects[i];
		assert(r.x >= 0 && r.y >= 0 && r.w > 0 && r.h > 0 &&
		       r.x + r.w < width && r.y + r.h < height);
		subs[i] = { u16(r.w), u16(r.h), float(r.x) / width, 1.0f - float(r.y) / height,
		            float(r.x + r.w) / width, 1.0f - float(r.y + r.h) / height };
	}
	return true;
}

bool prepareIntroTexture(C3D_Tex& target, const C3D_Tex& source)
{
	if (!C3D_TexInit(&target, source.width, source.height, GPU_RGBA5551))
		return false;
	C3D_TexSetFilter(&target, GPU_NEAREST, GPU_NEAREST);
	gameview::copyIntroPlayerPalette(target, source);
	return true;
}

} // namespace

bool load(bool introStage)
{
	if (loadAtlas("romfs:/zero_sheet.t3x", s_texture, zeroRects, s_rects, ZERO_ATLAS_WIDTH, ZERO_ATLAS_HEIGHT) &&
	    loadAtlas("romfs:/zero_charge.t3x", s_chargeTexture, zeroChargeRects, s_chargeRects,
	              ZERO_CHARGE_WIDTH, ZERO_CHARGE_HEIGHT) &&
	    (!introStage || (prepareIntroTexture(s_introTexture, s_texture) &&
	                     prepareIntroTexture(s_introChargeTexture, s_chargeTexture))))
		return true;
	unload();
	return false;
}

void unload()
{
	C3D_Tex* textures[] = { &s_texture, &s_chargeTexture, &s_introTexture, &s_introChargeTexture };
	for (C3D_Tex* texture : textures)
	{
		if (texture->data)
			C3D_TexDelete(texture);
		*texture = {};
	}
	s_anim = {};
	s_pose = nullptr;
	s_near = s_far = {};
}

int teleportInTicks()
{
	return ZERO_TELEPORT_IN_TICKS;
}

int teleportInLastFrame()
{
	static const int last = zeroClips[findClip("teleportIn")].count - 1;
	return last;
}

int teleportOutLastFrame()
{
	static const int last = zeroClips[findClip("teleportOut")].count - 1;
	return last;
}

int spriteY()
{
	return zeroSpriteY[s_anim.id];
}

int selfLightY()
{
	return spriteY() + ZERO_SELF_LIGHT_Y;
}

void startSaber(SpriteAnim& anim, const char* pose)
{
	anim = { findClip(pose), 0, 0, false };
}

bool advanceSaber(SpriteAnim& anim)
{
	constexpr int step = (1000 * ZERO_TICKS_PER_MS + 30) / 60;
	return animAdvance(anim, zeroClips, zeroSteps, step);
}

int update(const Player& player, const char* pose, float milliseconds, bool reset)
{
	const int attackFrame = weaponsZero::saberFrame(pose);
	if (attackFrame >= 0)
	{
		if (!s_pose || std::strcmp(pose, s_pose) != 0)
			startSaber(s_anim, pose);
		s_anim.frame = attackFrame;
		s_pose = pose;
	}
	else if (reset || !s_pose || std::strcmp(pose, s_pose) != 0)
	{
		const int clip = findClip(pose);
		if (reset)
			s_anim = { clip, 0, 0, false };
		else if (isFallClip(s_anim.id) && isFallClip(clip))
			s_anim.id = clip;
		else
			animPlay(s_anim, clip);
		s_pose = pose;
	}
	else if (animAdvance(s_anim, zeroClips, zeroSteps, int(std::round(milliseconds * ZERO_TICKS_PER_MS)),
	                     isFallClip(s_anim.id) ? ZERO_FALL_LOOP_START : 0))
		s_anim.ticks = 0;

	if (hasTrail(player) && !reset)
	{
		followVelocity(s_near, player, 35.0f);
		followVelocity(s_far, player, 15.0f);
	}
	else
		s_near = s_far = {};
	return s_anim.frame;
}

void draw(const Player& player, u32 lightTint, bool scaledLight)
{
	if (!s_texture.data)
		return;
	const int step = zeroClips[s_anim.id].start + s_anim.frame;
	const bool intro = lightTint && s_introTexture.data;
	const int chargeRect = weaponsZero::chargePaletteActive() ? zeroChargeCels[step] : -1;
	const float x = VIEW_X + player.x - gameview::camPixelX;
	const float y = VIEW_Y + player.y - gameview::camPixelY;
	const bool trail = hasTrail(player) && zeroShadows[step].rect >= 0;
	if (trail)
	{
		const C2D_Image image = spriteImage(zeroShadows[step].rect, -1, intro);
		const u32 rgb = intro ? lightTint & 0x00FFFFFF : 0x00FFFFFF;
		C2D_SetTintMode(C2D_TintMult);
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, rgb | (25u << 24), 1.0f);
		drawCel(zeroShadows[step], image, x + s_near.x, y + s_near.y, player.facing, &tint);
		C2D_PlainImageTint(&tint, rgb | (38u << 24), 1.0f);
		drawCel(zeroShadows[step], image, x + s_far.x, y + s_far.y, player.facing, &tint);
	}
	if (scaledLight)
		lighting::beginWaterScaledTint();
	C2D_ImageTint tint;
	if (lightTint)
	{
		C2D_SetTintMode(C2D_TintMult);
		C2D_PlainImageTint(&tint, lightTint, 1.0f);
	}
	drawCel(zeroSteps[step], spriteImage(zeroSteps[step].rect, chargeRect, intro), x, y,
	        player.facing, lightTint ? &tint : nullptr);
	if (scaledLight)
		lighting::endWaterScaledTint();
	if (trail || lightTint)
		C2D_SetTintMode(C2D_TintSolid);
}

bool saberLightPosition(const Player& player, float& x, float& y)
{
	const auto& light = zeroSaberLight[zeroClips[s_anim.id].start + s_anim.frame];
	if (!light.enabled)
		return false;
	x = std::round(player.x) + player.facing * light.x;
	y = std::round(player.y) + spriteY() + light.y;
	return true;
}

} // namespace zeroSprites
