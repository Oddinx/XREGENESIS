#include "sigma4_bosses.h"

#include "audio.h"
#include "audio_manifest.h"
#include "boss_hud.h"
#include "boss_velguarder.h"
#include "boss_sigma.h"
#include "boss_sigmawolf.h"
#include "sigma4_boss_shots.h"
#include "sigma4_progression.h"
#include "sigma4_stage.h"

namespace sigma4::bosses {
namespace {

enum class Phase { Approach, WalkIn, Warning, DogsIntro, DogsFight, Return, SigmaDelay, SigmaFight, Wolf };
struct Encounter
{
	Phase phase;
	int ticks, shownHp, count, walkDir;
	bool showDialog;
};

Encounter s;
constexpr int INTRO_BOSS_TRACK = 2;
constexpr int DIALOG_TRACK = 3;
constexpr int SIGMA_SPAWN_DELAY = 150;
constexpr int SIGMA_MUSIC_TICK = 154 + 30; // HealthBarBoss.StartFightTimer
constexpr int SIGMA_FIGHT_TICK = SIGMA_MUSIC_TICK + 66; // WarningLabel.startFightTimer

float originX(const Player& player) { return player.x - SIGMA4_PLAYER_ORIGIN_X; }

void beginSigmaDelay(bool showDialog)
{
	s.phase = Phase::SigmaDelay;
	s.count = 1;
	s.ticks = 0;
	s.walkDir = 0;
	s.showDialog = showDialog;
}

void startSigmaReturn(const Player& player)
{
	s.phase = Phase::Return;
	const float x = originX(player);
	s.walkDir = x < 1010.0f ? 1 : x > 1040.0f ? -1 : 0;
	audioSetBgm(-1);
}

void finishSigmaEncounter()
{
	s.count = 2;
	s.phase = Phase::Wolf;
	audioStopLoops();
	audioSetBgm(-1);
	startFinalBoss();
}

} // namespace

bool load()
{
	return velguarder::load() && sigma::load() && wolf::load();
}

void exit()
{
	if (velguarderAtlas.tex.data || sigmaAtlas.tex.data)
		resetBossShots();
	velguarder::exit();
	sigma::exit();
	wolf::exit();
	s = {};
}

void reset(int checkpoint)
{
	velguarder::reset();
	sigma::reset();
	wolf::reset();
	resetBossShots();
	s = {};
	s.shownHp = -1;
	if (finalArena())
		finishSigmaEncounter();
	else if (checkpoint == SIGMA4_FINAL_CHECKPOINT)
	{
		beginSigmaDelay(false);
		audioSetBgm(-1);
	}
}

int bossCount() { return s.count; }
bool finalBossReady() { return s.phase == Phase::Wolf && wolf::endingReady(); }

void overrideInput(PlayerInput& input, const Player& player)
{
	if (player.hp <= 0 || s.phase == Phase::Approach || s.phase == Phase::DogsFight || finalBossReady())
		return;
	if (s.phase == Phase::SigmaFight && !locksControls())
		return;
	if (s.phase == Phase::Wolf && !wolf::locksControls())
		return;
	input = {};
	if (s.phase == Phase::WalkIn || s.phase == Phase::Return)
	{
		input.scripted = true;
		input.right = s.walkDir > 0;
		input.left = s.walkDir < 0;
	}
}

bool locksControls()
{
	switch (s.phase)
	{
		case Phase::Warning:
		case Phase::DogsIntro:
		case Phase::SigmaDelay: return true;
		case Phase::Return: return s.walkDir == 0;
		case Phase::SigmaFight: return s.ticks >= 0 || sigma::dying();
		case Phase::Wolf: return wolf::locksControls();
		default: return false;
	}
}

void update(Player& player, int& checkpoint, float dt, bool worldFrozen)
{
	if (s.phase == Phase::SigmaFight)
		sigma::update(player, dt, worldFrozen);
	if (s.phase == Phase::Wolf)
	{
		wolf::update(player, dt, worldFrozen);
		return;
	}
	if (player.hp <= 0)
	{
		if (s.phase == Phase::DogsFight)
			velguarder::update(player, dt);
		return;
	}
	if (worldFrozen)
		return;

	const float x = originX(player);
	switch (s.phase)
	{
		case Phase::Approach:
			if (checkpoint == 1 && x > 920.0f)
			{
				s.phase = Phase::WalkIn;
				s.walkDir = 1;
				audioSetBgm(-1);
			}
			break;
		case Phase::WalkIn:
			if (x >= 1090.0f && player.onGround)
			{
				s.phase = Phase::Warning;
				s.walkDir = s.ticks = 0;
				player.vx = 0.0f;
			}
			break;
		case Phase::Warning:
			if (bossHud::updateWarning(++s.ticks))
			{
				velguarder::spawn(x);
				s.phase = Phase::DogsIntro;
				s.ticks = 0;
			}
			break;
		case Phase::DogsIntro:
			velguarder::update(player, dt);
			if (++s.ticks >= 90)
			{
				if (s.shownHp < 0)
					s.shownHp = 0;
				const int fill = (s.ticks - 90) * 2;
				bossHud::updateBarFill(fill, velguarder::MAX_HP, s.shownHp, INTRO_BOSS_TRACK);
				velguarder::setHudHp(s.shownHp);
				// The 0.5 s HUD timer and 1.1 s WarningLabel timer run after the fill.
				if (fill >= 154 + 2 * 96)
				{
					velguarder::startFight();
					s.phase = Phase::DogsFight;
				}
			}
			break;
		case Phase::DogsFight:
			velguarder::update(player, dt);
			if (velguarder::deadCount() == velguarder::COUNT)
				startSigmaReturn(player);
			break;
		case Phase::Return:
			velguarder::update(player, dt);
			if (x >= 1010.0f && x <= 1041.0f)
			{
				player.facing = 1;
				player.vx = 0.0f;
				checkpoint = SIGMA4_FINAL_CHECKPOINT; // The port uses normal difficulty.
				fadeLightsDown();
				beginSigmaDelay(true);
			}
			break;
		case Phase::SigmaDelay:
			velguarder::update(player, dt);
			if (++s.ticks >= SIGMA_SPAWN_DELAY)
			{
				sigma::spawn(s.showDialog);
				s.phase = Phase::SigmaFight;
				s.ticks = 0;
				s.shownHp = 0;
				audioSetBgm(DIALOG_TRACK);
			}
			break;
		case Phase::SigmaFight:
			if (sigma::barFilling())
			{
				bossHud::updateBarFill(++s.ticks, sigma::MAX_HP, s.shownHp, -1);
				sigma::setHudHp(s.shownHp);
				if (s.ticks == SIGMA_MUSIC_TICK)
					audioSetBgm(SIGMA_BATTLE_BGM_TRACK);
				if (s.ticks >= SIGMA_FIGHT_TICK)
				{
					s.ticks = -1;
					sigma::startFight();
				}
			}
			if (sigma::deathDone())
			{
				resetBossShots();
				finishSigmaEncounter();
				return;
			}
			break;
		default: break;
	}
	if (s.phase >= Phase::DogsIntro)
		updateBossShots(dt);
}

void damagePlayer(Player* player)
{
	if (s.phase == Phase::DogsFight)
		velguarder::damagePlayer(*player);
	else if (s.phase == Phase::SigmaFight)
		sigma::damagePlayer(*player);
	else if (s.phase == Phase::Wolf)
		wolf::damagePlayer(*player);
	if (s.phase == Phase::DogsFight || s.phase == Phase::SigmaFight)
		touchBossShots(*player);
}

void draw(float ox, float oy)
{
	if (s.phase < Phase::DogsIntro || s.phase == Phase::Wolf)
		return;

	// Godot draws the Buster over the bosses. Leave depth unchanged so their
	// sprite rectangles cannot mask the shots and impact effects drawn next.
	C2D_Flush();
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_COLOR);
	velguarder::draw(ox, oy);
	sigma::draw(ox, oy);
	drawBossShots(ox, oy, false);
	C2D_Flush();
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
}

void drawEffects(float ox, float oy)
{
	if (s.phase == Phase::Wolf)
		wolf::drawEffects(ox, oy);
	else
		drawBossShots(ox, oy, true);
}

void drawHud(float x, float y, float width, float height)
{
	if (s.phase == Phase::Warning)
		bossHud::drawWarning(s.ticks, x, y, width, height);
	else if (s.phase == Phase::DogsIntro || s.phase == Phase::DogsFight)
		velguarder::drawHud(x, y, width);
	else if (s.phase == Phase::SigmaFight)
		sigma::drawHud(s.shownHp, x, y, width);
	else if (s.phase == Phase::Wolf)
		wolf::drawHud(x, y, width, height);
}

void submitLights()
{
	sigma::submitLights();
	submitBossShots();
	wolf::submitLights();
}

} // namespace sigma4::bosses
