/* Ride Armor #37, the controllable mech of scripts/Player/ride_armor.gd.
 *
 * The armor is one enemy-pool entry that normally stands parked.  When X walks into it, X is
 * hidden and locked by the stage hooks while this file reads the buttons itself: it walks, dashes,
 * jumps and punches like the original, takes the damage X would take, and X steps out with
 * Up + Jump.  Nothing here touches player.cpp: X is only placed on the armor every frame.
 */
#include <math.h>
#include <stdint.h>

#include "audio.h"
#include "camera.h"
#include "character_swap.h"
#include "dialog.h"
#include "game_state.h"
#include "ride_armor.h"
#include "snow_enemy_internal.h"
#include "snow_gimmicks.h"
#include "snow_stage.h"
#include "vfx.h"

namespace {

const rideArmor::StageHooks SNOW_HOOKS = {
	snow::doorActive, snow::gimmicks::damagePlayer,
	[](float left, float top, float right, float bottom, uint32_t* hits, int damage) {
		snow::gimmicks::punch(left, top, right, bottom, hits[0], damage);
	},
	nullptr,
	nullptr,
};
const rideArmor::StageHooks* s_stage = &SNOW_HOOKS;

}

void rideArmor::bindStage(const StageHooks* hooks)
{
	s_stage = hooks ? hooks : &SNOW_HOOKS;
}

bool rideArmor::canBoard(const Player& player, bool overlaps, bool& showHint, bool allowWalking)
{
	// Godot keeps its normal walking player in the "idle" gameplay state.
	const bool ready = overlaps && (player.state == PLAYER_IDLE ||
	                               (allowWalking && player.state == PLAYER_RUN && player.onGround));
	const bool zero = gameStateIsZeroActive();
	if (!showHint && ready && zero)
		audioPlaySfx(SFX_INTRO_DATA_SCREEN);
	showHint = ready && zero;
	return ready && !zero;
}

void rideArmor::drawCel(C2D_Image image, const Cel& cel, float x, float y, bool flip,
                        const C2D_ImageTint* tint)
{
	if (!image.subtex)
		return;
	const float side = flip ? -1.0f : 1.0f;
	const float left = roundf(x) + (cel.centerX2 * side - image.subtex->width) * 0.5f;
	const float top = roundf(y) + (cel.centerY2 - image.subtex->height) * 0.5f;
	C2D_DrawImageAt(image, roundf(left), roundf(top), 0.0f, tint, side, 1.0f);
}

void rideArmor::drawPilot(const Cel (&layers)[PILOT_LAYERS], C2D_Image (*image)(int),
                          float x, float y, bool flip, const C2D_ImageTint* tint)
{
	// Child sprite order of RideArmorSprite in both Godot scenes.
	constexpr u32 upgrades[] = { UPGRADE_HELMET, UPGRADE_ARM, UPGRADE_CHEST,
	                             UPGRADE_CHEST2, UPGRADE_HADOUKEN };
	for (int i = 0; i < PILOT_LAYERS; ++i)
	{
		const Cel& cel = layers[i];
		if (cel.rect >= 0 && (gameState.upgradesUnlocked & upgrades[i]))
			drawCel(image(cel.rect), cel, x, y, flip, tint);
	}
}

