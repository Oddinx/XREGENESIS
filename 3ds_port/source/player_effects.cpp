/* Effects of the movement of X: dash smoke, wall smoke and wall sparks. */
#include <cmath>

#include "player_afterimage.h"
#include "player_internal.h"
#include "vfx.h"
#include "water.h"

/* The pictures of the smoke of the dash, of the smoke of the wall and of
 * the sparks of the wall.  They live in the small texture of the effects. */
static int s_dashSmokeAnim = -1;
static int s_dashSparkAnim = -1;
static float s_dashSparkLife;
static int s_wallSmokeAnim = -1;
static int s_wallSparkAnim = -1;
static int s_airJumpAnim = -1;
static int s_airDashAnim = -1;

namespace {

// player_sprite.gd::_dash_shadow follows velocity with these two offsets.
constexpr float SHADOW_DIVISORS[PLAYER_AFTERIMAGE_COUNT] = { 35.0f, 15.0f };
constexpr float SHADOW_FOLLOW = 0.3f;
constexpr float SHADOW_REST_Y = 6.0f; // Neutral sprite position (-26) plus 32.
// Both shadow materials output texture alpha times 0.30.
constexpr int SHADOW_ALPHA = 77;
constexpr int SHADOW_FADE_TICKS = 6;

struct ShadowOffset { float x, y; };
ShadowOffset s_shadowOffsets[PLAYER_AFTERIMAGE_COUNT] = { { 0, SHADOW_REST_Y }, { 0, SHADOW_REST_Y } };
PlayerAfterimages s_afterimages;
int s_shadowLife;

void resetShadowOffsets()
{
	for (auto& offset : s_shadowOffsets)
		offset = { 0.0f, SHADOW_REST_Y };
}

} // namespace

void playerAfterimagesReset()
{
	for (auto& afterimage : s_afterimages)
		afterimage.alpha = 0;
	resetShadowOffsets();
	s_shadowLife = 0;
}

void playerAfterimagesUpdate(const Player& player, int animation, int frame, bool allowTrail)
{
	if (player.hp <= 0)
	{
		playerAfterimagesReset();
		return;
	}
	const bool leavingTrail = allowTrail && (player.dashing || (player.dashJump && !player.wallSliding));
	if (!leavingTrail)
	{
		if (s_shadowLife > 0)
		{
			--s_shadowLife;
			for (auto& afterimage : s_afterimages)
				afterimage.alpha = SHADOW_ALPHA * s_shadowLife / SHADOW_FADE_TICKS;
			resetShadowOffsets();
		}
		return;
	}

	s_shadowLife = SHADOW_FADE_TICKS;
	const WeaponId weapon = gameStateWeaponUsesAmmo(gameState.currentWeapon) ? gameState.currentWeapon : WEAPON_BUSTER;
	for (int i = 0; i < PLAYER_AFTERIMAGE_COUNT; ++i)
	{
		auto& offset = s_shadowOffsets[i];
		const float divisor = SHADOW_DIVISORS[i];
		offset.x += SHADOW_FOLLOW * (std::round(-player.vx / divisor) - offset.x);
		offset.y += SHADOW_FOLLOW * (std::round(-player.vy / divisor) - offset.y);
		s_afterimages[i] = { player.x + offset.x, player.y + offset.y, gameState.upgradesUnlocked,
		                     weapon, animation, frame, player.facing, SHADOW_ALPHA };
	}
}

const PlayerAfterimages& playerAfterimages() { return s_afterimages; }

/* Look the pictures of the effects up once. */
void playerEffectsInit(void)
{
	if (s_dashSmokeAnim >= 0)
		return;

	s_dashSmokeAnim = vfxFindAnim("dashSmoke");
	s_dashSparkAnim = vfxFindAnim("dashSpark");
	s_dashSparkLife = vfxAnimLength(s_dashSparkAnim);
	s_wallSmokeAnim = vfxFindAnim("wallSmoke");
	s_wallSparkAnim = vfxFindAnim("wallSpark");
	s_airJumpAnim = vfxFindAnim("airJump");
	s_airDashAnim = vfxFindAnim("airDash");
}

