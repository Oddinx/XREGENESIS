/* The health bar and the lives counter of the HUD (scenes/Menu/health_bar.tscn), and the energy
 * bar of the equipped special weapon (scenes/Menu/weapon_bar.tscn).
 *
 * With the base 16 health points the bar is one pre-composed frame per health value.  Every Heart
 * Tank makes the tube 4 px taller (two health points of 2 px): the bar is then built from the
 * empty frame cut at HUD_FILL_ROW, a straight row stretched to the new height, and the pips
 * drawn one by one.  Only slices of the empty frame and 8x1 pips are used, so the growth costs
 * no texture memory.
 *
 * The weapon bar sits right of the health bar and is only shown while a special weapon is
 * equipped.  Its 32 pips are the flat 8x3 frames of oneAmmoAnimated.png, pre-coloured per weapon
 * by the asset tool, so nothing is tinted at run time.
 */
#include <3ds.h>
#include <citro2d.h>

#include "audio.h"
#include "game_state.h"
#include "game_view.h"
#include "gameplay_anims.h"
#include "zero_fx.h"

namespace gameview {

namespace {

static_assert(HUD_MAX_HP == GAME_BASE_MAX_HP, "the pre-composed HUD frames cover the base health bar");

constexpr float BAR_X = VIEW_X + 3.0f;
constexpr float BAR_Y = VIEW_Y + 41.0f;     // top of the base frame, the bottom stays put
constexpr float PIP_X = BAR_X + 11.0f;
constexpr float PIP_BOTTOM_Y = BAR_Y + 35.0f; // the first pip, the next ones are 2 px higher
constexpr float LIFE_DIGIT_X = BAR_X + 3.0f;  // inside the left box of the X emblem
constexpr float LIFE_DIGIT_Y = BAR_Y + 42.0f;
constexpr float HUD_DEPTH = 0.2f;

/* weapon_bar.tscn, in the coordinates of the 384x216 picture of the original game. */
constexpr float WEAPON_BAR_X = VIEW_X + 29.0f;
constexpr float WEAPON_BAR_Y = VIEW_Y + 10.0f;
constexpr float WEAPON_PIP_X = VIEW_X + 32.0f;
constexpr float WEAPON_PIP_BOTTOM_Y = VIEW_Y + 75.0f;  // the first pip, the next ones are 2 px higher
constexpr float WEAPON_ICON_X = VIEW_X + 31.0f;
constexpr float WEAPON_ICON_Y = VIEW_Y + 80.0f;
constexpr int WEAPON_PIP_STEADY_FRAME = 3;  // the last frame of the flash is the resting colour

int s_pipFrame, s_pipTicks;
// health_bar.gd waits 40 ms between pips. Keep the remainder at 60 Hz.
constexpr int REFILL_PIP_INTERVAL = 40 * 60;
constexpr int REFILL_STEP = 1000;
int s_refillPips, s_refillDelay;

/* The energy the weapon bar shows.  It follows the real energy at once when a shot takes some
 * away and pip by pip, each with its sound, when a pickup adds some (weapon_bar.gd). */
WeaponId s_weaponShownId = WEAPON_BUSTER;
int s_weaponShown;
int s_weaponFlashPip = -1;
int s_weaponFlashTicks;

enum Slice { SLICE_TOP, SLICE_FILL, SLICE_BOTTOM, SLICE_COUNT };
Tex3DS_SubTexture s_sub[SLICE_COUNT];
C2D_Image s_slice[SLICE_COUNT];
bool s_sliced;

/* Cuts the empty bar frame (the same for every pip frame) into its three parts. */
void buildSlices()
{
	const int rectIndex = gameplayHealthFrames[0][0];
	const GameplayRect& rect = gameplayRects[rectIndex];
	const C2D_Image& whole = gameplayImages[rectIndex];
	const float size = (float)GAMEPLAY_ATLAS_SIZE;
	const int rows[SLICE_COUNT][2] = { { 0, HUD_FILL_ROW }, { HUD_FILL_ROW, HUD_FILL_ROW + 1 },
	                                   { HUD_FILL_ROW, rect.h } };
	for (int i = 0; i < SLICE_COUNT; ++i)
	{
		Tex3DS_SubTexture& sub = s_sub[i];
		sub.width = rect.w;
		sub.height = rows[i][1] - rows[i][0];
		sub.left = rect.x / size;
		sub.right = (rect.x + rect.w) / size;
		sub.top = 1.0f - (rect.y + rows[i][0]) / size;
		sub.bottom = 1.0f - (rect.y + rows[i][1]) / size;
		s_slice[i] = { whole.tex, &sub };
	}
	s_sliced = true;
}

void drawSlicedBar(const Player* player, float offsetY, const C2D_Image* slices, int extraHp)
{
	const float extra = (float)(extraHp * 2);
	const float top = BAR_Y - extra + offsetY;
	C2D_DrawImageAt(slices[SLICE_TOP], BAR_X, top, HUD_DEPTH, NULL);
	if (extraHp > 0)
		C2D_DrawImageAt(slices[SLICE_FILL], BAR_X, top + HUD_FILL_ROW, HUD_DEPTH, NULL, 1.0f, extra);
	C2D_DrawImageAt(slices[SLICE_BOTTOM], BAR_X, BAR_Y + HUD_FILL_ROW + offsetY, HUD_DEPTH, NULL);
	const C2D_Image pip = gameplayImages[gameplayHudPips[s_pipFrame]];
	for (int n = 0; n < player->hp; ++n)
		C2D_DrawImageAt(pip, PIP_X, PIP_BOTTOM_Y + offsetY - 2.0f * n, HUD_DEPTH, NULL);
}

void drawLives(float offsetY, bool zero)
{
	int lives = gameState.lives;
	lives = lives < 0 ? 0 : lives > 9 ? 9 : lives; // the HUD has a single digit, like Godot
	const C2D_Image digit = zero ? zeroFx::lifeDigit(lives) : gameplayImages[gameplayLifeDigits[lives]];
	C2D_DrawImageAt(digit, LIFE_DIGIT_X, LIFE_DIGIT_Y + offsetY, HUD_DEPTH + 0.01f, NULL);
}

} // namespace

void queueHealthRefillSfx(int amount)
{
	if (amount <= 0)
		return;
	if (!s_refillPips)
		s_refillDelay = REFILL_STEP;
	s_refillPips += amount;
}

void updateHealthHud(bool resetRefillSfx)
{
	if (resetRefillSfx)
		s_refillPips = 0;
	if (s_refillPips > 0 && (s_refillDelay -= REFILL_STEP) <= 0)
	{
		// Godot restarts the same sample each time and lets the last pip ring out.
		audioRestartExplosionSfx(SFX_HEALTH_REFILL, 1.0f);
		--s_refillPips;
		s_refillDelay += REFILL_PIP_INTERVAL;
	}
	const GameplayAnim& pip = gameplayAnims[HUD_PIP];
	if (++s_pipTicks >= gameplaySteps[pip.start + s_pipFrame].ticks)
	{
		s_pipTicks = 0;
		s_pipFrame = (s_pipFrame + 1) % pip.count;
	}
}

void drawHealthHud(const Player* player, float offsetY)
{
	C2D_SetTintMode(C2D_TintSolid);
	const bool zero = gameStateIsZeroActive();
	if (zero)
		drawSlicedBar(player, offsetY, zeroFx::hudSlices(), player->maxHp - HUD_MAX_HP);
	else if (player->maxHp <= HUD_MAX_HP)
		C2D_DrawImageAt(gameplayImages[gameplayHealthFrames[s_pipFrame][player->hp]], BAR_X, BAR_Y + offsetY,
		                HUD_DEPTH, NULL);
	else
	{
		if (!s_sliced)
			buildSlices();
		drawSlicedBar(player, offsetY, s_slice, player->maxHp - HUD_MAX_HP);
	}
	drawLives(offsetY, zero);
}

void updateWeaponHud(void)
{
	if (gameStateIsZeroActive())
		return;
	const WeaponId weapon = gameState.currentWeapon;
	if (weapon != s_weaponShownId)
	{
		/* Another weapon is equipped: the bar starts again from its real energy. */
		s_weaponShownId = weapon;
		s_weaponShown = gameStateWeaponAmmo(weapon);
		s_weaponFlashPip = -1;
		s_weaponFlashTicks = 0;
		return;
	}

	const int ammo = gameStateWeaponAmmo(weapon);
	if (s_weaponShown > ammo)
	{
		s_weaponShown = ammo;
		s_weaponFlashPip = -1;
	}
	else if (s_weaponShown < ammo)
	{
		/* weapon_bar.gd: every new pip appears with the flash and the sound of the bar. */
		s_weaponFlashPip = s_weaponShown;
		s_weaponFlashTicks = 0;
		++s_weaponShown;
		audioPlaySfx(SFX_BAR_TICK);
	}
	else if (s_weaponFlashPip >= 0 && ++s_weaponFlashTicks > WEAPON_PIP_STEADY_FRAME * 2)
	{
		s_weaponFlashPip = -1;
	}
}

void drawWeaponHud(float offsetY)
{
	if (gameStateIsZeroActive())
		return;
	const WeaponId weapon = gameState.currentWeapon;
	if (!gameStateWeaponUsesAmmo(weapon))
		return;

	C2D_SetTintMode(C2D_TintSolid);
	C2D_DrawImageAt(gameplayImages[gameplayWeaponBarFrame], WEAPON_BAR_X, WEAPON_BAR_Y + offsetY,
	                HUD_DEPTH, NULL);
	const int* frames = gameplayWeaponAmmoFrames[weapon];
	const C2D_Image steady = gameplayImages[frames[WEAPON_PIP_STEADY_FRAME]];
	for (int n = 0; n < s_weaponShown; ++n)
	{
		const C2D_Image& pip = n == s_weaponFlashPip ?
		                       gameplayImages[frames[s_weaponFlashTicks / 2]] : steady;
		C2D_DrawImageAt(pip, WEAPON_PIP_X, WEAPON_PIP_BOTTOM_Y + offsetY - 2.0f * (float)n,
		                HUD_DEPTH + 0.01f, NULL);
	}
	C2D_DrawImageAt(gameplayImages[gameplayWeaponIconFrames[weapon]], WEAPON_ICON_X, WEAPON_ICON_Y + offsetY,
	                HUD_DEPTH + 0.01f, NULL);
}

} // namespace gameview
