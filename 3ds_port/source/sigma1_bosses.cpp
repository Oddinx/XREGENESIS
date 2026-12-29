#include "sigma1_bosses.h"

#include <algorithm>

#include "audio.h"
#include "audio_manifest.h"
#include "boss_desert.h"
#include "boss_sigma1.h"
#include "boss_sigma1_vile.h"
#include "boss_space.h"
#include "dialog.h"
#include "sigma1_gimmicks.h"
#include "sigma1_progression.h"
#include "sigma1_stage.h"
#include "vile_boss_data.h"
#include "weapons.h"

namespace sigma1::bosses {
namespace {

constexpr space::boss::RematchArena SPACE_REMATCH_ARENA = {
	2015.0f, -1550.0f, // spawnPos from sigma1_level.gd
	-1454.0f,          // verified floor in sigma1_stage.bin (+ TallDoor2 horizontal top)
	-1633.0f,          // verified ceiling in sigma1_stage.bin
	1728.0f, 2080.0f,  // verified arena walls
	2,                 // IntroBossSong (AlternateBossBattleSong.ogg in sigma1_level.tscn WarningLabel)
};

constexpr desert::boss::RematchArena DESERT_REMATCH_ARENA = {
	1672.0f, -755.0f,               // spawnPos from sigma1_level.gd
	7,                              // BossBattleSong
	sigma1::gimmicks::startCrushers // Sigma 1 crusher hook
};

enum class ActiveBoss { None, Vile, Space, Desert, Sigma1 };

struct Orchestrator
{
	ActiveBoss current;
	bool runningIn;
	bool sceneEnded;
	bool midBossDyingHandled;
	bool returningXToPos;
	bool spaceEntryPause;
	bool vilePostfightDialog;
	bool vilePostfightActive;
	int returnDir;
};

Orchestrator s_state;

int bossCountForCheckpoint(int checkpoint)
{
	return std::max(0, std::min(3, checkpoint / 2));
}

void triggerBossScene(const Player& player, int checkpoint, float x1, float y1, float y2, float x2)
{
	const float ox = player.x - SIGMA1_PLAYER_ORIGIN_X;
	const float py = player.y;
	const int bossCount = bossCountForCheckpoint(checkpoint);

	// CP 3 (Space rematch): pause mid-air in (1712..1784, -1648..-1440) until grounded.
	s_state.spaceEntryPause = false;
	if (checkpoint == 3 && ox > 1712.0f && ox < 1784.0f && py > -1648.0f && py < -1440.0f &&
	    !s_state.runningIn && !s_state.sceneEnded && bossCount == 1)
	{
		if (player.onGround)
			s_state.runningIn = true;
		else
			s_state.spaceEntryPause = true;
	}

	if (ox > x1 && py > y1 && py < y2 && !s_state.runningIn)
	{
		s_state.runningIn = true;
	}
	else if (s_state.runningIn && ox >= x2 && !s_state.sceneEnded)
	{
		s_state.sceneEnded = true;
		s_state.runningIn = false;
		s_state.midBossDyingHandled = false;

		if (bossCount == 0)
		{
			s_state.current = ActiveBoss::Vile;
			sigma1::vileBoss::startEncounter();
		}
		else if (bossCount == 1)
		{
			s_state.current = ActiveBoss::Space;
			space::boss::startRematch(SPACE_REMATCH_ARENA);
		}
		else if (bossCount == 2)
		{
			s_state.current = ActiveBoss::Desert;
			sigma1::closeTallDoor();
			desert::boss::startRematch(DESERT_REMATCH_ARENA);
		}
		else if (bossCount == 3)
		{
			s_state.current = ActiveBoss::Sigma1;
			sigma1::boss::startEncounter();
		}
	}
}

void updateReturnXToStartPos(Player& player)
{
	const float ox = player.x - SIGMA1_PLAYER_ORIGIN_X;
	if (ox > 1795.0f)
	{
		s_state.returnDir = -1;
	}
	else if (ox < 1790.0f)
	{
		s_state.returnDir = 1;
	}
	else
	{
		s_state.returnDir = 0;
		player.facing = 1;
		s_state.returningXToPos = false;
	}
}

} // namespace

bool load()
{
	return sigma1::vileBoss::load() && space::boss::load() &&
	       desert::boss::load() && sigma1::boss::load();
}

void exit()
{
	sigma1::boss::exit();
	sigma1::vileBoss::exit();
	// space::boss::exit() and desert::boss::exit() are already called null-safely by stageManagerUnload().
	s_state = {};
}

void start()
{
	s_state = {};
	sigma1::vileBoss::reset(true);
	sigma1::boss::reset();
	space::boss::clearRematch();
	desert::boss::clearRematch();
}

void reset(int)
{
	s_state = {};
	sigma1::vileBoss::reset(false);
	sigma1::boss::reset();
	space::boss::clearRematch();
	desert::boss::clearRematch();
}

void overrideInput(PlayerInput& input, const Player& player)
{
	if (player.hp <= 0)
		return;
	if (s_state.returningXToPos)
	{
		input = {};
		input.scripted = true;
		if (s_state.returnDir < 0)
			input.left = 1;
		else if (s_state.returnDir > 0)
			input.right = 1;
		return;
	}
	if (s_state.spaceEntryPause)
	{
		input = {};
		return;
	}
	if (s_state.runningIn)
	{
		input = {};
		input.scripted = true;
		input.right = 1;
		return;
	}
	if (locksControls())
		input = {};
}

bool locksControls()
{
	if (s_state.returningXToPos)
		return false; // overrideInput drives X back to [1790, 1795] without player input
	if (s_state.spaceEntryPause || s_state.vilePostfightActive)
		return true;
	switch (s_state.current)
	{
		case ActiveBoss::Vile:   return sigma1::vileBoss::locksControls();
		case ActiveBoss::Space:  return space::boss::locksControls();
		case ActiveBoss::Desert: return desert::boss::locksControls();
		case ActiveBoss::Sigma1: return sigma1::boss::locksControls();
		default:                 return false;
	}
}

bool warningActive()
{
	switch (s_state.current)
	{
		case ActiveBoss::Vile:   return sigma1::vileBoss::warningActive();
		case ActiveBoss::Space:  return space::boss::warningActive();
		case ActiveBoss::Desert: return desert::boss::warningActive();
		case ActiveBoss::Sigma1: return sigma1::boss::warningActive();
		default:                 return false;
	}
}

bool freezesWorld()
{
	if (s_state.vilePostfightActive && dialogActive())
		return true;
	switch (s_state.current)
	{
		case ActiveBoss::Vile:   return sigma1::vileBoss::freezesWorld();
		case ActiveBoss::Space:  return space::boss::freezesWorld();
		case ActiveBoss::Desert: return desert::boss::freezesWorld();
		case ActiveBoss::Sigma1: return sigma1::boss::freezesWorld();
		default:                 return false;
	}
}

bool usesDesertArenaHud()
{
	return s_state.current == ActiveBoss::Desert && desert::boss::usesArenaHud();
}

void update(Player& player, int& checkpoint, float dt, bool worldFrozen)
{
	if (player.hp <= 0)
	{
		s_state.runningIn = false;
		s_state.returningXToPos = false;
		s_state.spaceEntryPause = false;
	}

	if (s_state.returningXToPos)
		updateReturnXToStartPos(player);

	if (s_state.current == ActiveBoss::None)
	{
		if (player.hp <= 0)
			return;
		int doorDir = 0;
		bool doorWalk = false;
		if (!worldFrozen && !sigma1::doorActive(&doorDir, &doorWalk))
		{
			if (checkpoint == 1)
				triggerBossScene(player, checkpoint, 1656.0f, -2352.0f, -2088.0f, 1792.0f);
			else if (checkpoint == 3)
				triggerBossScene(player, checkpoint, 1720.0f, -1660.0f, -1370.0f, 1820.0f);
			else if (checkpoint == 5)
				triggerBossScene(player, checkpoint, 1310.0f, -896.0f, -576.0f, 1510.0f);
			else if (checkpoint == 7)
				triggerBossScene(player, checkpoint, 2772.0f, -1712.0f, -1440.0f, 3030.0f);
		}
		return;
	}

	switch (s_state.current)
	{
		case ActiveBoss::Vile:
			sigma1::vileBoss::update(player, dt, worldFrozen);
			if (player.hp <= 0)
				break;
			if (!s_state.midBossDyingHandled && sigma1::vileBoss::startedDying())
			{
				s_state.midBossDyingHandled = true;
				s_state.runningIn = false;
				s_state.sceneEnded = false;
				if (checkpoint == 1)
					checkpoint = 2;
				weaponsCancelCharge();
				s_state.returningXToPos = true;
				updateReturnXToStartPos(player);
			}
			if (!s_state.vilePostfightDialog && sigma1::vileBoss::deathFinished())
			{
				s_state.vilePostfightDialog = true;
				s_state.vilePostfightActive = true;
				s_state.returningXToPos = false;
				player.facing = 1;
				sigma1::openTallDoor();
				dialogStart(sigma1VilePostfightDialog,
				            sizeof(sigma1VilePostfightDialog) / sizeof(*sigma1VilePostfightDialog));
			}
			if (s_state.vilePostfightActive && dialogFinished())
			{
				s_state.vilePostfightActive = false;
				audioSetBgm(SIGMA1_BGM_TRACK);
				sigma1::vileBoss::startFlee();
			}
			if (sigma1::vileBoss::fleeFinished())
			{
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_VILE1, false);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_VILE2, false);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_VILE3, false);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_VILE_DEFEATED, true);
				s_state.current = ActiveBoss::None;
				s_state.vilePostfightDialog = false;
				s_state.vilePostfightActive = false;
			}
			break;

		case ActiveBoss::Space:
			space::boss::update(player, checkpoint, dt, worldFrozen);
			if (player.hp <= 0)
				break;
			if (!s_state.midBossDyingHandled && space::boss::rematchStartedDying())
			{
				s_state.midBossDyingHandled = true;
				s_state.runningIn = false;
				s_state.sceneEnded = false;
				if (checkpoint == 3)
					checkpoint = 4;
			}
			if (space::boss::rematchFinished())
			{
				sigma1::openTallDoor();
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_SPACE1, false);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_SPACE2, false);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_SPACE_DEFEATED, true);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_SPACE_DEFEATED2, true);
				audioSetBgm(SIGMA1_BGM_TRACK);
				space::boss::clearRematch();
				s_state.current = ActiveBoss::None;
			}
			break;

		case ActiveBoss::Desert:
			desert::boss::update(player, checkpoint, dt, worldFrozen);
			if (player.hp <= 0)
				break;
			if (!s_state.midBossDyingHandled && desert::boss::rematchStartedDying())
			{
				s_state.midBossDyingHandled = true;
				s_state.runningIn = false;
				s_state.sceneEnded = false;
				if (checkpoint == 5)
					checkpoint = 6;
			}
			if (desert::boss::rematchFinished())
			{
				sigma1::openTallDoor();
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_DESERT1, false);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_DESERT2, false);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_SPACE_DEFEATED, false);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_SPACE_DEFEATED2, false);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_DESERT_DEFEATED, true);
				sigma1::setCameraZoneEnabled(SIGMA1_ZONE_DESERT_DEFEATED2, true);
				audioSetBgm(SIGMA1_BGM_TRACK);
				desert::boss::clearRematch();
				s_state.current = ActiveBoss::None;
			}
			break;

		case ActiveBoss::Sigma1:
			sigma1::boss::update(player, dt, worldFrozen);
			break;

		default:
			break;
	}
}

