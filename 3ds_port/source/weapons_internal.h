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
extern int s_airCooldown;       /* airShotTimer */
extern int s_frame;             /* the number of the update, used to defer a newborn shot */

/* False while the shots belong to the weapon obtain screen, which has no stage to hit. */
extern bool s_targetsEnabled;
extern WeaponDemoCollision s_demoSolid, s_demoTarget;
extern WeaponDemoSeek s_demoSeek;

/* The picture of the sparks of a wall. */
extern int s_wallSparkAnim;
extern MuzzleFlash s_muzzleFlash;

/* The tip of the cannon of X: sideways with the sign of the way X looks, upwards, and whether
 * the tip is behind X because he slides down a wall. */
void muzzlePosition(const Player* p, int* dx, int* dy, int* behind);
void shotOrigin(const Player& player, float& x, float& y, int& direction);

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

void traceWeaponTargets(BusterSweep& sweep);
bool hitWeaponTarget(const PlayerShot& shot, const BusterSweep& sweep, int bossDamage,
                     bool useTargetBossDamage = true); // True for an unarmored boss hit.

/* Forget the charge and stop its sound. */
void cancelCharge();

int specialCooldownFrames();

/* The weapon of Arson Vulpine (weapons_fire.cpp). */

/* Looks up the pictures of the fire shots; call from weaponsReset(). */
void fireReset();

void fireShoot(Player* p, const PlayerInput* input, int charge);
bool fireCanCharge();

/* One big fireball and three small ones at the given place, without energy or cooldown.  Gives
 * back the big one, NULL when the pool is full. */
PlayerShot* fireSpawnVolley(float x, float y, int travel, int shotType, bool underwater = false);

/* One step of a shot of the fire weapon, hit test included.  False when the shot is over. */
bool fireUpdateShot(PlayerShot& s, const Player*, float dt);

struct ShieldContacts
{
	BusterTarget targets[MAX_SHOT_HITS];
	int indices[MAX_SHOT_HITS];
	int count;
};

void hitSwampShieldTargets(PlayerShot& shot, ShieldContacts& contacts);
void swampWeaponReset();
void swampShoot(Player* p, const PlayerInput* input, int charge);
bool swampCanCharge();
bool swampUpdateShot(PlayerShot& shot, const Player* player, float dt);

void snowWeaponReset();
void snowImpact(PlayerShot& shot, float x);
PlayerShot* snowSpawnShot(float x, float y, int direction, int aim, bool counted);
void snowShoot(Player* p, const PlayerInput* input, int charge);
bool snowUpdateShot(PlayerShot& shot, const Player*, float dt);

void desertWeaponReset();
PlayerShot* desertSpawnShot(float x, float y, int direction, float vx, float vy);
void desertShoot(Player* p, const PlayerInput* input, int charge);
bool desertUpdateShot(PlayerShot& shot, const Player*, float dt);

void trainWeaponReset();
void trainShoot(Player* player, const PlayerInput*, int charge);
bool trainUpdateShot(PlayerShot& shot, const Player*, float dt);

void airWeaponReset();
void airShoot(Player* player, const PlayerInput*, int charge);
bool airUpdateShot(PlayerShot& shot, const Player*, float dt);

void waterWeaponReset();
void waterShoot(Player* player, const PlayerInput*, int charge);
bool waterUpdateShot(PlayerShot& shot, const Player*, float dt);

void spaceWeaponReset();
void spaceShoot(Player* player, const PlayerInput*, int charge);
bool spaceUpdateShot(PlayerShot& shot, const Player*, float dt);

void chargeBeamReset();
void chargeBeamShoot(Player* player);
bool chargeBeamUpdate(PlayerShot& shot, float dt);

} // namespace weapons
