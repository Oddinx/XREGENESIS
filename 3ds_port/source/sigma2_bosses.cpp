#include "sigma2_bosses.h"

#include <algorithm>

#include "audio.h"
#include "audio_manifest.h"
#include "boss_death.h"
#include "boss_fire.h"
#include "boss_sigma2.h"
#include "boss_snow.h"
#include "boss_swamp.h"
#include "sigma2_progression.h"
#include "sigma2_stage.h"

namespace sigma2::bosses {
namespace {

constexpr int BOSSES_BEATEN[6] = { 0, 0, 1, 2, 3, 3 };

// Verified against sigma2_stage.bin floor heights:
// - CP 1 FireBoss:  floor = -318 (Door0 right wall = 1216, TallDoor1 left wall = 1568)
// - CP 2 SwampBoss: spawn (3509, -382), floor at spawn = -371, hill tops = -382, flats = -334
// - CP 3 SnowBoss:  floor = -1038 (Door2 right wall = 2640, TallDoor3 left wall = 2992)
// - CP 5 SigmaBoss2: floating boss at (5424, -1166), floor = -1086, ceiling = -1296
constexpr FireBossRematchArena FIRE_REMATCH_ARENA = {
	1520.0f, -318.0f,
	1216.0f + PLAYER_HITBOX_WIDTH * 0.5f,
	2, // IntroBossSong (boss_song in sigma2_level.tscn WarningLabel)
};

constexpr swamp::boss::RematchArena SWAMP_REMATCH_ARENA = {
	3509.0f, -382.0f,
	7, // BossBattleSong (default boss_song1 in warning_label.tscn)
};

constexpr snow::boss::RematchArena SNOW_REMATCH_ARENA = {
	2912.0f, -1038.0f,
	2, // IntroBossSong (boss_song2 in sigma2_level.tscn WarningLabel)
};

enum class ActiveBoss { None, Fire, Swamp, Snow, Sigma2 };

struct Orchestrator
{
	ActiveBoss current;
	bool runningIn;
	bool sceneEnded;
	bool midBossDyingHandled;
};

Orchestrator s_state;

int bossCountForCheckpoint(int checkpoint)
{
	return BOSSES_BEATEN[std::max(0, std::min(5, checkpoint))];
}

void triggerBossScene(const Player& player, int checkpoint, float x1, float y1, float y2, float x2)
{
	const float ox = player.x - SIGMA2_PLAYER_ORIGIN_X;
	const float py = player.y;
	const int bossCount = bossCountForCheckpoint(checkpoint);

	if (ox > x1 && py > y1 && py < y2 && player.onGround && !s_state.runningIn)
	{
		s_state.runningIn = true;
	}
	else if (s_state.runningIn && ox >= x2 && !s_state.sceneEnded)
	{
		s_state.sceneEnded = true;
		s_state.runningIn = false;
		s_state.midBossDyingHandled = false;
		bossDeathReset();

		if (bossCount == 0)
		{
			s_state.current = ActiveBoss::Fire;
			sigma2::closeTallDoor();
			fireBossStartRematch(FIRE_REMATCH_ARENA);
		}
		else if (bossCount == 1)
		{
			s_state.current = ActiveBoss::Swamp;
			sigma2::closeTallDoor();
			swamp::boss::startRematch(SWAMP_REMATCH_ARENA);
		}
		else if (bossCount == 2)
		{
			s_state.current = ActiveBoss::Snow;
			snow::boss::startRematch(SNOW_REMATCH_ARENA);
		}
		else if (bossCount == 3)
		{
			s_state.current = ActiveBoss::Sigma2;
			sigma2::boss::startEncounter();
		}
	}
}

} // namespace

bool load()
{
	return fireBossLoad(TextureMemory::Ram) &&
	       swamp::boss::load(TextureMemory::Ram) &&
	       snow::boss::load(TextureMemory::Ram) &&
	       sigma2::boss::load();
}

void exit()
{
	sigma2::boss::exit();
	// fireBossExit(), swamp::boss::exit(), and snow::boss::exit() are called null-safely by stageManagerUnload().
	s_state = {};
}

void start()
{
	s_state = {};
	sigma2::boss::reset();
	fireBossClearRematch();
	swamp::boss::clearRematch();
	snow::boss::clearRematch();
}

void reset(int)
{
	s_state = {};
	sigma2::boss::reset();
	fireBossClearRematch();
	swamp::boss::clearRematch();
	snow::boss::clearRematch();
}

void overrideInput(PlayerInput& input, const Player& player)
{
	if (player.hp <= 0)
		return;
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
	switch (s_state.current)
	{
		case ActiveBoss::Fire:   return fireBossLocksControls();
		case ActiveBoss::Swamp:  return swamp::boss::locksControls();
		case ActiveBoss::Snow:   return snow::boss::locksControls();
		case ActiveBoss::Sigma2: return sigma2::boss::locksControls();
		default:                 return false;
	}
}

bool warningActive()
{
	switch (s_state.current)
	{
		case ActiveBoss::Fire:   return fireBossWarningActive();
		case ActiveBoss::Swamp:  return swamp::boss::warningActive();
		case ActiveBoss::Snow:   return snow::boss::warningActive();
		case ActiveBoss::Sigma2: return sigma2::boss::warningActive();
		default:                 return false;
	}
}

bool freezesWorld()
{
	switch (s_state.current)
	{
		case ActiveBoss::Fire:   return fireBossFreezesWorld();
		case ActiveBoss::Swamp:  return swamp::boss::freezesWorld();
		case ActiveBoss::Snow:   return snow::boss::freezesWorld();
		case ActiveBoss::Sigma2: return sigma2::boss::freezesWorld();
		default:                 return false;
	}
}

void update(Player& player, int& checkpoint, float dt, bool worldFrozen)
{
	if (player.hp <= 0)
		s_state.runningIn = false;

	if (s_state.current == ActiveBoss::None)
	{
		if (player.hp <= 0)
			return;
		int doorDir = 0;
		bool doorWalk = false;
		if (!worldFrozen && !sigma2::doorActive(&doorDir, &doorWalk))
		{
			if (checkpoint == 1)
				triggerBossScene(player, checkpoint, 1200.0f, -432.0f, -304.0f, 1304.0f);
			else if (checkpoint == 2)
				triggerBossScene(player, checkpoint, 2688.0f, -416.0f, -256.0f, 3255.0f);
			else if (checkpoint == 3)
				triggerBossScene(player, checkpoint, 2625.0f, -1168.0f, -1008.0f, 2750.0f);
			else if (checkpoint == 5)
				triggerBossScene(player, checkpoint, 5064.0f, -1168.0f, -1064.0f, 5140.0f);
		}
		return;
	}

	switch (s_state.current)
	{
		case ActiveBoss::Fire:
			fireBossUpdate(player, dt, checkpoint, worldFrozen);
			if (player.hp <= 0)
				break;
			fireBossLimitPlayer(player);
			if (!s_state.midBossDyingHandled && fireBossRematchStartedDying())
			{
				s_state.midBossDyingHandled = true;
				s_state.runningIn = false;
				s_state.sceneEnded = false;
				if (checkpoint == 1)
					checkpoint = 2;
			}
			if (fireBossRematchFinished())
			{
				sigma2::openTallDoor();
				sigma2::setCameraZoneEnabled(SIGMA2_ZONE_FIRE1, false);
				sigma2::setCameraZoneEnabled(SIGMA2_ZONE_FIRE2, false);
				sigma2::setCameraZoneEnabled(SIGMA2_ZONE_FIRE_DEFEATED, true);
				audioSetBgm(SIGMA2_BGM_TRACK);
				fireBossClearRematch();
				s_state.current = ActiveBoss::None;
			}
			break;

		case ActiveBoss::Swamp:
			swamp::boss::update(player, checkpoint, dt, worldFrozen);
			if (player.hp <= 0)
				break;
			if (!s_state.midBossDyingHandled && swamp::boss::rematchStartedDying())
			{
				s_state.midBossDyingHandled = true;
				s_state.runningIn = false;
				s_state.sceneEnded = false;
				if (checkpoint == 2)
					checkpoint = 3;
			}
			if (swamp::boss::rematchFinished())
			{
				sigma2::openTallDoor();
				sigma2::setCameraZoneEnabled(SIGMA2_ZONE_SWAMP1, false);
				sigma2::setCameraZoneEnabled(SIGMA2_ZONE_SWAMP2, false);
				sigma2::setCameraZoneEnabled(SIGMA2_ZONE_SWAMP_DEFEATED, true);
				audioSetBgm(SIGMA2_BGM_TRACK);
				swamp::boss::clearRematch();
				s_state.current = ActiveBoss::None;
			}
			break;

		case ActiveBoss::Snow:
			snow::boss::update(player, checkpoint, dt, worldFrozen);
			if (player.hp <= 0)
				break;
			if (!s_state.midBossDyingHandled && snow::boss::rematchStartedDying())
			{
				s_state.midBossDyingHandled = true;
				s_state.runningIn = false;
				s_state.sceneEnded = false;
				if (checkpoint == 3)
					checkpoint = 4;
			}
			if (snow::boss::rematchFinished())
			{
				sigma2::openTallDoor();
				sigma2::setCameraZoneEnabled(SIGMA2_ZONE_SNOW1, false);
				sigma2::setCameraZoneEnabled(SIGMA2_ZONE_SNOW2, false);
				sigma2::setCameraZoneEnabled(SIGMA2_ZONE_SNOW_DEFEATED, true);
				audioSetBgm(SIGMA2_BGM_TRACK);
				snow::boss::clearRematch();
				s_state.current = ActiveBoss::None;
			}
			break;

		case ActiveBoss::Sigma2:
			sigma2::boss::update(player, dt, worldFrozen);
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
		case ActiveBoss::Fire:   fireBossDamagePlayer(player); break;
		case ActiveBoss::Swamp:  swamp::boss::damagePlayer(player); break;
		case ActiveBoss::Snow:   snow::boss::damagePlayer(player); break;
		case ActiveBoss::Sigma2: sigma2::boss::damagePlayer(player); break;
		default: break;
	}
}

void draw(float offsetX, float offsetY)
{
	switch (s_state.current)
	{
		case ActiveBoss::Fire:   fireBossDraw(offsetX, offsetY); break;
		case ActiveBoss::Swamp:  swamp::boss::draw(offsetX, offsetY); break;
		case ActiveBoss::Snow:   snow::boss::draw(offsetX, offsetY); break;
		case ActiveBoss::Sigma2: sigma2::boss::draw(offsetX, offsetY); break;
		default: break;
	}
}

void drawEffects(float offsetX, float offsetY)
{
	if (s_state.current == ActiveBoss::Fire)
		fireBossDrawForeground(offsetX, offsetY);
}

void drawLights(float offsetX, float offsetY, C2D_Image radialLight)
{
	if (s_state.current == ActiveBoss::Fire)
		fireBossDrawLights(offsetX, offsetY, radialLight);
	else if (s_state.current == ActiveBoss::Snow)
		snow::boss::drawLights(offsetX, offsetY, radialLight);
	else if (s_state.current == ActiveBoss::Sigma2)
		sigma2::boss::drawLights(offsetX, offsetY, radialLight);
}

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	switch (s_state.current)
	{
		case ActiveBoss::Fire:
			fireBossDrawHud(viewX, viewY, viewWidth);
			fireBossDrawOverlay(viewX, viewY, viewWidth, viewHeight);
			break;
		case ActiveBoss::Swamp:  swamp::boss::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		case ActiveBoss::Snow:   snow::boss::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		case ActiveBoss::Sigma2: sigma2::boss::drawHud(viewX, viewY, viewWidth, viewHeight); break;
		default: break;
	}
}

} // namespace sigma2::bosses
