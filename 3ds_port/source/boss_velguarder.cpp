#include "boss_velguarder.h"
#include "sigma4_boss_shots.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "camera.h"
#include "game_state.h"
#include "sigma4_progression.h"
#include "props.h"
#include "vfx.h"
#include "velguarder_boss_data.h"

namespace sigma4 {
namespace {

Tex3DS_SubTexture s_rects[sizeof(velguarderRects) / sizeof(*velguarderRects)];

}

BossAtlas velguarderAtlas = { {}, s_rects, velguarderSteps, velguarderClips, velguarderPoses };

namespace velguarder {
namespace {

enum class Action { Drop, Intro, Idle, Walk, WallApproach, Leap, Land, WallWalk, WallLeap, Hurt, Attack, Dying, Gone };

struct Guard
{
	BossBody body;
	SpriteAnim anim;
	Action action;
	int hp, dir, entryClear, previousAction, timer, shotTimer, invuln, stunCooldown;
	bool red, weak, firstAction;
	float angle;
};

Guard s_guards[COUNT];
int s_dead;
int s_hudTick, s_hudHp;
int s_pipStart[MAX_HP];
float s_playerX;
bool s_fighting;
constexpr int DEATH_BURST_INTERVAL = 18; // explosionTimer in velguarder.tscn, 0.3 seconds.
constexpr float DEATH_EXPLOSION_DEPTH = 0.11f;
constexpr int CONTACT_DAMAGE = 3;
constexpr int INVULN_TICKS = 42;
constexpr int WALL_RAY = 30;
constexpr int WALL_CONTACT = 16;
constexpr int SHOT_TICK_UNITS = 100;
// shotFireTimer is 0.05 s and shotIceTimer is 0.12 s at 60 Hz.
constexpr int FIRE_INTERVAL = 300, ICE_INTERVAL = 720;
constexpr float HALF_W = 14.0f, BODY_TOP = 0.0f, FEET = 14.0f;

int ticks(float seconds) { return int(std::round(seconds * 60.0f)); }
float jumpSpeed(const Guard& g) { return g.red ? -320.0f : -350.0f; }
float walkSpeed(const Guard& g) { return g.red ? 140.0f : 200.0f; }
WeaponId weakness(const Guard& g) { return g.red ? WEAPON_SNOW : WEAPON_FIRE; }

void idle(Guard& g)
{
	g.action = Action::Idle;
	g.timer = 6;
	g.body.vx = g.body.vy = g.angle = 0.0f;
	animPlay(g.anim, VG_IDLE);
}

void fall(Guard& g)
{
	g.action = Action::Leap;
	g.angle = g.body.vx = 0.0f;
	g.body.grounded = false;
	animPlay(g.anim, VG_LEAP);
}

bool attach(Guard& g, int dir)
{
	return bossAttachWall(g.body, dir, WALL_CONTACT, HALF_W, BODY_TOP, FEET);
}

void wallLeap(Guard& g)
{
	if (!attach(g, g.dir))
	{
		fall(g);
		return;
	}
	g.action = Action::WallLeap;
	g.dir = -g.dir;
	g.angle = g.body.vx = g.body.vy = 0.0f;
	animPlay(g.anim, VG_START_WALL_LEAP);
}

void choose(Guard& g)
{
	int next = 1; // velguarder.tscn first_action = "leap"
	if (!g.firstAction)
	{
		next = bossPick(2);
		if (next >= g.previousAction)
			++next;
	}
	g.firstAction = false;
	g.previousAction = next;
	if (next == 2)
	{
		g.action = Action::Attack;
		g.timer = 60;
		g.shotTimer = g.red ? FIRE_INTERVAL : ICE_INTERVAL;
		animPlay(g.anim, VG_START_ATTACK);
		return;
	}

	g.dir = s_playerX < g.body.x ? -1 : 1;
	if (bossWall(g.body, g.dir, WALL_RAY))
	{
		// The ray starts the approach. Apply the wall rotation only once the feet reach it.
		g.action = Action::WallApproach;
		g.body.vx = g.dir * walkSpeed(g);
		animPlay(g.anim, VG_WALK);
	}
	else if (next == 0)
	{
		g.action = Action::Walk;
		g.timer = ticks(bossRandom(0.4f, 1.2f));
		g.body.vx = g.dir * walkSpeed(g);
		animPlay(g.anim, VG_WALK);
	}
	else
	{
		g.action = Action::Leap;
		g.body.grounded = false;
		g.body.vx = -jumpSpeed(g) * g.dir + bossRandom(-10.0f, 10.0f);
		g.body.vy = jumpSpeed(g) + bossRandom(-20.0f, 20.0f);
		animPlay(g.anim, VG_START_LEAP);
	}
}

void deathBurst(float x, float y, float smokeY)
{
	constexpr SfxId sounds[] = { SFX_ENEMY_EXPLOSION, SFX_SPACE_PLATFORM_EXPLOSION_2, SFX_SPACE_PLATFORM_EXPLOSION_3 };
	vfxSpawnLitEnemyExplosion(x, y, bossPick(2) != 0, DEATH_EXPLOSION_DEPTH, gameState.lightsEnabled);
	spawnBossShot(BossShot::MediumSmoke, x, smokeY, bossPick(2));
	audioPlaySfx(sounds[bossPick(3)]);
	cameraShakeAt(1.2f, x, y - 30.0f, true);
}

void breakApart(Guard& g)
{
	static constexpr int PARTS[] = { 0, 1, 2, 2, 3, 3 };
	const float x = g.body.x, y = g.body.y;
	deathBurst(x, y, y);
	for (int i : PARTS)
	{
		const int dir = i == 1 || i == 2 ? g.dir : -g.dir;
		vfxSpawnDebris(velguarderDebris[i], x, y, dir, DEBRIS_VELGUARDER);
	}
	g.action = Action::Gone;
}

void step(Guard& g, float dt)
{
	if (g.action == Action::Gone)
		return;
	if (g.invuln > 0)
		--g.invuln;
	if (g.stunCooldown > 0)
		--g.stunCooldown;
	velguarderAtlas.advance(g.anim);

	BossBody& b = g.body;
	// Godot runs gravity before the action. The leap or rebound then replaces
	// velocity.y, so the authored impulse is intact on the launch frame.
	if (!b.grounded && g.action != Action::WallWalk && g.action != Action::WallLeap &&
	    g.action != Action::Dying)
		b.vy += 1050.0f * dt;
	switch (g.action)
	{
		case Action::Drop:
			// The left dog is instantiated inside the ceiling at y=-985.
			if (b.y < g.entryClear)
				b.y += b.vy * dt;
			else
				bossMove(b, dt, HALF_W, BODY_TOP, FEET);
			if (b.grounded)
			{
				g.action = Action::Intro;
				g.timer = 84;
				animPlay(g.anim, VG_IDLE);
				audioPlaySfx(SFX_ENEMY_SOUND1);
				cameraShakeAt(0.7f, b.x, b.y, true);
			}
			return;
		case Action::Intro:
			if (g.timer > 0 && --g.timer == 0)
			{
				animPlay(g.anim, VG_ATTACK);
				audioPlaySfx(SFX_VELGUARDER_HOWL);
			}
			if (g.timer == 0 && s_fighting)
				idle(g);
			return;
		case Action::Idle:
			if (b.grounded && --g.timer <= 0)
				choose(g);
			break;
		case Action::Walk:
			if (--g.timer == 0 || bossWall(b, g.dir, WALL_RAY))
				idle(g);
			break;
		case Action::WallApproach:
			if (attach(g, g.dir))
			{
				g.action = Action::WallWalk;
				g.timer = ticks(bossRandom(0.3f, 1.2f));
				g.angle = g.dir * -1.5707963f;
				b.vx = b.vy = 0.0f;
				b.grounded = false;
			}
			else if (!bossWall(b, g.dir, WALL_RAY))
				idle(g);
			break;
		case Action::Leap:
			if (g.anim.id == VG_START_LEAP && !b.grounded)
				animPlay(g.anim, bossPick(2) ? VG_LEAP : VG_SPIN);
			if (b.grounded)
			{
				g.action = Action::Land;
				b.vx = 0.0f;
				animPlay(g.anim, VG_END_LEAP);
			}
			else if (g.anim.id != VG_SPIN && bossWall(b, g.dir, WALL_CONTACT))
				wallLeap(g);
			break;
		case Action::Land:
			if (g.anim.frame >= 1)
				idle(g);
			break;
		case Action::WallWalk:
		{
			const float nextY = b.y - walkSpeed(g) * dt;
			// Rotating the Godot capsule puts its 14 px half-length along Y.
			// Its feet lie at x +/- 14 along the wall, so check that same column.
			const int foot = int(std::floor(b.x + g.dir * (FEET + 0.01f)));
			if (!worldSolidPixel(foot, int(std::floor(b.y))))
				fall(g);
			else if (--g.timer <= 0 || !worldSolidPixel(foot, int(std::floor(nextY))) ||
			         worldBoxSolid(b.x - (g.dir < 0 ? FEET : 0.0f), nextY - HALF_W,
			                       b.x + (g.dir > 0 ? FEET : 0.0f), b.y - HALF_W))
				wallLeap(g);
			else
				b.y = nextY;
			return;
		}
		case Action::WallLeap:
			if (!attach(g, -g.dir))
				fall(g);
			else if (g.anim.frame >= 3)
			{
				g.action = Action::Leap;
				b.vx = -jumpSpeed(g) * g.dir;
				b.vy = jumpSpeed(g) + bossRandom(-20.0f, 20.0f);
				b.grounded = false;
				animPlay(g.anim, VG_LEAP);
			}
			break;
		case Action::Hurt:
			if (b.grounded && g.anim.frame >= 2)
				idle(g);
			break;
		case Action::Attack:
			if (g.anim.id == VG_START_ATTACK && g.anim.frame >= 3)
			{
				animPlay(g.anim, VG_ATTACK);
				cameraShakeAt(0.7f, b.x, b.y, true);
				spawnBossShot(BossShot::DogFlash, std::round(b.x) + 18.0f * g.dir, std::round(b.y) - 6.0f);
			}
			if ((g.shotTimer -= SHOT_TICK_UNITS) <= 0)
			{
				if (g.anim.id == VG_ATTACK)
				{
					spawnBossShot(g.red ? BossShot::Fire : BossShot::Ice,
					              std::round(b.x) + g.dir * (g.red ? 20.0f : 18.0f), std::round(b.y) - 6.0f, g.dir);
					audioPlaySfx(g.red ? (bossPick(2) ? SFX_FIRE1 : SFX_FIRE2)
					                 : (bossPick(2) ? SFX_VELGUARDER_ICE1 : SFX_VELGUARDER_ICE2));
				}
				g.shotTimer += g.red ? FIRE_INTERVAL : ICE_INTERVAL;
			}
			if (g.timer > 0)
				--g.timer;
			if (g.timer == 0 && g.anim.id == VG_ATTACK)
				idle(g);
			break;
		case Action::Dying:
			if (++g.timer % DEATH_BURST_INTERVAL == 0)
			{
				const float x = b.x + bossPick(11) - 5.0f;
				const float y = b.y + bossPick(26) - 5.0f;
				deathBurst(x, y, y - 8.0f);
			}
			if (g.anim.frame >= 2)
				breakApart(g);
			return;
		default: return;
	}

	const bool wall = bossMove(b, dt, HALF_W, BODY_TOP, FEET);
	if (wall && g.action == Action::Leap && g.anim.id != VG_SPIN && bossWall(b, g.dir, WALL_CONTACT))
		wallLeap(g);
}

} // namespace

bool load()
{
	return velguarderAtlas.load("romfs:/boss_velguarder.t3x", velguarderRects,
	                            sizeof(velguarderRects) / sizeof(*velguarderRects));
}

void reset()
{
	for (auto& g : s_guards)
		g = { {}, {}, Action::Gone };
	s_dead = s_hudTick = 0;
	s_hudHp = -1;
	s_fighting = false;
}

void exit()
{
	reset();
	velguarderAtlas.release();
}

void spawn(float playerX)
{
	reset();
	for (int i = 0; i < COUNT; ++i)
	{
		Guard& g = s_guards[i];
		g.body.x = velguarderSpawns[i][0];
		g.body.y = velguarderSpawns[i][1];
		g.entryClear = velguarderEntryClear[i];
		g.red = g.body.x > playerX;
		g.dir = g.red ? -1 : 1;
		g.hp = MAX_HP;
		g.firstAction = true;
		g.action = Action::Drop;
		animPlay(g.anim, VG_SPIN);
	}
}

void startFight() { s_fighting = true; }
int deadCount() { return s_dead; }

void update(const Player& player, float dt)
{
	++s_hudTick;
	s_playerX = player.x - SIGMA4_PLAYER_ORIGIN_X;
	for (Guard& g : s_guards)
		step(g, dt);
}

void trace(BusterSweep& sweep)
{
	if (!s_fighting)
		return;
	for (int i = 0; i < COUNT; ++i)
	{
		const Guard& g = s_guards[i];
		if (g.hp <= 0 || g.action == Action::Drop || g.action == Action::Intro)
			continue;
		const float x = g.body.x - 7.0f * std::sin(g.angle);
		const float y = g.body.y + 7.0f * std::cos(g.angle);
		sweep.testBoss(x - 10.05f, y - 10.05f, x + 10.05f, y + 10.05f, BUSTER_VELGUARDER_BOSS, i, false, sweep.saber && g.invuln > 0);
	}
}

int hp(int slot) { return s_guards[slot].hp; }
int shotDamage(int slot, const PlayerShot& shot) { return weaponsBossShotDamage(shot, weakness(s_guards[slot])); }

void hit(int slot, int damage, WeaponId weapon)
{
	Guard& g = s_guards[slot];
	if (g.hp <= 0 || (g.invuln > 0 && !weaponsSaberFollowup()))
		return;
	g.hp = std::max(0, g.hp - damage);
	g.weak = weapon == weakness(g);
	g.invuln = INVULN_TICKS;
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShakeAt(2.0f, g.body.x, g.body.y, true);
	const bool stunned = g.stunCooldown == 0 && (damage >= 3 || (damage > 1 && bossPick(2)));
	if (stunned)
		g.angle = 0.0f;
	if (g.hp == 0)
	{
		++s_dead;
		g.action = Action::Dying;
		g.timer = 0;
		g.body.vx = g.body.vy = 0.0f;
		animPlay(g.anim, VG_DYING);
	}
	else if (stunned)
	{
		g.action = Action::Hurt;
		g.stunCooldown = 180;
		g.dir = s_playerX < g.body.x ? -1 : 1;
		g.body.vx = -g.dir * 100.0f;
		g.body.vy = -300.0f;
		g.body.grounded = false;
		animPlay(g.anim, VG_HURT);
	}
}

void damagePlayer(Player& player)
{
	if (!s_fighting)
		return;
	for (const Guard& g : s_guards)
		if (g.hp > 0 && g.action != Action::Drop && g.action != Action::Intro)
			bossHurtPlayer(player, g.body.x - 7.0f * std::sin(g.angle),
			               g.body.y + 7.0f * std::cos(g.angle), 10.05f, 10.05f, CONTACT_DAMAGE);
}

void draw(float ox, float oy)
{
	for (const Guard& g : s_guards)
		if (g.action != Action::Gone)
		{
			// BossBase adds ambient to the root SelfLight; the child has its own light.
			drawBossBody(velguarderAtlas, g.anim, g.body, ox, oy, g.dir > 0, g.angle, 0.52f, g.hp > 0 ? g.invuln : 0, INVULN_TICKS, g.weak,
			             g.red ? nullptr : velguarderAltRects);
		}
}

C2D_Image debrisImage(int rect)
{
	return velguarderAtlas.tex.data ? velguarderAtlas.image(rect) : C2D_Image{};
}

void setHudHp(int shownHp)
{
	for (int i = std::max(0, s_hudHp); i < shownHp; ++i)
		s_pipStart[i] = s_hudTick;
	s_hudHp = shownHp;
}

void drawHud(float x, float y, float width)
{
	if (s_hudHp < 0 || s_dead == COUNT)
		return;
	static_assert(sizeof(velguarderHudPips) / sizeof(*velguarderHudPips) == MAX_HP,
	              "Godot HUD must have one sprite per Velguarder HP");
	constexpr BossClip clip = velguarderClips[VG_HUD_DEFAULT];
	for (const Guard& g : s_guards)
	{
		if (g.action == Action::Gone)
			continue;
		const int side = g.red ? 0 : 1;
		const float cx = x + width + velguarderHudOrigins[side][0];
		const float cy = y + velguarderHudOrigins[side][1];
		const auto& black = velguarderHudBlack;
		C2D_DrawRectSolid(std::round(cx + black[0]), std::round(cy + black[1]), 0.2f,
		                  black[2] - black[0], black[3] - black[1], C2D_Color32(24, 24, 24, 255));
		for (int i = 0; i < std::min(s_hudHp, g.hp); ++i)
		{
			int age = s_hudTick - s_pipStart[i];
			if (g.invuln > 0)
				age = std::min(age, INVULN_TICKS - g.invuln);
			int64_t remaining = int64_t(age) * BOSS_ANIM_TICK;
			int step = clip.start;
			while (step < clip.start + clip.count - 1 && remaining >= velguarderSteps[step].ticks)
				remaining -= velguarderSteps[step++].ticks;
			const C2D_Image pip = velguarderAtlas.image(velguarderSteps[step].rect);
			const float px = cx + velguarderHudPips[i][0] - pip.subtex->width * 0.5f;
			const float py = cy + velguarderHudPips[i][1] - pip.subtex->height * 0.5f;
			C2D_DrawImageAt(pip, std::round(px), std::round(py), 0.201f);
		}
		// EmptyHealthBar is above the pips and their black backing in Godot.
		drawBossPart(velguarderAtlas, velguarderColoredBars[side], cx, cy, 0.202f);
	}
}

} // namespace velguarder
} // namespace sigma4
