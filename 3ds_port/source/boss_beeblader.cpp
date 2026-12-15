#include <math.h>
#include <stdint.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "boss_beeblader_data.h"
#include "camera.h"
#include "props.h"
#include "stage.h"
#include "tex_loader.h"
#include "vfx.h"
#include "weapons.h"

namespace {

enum class Phase { Dormant, Entering, Combat, Dying, BreakingBridge, Defeated };

constexpr int MAX_SHOTS = 2; // One every 1.5 s with a lifetime of 2.5 s.
constexpr int MAX_HP = 48;
// Intro Normal applies a minimum of 3, then halves and rounds up.
constexpr int CONTACT_DAMAGE = 3; // Godot base damage 6.
constexpr int GUN_DAMAGE = 2;     // Godot base damage 2.
constexpr int SHOT_DAMAGE = 2;    // Godot base damage 2.
constexpr int ENTRY_TICKS = 46;
constexpr int SHOT_INTERVAL = 90;
constexpr int GUN_INTERVAL = 240;
constexpr int DEATH_TICKS = 108;
constexpr float SHOT_RADIUS = 3.0f;
constexpr WorldRect HULL = { -30.5f, -36.75f, 53.5f, 32.75f };
constexpr WorldRect ROTOR = { -68.0f, -48.0f, 53.0f, -40.0f };

struct Playback
{
	int frame, ticks;
};

struct BeeBlader
{
	Phase phase;
	int hp, phaseTicks, flash;
	int shotTimer, machineTimer;
	bool firedAngled, machineOn, started;
	float x, y, pushBack;
	Playback body, rotor, machine;
};

struct Shot
{
	int life;
	bool angled;
	float x, y, vx, vy, spawnY;
};

BeeBlader s_boss;
Shot s_shots[MAX_SHOTS];
uint32_t s_random;
C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(beeRects) / sizeof(beeRects[0])];
int s_smoke, s_spark;

void advance(Playback& anim, BeeAnim id)
{
	const BeeClip& clip = beeClips[id];
	if (++anim.ticks < beeFrames[clip.start + anim.frame].ticks)
		return;
	anim.ticks = 0;
	if (anim.frame + 1 < clip.count)
		++anim.frame;
	else if (clip.loop)
		anim.frame = 0;
}

float cubic(float before, float from, float to, float after, float t)
{
	return from + 0.5f * t * (to - before + t * (2.0f * before - 5.0f * from +
	       4.0f * to - after + t * (3.0f * (from - to) + after - before)));
}

float hoverY(int tick)
{
	// The looping default animation has keys at 0, 46, 138 and wraps at 180.
	if (tick < 46)
		return cubic(-13.0f, 0.0f, 10.0f, -13.0f, tick / 46.0f);
	if (tick < 138)
		return cubic(0.0f, 10.0f, -13.0f, 0.0f, (tick - 46) / 92.0f);
	return cubic(10.0f, -13.0f, 0.0f, 10.0f, (tick - 138) / 42.0f);
}

float deathY(float time)
{
	constexpr float rise = 0.53204334f;
	constexpr float drop = 1.7367647f;
	if (time < rise)
		return cubic(0.0f, 0.0f, -32.0f, 50.0f, time / rise);
	return cubic(0.0f, -32.0f, 50.0f, 50.0f, fminf((time - rise) / (drop - rise), 1.0f));
}

float randomBetween(float low, float high)
{
	s_random = s_random * 1664525u + 1013904223u;
	return low + (high - low) * ((s_random >> 16) / 65535.0f);
}

void explosionBurst(int count, float left, float right, float height)
{
	for (int i = 0; i < count; ++i)
	{
		const float x = s_boss.x + randomBetween(left, right);
		const float y = s_boss.y + randomBetween(-height, height) - 30.0f;
		vfxSpawnExplosion(x, y, (i & 1) && count == 2);
	}
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
}

void finishCrash(const Player& player)
{
	audioStopLoops();
	audioPlaySfx(SFX_BOSS_CRASH);
	explosionBurst(6, -40.0f, 50.0f, 30.0f);
	const float dx = player.x - s_boss.x;
	const float dy = player.y - PLAYER_HITBOX_HEIGHT * 0.5f - (s_boss.y - 10.0f);
	if (dx * dx + dy * dy <= 300.0f * 300.0f)
	{
		for (const BeeDebris& part : beeDebris)
			vfxSpawnDebris(part.rect, s_boss.x + part.x, s_boss.y + part.y,
			               part.direction, DEBRIS_BEE_BLADER);
	}
	propsBreakBeeBridge();
	// _explode emits break_long_bridge, which restores CameraZoneNode3 in Godot.
	cameraSetEncounterZone(nullptr, BEE_REPLACED_ZONE);
	cameraShake(6.0f);
	s_boss.phase = Phase::BreakingBridge;
}

