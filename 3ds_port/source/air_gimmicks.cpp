#include "air_gimmicks.h"

#include <cmath>

#include "air_gimmicks_internal.h"
#include "air_progression.h"
#include "game_view.h"
#include "tex_loader.h"

namespace air { namespace gimmicks {
namespace {

constexpr int ART_COUNT = sizeof(artRects) / sizeof(*artRects);
constexpr float FAN_ROTATION = -8.0f; // spinning_fan.gd
constexpr float SMALL_ROTOR_SPEED = 1.0f; // small_turbine.gd
constexpr float PARALLAX_LIMIT = 36.0f, BLADE_SHIFT = 18.0f, SHADOW_SHIFT = 12.0f;

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[ART_COUNT];

C2D_Image image(int rect)
{
	return rect < 0 ? C2D_Image{} : C2D_Image{ &s_texture, &s_subtextures[rect] };
}

int animationRect(const SpriteAnim& anim)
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

C2D_ImageTint imageTint(const unsigned char (&rgba)[4])
{
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(rgba[0], rgba[1], rgba[2], rgba[3]), 1.0f);
	return tint;
}

void drawSpinningFans(float ox, float oy, const Player& player)
{
	const C2D_Image blades = image(FAN_BLADES_RECT), trails = image(FAN_TRAILS_RECT);
	const float reach = (blades.subtex->width + blades.subtex->height) * 0.5f + 3.0f;
	const float angle = visuals.seconds * FAN_ROTATION;
	const C2D_ImageTint shadowTint = imageTint(FAN_SHADOW_RGBA), trailsTint = imageTint(FAN_TRAILS_RGBA);
	C2D_SetTintMode(C2D_TintMult);
	for (const Point& fan : spinningFans)
	{
		if (!enemyNearView(fan.x, fan.y, reach))
			continue;
		const float x = fan.x + ox, y = fan.y + oy;
		const float dx = fmaxf(-PARALLAX_LIMIT, fminf(PARALLAX_LIMIT, player.x - AIR_PLAYER_ORIGIN_X - fan.x));
		const float dy = fmaxf(-PARALLAX_LIMIT, fminf(PARALLAX_LIMIT, player.y - fan.y));
		C2D_DrawImageAtRotated(blades, roundf(x + dx / SHADOW_SHIFT), roundf(y + dy / SHADOW_SHIFT),
		                       0.0f, angle, &shadowTint);
		C2D_DrawImageAtRotated(trails, roundf(x), roundf(y), 0.0f, angle, &trailsTint);
		C2D_DrawImageAtRotated(blades, roundf(x - dx / BLADE_SHIFT), roundf(y - dy / BLADE_SHIFT), 0.0f, angle);
	}
	C2D_SetTintMode(C2D_TintSolid);
}

void drawMovingPlatforms(float ox, float oy)
{
	for (int i = 0; i < FALL_COUNT; ++i)
	{
		const FallPlatform& platform = falls[i];
		if (platform.mode == FallMode::Fallen)
			continue;
		const float x = fallSpawns[i].x + ox, y = platform.y + oy;
		drawCentered(FALL_PLATFORM_RECT, x, y);
		drawCentered(animationRect(platform.fan), x + FALL_FAN_OFFSET.x, y + FALL_FAN_OFFSET.y);
	}
	for (int i = 0; i < JET_COUNT; ++i)
	{
		const JetPlatform& platform = jets[i];
		const float x = jetSpawns[i].pos.x + ox, y = platform.y + oy;
		drawCentered(JET_PLATFORM_RECT, x, y);
		drawCentered(animationRect(platform.jet), x + JET_OFFSET.x, y + JET_OFFSET.y);
		drawCentered(animationRect(platform.lamp), x + JET_LAMP_OFFSET.x, y + JET_LAMP_OFFSET.y);
	}
}

void drawBoxes(float ox, float oy)
{
	const int largeFrame = animationRect(visuals.largeBox);
	const int largeHit = largeBoxHitRects[visuals.largeBox.frame];
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		const Box& box = boxes[i];
		if (box.gone)
			continue;
		const bool flash = box.flash > 0 || box.fuse > 0;
		const int rect = i < SMALL_BOX_COUNT ? boxRects[flash] : flash ? largeHit : largeFrame;
		drawCentered(rect, ox + box.pos.x, oy + box.pos.y);
	}
}

} // namespace

bool loaded()
{
	return s_texture.data != nullptr;
}

