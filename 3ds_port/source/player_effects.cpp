/* Effects of the movement of X: dash smoke, wall smoke and wall sparks. */
#include "player_internal.h"
#include "vfx.h"
#include "water.h"

/* The pictures of the smoke of the dash, of the smoke of the wall and of
 * the sparks of the wall.  They live in the small texture of the effects. */
static int s_dashSmokeAnim = -1;
static int s_wallSmokeAnim = -1;
static int s_wallSparkAnim = -1;
static int s_airJumpAnim = -1;
static int s_airDashAnim = -1;

/* Look the pictures of the effects up once. */
void playerEffectsInit(void)
{
	if (s_dashSmokeAnim >= 0)
		return;

	s_dashSmokeAnim = vfxFindAnim("dashSmoke");
	s_wallSmokeAnim = vfxFindAnim("wallSmoke");
	s_wallSparkAnim = vfxFindAnim("wallSpark");
	s_airJumpAnim = vfxFindAnim("airJump");
	s_airDashAnim = vfxFindAnim("airDash");
}

void spawnAirDashSpark(const Player* p)
{
	playerEffectsInit();
	// air_dash.gd offsets the effect by (8,-7) from the Godot origin, plus 20 x when flipped.
	const float x = p->x - PLAYER_GODOT_X_OFFSET + (p->facing < 0 ? 28.0f : 8.0f);
	vfxSpawn(s_airDashAnim, x, p->y - 7.0f, 0.0f, 0.0f, p->facing < 0, 6.0f / 28.0f);
}

void spawnAirJumpSpark(const Player* p)
{
	// player_sprite.gd: (+14, +20) from the Godot origin, minus 24 x when flipped.
	const float originX = p->x - PLAYER_GODOT_X_OFFSET;
	vfxSpawn(s_airJumpAnim, originX + (p->facing < 0 ? -10.0f : 14.0f), p->y + 20.0f,
	         0.0f, 0.0f, p->facing < 0, 6.0f / 28.0f);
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