void fireShot()
{
	audioPlaySfx(SFX_VILE_SHOT);
	for (Shot& shot : s_shots)
	{
		if (shot.life > 0)
			continue;
		s_boss.firedAngled = !s_boss.firedAngled;
		const float y = s_boss.y + 14.0f;
		shot = { 150, s_boss.firedAngled, s_boss.x - 19.5f, y, 0.0f, 0.0f, y };
		for (int i = 0; i < 4; ++i)
		{
			const float vx = randomBetween(-90.0f, -20.0f);
			const float vy = randomBetween(-80.0f, -12.0f);
			vfxSpawn(s_spark, s_boss.x - 19.0f, s_boss.y + 10.0f, vx, vy, i & 1, 0.25f);
		}
		return;
	}
}

void burstShot(Shot& shot)
{
	shot.life = 0;
	vfxSpawnExplosion(shot.x, shot.y - 13.0f);
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
}

void updateShots(float dt)
{
	for (Shot& shot : s_shots)
	{
		if (shot.life <= 0)
			continue;
		shot.vx += (-175.0f - shot.vx) * 0.1f;
		if (shot.angled)
			shot.vy += 45.0f * dt;
		shot.x += shot.vx * dt;
		shot.y += shot.vy * dt;
		if (--shot.life == 0 || stageBoxSolid(shot.x - SHOT_RADIUS, shot.y - SHOT_RADIUS,
		                                    shot.x + SHOT_RADIUS, shot.y + SHOT_RADIUS))
			burstShot(shot);
		else if (shot.life % 5 == 0)
			vfxSpawn(s_smoke, shot.x + 4.0f, shot.y + 3.0f, 0.0f, -12.0f, 0, 0.4f);
	}
}

bool gunHitsPlayer(float dx, float dy)
{
	// Separating axes for Godot's 10.298279 x 38.10643 rectangle, rotated 0.6928957 rad.
	constexpr float c = 0.76939956f;
	constexpr float s = 0.63876781f;
	constexpr float w = 10.298279f * 0.5f, h = 38.10643f * 0.5f;
	constexpr float pw = PLAYER_HITBOX_WIDTH * 0.5f, ph = PLAYER_HITBOX_HEIGHT * 0.5f;
	return fabsf(dx) < pw + c * w + s * h && fabsf(dy) < ph + s * w + c * h &&
	       fabsf(c * dx + s * dy) < w + c * pw + s * ph &&
	       fabsf(c * dy - s * dx) < h + s * pw + c * ph;
}

bool overlapsHeight(const Player& player, const WorldRect& wall)
{
	return player.y > wall.top && player.y - PLAYER_HITBOX_HEIGHT < wall.bottom;
}

void drawFrame(BeeAnim id, int frame, float x, float y, const C2D_ImageTint* tint = nullptr)
{
	const BeeFrame& step = beeFrames[beeClips[id].start + frame];
	if (step.rect < 0)
		return;
	const C2D_Image image = beeBladerImage(step.rect);
	C2D_DrawImageAt(image, floorf(x + (step.centerX2 - image.subtex->width) * 0.5f),
	                floorf(y + (step.centerY2 - image.subtex->height) * 0.5f), 0.0f, tint);
}

} // namespace

bool beeBladerLoad()
{
	if (!texLoad("romfs:/boss_beeblader.t3x", s_texture, TextureMemory::Vram))
		return false;
	for (unsigned i = 0; i < sizeof(beeRects) / sizeof(beeRects[0]); ++i)
	{
		const BeeRect& rect = beeRects[i];
		s_subtextures[i] = {
			(u16)rect.w, (u16)rect.h,
			(float)rect.x / BEE_ATLAS_SIZE, 1.0f - (float)rect.y / BEE_ATLAS_SIZE,
			(float)(rect.x + rect.w) / BEE_ATLAS_SIZE, 1.0f - (float)(rect.y + rect.h) / BEE_ATLAS_SIZE
		};
	}
	s_smoke = vfxFindAnim("dashSmoke");
	s_spark = vfxFindAnim("wallSpark");
	return true;
}

void beeBladerExit()
{
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
}

void beeBladerReset(bool pastEncounter)
{
	audioStopLoops();
	s_boss = {};
	s_boss.phase = pastEncounter ? Phase::Defeated : Phase::Dormant;
	s_boss.hp = pastEncounter ? 0 : MAX_HP;
	s_boss.x = BEE_SPAWN_X;
	s_boss.y = BEE_SPAWN_Y - 532.0f;
	s_random = 0x16730AFFu;
	for (Shot& shot : s_shots)
		shot = {};
	cameraSetEncounterZone(nullptr, BEE_REPLACED_ZONE);
}

