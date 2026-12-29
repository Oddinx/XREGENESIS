#include "bottom_hud.h"

#include <algorithm>

#include "audio.h"
#include "dialog.h"
#include "game_state.h"
#include "loc.h"
#include "sigma4_boss_sprite.h"
#include "weapons.h"

namespace bottomHud {
namespace {

struct Point { int x, y; };
struct Visual { int sprite, x, y; };
struct AnimatedSprite { int sprite, x, y, ticks; };
struct PaletteVisual { int sprites[WEAPON_COUNT], x, y; };
struct ArmorLayer { u32 upgrade; PaletteVisual part; Visual tag; };
struct LocalizedHud { Visual title, escape; };

struct Box
{
	int x, y, w, h;
	bool hit(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

#include "bottom_hud_data.h"

static_assert(sizeof(WEAPONS) / sizeof(*WEAPONS) == WEAPON_COUNT, "One pause sprite per weapon");
static_assert(sizeof(LOCALIZED_HUD) / sizeof(*LOCALIZED_HUD) == unsigned(LanguageId::Count),
              "Each language has a HUD");
Tex3DS_SubTexture s_sub[sizeof(RECTS) / sizeof(*RECTS)];
sigma4::BossAtlas s_atlas = { {}, s_sub, nullptr, nullptr, nullptr, false };
unsigned s_tick;

Box hitBox(const Visual& visual, int padding)
{
	const auto& r = RECTS[visual.sprite];
	return { visual.x - padding, visual.y - padding, r.w + 2 * padding, r.h + 2 * padding };
}

void drawSprite(const Visual& visual, float depth, const C2D_ImageTint* tint = nullptr, bool flip = false)
{
	const C2D_Image image = s_atlas.image(visual.sprite);
	const float x = flip ? visual.x + image.subtex->width : visual.x;
	C2D_DrawImageAt(image, x, visual.y, depth, tint, flip ? -1.0f : 1.0f);
}

template<unsigned N>
Visual animationFrame(const AnimatedSprite (&frames)[N])
{
	unsigned period = 0;
	for (const auto& frame : frames)
		period += frame.ticks;
	unsigned age = s_tick % period;
	for (const auto& frame : frames)
	{
		if (age < static_cast<unsigned>(frame.ticks))
			return { frame.sprite, frame.x, frame.y };
		age -= frame.ticks;
	}
	return { frames[0].sprite, frames[0].x, frames[0].y };
}

void drawAmmo(WeaponId weapon, const C2D_ImageTint* tint)
{
	const int amount = gameStateWeaponAmmo(weapon);
	const int maximum = gameStateWeaponMaxAmmo(weapon);
	const int pips = RECTS[AmmoStrip].w / 2;
	if (amount <= 0 || maximum <= 0)
		return;
	const int filled = std::min(pips, (amount * pips + maximum - 1) / maximum);
	C2D_Image strip = s_atlas.image(AmmoStrip);
	Tex3DS_SubTexture crop = *strip.subtex;
	crop.width = filled * 2;
	crop.right = crop.left + (crop.right - crop.left) * filled / pips;
	strip.subtex = &crop;
	const Point pos = AMMO[weapon - 1];
	C2D_DrawImageAt(strip, pos.x, pos.y, 0.42f, tint);
}

void drawWeapons(bool zero, Mode mode, const Visual& escape)
{
	C2D_ImageTint dim;
	C2D_PlainImageTint(&dim, C2D_Color32(153, 153, 153, 255), 1.0f);
	const int count = zero ? 1 : WEAPON_COUNT;
	for (int i = 0; i < count; ++i)
	{
		const WeaponId weapon = WeaponId(i);
		if (!gameStateWeaponAvailable(weapon))
			continue;
		const C2D_ImageTint* tint = zero || gameState.currentWeapon == weapon ? nullptr : &dim;
		drawSprite(WEAPONS[i], 0.4f, tint);
		if (gameStateWeaponUsesAmmo(weapon))
			drawAmmo(weapon, tint);
	}
	drawSprite(escape, 0.4f, mode == Mode::StageSelect ? &dim : nullptr);
	if (locUsesExtraFont())
	{
		const char* text = locGet(LocKey::escape);
		const int center = escape.x + (16 + RECTS[escape.sprite].w) / 2;
		const u32 color = mode == Mode::StageSelect ? C2D_Color32(136, 149, 171, 255) : C2D_Color32(218, 233, 255, 255);
		dialogDrawLabel(text, center - dialogLabelWidth(text) / 2, escape.y - 4, 0.41f, color);
	}
}

void drawCharacter(bool zero)
{
	if (zero)
	{
		drawSprite(ZERO, 0.4f);
		return;
	}
	const WeaponId equipped = gameState.currentWeapon;
	const WeaponId palette = gameStateWeaponUsesAmmo(equipped) ? equipped : WEAPON_BUSTER;
	drawSprite({ BASE.sprites[palette], BASE.x, BASE.y }, 0.4f);
	for (const auto& layer : ARMOR)
		if (gameState.upgradesUnlocked & layer.upgrade)
			drawSprite({ layer.part.sprites[palette], layer.part.x, layer.part.y }, 0.41f);
	for (const auto& layer : ARMOR)
		if (gameState.upgradesUnlocked & layer.upgrade)
			drawSprite(layer.tag, 0.42f);
}

void drawTanks()
{
	const int count = gameStateEtankCount();
	const int capacity = gameStateEtankCapacity();
	C2D_ImageTint dim;
	C2D_PlainImageTint(&dim, C2D_Color32(153, 153, 153, 255), 1.0f);
	for (int i = 0; i < count; ++i)
	{
		drawSprite(TANKS[i], 0.4f, &dim);
		const Box mask = TANK_MASKS[i];
		const int height = mask.h - gameStateEtankCharge(i) * mask.h / capacity;
		if (height > 0)
			C2D_DrawRectSolid(mask.x, mask.y, 0.42f, mask.w, height, C2D_Color32(24, 24, 24, 255));
	}
}

void drawNumber(int value, Point center)
{
	const int width = RECTS[Digit0].w;
	const int digits = value >= 100 ? 3 : value >= 10 ? 2 : 1;
	int x = center.x + digits * width / 2;
	do
	{
		x -= width;
		drawSprite({ Digit0 + value % 10, x, center.y - RECTS[Digit0].h / 2 }, 0.4f);
		value /= 10;
	} while (value > 0);
}

} // namespace

bool load() { return s_atlas.load("romfs:/bottom_hud.t3x", RECTS, sizeof(s_sub) / sizeof(*s_sub)); }
void unload() { s_atlas.release(); }

void draw(C3D_RenderTarget* target, Mode mode)
{
	if (!target)
		return;
	const bool zero = gameStateIsZeroActive();
	C2D_TargetClear(target, C2D_Color32(0, 0, 0, 255));
	C2D_SceneBegin(target);
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C2D_SetTintMode(C2D_TintMult);
	drawSprite(PANEL, 0.1f);
	const auto language = locGetLanguage();
	const auto& labels = LOCALIZED_HUD[unsigned(language)];
	if (locUsesExtraFont())
	{
		const char* text = locGet(LocKey::weaponEnergy);
		const int center = labels.title.x + RECTS[labels.title.sprite].w / 2;
		dialogDrawLabel(text, center - dialogLabelWidth(text) / 2, labels.title.y - 2, 0.4f,
		                C2D_Color32(255, 224, 120, 255));
	}
	else
		drawSprite(language == LanguageId::EN ? animationFrame(TITLE) : labels.title, 0.4f);
	const Visual arrow = animationFrame(ARROWS);
	drawSprite(arrow, 0.4f);
	drawSprite({ arrow.sprite, LEFT_ARROW_X, arrow.y }, 0.4f, nullptr, true);
	drawWeapons(zero, mode, labels.escape);
	drawTanks();
	drawCharacter(zero);
	drawSprite(animationFrame(CHIP), 0.4f);
	drawNumber(gameStateChipsAvailable(), CHIPS_COUNT);
	drawSprite(zero ? LIFE_ZERO : LIFE_X, 0.4f);
	drawNumber(std::max(0, gameState.lives), LIFE_COUNT);
	++s_tick;
	C2D_Flush();
}

Action touchGameplay(int x, int y, Player& player)
{
	if (hitBox(ESCAPE, 1).hit(x, y))
		return Action::Escape;
	if (!gameStateIsZeroActive())
	{
		for (int i = WEAPON_BUSTER; i < WEAPON_COUNT; ++i)
		{
			const WeaponId weapon = WeaponId(i);
			if (hitBox(WEAPONS[i], 1).hit(x, y) && weapon != gameState.currentWeapon && gameStateSetWeapon(weapon))
			{
				weaponsCancelCharge();
				audioPlaySfx(SFX_MENU_CURSOR);
				return Action::None;
			}
		}
	}
	const int count = gameStateEtankCount();
	for (int i = 0; i < count; ++i)
	{
		if (!hitBox(TANKS[i], 3).hit(x, y))
			continue;
		const int heal = gameStateSpendEtankEnergy(i, player.maxHp - player.hp);
		if (heal)
			playerHeal(&player, heal);
		break;
	}
	return Action::None;
}

} // namespace bottomHud