bool load()
{
	if (!texLoad("romfs:/air_gimmicks.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const ArtRect& r = artRects[i];
		if (r.x + r.w > s_texture.width || r.y + r.h > s_texture.height)
			return false;
		s_subtextures[i] = { (u16)r.w, (u16)r.h, (float)r.x / s_texture.width,
		                     1.0f - (float)r.y / s_texture.height,
		                     (float)(r.x + r.w) / s_texture.width,
		                     1.0f - (float)(r.y + r.h) / s_texture.height };
	}
	return true;
}

void exit()
{
	if (!loaded())
		return;
	unbindCollision();
	C3D_TexDelete(&s_texture);
	s_texture = {};
}

C2D_Image debrisImage(int rect)
{
	return loaded() && rect >= 0 && rect < ART_COUNT ? image(rect) : C2D_Image{};
}

void draw(float ox, float oy, const Player& player)
{
	if (!loaded())
		return;
	const int fan = animationRect(visuals.fan);
	for (const Point& pos : platformFans)
		drawCentered(fan, pos.x + ox, pos.y + oy);
	drawSpinningFans(ox, oy, player);
	drawMovingPlatforms(ox, oy);
	drawBoxes(ox, oy);
}

void advanceAmbientRotors(float dt)
{
	// wind_turbine.gd and small_turbine.gd rotate in _process during the warning.
	visuals.rotorSeconds += dt;
}

void drawSmallRotors(float ox, float oy)
{
	if (!loaded())
		return;
	const C2D_Image rotor = image(SMALL_ROTOR_RECT);
	const float reach = rotor.subtex->width * 0.5f * 1.414214f;
	for (const Point& pos : smallRotors)
		if (enemyNearView(pos.x, pos.y, reach))
			C2D_DrawImageAtRotated(rotor, roundf(pos.x + ox), roundf(pos.y + oy), 0.0f,
			                       visuals.rotorSeconds * SMALL_ROTOR_SPEED);
}

void drawWarnings(float ox, float oy)
{
	if (!loaded())
		return;
	const int rect = animationRect(visuals.warning);
	if (rect < 0)
		return;
	const C2D_ImageTint warningTint = imageTint(WARNING_RGBA), shadowTint = imageTint(WARNING_SHADOW_RGBA);
	C2D_SetTintMode(C2D_TintMult);
	for (const Point& pos : warningSpawns)
	{
		drawCentered(rect, pos.x + ox + WARNING_SHADOW_OFFSET.x, pos.y + oy + WARNING_SHADOW_OFFSET.y, &shadowTint);
		drawCentered(rect, pos.x + ox, pos.y + oy, &warningTint);
	}
	C2D_SetTintMode(C2D_TintSolid);
}

// Called by the Air parallax layer with its own scroll and repeat coordinates.
void drawWindTurbines(float x, float y, float repeatX)
{
	if (!loaded())
		return;
	const C2D_Image support = image(WIND_SUPPORT_RECT), blade = image(WIND_BLADE_RECT);
	for (const WindTurbine& turbine : windTurbines)
	{
		const float scale = turbine.scale;
		const float w = support.subtex->width * scale;
		const float h = support.subtex->height * scale;
		const float reach = (blade.subtex->height + blade.subtex->width) * scale;
		const float supportY = y + turbine.y + WIND_SUPPORT.y * scale;
		const float hubY = y + turbine.y + WIND_HUB.y * scale;
		const bool supportVisible = supportY + h * 0.5f > 0.0f && supportY - h * 0.5f < VIEW_HEIGHT;
		const bool hubVisible = hubY + reach > 0.0f && hubY - reach < VIEW_HEIGHT;
		if (!supportVisible && !hubVisible)
			continue;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(turbine.rgb[0], turbine.rgb[1], turbine.rgb[2], 255), 1.0f);
		const float bladeW = blade.subtex->width * scale, bladeH = blade.subtex->height * scale;
		const float origin = x + turbine.x;
		const float first = repeatX > 0.0f ? origin - floorf((origin + reach) / repeatX) * repeatX : origin;
		for (float px = first; px - reach < VIEW_WIDTH; px += repeatX)
		{
			if (supportVisible && px + w * 0.5f > 0.0f && px - w * 0.5f < VIEW_WIDTH)
				C2D_DrawImageAt(support, VIEW_X + roundf(px + WIND_SUPPORT.x * scale - w * 0.5f),
				                VIEW_Y + roundf(supportY - h * 0.5f), 0.0f, &tint, scale, scale);
			if (hubVisible && px + reach > 0.0f)
				for (const WindBlade& part : windBlades)
				{
					const C2D_DrawParams params = {
						{ VIEW_X + roundf(px + WIND_HUB.x * scale), VIEW_Y + roundf(hubY), bladeW, bladeH },
						{ bladeW * 0.5f - part.offsetX * scale, bladeH * 0.5f - part.offsetY * scale },
						0.0f, visuals.rotorSeconds * turbine.speed + part.angle,
					};
					C2D_DrawImage(blade, &params, &tint);
				}
			if (repeatX <= 0.0f)
				break;
		}
	}
}

} } // namespace air::gimmicks