void beeBladerUpdate(Player& player, float dt)
{
	updateShots(dt);
	if (s_boss.phase == Phase::Dormant && player.hp > 0 && player.x - PLAYER_GODOT_X_OFFSET > BEE_TRIGGER_X &&
	    player.x - PLAYER_GODOT_X_OFFSET < BEE_SPAWN_X + 200.0f)
	{
		s_boss.phase = Phase::Entering;
		s_boss.started = true;
		s_boss.y = BEE_SPAWN_Y - 400.0f;
		// CameraZoneNode3 is replaced by BeeBladerBattleZone during the fight.
		cameraSetEncounterZone(&BEE_BATTLE_ZONE, BEE_REPLACED_ZONE);
		return;
	}
	if (s_boss.phase == Phase::BreakingBridge && !propsBeeBridgeFalling())
		s_boss.phase = Phase::Defeated;
	if (s_boss.phase != Phase::Entering && s_boss.phase != Phase::Combat && s_boss.phase != Phase::Dying)
		return;

	{
		const float dx = fabsf(player.x - s_boss.x);
		const float volume = 1.0f - dx / 420.0f;
		audioSetLoop(SFX_ROTOR_LOOP, s_boss.phase != Phase::Dying && volume > 0.0f);
		audioSetLoopVolume(SFX_ROTOR_LOOP, volume);
		audioSetLoop(SFX_GUN_LOOP, s_boss.phase == Phase::Combat && s_boss.machineOn && volume > 0.0f);
		audioSetLoopVolume(SFX_GUN_LOOP, volume);
	}
	advance(s_boss.body, BEE_BODY);
	advance(s_boss.rotor, BEE_ROTOR);
	if (s_boss.flash > 0)
		--s_boss.flash;
	const float target = 150.0f * (MAX_HP - s_boss.hp) / MAX_HP;
	s_boss.pushBack = fminf(s_boss.pushBack + 20.0f * dt, target);
	s_boss.x = BEE_SPAWN_X - s_boss.pushBack;
	++s_boss.phaseTicks;

	switch (s_boss.phase)
	{
		case Phase::Entering:
			s_boss.y = BEE_SPAWN_Y + cubic(-400.0f, -400.0f, 0.0f, 0.0f,
			                              fminf(s_boss.phaseTicks / 42.0f, 1.0f));
			if (s_boss.phaseTicks >= ENTRY_TICKS)
			{
				s_boss.phase = Phase::Combat;
				s_boss.phaseTicks = 0;
				s_boss.shotTimer = SHOT_INTERVAL;
				s_boss.machineTimer = GUN_INTERVAL;
			}
			break;
		case Phase::Combat:
			s_boss.phaseTicks %= 180;
			s_boss.y = BEE_SPAWN_Y + hoverY(s_boss.phaseTicks);
			if (--s_boss.shotTimer == 0)
			{
				fireShot();
				s_boss.shotTimer = SHOT_INTERVAL;
			}
			if (--s_boss.machineTimer == 0)
			{
				s_boss.machineOn = !s_boss.machineOn;
				s_boss.machine = {};
				s_boss.machineTimer = GUN_INTERVAL;
			}
			if (s_boss.machineOn)
				advance(s_boss.machine, BEE_MACHINE_GUN);
			break;
		case Phase::Dying:
			s_boss.y = BEE_SPAWN_Y + deathY(s_boss.phaseTicks * dt);
			if (s_boss.phaseTicks >= DEATH_TICKS)
				finishCrash(player);
			else if (s_boss.phaseTicks % 6 == 0)
				explosionBurst(2, -5.0f, 28.0f, 25.0f);
			break;
		default: break;
	}
}

bool beeBladerLocksControls()
{
	return s_boss.phase == Phase::Entering || s_boss.phase == Phase::BreakingBridge;
}

float beeBladerLimitPlayerX(const Player& player, float nextX)
{
	constexpr float halfW = PLAYER_HITBOX_WIDTH * 0.5f;
	const float left = BEE_LEFT_WALL.right + halfW;
	const float right = BEE_RIGHT_WALL.left - halfW;
	if (s_boss.started && player.x >= left && nextX < left && overlapsHeight(player, BEE_LEFT_WALL))
		return left;
	if (s_boss.phase != Phase::Defeated && s_boss.phase != Phase::BreakingBridge &&
	    player.x <= right && nextX > right && overlapsHeight(player, BEE_RIGHT_WALL))
		return right;
	return nextX;
}

