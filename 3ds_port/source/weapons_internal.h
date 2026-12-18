/* Private to the weapon modules (weapons.cpp for the buster and the shared pool,
 * weapons_fire.cpp for the weapon of Arson Vulpine).  Nothing outside them includes it. */
#pragma once

#include "weapons.h"

namespace weapons {

/* The pool of the shots. */
extern PlayerShot s_shots[MAX_PLAYER_SHOTS];

/* The state of the charge. */
extern int s_chargeLevel;       /* 0, 1 or 2 */
extern int s_chargeTimer;       /* the frames the button is held */
extern int s_chargeTimer2;      /* the frames the button is held after the first level */
extern int s_cooldown;          /* canShootAgainTimer */
extern int s_specialCooldown;   /* defaultSpecialShotTimer */
extern int s_frame;             /* the number of the update, used to defer a newborn shot */

/* False while the shots belong to the weapon obtain screen, which has no stage to hit. */
extern bool s_targetsEnabled;
extern WeaponDemoCollision s_demoSolid, s_demoTarget;

/* The picture of the sparks of a wall. */
extern int s_wallSparkAnim;
extern MuzzleFlash s_muzzleFlash;

/* The tip of the cannon of X: sideways with the sign of the way X looks, upwards, and whether
 * the tip is behind X because he slides down a wall. */
void muzzlePosition(const Player* p, int* dx, int* dy, int* behind);

/* A free place of the pool, NULL when the pool is full.  The shot is moved from the next update
 * on; use allocateShotNextFrame() for a shot made while the pool is being walked. */
PlayerShot* allocateShot();
PlayerShot* allocateShotNextFrame();

/* X shows the picture of shooting, the next shot has to wait and the barrel flashes. */
void armShot(Player* p, PlayerShot* s);

/* Stop the shot where it is and let it show the flash of the hit. */
void stopShot(PlayerShot* s, float x, float life);

/* Deal the damage of the shot to every target it meets between two places.  Returns true when
 * the shot has to stop moving. */
bool hitTargets(PlayerShot& shot, float fromX, float toX);

/* Forget the charge and stop its sound. */
void cancelCharge();

/* True while a special weapon may be charged (player.gd: only with the Helmet upgrade; the
 * pause menu toggle lets the fire weapon be charged for testing). */
bool specialChargeAllowed();
int specialCooldownFrames();

/* The weapon of Arson Vulpine (weapons_fire.cpp). */

/* Looks up the pictures of the fire shots; call from weaponsReset(). */
void fireReset();

/* Lets a volley of the standard fire shot go out.  False when the weapon may not fire, which
 * leaves the energy alone. */
bool fireShootStandard(Player* p, const PlayerInput* input);

/* One big fireball and three small ones at the given place, without energy or cooldown.  Gives
 * back the big one, NULL when the pool is full. */
PlayerShot* fireSpawnVolley(float x, float y, int travel, int shotType);

/* Lets the wall of the charged fire shot go out.  False when the weapon may not fire. */
bool fireShootCharged(Player* p);

/* One step of a shot of the fire weapon, hit test included.  False when the shot is over. */
bool fireUpdateShot(PlayerShot& s, float dt);

struct ShieldContacts
{
	BusterTarget targets[MAX_SHOT_HITS];
	int indices[MAX_SHOT_HITS];
	int count;
};

void hitSwampShieldTargets(PlayerShot& shot, ShieldContacts& contacts);
void swampWeaponReset();
bool swampShootStandard(Player* p, const PlayerInput* input);
bool swampShootCharged(Player* p);
bool swampUpdateShot(PlayerShot& shot, const Player* player, float dt);

void snowWeaponReset();
PlayerShot* snowSpawnShot(float x, float y, int direction, int aim, bool counted);
bool snowShootStandard(Player* p);
bool snowShootCharged(Player* p);
bool snowUpdateShot(PlayerShot& shot, float dt);

} // namespace weapons