void damagePlayer(Player& player)
{
	if (locksControls())
		return;
	switch (s_state.current)
	{
		case ActiveBoss::Vile:   sigma1::vileBoss::damagePlayer(player); break;
		case ActiveBoss::Space:  space::boss::damagePlayer(player); break;
		case ActiveBoss::Desert: desert::boss::damagePlayer(player); break;
		case ActiveBoss::Sigma1: sigma1::boss::damagePlayer(player); break;
		default: break;
	}
}

void draw(float offsetX, float offsetY)
{
	switch (s_state.current)
	{
		case ActiveBoss::Vile:   sigma1::vileBoss::draw(offsetX, offsetY); break;
		case ActiveBoss::Space:  space::boss::draw(offsetX, offsetY); break;
		case ActiveBoss::Desert: desert::boss::draw(offsetX, offsetY); break;
		case ActiveBoss::Sigma1: sigma1::boss::draw(offsetX, offsetY); break;
		default: break;
	}
}

void drawEffects(float offsetX, float offsetY)
{
	if (s_state.current == ActiveBoss::Space)
		space::boss::drawFlashes(offsetX, offsetY);
	else if (s_state.current == ActiveBoss::Desert)
		desert::boss::drawBlastEffects(offsetX, offsetY);
}

void drawLowHealthPulse(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (s_state.current == ActiveBoss::Desert)
		desert::boss::drawLowHealthPulse(viewX, viewY, viewWidth, viewHeight);
}

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	switch (s_state.current)
	{
		case ActiveBoss::Vile:   sigma1::vileBoss::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		case ActiveBoss::Space:  space::boss::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		case ActiveBoss::Desert: desert::boss::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		case ActiveBoss::Sigma1: sigma1::boss::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		default: break;
	}
}

} // namespace sigma1::bosses
