/* Space Stage Ride Armor (ride_armor_space.gd) and its projectile (space_armor_shot.gd).
 *
 * Uses rideCaptureInput so player.cpp stays untouched: X rides inside the armor, which hovers
 * with its jetpack while Jump is held, dashes, fires alternating energy shots, and shatters
 * glass spikes and kickable floors in space::gimmicks.
 */
#include <math.h>
#include <stdint.h>

#include "audio.h"
#include "camera.h"
#include "character_swap.h"
#include "collision_rect.h"
#include "dialog.h"
#include "enemy_system.h"
#include "game_state.h"
#include "lighting.h"
#include "space_enemies.h"
#include "space_enemy_internal.h"
#include "space_gimmicks.h"
#include "space_internal.h"
#include "space_lights.h"
#include "space_stage.h"
#include "vfx.h"
#include "water_lit_sprite.h"
#include "weapons.h"

namespace space::enemies {
namespace {

constexpr WalkerBody BODY = { 13.0f, 66, 0.0f, 0.0f, false, 0 };
constexpr float CENTER_X = 25.0f;         // RideArmorSprite position (25, -32)
constexpr float SPEED = 110.0f;
constexpr float DASH_SPEED = 210.0f;
constexpr float DASH_DISTANCE = 210.0f;
constexpr float JUMP_VELOCITY = -80.0f;
constexpr float GRAVITY = 550.0f;
constexpr float MAX_FALL = 500.0f;
constexpr float MOVEMENT_WEIGHT = 0.8f;
constexpr float X_OFFSET = 6.0f;          // X's origin lies 19 px right of the node, armor 25
constexpr float STEP_DT = 1.0f / 60.0f;
constexpr int MAX_HEALTH = 32;            // GameManager.RIDE_ARMOR_MAX_HEALTH
constexpr int INVULN_TICKS = 150;         // takingDamageTimer 2.5 s
constexpr int DYING_TICKS = 600;          // dyingTimer 10 s
constexpr int REBOARD_TICKS = 60;         // activateTimer 1.0 s
constexpr int DASH_POSSIBLE_TICKS = 9;    // dashPossibleTimer 0.15 s
constexpr int COMBO_TICKS = 8;            // Up + Jump exit window
constexpr int PROBE_HP = 1000;

constexpr int MAX_ARMOR_SHOTS = 8;
constexpr float ARMOR_SHOT_SPEED = 550.0f; // STANDARD_SHOT_SPEED
constexpr int ARMOR_SHOT_DAMAGE = 4;       // GameManager.charge_lvl1_shot_damage
constexpr int ARMOR_SHOT_BOSS_DAMAGE = 2;
constexpr int ARMOR_SHOT_START_TICKS = 6;  // startOfShotTimer 0.1 s
constexpr int ARMOR_SHOT_HIT_TICKS = 6;    // lifeOfShotHitTimer 0.1 s
constexpr int ARMOR_SHOT_LIFE_TICKS = 90;  // lifeOfShotTimer 1.5 s

struct ArmorShot
{
	bool active;
	bool flip;
	bool hit;
	bool startPhase;
	float x, y, vx;
	int life;
	int startTicks;
	int hitTicks;
	uint32_t gimmickHits[DESERT_SHOT_HIT_WORDS];
	SpriteAnim anim;
};

ArmorShot s_shots[MAX_ARMOR_SHOTS];

struct Ride
{
	bool boarded, dying, flip, dashing, dashJump, jumping, shooting, showHint;
	bool dashPossible, jumpPossible, releaseRequired, blocked;
	bool canCreateShot, lastShotWas2, jetSoundActive;
	int dir, health, invuln, dyingTicks, cooldown, dashTimer, upAge, jumpAge, smokeTick, stepFrame;
	float dashStartX, playerX, flashX, flashY;
	PlayerInput input;
};

Ride s_ride;

constexpr unsigned TERRAIN_LIGHT_MASK = spaceTerrainMasks[0] | spaceTerrainMasks[1] | spaceTerrainMasks[2];
constexpr int ROUND_LIGHT_SIZE = SPACE_LIGHT_GRADIENT_SIZE;
constexpr float JET_TERRAIN_GAIN = 0.75f;
constexpr float JET_VERTICAL_SPREAD = 0.72f;
constexpr float PILOT_FILL_REDUCTION = 0.75f;

struct PlacedLight
{
	const SpaceRideLight& source;
	float x, y, energy;