namespace snow { namespace enemies {
namespace {

constexpr WalkerBody BODY = { 13.0f, 66, 0.0f, 0.0f, false, 0 };
constexpr float CENTER_X = 25.0f;        // the sprite sits 25 px right of the node origin
constexpr float SPEED = 90.0f;
constexpr float DASH_SPEED = 210.0f;
constexpr float DASH_DISTANCE = 210.0f;
constexpr float JUMP_VELOCITY = -230.0f;
constexpr float JUMP_HEIGHT = 5.0f;
constexpr float GRAVITY = 550.0f;
constexpr float MAX_FALL = 500.0f;
constexpr float X_OFFSET = 6.0f;         // X's origin lies 19 px right of the node, the armor 25
constexpr float STEP_DT = 1.0f / 60.0f;
constexpr int MAX_HEALTH = 32;           // GameManager.RIDE_ARMOR_MAX_HEALTH
constexpr int INVULN_TICKS = 150;        // takingDamageTimer 2.5 s
constexpr int DYING_TICKS = 600;         // dyingTimer 10 s
constexpr int REBOARD_TICKS = 60;        // activateTimer
constexpr int DASH_POSSIBLE_TICKS = 9;   // dashPossibleTimer 0.15 s
constexpr int COMBO_TICKS = 8;           // RIDE_ARMOR_COMBO_WINDOW 140 ms
constexpr int PUNCH_DAMAGE = 16;
constexpr int PROBE_HP = 1000;

struct PunchBox { float right, left, dy; };
constexpr PunchBox PUNCH_BOXES[3][3] = {
	{ { 34.0f, 15.0f, -29.0f }, { 62.0f, -12.0f, -31.0f }, { 66.0f, -16.0f, -31.0f } },
	{ { 35.0f, 15.0f, -26.0f }, { 62.0f, -12.0f, -27.0f }, { 66.0f, -16.0f, -27.0f } },
	{ { 32.0f, 15.0f, -39.0f }, { 62.0f, -12.0f, -40.0f }, { 66.0f, -16.0f, -40.0f } },
};

struct Ride
{
	bool boarded, dying, flip, dashing, dashJump, jumping, punching, showHint;
	bool dashPossible, jumpPossible, releaseRequired, blocked;
	int dir, health, invuln, dyingTicks, cooldown, dashTimer, upAge, jumpAge, smokeTick, stepFrame;
	float dashStartX, jumpStartY, playerX;
	uint32_t punchHits, gimmickHits[rideArmor::PUNCH_HIT_WORDS];
	PlayerInput input;
};
Ride s_ride;

void freshRide()
{
	s_ride = {};
	s_ride.health = MAX_HEALTH;
	s_ride.dashPossible = s_ride.jumpPossible = true;
	s_ride.upAge = s_ride.jumpAge = 99;
}

Enemy* findArmor()
{
	for (Enemy& e : enemyPool)
		if (e.active && e.type == ENEMY_RIDE_ARMOR)
			return &e;
	return nullptr;
}

void land(Enemy& e)
{
	animPlay(e.anim, RIDE_ARMOR_LANDING);
	audioPlaySfx(SFX_SUIT_LAND);
	cameraShake(1.5f);
	smoke(e.x - 10.0f, e.y);
	smoke(e.x + 10.0f, e.y, true);
	s_ride.jumping = false;
}

void punchHit(const Enemy& self, int anim, int frame)
{
	const int kind = anim == RIDE_ARMOR_PUNCH ? 0 : anim == RIDE_ARMOR_DASH_PUNCH ? 1 : 2;
	const int part = frame == 2 ? 2 : (frame == 1 || frame == 3) ? 1 : 0;
	const PunchBox& box = PUNCH_BOXES[kind][part];
	const float px = self.x - CENTER_X + (s_ride.flip ? box.left : box.right);
	const float py = self.y + box.dy;
	if (s_stage->punch)
		s_stage->punch(px - 8.0f, py - 8.0f, px + 8.0f, py + 8.0f, s_ride.gimmickHits, PUNCH_DAMAGE);
	for (int i = 0; i < MAX_ENEMIES; ++i)
	{
		Enemy& target = enemyPool[i];
		if (&target == &self || !enemyCanBeHit(target) || (s_ride.punchHits >> i & 1u))
			continue;
		const EnemyHurtBox hurt = enemyHurtBox(target);
		if (fabsf(hurt.x - px) < hurt.halfW + 8.0f && fabsf(hurt.y - py) < hurt.halfH + 8.0f)
		{
			s_ride.punchHits |= 1u << i;
			audioPlaySfx(SFX_VILE_PUNCH);
			enemyHit(target, PUNCH_DAMAGE);
		}
	}
}

void updatePunch(Enemy& e)
{
	Ride& r = s_ride;
	const int id = e.anim.id;
	if (id == RIDE_ARMOR_JUMP_PUNCH && e.grounded && e.vy >= 0.0f)
	{
		r.punching = false;
		land(e);
	}
	else if (id == RIDE_ARMOR_PUNCH || id == RIDE_ARMOR_DASH_PUNCH || id == RIDE_ARMOR_JUMP_PUNCH)
	{
		if (e.anim.frame >= 5)
		{
			r.punching = false;
			if (id == RIDE_ARMOR_PUNCH)
				animPlay(e.anim, RIDE_ARMOR_IDLE);
			else
			{
				animPlay(e.anim, id == RIDE_ARMOR_DASH_PUNCH ? RIDE_ARMOR_DASH : RIDE_ARMOR_JUMP);
				e.anim.frame = 2;
			}
		}
		else
			punchHit(e, id, e.anim.frame);
	}
	else
		r.punching = false;
}

void updateAnimation(Enemy& e)
{
	Ride& r = s_ride;
	const int id = e.anim.id;
	if (id == RIDE_ARMOR_JUMP && e.grounded && e.vy >= 0.0f)
		land(e);
	else if (id == RIDE_ARMOR_LANDING && e.anim.frame == 6)
		animPlay(e.anim, RIDE_ARMOR_IDLE);
	else if (e.grounded && r.dir == 0 && id != RIDE_ARMOR_LANDING && id != RIDE_ARMOR_END_DASH &&
	         !r.dashing && !r.jumping)
		animPlay(e.anim, RIDE_ARMOR_IDLE);
	else if (e.grounded && r.dir != 0 && id != RIDE_ARMOR_LANDING && !r.jumping)
	{
		animPlay(e.anim, RIDE_ARMOR_WALK);
		if ((e.anim.frame == 2 || e.anim.frame == 6) && e.anim.frame != r.stepFrame)
			audioPlaySfx(e.anim.frame == 2 ? SFX_SUIT_LAND : SFX_HEAVY_STEP);
	}
	else if (id == RIDE_ARMOR_END_DASH && e.anim.frame == 3)
		animPlay(e.anim, RIDE_ARMOR_IDLE);
	r.stepFrame = e.anim.id == RIDE_ARMOR_WALK ? e.anim.frame : -1;
}

void steer(Enemy& e, const PlayerInput& in, float slow)
{
	Ride& r = s_ride;
	if (r.punching && e.grounded)
	{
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
			animPlay(e.anim, RIDE_ARMOR_END_DASH);
			e.vx = 0.0f;
		}
	}
	else if (r.dashing && !e.grounded && !r.dashJump)
	{
		r.dashing = false;
		r.dashJump = true;
		r.dashPossible = true;
		r.releaseRequired = in.dashHeld;
		animPlay(e.anim, RIDE_ARMOR_JUMP);
		e.anim.frame = 2;
		e.vx = 0.0f;
	}
	else if (r.dashing && r.blocked && !r.dashJump)
	{
		r.dashing = false;
		r.releaseRequired = in.dashHeld;
		e.vx = 0.0f;
		startDashTimer();
		if (e.anim.id == RIDE_ARMOR_DASH)
			animPlay(e.anim, RIDE_ARMOR_END_DASH);
	}
	else if ((in.dashHeld || in.dashPressed) && !r.dashing && r.dashPossible && !r.releaseRequired &&
	         !r.punching && e.grounded)
	{
		r.dir = 0;
		r.dashPossible = false;
		animPlay(e.anim, RIDE_ARMOR_DASH);
		r.dashing = true;
		audioPlaySfx(SFX_VILE_DASH);
		r.dashStartX = e.x;
		e.vx = heading;
	}
	else if (r.dashing && fabsf(r.dashStartX - e.x) < DASH_DISTANCE)
	{
		if (++r.smokeTick % 6 == 0)
			smoke(e.x - (r.flip ? -25.0f : 25.0f), e.y, r.flip);
		e.vx = heading;
	}
	else if (r.dashing)
	{
		r.dashing = false;
		r.releaseRequired = true;
		animPlay(e.anim, RIDE_ARMOR_END_DASH);
		e.vx = 0.0f;
		startDashTimer();
	}
}

void jump(Enemy& e, const PlayerInput& in, float slow)
{
	Ride& r = s_ride;
	const bool held = in.jumpHeld || in.jumpPressed;
	// move_and_slide applies the gravity of this frame on top, so the launch speed is pre-compensated.
	const float launch = JUMP_VELOCITY - GRAVITY * STEP_DT;
	if (held && r.jumpPossible && e.grounded)
	{
		if (!r.punching)
		{
			if (r.dashing)
			{
				r.dashJump = true;
				r.dashing = false;
				e.vx = (r.flip ? -1.0f : 1.0f) * DASH_SPEED / slow;
				startDashTimer();
			}
			r.jumpStartY = e.y;
			r.jumpPossible = false;
			r.jumping = true;
			audioPlaySfx(SFX_SUIT_JUMP);
			e.vy = launch;
			animPlay(e.anim, RIDE_ARMOR_JUMP);
		}
	}
	else if (held && r.jumping)
	{
		if (fabsf(r.jumpStartY - e.y) < JUMP_HEIGHT)
			e.vy = launch;
		else
			r.jumping = false;
	}
	else if (!held && !e.grounded && e.vy < 0.0f)
		e.vy = 0.0f;
}

void punch(Enemy& e, const PlayerInput& in)
{
	Ride& r = s_ride;
	if (!in.shotPressed || r.punching)
		return;
	r.punching = true;
	r.punchHits = 0;
	for (uint32_t& word : r.gimmickHits)
		word = 0;
	animPlay(e.anim, !e.grounded ? RIDE_ARMOR_JUMP_PUNCH : r.dashing ? RIDE_ARMOR_DASH_PUNCH : RIDE_ARMOR_PUNCH);
}

void tickControls(Enemy& e, const PlayerInput& in, float slow)
{
	Ride& r = s_ride;
	if (e.grounded)
	{
		if (!r.jumping)
			r.dashJump = false;
		if (!in.jumpHeld)
			r.jumpPossible = true;
	}
	const bool sittingUp = e.anim.id == RIDE_ARMOR_SIT_UP;
	if (r.punching)
		updatePunch(e);
	else if (!sittingUp)
		updateAnimation(e);

	if (sittingUp)
	{
		if (e.anim.frame >= 5)
			animPlay(e.anim, RIDE_ARMOR_IDLE);
		return;
	}
	steer(e, in, slow);
	dash(e, in, slow);
	jump(e, in, slow);
	punch(e, in);
}

void board(Enemy& e, Player& player)
{
	Ride& r = s_ride;
	r.boarded = true;
	r.upAge = r.jumpAge = 99;
	animPlay(e.anim, RIDE_ARMOR_SIT_UP);
	audioPlaySfx(SFX_RIDE_ARMOR_ACTIVATE);
	audioSetChargeLoop(false);
	gameStateSetWeapon(WEAPON_BUSTER);
	player.vx = player.vy = 0.0f;
	player.ladder = 0;
}

void stepOut(Enemy& e, Player& player, bool voluntary = true)
{
	Ride& r = s_ride;
	r.boarded = false;
	r.dir = 0;
	r.dashing = r.dashJump = r.jumping = r.punching = false;
	e.vx = 0.0f;
	if (e.vy < 0.0f)
		e.vy = 0.0f;
	player.x = e.x - X_OFFSET;
	player.y = e.y - 36.0f;
	player.vx = 0.0f;
	player.vy = PLAYER_JUMP_VELOCITY; // player.gd: jump_out_of_ride_armor forces a full jump next frame
	player.jumping = 1;
	player.jumpPossible = 0;
	player.onGround = 0;
	audioPlaySfx(SFX_JUMP);
	player.facing = r.flip ? -1 : 1;
	player.state = PLAYER_JUMP;
	r.cooldown = REBOARD_TICKS;
	animPlay(e.anim, RIDE_ARMOR_SIT_DOWN);
	if (voluntary)
		audioPlaySfx(SFX_RIDE_ARMOR_DEACTIVATE);
	gameStateSetWeapon(WEAPON_BUSTER);
}

void destroyArmor(Enemy& e, Player& player)
{
	if (s_ride.boarded)
		stepOut(e, player, false);
	enemyKill(e, false);
}

void updateDying(Enemy& e, Player& player)
{
	const int elapsed = ++s_ride.dyingTicks;
	if (elapsed >= DYING_TICKS)
		destroyArmor(e, player);
	else if (elapsed % ENEMY_DEATH_BURST_TICKS == 0)
		enemySpawnDeathBursts(e.x - CENTER_X, e.y, 25, 20);
}

} // namespace

const EnemyDef RIDE_ARMOR_DEF = {
	.hp = 1, .contactDamage = 0,
	.init = [](Enemy& e, const Player&) {
		freshRide();
		e.x += CENTER_X;
		e.dir = 1;
		animPlay(e.anim, RIDE_ARMOR_PARKED);
		enemySnapWalker(e.x, e.y, e.grounded, 1, BODY);
	},
	.update = [](Enemy&, const Player&, float) {},
	.hurtBox = hiddenBox,
	.debris = [](const Enemy& e) {
		enemySpawnDebrisParts(e.x - CENTER_X, e.y, rideArmorDebris, DEBRIS_SNOW_ENEMIES);
	},
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		C2D_ImageTint blink;
		const C2D_ImageTint* tint = c.tint;
		const int phase = s_ride.dying ? s_ride.dyingTicks : s_ride.invuln;
		const bool blinking = (s_ride.dying || s_ride.invuln > 0) && (phase / 2) % 2 == 0;
		const bool snowLight = s_stage == &SNOW_HOOKS && gameState.lightsEnabled;
		if (snowLight)
		{
			C2D_Flush();
			C2D_SetTintMode(C2D_TintMult);
			C2D_PlainImageTint(&blink, C2D_Color32(snowRideArmorTint[0], snowRideArmorTint[1],
			                                      snowRideArmorTint[2], blinking ? 76 : 255), 1.0f);
			tint = &blink;
		}
		else if (blinking)
		{
			C2D_AlphaImageTint(&blink, 0.3f);
			tint = &blink;
		}
		C2D_Image litFrame = {};
		const int step = clips[e.anim.id].start + e.anim.frame - rideArmorStepStart;
		if (s_stage->litFrame && gameState.lightsEnabled)
			litFrame = s_stage->litFrame(step, s_ride.flip);
		const float y = c.y - 32.0f;
		drawClip(e.anim, c.x, y, s_ride.flip, tint, litFrame);
		if (s_ride.boarded)
			rideArmor::drawPilot(rideArmorPilot[step], image, c.x, y, s_ride.flip, tint);
		if (snowLight)
		{
			C2D_Flush();
			C2D_SetTintMode(C2D_TintSolid);
		}
		if (!s_ride.boarded && s_ride.showHint && gameStateIsZeroActive())
			rideArmor::drawCel(image(rideArmorHint.rect), rideArmorHint, c.x, y, false);
	},
	// ride_armor.gd only frees itself from _physics_process, which never runs while it is parked off screen.
	.stayInRange = [](const Enemy&) { return true; },
	.drawMargin = 80.0f, .fixedFacing = true, .clearsSpawn = true, .noDrop = true,
	.customDeathDebris = true,
};