void beeBladerDamagePlayer(Player& player)
{
	const float dx = player.x - s_boss.x;
	const float centerY = player.y - PLAYER_HITBOX_HEIGHT * 0.5f;
	const float dy = centerY - s_boss.y;
	const bool vulnerable = player.hp > 0 && !beeBladerLocksControls();
	constexpr float halfW = PLAYER_HITBOX_WIDTH * 0.5f, halfH = PLAYER_HITBOX_HEIGHT * 0.5f;
	if (vulnerable && s_boss.phase == Phase::Combat)
	{
		if (dx + halfW > HULL.left && dx - halfW < HULL.right &&
		    dy + halfH > HULL.top && dy - halfH < HULL.bottom)
			playerDamage(&player, CONTACT_DAMAGE, s_boss.x);
		else if (s_boss.machineOn && gunHitsPlayer(dx + 55.0f, dy - 36.0f))
			playerDamage(&player, GUN_DAMAGE, s_boss.x);
	}
	for (Shot& shot : s_shots)
	{
		if (shot.life <= 0 || player.hp <= 0)
			continue;
		const float x = fmaxf(0.0f, fabsf(player.x - shot.x) - halfW);
		const float y = fmaxf(0.0f, fabsf(centerY - shot.y) - halfH);
		if (x * x + y * y < SHOT_RADIUS * SHOT_RADIUS)
		{
			if (vulnerable)
				playerDamage(&player, SHOT_DAMAGE, s_boss.x);
			burstShot(shot);
		}
	}
}

void beeBladerTraceBuster(BusterSweep& sweep)
{
	if (s_boss.phase != Phase::Combat && s_boss.phase != Phase::Entering)
		return;
	const float x = s_boss.x, y = s_boss.y;
	if (sweep.y + sweep.halfH > y + HULL.top && sweep.y - sweep.halfH < y + HULL.bottom)
		sweep.test(x + HULL.left, y + HULL.top, x + HULL.right, y + HULL.bottom, BUSTER_BEE_BLADER, 0, false);
	else
		sweep.test(x + ROTOR.left, y + ROTOR.top, x + ROTOR.right, y + ROTOR.bottom, BUSTER_BEE_BLADER, 0, true);
}

int beeBladerBusterHp()
{
	return s_boss.hp;
}

void beeBladerApplyBuster(int damage, WeaponId weapon)
{
	/* No weakness is ported yet: the boss takes the damage the shot carries. */
	(void)weapon;
	audioPlaySfx(SFX_ENEMY_HIT);
	if (s_boss.flash == 0)
		s_boss.flash = 6;
	s_boss.hp -= damage;
	if (s_boss.hp > 0)
		return;
	s_boss.hp = 0;
	s_boss.phase = Phase::Dying;
	s_boss.phaseTicks = 0;
	s_boss.machineOn = false;
	audioStopLoops();
	explosionBurst(2, -5.0f, 28.0f, 25.0f);
}

C2D_Image beeBladerImage(int rect)
{
	return { &s_texture, &s_subtextures[rect] };
}

void beeBladerDraw(float offsetX, float offsetY)
{
	if (s_boss.phase == Phase::Entering || s_boss.phase == Phase::Combat || s_boss.phase == Phase::Dying)
	{
		const bool dying = s_boss.phase == Phase::Dying;
		const float x = s_boss.x + offsetX, y = s_boss.y + offsetY;
		const float detach = dying ? fminf(fmaxf((s_boss.phaseTicks / 60.0f - 0.5573787f) /
		                     (1.7666667f - 0.5573787f), 0.0f), 1.0f) : 0.0f;
		C2D_ImageTint flash;
		if (s_boss.flash > 0)
			C2D_PlainImageTint(&flash, C2D_Color32(222, 230, 255, 255), 0.60f);
		drawFrame(BEE_BODY, s_boss.body.frame, x - 0.5f, y, s_boss.flash > 0 ? &flash : nullptr);
		drawFrame(BEE_ROTOR, s_boss.rotor.frame, x - 7.5f, y - 44.0f - 306.0f * detach);
		if (s_boss.machineOn)
			drawFrame(BEE_MACHINE_GUN, s_boss.machine.frame, x - 58.5f, y + 40.0f);
	}
	for (const Shot& shot : s_shots)
	{
		if (shot.life > 0)
			drawFrame(shot.y > shot.spawnY + 11.0f ? BEE_SHOT_ANGLED : BEE_SHOT_STRAIGHT,
			          0, shot.x + offsetX, shot.y + offsetY);
	}
}

void beeBladerDrawBrokenBridge(float x, float y)
{
	drawFrame(BEE_BRIDGE_BROKEN, 0, x, y);
}