static void spawnAirSpark(const Player* p, int anim, float offsetX, float offsetY)
{
	const bool flip = p->facing < 0;
	// Both scenes use air_dash.gd, which adds this offset after spawnPos is set.
	const float x = p->x - PLAYER_GODOT_X_OFFSET + offsetX + (flip ? 28.0f : 8.0f);
	vfxSpawn(anim, x, p->y + offsetY - 7.0f, 0.0f, 0.0f, flip, 6.0f / 28.0f);
}

void spawnDashSpark(const Player* p)
{
	playerEffectsInit();
	// dash_spark.gd offsets the origin by 15 px behind X, then mirrors the art.
	constexpr float SPACING = 15.0f;
	// AnimatedSprite2D.position in dash_spark.tscn.
	constexpr float SPRITE_X = 21.0f;
	constexpr float SPRITE_Y = -16.0f;
	const float x = p->x - PLAYER_GODOT_X_OFFSET + SPRITE_X - p->facing * SPACING;
	vfxSpawn(s_dashSparkAnim, x, p->y + SPRITE_Y, 0.0f, 0.0f, p->facing > 0, s_dashSparkLife, false);
}

void spawnAirDashSpark(const Player* p)
{
	playerEffectsInit();
	spawnAirSpark(p, s_airDashAnim, 0.0f, 0.0f);
}

void spawnAirJumpSpark(const Player* p)
{
	// player_sprite.gd and player_sprite_zero.gd set the same air jump spawnPos.
	spawnAirSpark(p, s_airJumpAnim, p->facing < 0 ? -10.0f : 14.0f, 20.0f);
}

/* The smoke that the dash leaves behind.
 *
 * The original game puts the smoke at the feet of X: the scene
 * scenes/FX/dash_smoke.tscn holds its picture 13 pixels above the feet and
 * the picture itself is 32 by 32 pixels, whose lowest row is the bottom of
 * the puff.  The puff is drawn in the middle of the place it is given, so
 * the place is half a picture above the floor line and the bottom of the
 * puff rests on the floor instead of sinking into the block below X. */
#define DASH_SMOKE_HALF_HEIGHT 16.0f

void spawnDashSmoke(const Player* p)
{
	if (water::suppressesSmoke())
		return;
	playerEffectsInit();
	vfxSpawn(s_dashSmokeAnim,
	         p->x - (float)p->facing * 10.0f, p->y - DASH_SMOKE_HALF_HEIGHT,
	         -(float)p->facing * 20.0f, -10.0f, p->facing < 0, 0.3f);
}

/* The smoke that runs down the wall. */
void spawnWallSmoke(Player* p)
{
	if (water::suppressesSmoke())
		return;
	/* wall_smoke.tscn holds its picture 18 pixels right of and above the
	 * origin of the puff (5 more to the right when X looks right).  The
	 * origin of X in the original game is 19 pixels left of the centre of
	 * the port.  The puff alternates 0.8 pixels to each side, stays where
	 * it is and lives 0.462 s. */
	playerEffectsInit();
	const float adjust = p->wallSmokeAlt ? -0.8f : 0.8f;
	p->wallSmokeAlt = !p->wallSmokeAlt;
	const float x = p->x - 19.0f + 18.0f + (p->facing < 0 ? 0.0f : 5.0f) + adjust;

	vfxSpawn(s_wallSmokeAnim, x, p->y - 18.0f, 0.0f, 0.0f, p->facing < 0, 0.462f);
}

/* The sparks of the wall. */
void spawnWallSpark(const Player* p, float y)
{
	float x = p->x;

	playerEffectsInit();
	if (p->onLeftWall)
		x -= 8.0f;
	else if (p->onRightWall)
		x += 8.0f;

	vfxSpawn(s_wallSparkAnim, x, y, 0.0f, -30.0f, p->facing < 0, 0.2f);
}