void rideReset()
{
	freshRide();
}

bool rideBoarded()
{
	return s_ride.boarded;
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
		return;
	}
	if (player.hp <= 0)
		return;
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
	const bool door = s_stage->doorActive(&doorDirection, &doorWalking);
	const PlayerInput none = {};
	const PlayerInput& in = r.boarded && !door ? r.input : none;

	if (r.boarded)
	{
		e->x += player.x - r.playerX; // the walk through a door moves X, the armor follows
		const bool exitCombo = (in.upPressed && r.jumpAge <= COMBO_TICKS) ||
		                       (in.jumpPressed && r.upAge <= COMBO_TICKS);
		if (in.upPressed)
			r.upAge = 0;
		if (in.jumpPressed)
			r.jumpAge = 0;
		if (exitCombo && !r.punching)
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
		if (rideArmor::canBoard(player, overlaps, r.showHint, s_stage == &SNOW_HOOKS))
			board(*e, player);
	}
	else
	{
		r.showHint = false;
		e->vx = 0.0f;
	}

	r.blocked = enemyMoveWalker(e->x, e->y, e->vy, e->grounded, r.flip ? -1 : 1, e->vx, STEP_DT, BODY,
	                            false, true, GRAVITY, MAX_FALL);
	if (s_stage->touchesLethalTerrain && s_stage->touchesLethalTerrain(e->x, e->y, BODY.halfW, BODY.height))
	{
		destroyArmor(*e, player);
		return;
	}
	advance(e->anim);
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
	// Hurt a copy of X at two heights, so the whole 66 px tall armor can be hit.
	int worst = 0;
	for (int level = 0; level < 2; ++level)
	{
		Player probe = player;
		probe.hp = probe.maxHp = PROBE_HP;
		probe.invulnTimer = 0;
		probe.x = e->x;
		probe.y = e->y - 36.0f * level;
		s_stage->damage(&probe);
		enemySystemDamagePlayer(&probe);
		worst = worst > PROBE_HP - probe.hp ? worst : PROBE_HP - probe.hp;
	}
	if (worst == 0)
		return;
	r.health -= worst;
	r.invuln = INVULN_TICKS;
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
	// health_bar_ride_armor.tscn: the 14x84 frame, pips of 8x3 every 2 px from the bottom.
	const float x = viewX + 29.0f, y = viewY + 10.0f;
	C2D_DrawImageAt(image(rideBarRect), x, y, 0.2f, nullptr);
	for (int i = 0; i < s_ride.health; ++i)
		C2D_DrawImageAt(image(ridePipRect), x + 3.0f, y + 65.0f - 2.0f * (float)i, 0.2f, nullptr);
}

} }