	void submitToTerrain(const u8* gradient = spaceLightSamples[0], float heightScale = 1.0f) const
	{
		const unsigned mask = source.mask & TERRAIN_LIGHT_MASK;
		if (!mask || energy <= 0.0f)
			return;
		const float rgb[3] = { source.color[0] * energy, source.color[1] * energy, source.color[2] * energy };
		lighting::addWaterLight(x, y, source.rx, source.ry * heightScale, 0.0f, rgb, mask,
		                        gradient, ROUND_LIGHT_SIZE, ROUND_LIGHT_SIZE);
	}

	float strengthAt(float wx, float wy, unsigned mask) const
	{
		if (!(source.mask & mask) || energy <= 0.0f)
			return 0.0f;
		const float u = (0.5f + (wx - x) * (0.5f / source.rx)) * ROUND_LIGHT_SIZE;
		const float v = (0.5f + (wy - y) * (0.5f / source.ry)) * ROUND_LIGHT_SIZE;
		if (u < 0.0f || u >= ROUND_LIGHT_SIZE || v < 0.0f || v >= ROUND_LIGHT_SIZE)
			return 0.0f;
		return spaceLightSamples[0][int(v) * ROUND_LIGHT_SIZE + int(u)] / 255.0f;
	}

	void sample(lighting::BeamColor& light, float wx, float wy, unsigned mask) const
	{
		const float strength = strengthAt(wx, wy, mask) * energy;
		for (int i = 0; i < 3; ++i)
			light.rgb[i] += strength * source.color[i];
	}
};

struct RideLights
{
	PlacedLight self, head, glow, glow2, jet, muzzle;
};

bool jetFrame(const SpriteAnim& anim)
{
	return anim.id == SPACE_RIDE_JUMP && anim.frame == 1;
}

RideLights lightsForArmor(const Enemy& e)
{
	const Ride& r = s_ride;
	const float x = e.x - CENTER_X, y = e.y;
	const int clip = e.anim.id, frame = e.anim.frame;
	const bool airPose = clip == SPACE_RIDE_JUMP || clip == SPACE_RIDE_JUMP_SHOT1 || clip == SPACE_RIDE_JUMP_SHOT2;
	const bool lampsOn = r.boarded && (clip != SPACE_RIDE_SIT_UP || frame > 2);
	const bool muzzleOn = r.boarded && r.shooting && !r.canCreateShot && frame < 4;
	const auto place = [x, y](const SpaceRideLight& light, float dx, float dy, bool on = true) {
		return PlacedLight{ light, x + dx, y + dy, on ? light.energy : 0.0f };
	};
	// The animated light positions follow the poses in ride_armor_space.gd.
	return {
		place(spaceRideSelfLight, spaceRideSelfLight.x, spaceRideSelfLight.y),
		place(spaceRideHeadLight, airPose ? (r.flip ? 26.0f : 24.0f) : 25.0f,
		      airPose ? -73.0f : -63.0f, lampsOn),
		place(spaceRideGlowLight, r.flip ? (airPose ? 43.0f : 41.0f) : (airPose ? 8.0f : 9.0f),
		      airPose ? -11.0f : -5.0f, lampsOn),
		place(spaceRideGlowLight2, r.flip ? (airPose ? 46.0f : 45.0f) : (airPose ? 4.0f : 5.0f),
		      airPose ? -57.0f : -48.0f, lampsOn),
		place(spaceRideJetLight, r.flip ? 57.0f : -7.0f, -26.0f, r.boarded && jetFrame(e.anim)),
		place(spaceRideShotLight, r.flashX, r.flashY, muzzleOn),
	};
}

PlacedLight lightForShot(const ArmorShot& shot, const SpaceRideLight& light, const float (&flicker)[2])
{
	const int age = (ARMOR_SHOT_LIFE_TICKS - shot.life) / SPACE_ARMOR_SHOT_FLICKER_TICKS;
	return { light, shot.x + light.x, shot.y + light.y, age ? flicker[(age - 1) % 2] : light.energy };
}

template <int Divisions, typename Sample>
void drawLitClip(const SpriteAnim& anim, float x, float y, float ox, float oy, bool flip,
                 unsigned mask, u8 alpha, float ambient, Sample sample)
{
	C2D_DrawParams params;
	const C2D_Image sprite = clipFrame(anim, x, y, flip, params);
	if (!sprite.subtex)
		return;
	waterstage::drawLitSprite<Divisions>(sprite, params, [&](float sx, float sy) {
		const float wx = sx - ox, wy = sy - oy;
		auto light = lighting::waterBeamColor(wx, wy, mask);
		for (float& channel : light.rgb)
			channel += ambient;
		sample(light, wx, wy);
		return (space::scaledLightTint(light.rgb[0], light.rgb[1], light.rgb[2]) & 0x00FFFFFFu) |
		       (u32(alpha) << 24);
	});
}

void freshRide()
{
	s_ride = {};
	s_ride.health = MAX_HEALTH;
	s_ride.dashPossible = s_ride.jumpPossible = true;
	s_ride.canCreateShot = true;
	s_ride.lastShotWas2 = true; // last_shot_type = "shoot2" so first shot is shoot1
	s_ride.upAge = s_ride.jumpAge = 99;
}

Enemy* findArmor()
{
	for (Enemy& e : enemyPool)
		if (e.active && e.type == ENEMY_RIDE_ARMOR_SPACE)
			return &e;
	return nullptr;
}

void land(Enemy& e)
{
	animPlay(e.anim, SPACE_RIDE_LANDING);
	audioPlaySfx(SFX_SUIT_LAND);
	cameraShake(1.5f);
	spawnSmallSmoke(e.x - 10.0f, e.y);
	spawnSmallSmoke(e.x + 10.0f, e.y);
	s_ride.jumping = false;
	s_ride.jetSoundActive = false;
}

void createShot(const Enemy& e, int clip)
{
	// Projectile origin and ShotLight position for each pose in ride_armor_space.gd.
	struct ShotPose { float x, y, flashX, flashY; };
	constexpr ShotPose poses[2][4] = {
		{ { 53, -25, 42, -27 }, { 44, -25, 33, -26 }, { 53, -35, 39, -37 }, { 29, -34, 9, -37 } },
		{ { 0, -25, 7, -27 }, { 13, -24, 16, -27 }, { 5, -35, 9, -37 }, { 29, -34, 18, -37 } },
	};
	const int pose = clip == SPACE_RIDE_SHOOT1 ? 0 : clip == SPACE_RIDE_SHOOT2 ? 1 :
	                 clip == SPACE_RIDE_JUMP_SHOT1 ? 2 : 3;
	const auto& from = poses[s_ride.flip][pose];
	s_ride.canCreateShot = false;
	s_ride.flashX = from.flashX;
	s_ride.flashY = from.flashY;
	spaceArmorShotSpawn(e.x - CENTER_X + from.x, e.y + from.y, s_ride.flip, fabsf(e.vx), pose % 2);
}

void updateShooting(Enemy& e)
{
	Ride& r = s_ride;
	const int id = e.anim.id;
	const bool isShotAnim = id == SPACE_RIDE_JUMP_SHOT1 || id == SPACE_RIDE_JUMP_SHOT2 ||
	                        id == SPACE_RIDE_SHOOT1 || id == SPACE_RIDE_SHOOT2;
	if (!isShotAnim || e.anim.frame >= 4)
	{
		r.shooting = false;
		r.canCreateShot = true;
		if (e.grounded)
			animPlay(e.anim, SPACE_RIDE_IDLE);
		else
		{
			animPlay(e.anim, SPACE_RIDE_JUMP);
			e.anim.frame = 2;
		}
		return;
	}
	if (r.canCreateShot)
	{
		if ((id == SPACE_RIDE_JUMP_SHOT1 || id == SPACE_RIDE_SHOOT1) && e.anim.frame == 1)
			createShot(e, id);
		else if ((id == SPACE_RIDE_JUMP_SHOT2 || id == SPACE_RIDE_SHOOT2) && e.anim.frame == 2)
			createShot(e, id);
	}
}

void updateAnimation(Enemy& e)
{
	Ride& r = s_ride;
	const int id = e.anim.id;
	if (id == SPACE_RIDE_JUMP && e.grounded && e.vy >= 0.0f)
		land(e);
	else if (id == SPACE_RIDE_LANDING && e.anim.frame >= 6)
		animPlay(e.anim, SPACE_RIDE_IDLE);
	else if (e.grounded && r.dir == 0 && id != SPACE_RIDE_LANDING && id != SPACE_RIDE_END_DASH &&
	         !r.dashing && !r.jumping)
		animPlay(e.anim, SPACE_RIDE_IDLE);
	else if (e.grounded && r.dir != 0 && id != SPACE_RIDE_LANDING && !r.jumping)
	{
		animPlay(e.anim, SPACE_RIDE_WALK);
		if (e.anim.frame == 2 && e.anim.frame != r.stepFrame)
			audioPlaySfx(SFX_SUIT_LAND);
		else if (e.anim.frame == 6 && e.anim.frame != r.stepFrame)
			audioPlaySfx(SFX_HEAVY_STEP);
	}
	else if (id == SPACE_RIDE_END_DASH && e.anim.frame >= 3)
		animPlay(e.anim, SPACE_RIDE_IDLE);
	else if (!e.grounded && !r.jumping)
	{
		animPlay(e.anim, SPACE_RIDE_JUMP);
		e.anim.frame = 2;
	}
	r.stepFrame = e.anim.id == SPACE_RIDE_WALK ? e.anim.frame : -1;
}

void steer(Enemy& e, const PlayerInput& in, float slow)
{
	Ride& r = s_ride;
	if (r.shooting && e.grounded)
	{
		r.dir = 0;
		e.vx = 0.0f;
		return;
	}
	if (r.dashJump && !e.grounded)
	{
		r.dir = in.left ? -1 : in.right ? 1 : 0;
		if (r.dir != 0)
			r.flip = r.dir < 0;
		e.vx = r.dir * DASH_SPEED / slow;
		return;
	}
	const int want = in.left ? -1 : in.right ? 1 : 0;
	if (want == 0)
	{
		r.dir = 0;
		if (!r.dashing)
			e.vx = 0.0f;
		return;
	}
	if (r.dashing && r.flip == (want < 0))
		return;
	if (r.dashing)
	{
		r.dashing = false;
		r.dashPossible = true;
		r.releaseRequired = in.dashHeld;
	}
	r.dir = want;
	r.flip = want < 0;
	e.vx = want * SPEED / slow;
}

void startDashTimer()
{
	if (!s_ride.dashPossible && s_ride.dashTimer == 0)
		s_ride.dashTimer = DASH_POSSIBLE_TICKS;
}

void dash(Enemy& e, const PlayerInput& in, float slow)
{
	Ride& r = s_ride;
	if (!in.dashHeld)
		r.releaseRequired = false;
	const float heading = (r.flip ? -1.0f : 1.0f) * DASH_SPEED / slow;
	if (r.dashing && !in.dashHeld)
	{
		startDashTimer();
		r.dashing = false;
		if (!r.dashJump)
		{
			animPlay(e.anim, SPACE_RIDE_END_DASH);
			e.vx = 0.0f;
		}
	}
	else if (r.dashing && !e.grounded && !r.dashJump)
	{
		r.dashing = false;
		r.dashJump = true;
		r.dashPossible = true;
		r.releaseRequired = in.dashHeld;
		animPlay(e.anim, SPACE_RIDE_JUMP);
		e.anim.frame = 2;
		e.vx = 0.0f;
	}
	else if (r.dashing && r.blocked && !r.dashJump)
	{
		r.dashing = false;
		r.releaseRequired = in.dashHeld;
		e.vx = 0.0f;
		startDashTimer();
		if (e.anim.id == SPACE_RIDE_DASH)
			animPlay(e.anim, SPACE_RIDE_END_DASH);
	}
	else if ((in.dashHeld || in.dashPressed) && !r.dashing && r.dashPossible && !r.releaseRequired &&
	         !r.shooting && e.grounded)
	{
		r.dir = 0;
		r.dashPossible = false;
		animPlay(e.anim, SPACE_RIDE_DASH);
		r.dashing = true;
		audioPlaySfx(SFX_VILE_DASH);
		r.dashStartX = e.x;
		e.vx = heading;
	}
	else if (r.dashing && fabsf(r.dashStartX - e.x) < DASH_DISTANCE)
	{
		if (++r.smokeTick % 6 == 0)
			spawnSmoke(e.x - (r.flip ? -18.0f : 25.0f), e.y, r.flip);
		e.vx += (heading - e.vx) * MOVEMENT_WEIGHT;
	}
	else if (r.dashing)
	{
		r.dashing = false;
		r.releaseRequired = true;
		animPlay(e.anim, SPACE_RIDE_END_DASH);
		e.vx = 0.0f;
		startDashTimer();
	}
}

void jump(Enemy& e, const PlayerInput& in)
{
	Ride& r = s_ride;
	const bool held = in.jumpHeld || in.jumpPressed;
	// Jetpack hover: holding Jump sustains upward thrust at JUMP_VELOCITY (-80 px/s).
	const float launch = JUMP_VELOCITY - GRAVITY * STEP_DT;
	if (held && !r.jumping)
	{
		if (!r.shooting)
		{
			r.jumpPossible = false;
			r.jumping = true;
			audioPlaySfx(SFX_SUIT_JUMP);
			e.vy = launch;
			animPlay(e.anim, SPACE_RIDE_JUMP);
		}
	}
	else if (held && r.jumping)
	{
		e.vy += (launch - e.vy) * MOVEMENT_WEIGHT;
		r.jetSoundActive = true;
	}
	else if (!held)
	{
		r.jetSoundActive = false;
		r.jumping = false;
		if (e.vy < 0.0f)
			e.vy = 0.0f;
	}
}

void shoot(Enemy& e, const PlayerInput& in)
{
	Ride& r = s_ride;
	if (!in.shotPressed || r.shooting || (r.dashing && e.grounded))
		return;
	r.shooting = true;
	r.canCreateShot = true;
	const bool inAir = r.jumping || !e.grounded;
	if (!r.lastShotWas2)
	{
		animPlay(e.anim, inAir ? SPACE_RIDE_JUMP_SHOT2 : SPACE_RIDE_SHOOT2);
		r.lastShotWas2 = true;
	}
	else
	{
		animPlay(e.anim, inAir ? SPACE_RIDE_JUMP_SHOT1 : SPACE_RIDE_SHOOT1);
		r.lastShotWas2 = false;
	}
}

void tickControls(Enemy& e, const PlayerInput& in, float slow)
{
	Ride& r = s_ride;
	if (e.grounded)
	{
		if (!in.jumpHeld)
		{
			r.jumpPossible = true;
			r.dashJump = false;
		}
	}
	const bool sittingUp = e.anim.id == SPACE_RIDE_SIT_UP;
	if (r.shooting)
		updateShooting(e);
	else if (!sittingUp)
		updateAnimation(e);

	if (sittingUp)
	{
		if (e.anim.frame >= 5)
			animPlay(e.anim, SPACE_RIDE_IDLE);
		return;
	}
	steer(e, in, slow);
	dash(e, in, slow);
	jump(e, in);
	shoot(e, in);
}

void board(Enemy& e, Player& player)
{
	Ride& r = s_ride;
	r.boarded = true;
	r.upAge = r.jumpAge = 99;
	animPlay(e.anim, SPACE_RIDE_SIT_UP);
	audioPlaySfx(SFX_RIDE_ARMOR_ACTIVATE);
	audioSetChargeLoop(false);
	gameStateSetWeapon(WEAPON_BUSTER);
	player.vx = player.vy = 0.0f;
	player.ladder = 0;
}

void stepOut(Enemy& e, Player& player)
{
	Ride& r = s_ride;
	r.boarded = false;
	r.dir = 0;
	r.dashing = r.dashJump = r.jumping = r.shooting = false;
	r.jetSoundActive = false;
	e.vx = 0.0f;
	if (e.vy < 0.0f)
		e.vy = 0.0f;
	player.x = e.x - X_OFFSET;
	player.y = e.y - 36.0f;
	player.vx = 0.0f;
	player.vy = PLAYER_JUMP_VELOCITY;
	player.jumping = 1;
	player.jumpPossible = 0;
	player.onGround = 0;
	audioPlaySfx(SFX_JUMP);
	player.facing = r.flip ? -1 : 1;
	player.state = PLAYER_JUMP;
	r.cooldown = REBOARD_TICKS;
	animPlay(e.anim, SPACE_RIDE_SIT_DOWN);
	audioPlaySfx(SFX_RIDE_ARMOR_ACTIVATE);
	gameStateSetWeapon(WEAPON_BUSTER);
}

void updateDying(Enemy& e, Player& player)
{
	Ride& r = s_ride;
	if (r.dyingTicks % 18 == 0)
	{
		vfxSpawnExplosion(e.x + (float)((r.dyingTicks * 7) % 31 - 15),
		                  e.y - 33.0f + (float)((r.dyingTicks * 11) % 41 - 20));
		audioPlaySfx(SFX_ENEMY_EXPLOSION);
	}
	if (++r.dyingTicks >= DYING_TICKS)
	{
		if (r.boarded)
			stepOut(e, player);
		r.jetSoundActive = false;
		enemySpawnDebrisParts(e.x, e.y, rideArmorSpaceDebris, DEBRIS_SPACE_ENEMIES);
		enemyKill(e);
	}
}

void drawArmor(const Enemy& e, const EnemyDrawCtx& c)
{
	const int phase = s_ride.dying ? s_ride.dyingTicks : s_ride.invuln;
	const bool blink = (s_ride.dying || s_ride.invuln > 0) && (phase / 2) % 2 == 0;
	const float y = c.y - 32.0f;
	const float alpha = blink ? 0.3f : 1.0f;
	if (!lighting::waterLightsActive() || c.tint)
		drawClip(e.anim, c.x, y, s_ride.flip, blink ? nullptr : c.tint, alpha);
	else
	{
		const auto lights = lightsForArmor(e);
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
		drawLitClip<8>(e.anim, c.x, y, c.ox, c.oy, s_ride.flip, SPACE_RIDE_SPRITE_MASK,
		               blink ? 77 : 255, space::terrainAmbientGain(),
		               [&](lighting::BeamColor& color, float x, float wy) {
			for (const auto* light : { &lights.self, &lights.glow, &lights.glow2 })
				light->sample(color, x, wy, SPACE_RIDE_SPRITE_MASK);
			// Keep the neutral fill from washing out the red head lamp on the LCD.
			const float head = lights.head.strengthAt(x, wy, SPACE_RIDE_SPRITE_MASK);
			for (int i = 0; i < 3; ++i)
				color.rgb[i] += head * (lights.head.energy * lights.head.source.color[i] -
				                        fmaxf(color.rgb[i], 0.0f) * PILOT_FILL_REDUCTION);
			lights.muzzle.sample(color, x, wy, SPACE_RIDE_SPRITE_MASK);
		});
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
	if (jetFrame(e.anim))
		drawClip({ SPACE_RIDE_JET_EMISSIVE, 0, 0 }, c.x, y, s_ride.flip, nullptr, alpha);
	if (s_ride.boarded)
	{
		const int step = clips[e.anim.id].start + e.anim.frame - rideArmorStepStart;
		C2D_ImageTint fade;
		if (blink)
			C2D_AlphaImageTint(&fade, alpha);
		rideArmor::drawPilot(rideArmorPilot[step], image, c.x, y, s_ride.flip, blink ? &fade : c.tint);
	}
	else if (s_ride.showHint && gameStateIsZeroActive())
		rideArmor::drawCel(image(rideArmorHint.rect), rideArmorHint, c.x, y, false);
}

} // namespace

const EnemyDef RIDE_ARMOR_SPACE_DEF = {
	.hp = 1, .contactDamage = 0,
	.init = [](Enemy& e, const Player&) {
		freshRide();
		e.x += CENTER_X;
		e.dir = 1;
		animPlay(e.anim, SPACE_RIDE_PARKED);
		enemySnapWalker(e.x, e.y, e.grounded, 1, BODY);
	},
	.update = [](Enemy&, const Player&, float) {},
	.hurtBox = hiddenBox,
	.debris = [](const Enemy&) {},
	.draw = drawArmor,
	.stayInRange = [](const Enemy&) { return true; },
	.drawMargin = 80.0f, .fixedFacing = true, .clearsSpawn = true, .noDrop = true,
	.customDeathDebris = true,
};

void rideReset()
{
	freshRide();
}

void rideSubmitLights()
{
	if (const Enemy* armor = findArmor())
	{
		auto lights = lightsForArmor(*armor);
		lights.muzzle.submitToTerrain();
		lights.jet.energy *= JET_TERRAIN_GAIN;
		lights.jet.submitToTerrain(spaceRideJetSamples, JET_VERTICAL_SPREAD);
	}
	for (const auto& shot : s_shots)
		if (shot.active)
			lightForShot(shot, spaceArmorShotWorldLight, spaceArmorShotWorldLightFlicker).submitToTerrain();
}

bool rideBoarded()
{
	return s_ride.boarded;
}

bool rideJetSoundActive()
{
	return s_ride.boarded && s_ride.jetSoundActive;
}

bool rideHidesPlayer(const Player& player)
{
	return s_ride.boarded && player.hp > 0;
}

void rideCaptureInput(PlayerInput& input, const Player&)
{
	s_ride.input = input;
	if (s_ride.boarded)
		input = {};
}

void rideUpdate(Player& player)
{
	Enemy* e = findArmor();
	Ride& r = s_ride;
	if (!e)
	{
		r.boarded = false;
		r.jetSoundActive = false;
		return;
	}
	if (player.hp <= 0)
	{
		r.jetSoundActive = false;
		return;
	}
	if (r.invuln > 0)
		--r.invuln;
	if (r.cooldown > 0)
		--r.cooldown;
	if (r.dashTimer > 0 && --r.dashTimer == 0)
		r.dashPossible = true;
	if (r.upAge < 99)
		++r.upAge;
	if (r.jumpAge < 99)
		++r.jumpAge;

	int doorDirection;
	bool doorWalking;
	const bool door = space::doorActive(&doorDirection, &doorWalking);
	const PlayerInput none = {};
	const PlayerInput& in = r.boarded && !door ? r.input : none;

	if (r.boarded)
	{
		e->x += player.x - r.playerX;
		const bool exitCombo = (in.upPressed && r.jumpAge <= COMBO_TICKS) ||
		                       (in.jumpPressed && r.upAge <= COMBO_TICKS);
		if (in.upPressed)
			r.upAge = 0;
		if (in.jumpPressed)
			r.jumpAge = 0;
		if (exitCombo && !r.shooting)
		{
			stepOut(*e, player);
			return;
		}
		const float slow = r.dying ? fmaxf(r.dyingTicks / 60.0f, 1.0f) : 1.0f;
		tickControls(*e, in, slow);
	}
	else if (!r.dying && r.cooldown == 0 && !dialogActive() && !door &&
	         !characterSwap::active() && player.hurtTimer == 0 && !player.ladder)
	{
		const float zoneX = e->x + (r.flip ? 17.0f : -17.0f);
		const bool overlaps = enemyOverlapsPlayer({ zoneX, e->y - 22.0f, 7.0f, 22.0f }, player);
		if (rideArmor::canBoard(player, overlaps, r.showHint))
			board(*e, player);
	}
	else
	{
		r.showHint = false;
		e->vx = 0.0f;
	}

	r.blocked = enemyMoveWalker(e->x, e->y, e->vy, e->grounded, r.flip ? -1 : 1, e->vx, STEP_DT, BODY,
	                            false, true, GRAVITY, MAX_FALL);
	advance(e->anim);

	// Break glass spikes overlapped by the Ride Armor body.
	const collision::Rect armorBody = { e->x - BODY.halfW, e->y - (float)BODY.height,
	                                    e->x + BODY.halfW, e->y + 2.0f };
	space::gimmicks::shatterGlassSpikes(armorBody);

	if (r.dying)
		updateDying(*e, player);
	if (!r.boarded)
		return;
	player.x = e->x - X_OFFSET;
	player.y = e->y;
	player.vx = player.vy = 0.0f;
	player.onGround = 1;
	r.playerX = player.x;
}

void rideDamage(Player& player)
{
	Ride& r = s_ride;
	if (!r.boarded || r.dying || r.invuln > 0 || player.hp <= 0)
		return;
	Enemy* e = findArmor();
	if (!e)
		return;
	int worst = 0;
	for (int level = 0; level < 2; ++level)
	{
		Player probe = player;
		probe.hp = probe.maxHp = PROBE_HP;
		probe.invulnTimer = 0;
		probe.x = e->x;
		probe.y = e->y - 36.0f * level;
		space::gimmicks::damagePlayer(&probe);
		enemySystemDamagePlayer(&probe);
		worst = worst > PROBE_HP - probe.hp ? worst : PROBE_HP - probe.hp;
	}
	if (worst == 0)
		return;
	r.health -= worst;
	r.invuln = INVULN_TICKS;
	r.jetSoundActive = false;
	audioPlaySfx(SFX_HURT);
	if (r.health <= 0)
	{
		r.health = 0;
		r.dying = true;
		r.dyingTicks = 0;
	}
}

void rideDrawHud(float viewX, float viewY)
{
	if (!s_ride.boarded)
		return;
	// health_bar_ride_armor.tscn: 14x84 frame, 8x3 pips every 2 px from the bottom.
	const float x = viewX + 29.0f, y = viewY + 10.0f;
	C2D_DrawImageAt(image(SPACE_RIDE_BAR_RECT), x, y, 0.2f, nullptr);
	for (int i = 0; i < s_ride.health; ++i)
		C2D_DrawImageAt(image(SPACE_RIDE_PIP_RECT), x + 3.0f, y + 65.0f - 2.0f * (float)i, 0.2f, nullptr);
}

void spaceArmorShotsReset()
{
	for (ArmorShot& s : s_shots)
		s = {};
}

void spaceArmorShotSpawn(float x, float y, bool flip, float playerVel, int)
{
	for (ArmorShot& s : s_shots)
	{
		if (s.active)
			continue;
		s = {};
		s.active = true;
		s.flip = flip;
		s.startPhase = true;
		s.x = x;
		s.y = y;
		s.vx = (flip ? -1.0f : 1.0f) * playerVel;
		s.life = ARMOR_SHOT_LIFE_TICKS;
		s.startTicks = ARMOR_SHOT_START_TICKS;
		animPlay(s.anim, SPACE_ARMOR_SHOT_HIT);
		audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
		cameraShake(1.0f);
		return;
	}
}

void spaceArmorShotsUpdate(float dt)
{
	for (ArmorShot& s : s_shots)
	{
		if (!s.active)
			continue;
		if (--s.life <= 0)
		{
			s.active = false;
			continue;
		}
		if (s.hit)
		{
			advance(s.anim);
			if (--s.hitTicks <= 0)
				s.active = false;
			continue;
		}
		if (s.startPhase && --s.startTicks <= 0)
		{
			s.startPhase = false;
			s.vx = (s.flip ? -1.0f : 1.0f) * ARMOR_SHOT_SPEED;
			animPlay(s.anim, SPACE_ARMOR_SHOT_FLY);
		}
		const float fromX = s.x;
		const float toX = s.x + s.vx * dt;
		float impactX = toX;
		// CapsuleShape2D rotated 90 deg: radius 6, height 26 -> halfW 13, halfH 6.
		const SpaceShotHit res = weaponsHitSpaceArmorShot(fromX, toX, s.y, 13.0f, 6.0f,
		                                                  ARMOR_SHOT_DAMAGE, ARMOR_SHOT_BOSS_DAMAGE,
		                                                  s.gimmickHits, impactX);
		if (res == SpaceShotHit::Protected || res == SpaceShotHit::Stopped)
		{
			s.x = impactX + 8.0f;
			s.vx = 0.0f;
			s.hit = true;
			s.hitTicks = ARMOR_SHOT_HIT_TICKS;
			animPlay(s.anim, res == SpaceShotHit::Protected ? SPACE_ARMOR_SHOT_PROTECTED : SPACE_ARMOR_SHOT_HIT);
			cameraShake(0.7f);
			continue;
		}
		s.x = toX;
		if (!enemyNearView(s.x, s.y, 64.0f))
		{
			s.active = false;
			continue;
		}
		advance(s.anim);
	}
}

void spaceArmorShotsDraw(float ox, float oy)
{
	const bool useLights = lighting::waterLightsActive();
	bool tinted = false;
	for (const ArmorShot& s : s_shots)
	{
		if (!s.active)
			continue;
		// AnimatedSprite2D at (-7, 0) relative to SpaceArmorShot.
		const float x = s.x - 7.0f + ox, y = s.y + oy;
		if (!useLights)
		{
			drawClip(s.anim, x, y, s.flip);
			continue;
		}
		if (!tinted)
		{
			lighting::beginWaterScaledTint();
			C2D_SetTintMode(C2D_TintMult);
			tinted = true;
		}
		const auto self = lightForShot(s, spaceArmorShotSelfLight, spaceArmorShotSelfLightFlicker);
		drawLitClip<2>(s.anim, x, y, ox, oy, s.flip, SPACE_ARMOR_SHOT_SPRITE_MASK, 255, space::ambientGain(),
		               [&](lighting::BeamColor& color, float wx, float wy) {
			               self.sample(color, wx, wy, SPACE_ARMOR_SHOT_SPRITE_MASK);
		               });
	}
	if (tinted)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

}
