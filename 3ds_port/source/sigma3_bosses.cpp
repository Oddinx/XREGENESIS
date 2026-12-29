#include "sigma3_bosses.h"

#include <algorithm>

#include "audio.h"
#include "audio_manifest.h"
#include "boss_air.h"
#include "boss_death.h"
#include "boss_train.h"
#include "boss_vile_onfoot.h"
#include "boss_water.h"
#include "sigma3_gimmicks.h"
#include "sigma3_progression.h"
#include "sigma3_stage.h"

namespace sigma3::bosses {
namespace {

// Verified against sigma3_stage.bin collision heights:
// - CP 1 WaterBoss: spawn (2400, 960), platform 1 top = 961 (platforms at 737/849/961/1073), floor = 1073.
//   SlamParticlesFloor (2499, 1088), SlamParticlesWall (2716, 913), SlamParticlesWall2 (2275, 913).
// - CP 3 AirBoss:   spawn (4280, -550), floor = -222 (NonJumpableWall2/3 active during fight).
// - CP 5 TrainBoss: spawn (7050, 176), floor = 385 (385 - 176 = 209, matching Train stage; extra solid slots 13-14).
// - CP 6 VileBoss:  spawn (7983, -154), ElevatorLarge deck stops at y = -153..-154.
constexpr water::boss::RematchArena WATER_REMATCH_ARENA = {
	2400.0f, 960.0f, 1073.0f, 961.0f,
	2, // IntroBossSong (sigma3_level.tscn WarningLabel boss_song)
	{
		{ 2499.0f, 1088.0f, 250.0f,  20.0f, -50.0f, 1.0f, 8 },
		{ 2716.0f,  913.0f,  20.0f, 200.0f, -50.0f, 1.0f, 8 },
		{ 2275.0f,  913.0f,  20.0f, 200.0f, -50.0f, 1.0f, 8 },
	},
};

constexpr air::boss::RematchArena AIR_REMATCH_ARENA = {
	4280.0f, -550.0f, -222.0f,
	7, // BossBattleSong (default boss_song1 in warning_label.tscn)
};

constexpr train::boss::RematchArena TRAIN_REMATCH_ARENA = {
	7050.0f, 176.0f,
	13, // Sigma 3 uses extra solid slots 0..12; Train scrap walls use slots 13..14.
	2,  // IntroBossSong (sigma3_level.tscn WarningLabel boss_song2)
};

enum class ActiveBoss { None, Water, Air, Train, Vile };

struct Orchestrator
{
	ActiveBoss current;
	bool runningIn;
	int runningInDir;
	bool sceneEnded;
	bool airWallsEnabled;
	bool midBossDyingHandled;
	bool showBossDialog;
	bool vileStarted;
};

Orchestrator s_state;

int bossCountForCheckpoint(int checkpoint)
{
	// sigma3_level.gd _boss_count_for_checkpoint: clampi(checkpoint / 2, 0, final_boss_count)
	return std::max(0, std::min(3, checkpoint / 2));
}

void triggerBossScene(const Player& player, int checkpoint, bool doorActive,
                      float x1, float y1, float y2, float x2)
{
	const float ox = player.x - SIGMA3_PLAYER_ORIGIN_X;
	const float py = player.y;
	const int bossCount = bossCountForCheckpoint(checkpoint);
	const bool grounded = player.onGround && !doorActive;

	if (ox > x1 && py > y1 && py < y2 && !s_state.runningIn && (bossCount == 0 || bossCount == 2))
	{
		s_state.runningIn = true;
		s_state.runningInDir = 0;
	}
	else if (ox > x1 && !s_state.runningIn &&
	         ((bossCount == 1 && py < y2) || (py > y1 && py < y2 && grounded)))
	{
		s_state.runningIn = true;
		s_state.runningInDir = 1;
		sigma3::setCameraZoneEnabled(SIGMA3_ZONE_AIR_BOSS, true);
		sigma3::setCameraZoneEnabled(SIGMA3_ZONE_7, false);
		audioSetBgm(-1);
	}
	else if (s_state.runningIn && ox >= x2 && !s_state.sceneEnded && grounded)
	{
		s_state.sceneEnded = true;
		s_state.runningIn = false;
		s_state.runningInDir = 0;
		s_state.airWallsEnabled = false;
		s_state.midBossDyingHandled = false;
		bossDeathReset();

		if (bossCount == 0)
		{
			s_state.current = ActiveBoss::Water;
			sigma3::closeTallDoor();
			water::boss::startRematch(WATER_REMATCH_ARENA);
		}
		else if (bossCount == 1)
		{
			s_state.current = ActiveBoss::Air;
			air::boss::startRematch(AIR_REMATCH_ARENA);
		}
		else if (bossCount == 2)
		{
			s_state.current = ActiveBoss::Train;
			sigma3::closeTallDoor();
			train::boss::startRematch(TRAIN_REMATCH_ARENA);
		}
	}
}

} // namespace

bool load()
{
	return water::boss::load(TextureMemory::Ram) &&
	       air::boss::load(TextureMemory::Ram) &&
	       train::boss::load(TextureMemory::Ram) &&
	       sigma3::vileOnFoot::load(TextureMemory::Ram);
}

void exit()
{
	sigma3::vileOnFoot::exit();
	// water::boss::exit(), air::boss::exit(), and train::boss::exit() are called null-safely by stageManagerUnload().
	s_state = {};
}

void start()
{
	s_state = {};
	sigma3::vileOnFoot::reset(true);
	water::boss::clearRematch();
	air::boss::clearRematch();
	train::boss::clearRematch();
}

void reset(int checkpoint)
{
	s_state = {};
	s_state.showBossDialog = checkpoint == SIGMA3_FINAL_CHECKPOINT;
	sigma3::vileOnFoot::reset(false);
	water::boss::clearRematch();
	air::boss::clearRematch();
	train::boss::clearRematch();
}

void overrideInput(PlayerInput& input, const Player& player)
{
	if (player.hp <= 0)
		return;
	if (s_state.runningIn)
	{
		input = {};
		input.scripted = true;
		if (s_state.runningInDir > 0)
			input.right = 1;
		return;
	}
	if (locksControls())
		input = {};
}

bool locksControls()
{
	if (s_state.runningIn && s_state.runningInDir == 0)
		return true;
	switch (s_state.current)
	{
		case ActiveBoss::Water: return water::boss::locksControls();
		case ActiveBoss::Air:   return air::boss::locksControls();
		case ActiveBoss::Train: return train::boss::locksControls();
		case ActiveBoss::Vile:  return sigma3::vileOnFoot::locksControls();
		default:                return false;
	}
}

bool warningActive()
{
	switch (s_state.current)
	{
		case ActiveBoss::Water: return water::boss::warningActive();
		case ActiveBoss::Air:   return air::boss::warningActive();
		case ActiveBoss::Train: return train::boss::warningActive();
		case ActiveBoss::Vile:  return sigma3::vileOnFoot::warningActive();
		default:                return false;
	}
}

bool freezesWorld()
{
	switch (s_state.current)
	{
		case ActiveBoss::Water: return water::boss::freezesWorld();
		case ActiveBoss::Air:   return air::boss::freezesWorld();
		case ActiveBoss::Train: return train::boss::freezesWorld();
		case ActiveBoss::Vile:  return sigma3::vileOnFoot::freezesWorld();
		default:                return false;
	}
}

void update(Player& player, int& checkpoint, float dt, bool worldFrozen)
{
	if (player.hp <= 0)
	{
		s_state.runningIn = false;
		s_state.runningInDir = 0;
		switch (s_state.current)
		{
			case ActiveBoss::Water: water::boss::update(player, checkpoint, dt, worldFrozen); break;
			case ActiveBoss::Air:   air::boss::update(player, checkpoint, dt, worldFrozen); break;
			case ActiveBoss::Train: train::boss::update(player, checkpoint, dt, worldFrozen); break;
			case ActiveBoss::Vile:  sigma3::vileOnFoot::update(player, dt, worldFrozen); break;
			default: break;
		}
		return;
	}

	if (s_state.current == ActiveBoss::None)
	{
		if (sigma3::vileFightTriggered() && !s_state.vileStarted && bossCountForCheckpoint(checkpoint) == 3)
		{
			s_state.vileStarted = true;
			s_state.current = ActiveBoss::Vile;
			sigma3::vileOnFoot::startEncounter(s_state.showBossDialog);
			s_state.showBossDialog = false;
			return;
		}
		if (!worldFrozen)
		{
			int doorDir = 0;
			bool doorWalk = false;
			const bool door = sigma3::doorActive(&doorDir, &doorWalk);
			if (checkpoint == 1)
				triggerBossScene(player, checkpoint, door, 2450.0f, 652.0f, 675.0f, 2450.0f);
			else if (checkpoint == 3)
				triggerBossScene(player, checkpoint, door, 3984.0f, -300.0f, -208.0f, 4120.0f);
			else if (checkpoint == 5)
				triggerBossScene(player, checkpoint, door, 6720.0f, 72.0f, 100.0f, 6720.0f);
		}
		return;
	}

	switch (s_state.current)
	{
		case ActiveBoss::Water:
			water::boss::update(player, checkpoint, dt, worldFrozen);
			if (!s_state.midBossDyingHandled && water::boss::rematchStartedDying())
			{
				s_state.midBossDyingHandled = true;
				s_state.runningIn = false;
				s_state.sceneEnded = false;
				sigma3::gimmicks::explodeSpikes(player);
				if (checkpoint == 1)
					checkpoint = 2;
			}
			if (water::boss::rematchFinished())
			{
				sigma3::openTallDoor();
				sigma3::setCameraZoneEnabled(SIGMA3_ZONE_WATER1, false);
				sigma3::setCameraZoneEnabled(SIGMA3_ZONE_WATER2, false);
				sigma3::setCameraZoneEnabled(SIGMA3_ZONE_WATER_DEFEATED, true);
				sigma3::setCameraZoneEnabled(SIGMA3_ZONE_WATER_DEFEATED2, true);
				audioSetBgm(SIGMA3_BGM_TRACK);
				water::boss::clearRematch();
				s_state.current = ActiveBoss::None;
			}
			break;

		case ActiveBoss::Air:
			air::boss::update(player, checkpoint, dt, worldFrozen);
			if (!s_state.airWallsEnabled && air::boss::rematchSpawned())
			{
				s_state.airWallsEnabled = true;
				sigma3::setAirBossWalls(true);
			}
			if (!s_state.midBossDyingHandled && air::boss::rematchStartedDying())
			{
				s_state.midBossDyingHandled = true;
				s_state.runningIn = false;
				s_state.sceneEnded = false;
				sigma3::setAirBossWalls(false);
				if (checkpoint == 3)
					checkpoint = 4;
			}
			if (air::boss::rematchFinished())
			{
				sigma3::openTallDoor();
				sigma3::setCameraZoneEnabled(SIGMA3_ZONE_AIR_BOSS, false);
				sigma3::setCameraZoneEnabled(SIGMA3_ZONE_7, true);
				audioSetBgm(SIGMA3_BGM_TRACK);
				air::boss::clearRematch();
				s_state.current = ActiveBoss::None;
			}
			break;

		case ActiveBoss::Train:
			train::boss::update(player, checkpoint, dt, worldFrozen);
			if (!s_state.midBossDyingHandled && train::boss::rematchStartedDying())
			{
				s_state.midBossDyingHandled = true;
				s_state.runningIn = false;
				s_state.sceneEnded = false;
				sigma3::gimmicks::explodeSpikes(player);
				if (checkpoint == 5)
				{
					checkpoint = 6;
					s_state.showBossDialog = true;
				}
			}
			if (train::boss::rematchFinished())
			{
				sigma3::openTallDoor();
				sigma3::setCameraZoneEnabled(SIGMA3_ZONE_TRAIN1, false);
				sigma3::setCameraZoneEnabled(SIGMA3_ZONE_TRAIN2, false);
				sigma3::setCameraZoneEnabled(SIGMA3_ZONE_TRAIN_DEFEATED, true);
				audioSetBgm(SIGMA3_BGM_TRACK);
				train::boss::clearRematch();
				s_state.current = ActiveBoss::None;
			}
			break;

		case ActiveBoss::Vile:
			sigma3::vileOnFoot::update(player, dt, worldFrozen);
			break;

		default:
			break;
	}
}

void postPlayer(Player& player, float dt)
{
	if (s_state.current == ActiveBoss::Water)
		water::boss::playRockImpact();
	else if (s_state.current == ActiveBoss::Air)
		air::boss::pushPlayer(player, dt);
}

void damagePlayer(Player& player)
{
	if (locksControls())
		return;
	switch (s_state.current)
	{
		case ActiveBoss::Water: water::boss::damagePlayer(player); break;
		case ActiveBoss::Air:   air::boss::damagePlayer(player); break;
		case ActiveBoss::Train: train::boss::damagePlayer(player); break;
		case ActiveBoss::Vile:  sigma3::vileOnFoot::damagePlayer(player); break;
		default: break;
	}
}

void drawBeforePlayer(float offsetX, float offsetY)
{
	if (s_state.current == ActiveBoss::Vile)
		vileOnFoot::draw(offsetX, offsetY);
}

void draw(float offsetX, float offsetY)
{
	switch (s_state.current)
	{
		case ActiveBoss::Water: water::boss::draw(offsetX, offsetY); break;
		case ActiveBoss::Air:   air::boss::draw(offsetX, offsetY); break;
		case ActiveBoss::Train: train::boss::draw(offsetX, offsetY); break;
		case ActiveBoss::Vile:  vileOnFoot::drawShots(offsetX, offsetY); break;
		default: break;
	}
}

void drawEffects(float offsetX, float offsetY)
{
	if (s_state.current == ActiveBoss::Water)
		water::boss::drawFlashes(offsetX, offsetY);
	else if (s_state.current == ActiveBoss::Vile)
		sigma3::vileOnFoot::drawEffects(offsetX, offsetY);
}

void submitLights()
{
	if (s_state.current == ActiveBoss::Vile)
		vileOnFoot::submitLights();
}

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	switch (s_state.current)
	{
		case ActiveBoss::Water: water::boss::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		case ActiveBoss::Air:   air::boss::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		case ActiveBoss::Train: train::boss::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		case ActiveBoss::Vile:  sigma3::vileOnFoot::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		default: break;
	}
}

} // namespace sigma3::bosses
