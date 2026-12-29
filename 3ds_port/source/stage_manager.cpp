#include <3ds.h>
#include <citro3d.h>

#include "air_art.h"
#include "air_progression.h"
#include "air_enemies.h"
#include "air_gimmicks.h"
#include "air_stage.h"
#include "boss_air.h"
#include "boss_water.h"
#include "boss_space.h"
#include "stage_manager.h"
#include "game_ending.h"
#include "stage.h"
#include "props.h"
#include "fire_entities.h"
#include "boss_beeblader.h"
#include "boss_intro.h"
#include "boss_vile.h"
#include "boss_fire.h"
#include "boss_swamp.h"
#include "boss_snow.h"
#include "boss_desert.h"
#include "boss_train.h"
#include "desert_stage.h"
#include "train_enemies.h"
#include "train_gimmicks.h"
#include "train_progression.h"
#include "train_stage.h"
#include "game_state.h"
#include "player_hadouken.h"
#include "player_kick.h"
#include "player_punch.h"
#include "player_zero_sprites.h"
#include "zero_fx.h"
#include "weapons_zero.h"
#include "game_view.h"
#include "gameplay_anims.h"
#include "enemy_catalog.h"
#include "tex_loader.h"
#include "swamp_enemies.h"
#include "snow_enemies.h"
#include "snow_gimmicks.h"
#include "desert_enemies.h"
#include "desert_gimmicks.h"
#include "swamp_gimmicks.h"
#include "swamp_progression.h"
#include "upgrade_pod.h"
#include "upgrade_pod_dialog_data.h"
#include "weapons.h"
#include "lighting.h"
#include "water.h"
#include "water_art.h"
#include "water_progression.h"
#include "water_stage.h"
#include "water_gimmicks.h"
#include "water_enemies.h"
#include "space_art.h"
#include "space_enemies.h"
#include "space_gimmicks.h"
#include "space_progression.h"
#include "space_stage.h"
#include "sigma1_art.h"
#include "sigma1_bosses.h"
#include "sigma1_enemies.h"
#include "sigma1_gimmicks.h"
#include "sigma1_progression.h"
#include "sigma1_stage.h"
#include "sigma2_art.h"
#include "sigma2_bosses.h"
#include "sigma2_enemies.h"
#include "sigma2_gimmicks.h"
#include "sigma2_stage.h"
#include "sigma3_art.h"
#include "sigma3_bosses.h"
#include "sigma3_enemies.h"
#include "sigma3_gimmicks.h"
#include "sigma3_stage.h"
#include "sigma4_art.h"
#include "sigma4_stage.h"
#include "sigma4_bosses.h"

namespace {

// The Objects parent in fire_level.tscn is a plain Node. The instance flips horizontally.
// _start_upgrade puts X's origin 21 px left of the pod. His body center is 19 px right of that origin.
constexpr UpgradePodDef FIRE_POD = {
	-3208.0f, 1425.0f, true, UPGRADE_BUSTER, 15,
	upgradePodDialog(POD_CAIN_INTRO), upgradePodDialog(FIRE_POD_LOCKED), upgradePodDialog(FIRE_POD_UNLOCKED),
	-2.0f, "upgradingBuster", "upgradeBuster", nullptr,
};
constexpr UpgradePodDef SWAMP_POD = {
	SWAMP_POD_X, SWAMP_POD_Y, true, UPGRADE_LEG2, 15,
	upgradePodDialog(POD_CAIN_INTRO), upgradePodDialog(SWAMP_POD_LOCKED), upgradePodDialog(SWAMP_POD_UNLOCKED),
	-2.0f, "upgradingNormal", "upgradeBoots2", nullptr,
};
constexpr UpgradePodDef SNOW_POD = {
	3417.0f, -576.0f, false, UPGRADE_CHEST, 15,
	upgradePodDialog(POD_CAIN_INTRO), upgradePodDialog(SNOW_POD_LOCKED), upgradePodDialog(SNOW_POD_UNLOCKED),
	-2.0f, "upgradingNormal", "upgradeChest", nullptr,
};
constexpr UpgradePodDef DESERT_POD = {
	3384.0f, 1488.0f, false, UPGRADE_HELMET, 15,
	upgradePodDialog(POD_CAIN_INTRO), upgradePodDialog(DESERT_POD_LOCKED), upgradePodDialog(DESERT_POD_UNLOCKED),
	-2.0f, "upgradingNormal", "upgradeHelmet", nullptr,
};
constexpr UpgradePodDef TRAIN_POD = {
	TRAIN_POD_X, TRAIN_POD_Y, false, UPGRADE_BUSTER2, 15,
	upgradePodDialog(POD_CAIN_INTRO), upgradePodDialog(TRAIN_POD_LOCKED), upgradePodDialog(TRAIN_POD_UNLOCKED),
	1.0f, "upgradingBuster", "upgradeBuster2", nullptr, weaponsBusterPodDemo,
};
constexpr UpgradePodDef AIR_POD = {
	AIR_POD_X, AIR_POD_Y, false, UPGRADE_ARM, 15,
	upgradePodDialog(POD_CAIN_INTRO), upgradePodDialog(AIR_POD_LOCKED), upgradePodDialog(AIR_POD_UNLOCKED),
	1.0f, "upgradingNormal", "upgradeGloves", nullptr, playerPunchPodDemo,
};
constexpr UpgradePodDef WATER_POD = {
	WATER_POD_X, WATER_POD_Y, false, UPGRADE_LEG, 15,
	upgradePodDialog(POD_CAIN_INTRO), upgradePodDialog(WATER_POD_LOCKED), upgradePodDialog(WATER_POD_UNLOCKED),
	1.0f, "upgradingNormal", "upgradeBoots", nullptr, playerAirDashPodDemo,
};
void onSigma1PodInstall()
{
	// upgrade_pod.gd sets GameManager.chips_spent = 160 on Sigma1Level.
	gameState.chipsSpent = 160;
}

constexpr UpgradePodDef SPACE_POD = {
	SPACE_POD_X, SPACE_POD_Y, false, UPGRADE_CHEST2, 15,
	upgradePodDialog(POD_CAIN_INTRO), upgradePodDialog(SPACE_POD_LOCKED), upgradePodDialog(SPACE_POD_UNLOCKED),
	1.0f, "upgradingNormal", "upgradeChest2", nullptr, playerKickPodDemo,
};
constexpr UpgradePodDef SIGMA1_POD = {
	SIGMA1_POD_X, SIGMA1_POD_Y, SIGMA1_POD_MIRRORED, UPGRADE_HADOUKEN, 0,
	upgradePodDialog(POD_CAIN_INTRO), upgradePodDialog(SIGMA1_POD_UNLOCKED), upgradePodDialog(SIGMA1_POD_UNLOCKED),
	-2.0f, "upgradingNormal", "upgradeHadouken", onSigma1PodInstall, playerHadoukenPodDemo,
};
collision::Rect s_podSolids[UPGRADE_POD_SOLID_COUNT];

} // namespace

static StageId s_current = STAGE_NONE;
static bool s_zeroAssetsLoaded;
static C3D_Tex s_bgTexture;
static C3D_Tex s_bgAnimTexture;
static C3D_Tex s_trainMountainTexture;
static C3D_Tex s_extraEnemiesTexture;
static C3D_Tex s_airTextures[sizeof(airTextures) / sizeof(*airTextures)];
static unsigned s_airTexturesLoaded;
static C3D_Tex s_waterTextures[sizeof(waterTexturePaths) / sizeof(*waterTexturePaths)];
static unsigned s_waterTexturesLoaded;
static C3D_Tex s_spaceTextures[sizeof(spaceTexturePaths) / sizeof(*spaceTexturePaths)];
static unsigned s_spaceTexturesLoaded;
static C3D_Tex s_sigma1Textures[sizeof(sigma1TexturePaths) / sizeof(*sigma1TexturePaths)];
static unsigned s_sigma1TexturesLoaded;
static C3D_Tex s_sigma2Textures[sizeof(sigma2TexturePaths) / sizeof(*sigma2TexturePaths)];
static unsigned s_sigma2TexturesLoaded;
static C3D_Tex s_sigma3Textures[sizeof(sigma3TexturePaths) / sizeof(*sigma3TexturePaths)];
static unsigned s_sigma3TexturesLoaded;
static C3D_Tex s_sigma4Textures[sizeof(sigma4TexturePaths) / sizeof(*sigma4TexturePaths)];
static unsigned s_sigma4TexturesLoaded;
static bool s_bgLoaded;
static bool s_bgAnimLoaded;
static bool s_trainMountainLoaded;
static bool s_extraLoaded;

static bool loadExtraEnemies(TextureMemory memory)
{
	if (!(s_extraLoaded = texLoad("romfs:/enemies_extra.t3x", s_extraEnemiesTexture, memory)))
		return false;
	gameview::setupGameplayRects(s_extraEnemiesTexture, ENEMIES_EXTRA_RECT_START, GAMEPLAY_RECT_COUNT);
	return true;
}

static bool loadIntro()
{
	if (!stageLoad())
		return false;
	if (!(s_bgLoaded = texLoad("romfs:/intro_bg.t3x", s_bgTexture, TextureMemory::Ram)))
		return false;
	if (!loadExtraEnemies(TextureMemory::Vram))
		return false;
	if (gameState.lightsEnabled)
		gameview::prepareIntroPlayerPalette();
	return propsLoad() && beeBladerLoad() && vileLoad() && introBossLoad();
}

static bool loadFire()
{
	if (!stageLoadFrom("romfs:/fire_stage.bin", "romfs:/fire_tiles.t3x", true))
		return false;
	if (!(s_bgLoaded = texLoad("romfs:/fire_bg.t3x", s_bgTexture, TextureMemory::Ram)))
		return false;
	if (!(s_bgAnimLoaded = texLoad("romfs:/fire_bg_anim.t3x", s_bgAnimTexture, TextureMemory::Ram)))
		return false;
	return upgradePodLoad(FIRE_POD) && feLoad() && fireBossLoad();
}

static bool loadSwamp()
{
	if (!stageLoadFrom("romfs:/swamp_stage.bin", "romfs:/swamp_tiles.t3x", true))
		return false;
	if (!(s_bgLoaded = texLoad("romfs:/swamp_bg.t3x", s_bgTexture, TextureMemory::Ram)))
		return false;
	s_bgAnimLoaded = texLoad("romfs:/swamp_bg_detail.t3x", s_bgAnimTexture, TextureMemory::Ram);
	return s_bgAnimLoaded && upgradePodLoad(SWAMP_POD) &&
	       upgradePodSolids(s_podSolids) && swamp::gimmicks::load() &&
	       loadExtraEnemies(TextureMemory::Ram) &&
	       feLoadAtlas(TextureMemory::Ram) && swamp::enemies::load() && swamp::boss::load();
}

static bool loadSnow()
{
	if (!stageLoadFrom("romfs:/snow_stage.bin", "romfs:/snow_tiles.t3x", true))
		return false;
	if (!(s_bgLoaded = texLoad("romfs:/snow_bg.t3x", s_bgTexture, TextureMemory::Ram)))
		return false;
	s_bgAnimLoaded = texLoad("romfs:/snow_bg_detail.t3x", s_bgAnimTexture, TextureMemory::Ram);
	return s_bgAnimLoaded && upgradePodLoad(SNOW_POD) &&
	       upgradePodSolids(s_podSolids) && snow::gimmicks::load() &&
	       loadExtraEnemies(TextureMemory::Ram) && snow::enemies::load() && snow::boss::load();
}

static bool loadDesert()
{
	if (!stageLoadFrom("romfs:/desert_stage.bin", "romfs:/desert_tiles.t3x", true))
		return false;
	if (!(s_bgLoaded = texLoad("romfs:/desert_bg.t3x", s_bgTexture, TextureMemory::Ram)))
		return false;
	s_bgAnimLoaded = texLoad("romfs:/desert_bg_detail.t3x", s_bgAnimTexture, TextureMemory::Ram);
	return s_bgAnimLoaded && upgradePodLoad(DESERT_POD) &&
	       upgradePodSolids(s_podSolids) && desert::load() && desert::gimmicks::load() &&
	       desert::enemies::load() && desert::boss::load();
}

static bool loadTrain()
{
	if (!stageLoadFrom("romfs:/train_stage.bin", "romfs:/train_tiles.t3x", true))
		return false;
	if (!(s_bgLoaded = texLoad("romfs:/train_bg.t3x", s_bgTexture, TextureMemory::Ram)))
		return false;
	if (!(s_bgAnimLoaded = texLoad("romfs:/train_bg_detail.t3x", s_bgAnimTexture, TextureMemory::Ram)))
		return false;
	s_trainMountainLoaded = texLoad("romfs:/train_mountains.t3x", s_trainMountainTexture, TextureMemory::Ram);
	return s_trainMountainLoaded && upgradePodLoad(TRAIN_POD) && upgradePodSolids(s_podSolids) &&
	       train::load(s_trainMountainTexture) && train::gimmicks::load() &&
	       loadExtraEnemies(TextureMemory::Ram) && feLoadAtlas(TextureMemory::Ram) &&
	       snow::enemies::load() && desert::enemies::load() && train::enemies::load() && train::boss::load();
}

static bool loadAir()
{
	if (!stageLoadFrom("romfs:/air_stage.bin", "romfs:/air_tiles.t3x", true))
		return false;
	for (const AirTexture& tex : airTextures)
	{
		if (!texLoad(tex.path, s_airTextures[s_airTexturesLoaded], TextureMemory::Ram))
			return false;
		++s_airTexturesLoaded;
	}
	// Reuse the existing enemy and projectile atlases without entering their stages.
	return upgradePodLoad(AIR_POD) && upgradePodSolids(s_podSolids) &&
	       air::load(s_airTextures) && air::gimmicks::load() &&
	       loadExtraEnemies(TextureMemory::Ram) && feLoadAtlas(TextureMemory::Ram) &&
	       swamp::enemies::load() && snow::enemies::load() && train::enemies::load() &&
	       air::enemies::load() && air::boss::load();
}

static bool loadWater()
{
	if (!stageLoadFrom("romfs:/water_stage.bin", "romfs:/water_tiles.t3x", true))
		return false;
	for (const char* path : waterTexturePaths)
	{
		if (!texLoad(path, s_waterTextures[s_waterTexturesLoaded], TextureMemory::Ram))
			return false;
		++s_waterTexturesLoaded;
	}
	return upgradePodLoad(WATER_POD) && upgradePodSolids(s_podSolids) &&
	       waterstage::load(s_waterTextures) && water::gimmicks::load() &&
	       swamp::enemies::load() && feLoadAtlas(TextureMemory::Ram) &&
	       water::enemies::load() && water::boss::load();
}

static bool loadSpace()
{
	if (!stageLoadFrom("romfs:/space_stage.bin", "romfs:/space_tiles.t3x", true))
		return false;
	for (const char* path : spaceTexturePaths)
	{
		if (!texLoad(path, s_spaceTextures[s_spaceTexturesLoaded], TextureMemory::Ram))
			return false;
		++s_spaceTexturesLoaded;
	}
	return upgradePodLoad(SPACE_POD) && upgradePodSolids(s_podSolids) &&
	       space::load(s_spaceTextures) && space::gimmicks::load() &&
	       loadExtraEnemies(TextureMemory::Ram) && feLoadAtlas(TextureMemory::Ram) &&
	       swamp::enemies::load() && desert::enemies::load() && air::enemies::load() &&
	       space::enemies::load() && space::boss::load();
}

static bool loadSigma1()
{
	if (!stageLoadFrom("romfs:/sigma1_stage.bin", "romfs:/sigma1_tiles.t3x", true))
		return false;
	for (const char* path : sigma1TexturePaths)
	{
		if (!texLoad(path, s_sigma1Textures[s_sigma1TexturesLoaded], TextureMemory::Ram))
			return false;
		++s_sigma1TexturesLoaded;
	}
	return upgradePodLoad(SIGMA1_POD) && sigma1::load(s_sigma1Textures) && sigma1::gimmicks::load() &&
	       loadExtraEnemies(TextureMemory::Ram) && feLoadAtlas(TextureMemory::Ram) &&
	       swamp::enemies::load() && snow::enemies::load() && desert::enemies::load() &&
	       train::enemies::load() && air::enemies::load() && water::enemies::load() &&
	       train::enemies::loadFortressHeadBangerArt() && sigma1::enemies::load() && sigma1::bosses::load();
}

static bool loadSigma2()
{
	if (!stageLoadFrom("romfs:/sigma2_stage.bin", "romfs:/sigma2_tiles.t3x", true))
		return false;
	for (const char* path : sigma2TexturePaths)
	{
		if (!texLoad(path, s_sigma2Textures[s_sigma2TexturesLoaded], TextureMemory::Ram))
			return false;
		++s_sigma2TexturesLoaded;
	}
	return sigma2::load(s_sigma2Textures) && sigma2::gimmicks::load() &&
	       loadExtraEnemies(TextureMemory::Ram) && feLoadAtlas(TextureMemory::Ram) &&
	       snow::enemies::load() && desert::enemies::load() && air::enemies::load() &&
	       sigma2::enemies::load() && sigma2::bosses::load();
}

static bool loadSigma3()
{
	if (!stageLoadFrom("romfs:/sigma3_stage.bin", "romfs:/sigma3_tiles.t3x", true))
		return false;
	for (const char* path : sigma3TexturePaths)
	{
		if (!texLoad(path, s_sigma3Textures[s_sigma3TexturesLoaded], TextureMemory::Ram))
			return false;
		++s_sigma3TexturesLoaded;
	}
	return sigma3::load(s_sigma3Textures) && sigma3::gimmicks::load() &&
	       loadExtraEnemies(TextureMemory::Ram) && feLoadAtlas(TextureMemory::Ram) &&
	       swamp::enemies::load() && train::enemies::load() && water::enemies::load() &&
	       train::enemies::loadFortressHeadBangerArt() && sigma3::enemies::load() && sigma3::bosses::load();
}

static bool loadSigma4()
{
	if (!stageLoadFrom("romfs:/sigma4_stage.bin", "romfs:/sigma4_tiles.t3x", true))
		return false;
	for (const char* path : sigma4TexturePaths)
	{
		if (!texLoad(path, s_sigma4Textures[s_sigma4TexturesLoaded], TextureMemory::Ram))
			return false;
		++s_sigma4TexturesLoaded;
	}
	return sigma4::load(s_sigma4Textures) && sigma4::bosses::load();
}

bool stageManagerLoadZeroAssets()
{
	if (s_zeroAssetsLoaded)
		return true;
	if (s_current == STAGE_NONE)
		return false;
	s_zeroAssetsLoaded = zeroSprites::load(s_current == STAGE_INTRO) && zeroFx::load();
	if (!s_zeroAssetsLoaded)
	{
		zeroSprites::unload();
		zeroFx::unload();
	}
	return s_zeroAssetsLoaded;
}

bool stageManagerZeroAssetsLoaded() { return s_zeroAssetsLoaded; }

bool stageManagerLoad(StageId id)
{
	stageManagerUnload();
	// A temporary unlock can be turned off while Zero is still in the previous stage.
	if (gameStateIsZeroActive() && !gameStateZeroAvailable())
		gameStateSelectCharacter(false);
	bool ok = false;
	switch (id)
	{
		case STAGE_INTRO: ok = loadIntro(); break;
		case STAGE_FIRE: ok = loadFire(); break;
		case STAGE_SWAMP: ok = loadSwamp(); break;
		case STAGE_SNOW: ok = loadSnow(); break;
		case STAGE_DESERT: ok = loadDesert(); break;
		case STAGE_TRAIN: ok = loadTrain(); break;
		case STAGE_AIR: ok = loadAir(); break;
		case STAGE_WATER: ok = loadWater(); break;
		case STAGE_SPACE: ok = loadSpace(); break;
		case STAGE_SIGMA1: ok = loadSigma1(); break;
		case STAGE_SIGMA2: ok = loadSigma2(); break;
		case STAGE_SIGMA3: ok = loadSigma3(); break;
		case STAGE_SIGMA4: ok = loadSigma4(); break;
		default: break;
	}
	if (!ok)
	{
		stageManagerUnload();
		return false;
	}
	s_current = id;
	if (!lightingLoad(id) || (gameStateZeroAvailable() && !stageManagerLoadZeroAssets()))
	{
		stageManagerUnload();
		return false;
	}
	if (id == STAGE_SWAMP || id == STAGE_SNOW || id == STAGE_DESERT || id == STAGE_TRAIN ||
	    id == STAGE_AIR || id == STAGE_WATER || id == STAGE_SPACE)
		worldBindPodSolids(s_podSolids, UPGRADE_POD_SOLID_COUNT);
	return true;
}

void stageManagerUnload()
{
	weaponsZero::reset();
	zeroSprites::unload();
	zeroFx::unload();
	s_zeroAssetsLoaded = false;
	gameEnding::unload();
	water::clear();
	lightingExit();
	worldBindBossSolids(nullptr, 0);
	worldBindBossDecks(nullptr, 0);
	sigma4::bosses::exit();
	sigma4::exit();
	while (s_sigma4TexturesLoaded)
		C3D_TexDelete(&s_sigma4Textures[--s_sigma4TexturesLoaded]);
	sigma3::bosses::exit();
	sigma3::enemies::exit();
	sigma3::gimmicks::exit();
	sigma3::exit();
	while (s_sigma3TexturesLoaded)
		C3D_TexDelete(&s_sigma3Textures[--s_sigma3TexturesLoaded]);
	sigma2::bosses::exit();
	sigma2::enemies::exit();
	sigma2::gimmicks::exit();
	sigma2::exit();
	while (s_sigma2TexturesLoaded)
		C3D_TexDelete(&s_sigma2Textures[--s_sigma2TexturesLoaded]);
	sigma1::bosses::exit();
	sigma1::enemies::exit();
	sigma1::gimmicks::exit();
	sigma1::exit();
	while (s_sigma1TexturesLoaded)
		C3D_TexDelete(&s_sigma1Textures[--s_sigma1TexturesLoaded]);
	space::boss::exit();
	space::enemies::exit();
	space::gimmicks::exit();
	space::exit();
	while (s_spaceTexturesLoaded)
		C3D_TexDelete(&s_spaceTextures[--s_spaceTexturesLoaded]);
	water::boss::exit();
	water::enemies::exit();
	water::gimmicks::exit();
	waterstage::exit();
	while (s_waterTexturesLoaded)
		C3D_TexDelete(&s_waterTextures[--s_waterTexturesLoaded]);
	// Each module's exit is null-safe, so a partial load can be unwound too.
	air::boss::exit();
	air::enemies::exit();
	introBossExit();
	vileExit();
	fireBossExit();
	swamp::boss::exit();
	snow::boss::exit();
	desert::boss::exit();
	train::boss::exit();
	worldBindPodSolids(nullptr, 0);
	upgradePodExit();
	beeBladerExit();
	propsExit();
	feExit();
	swamp::enemies::exit();
	swamp::gimmicks::exit();
	snow::gimmicks::exit();
	snow::enemies::exit();
	desert::enemies::exit();
	desert::gimmicks::exit();
	desert::exit();
	train::enemies::unloadFortressHeadBangerArt();
	train::enemies::exit();
	train::gimmicks::exit();
	train::exit();
	air::gimmicks::exit();
	air::exit();
	while (s_airTexturesLoaded)
		C3D_TexDelete(&s_airTextures[--s_airTexturesLoaded]);
	if (s_trainMountainLoaded)
	{
		C3D_TexDelete(&s_trainMountainTexture);
		s_trainMountainLoaded = false;
	}
	if (s_extraLoaded)
	{
		for (int i = ENEMIES_EXTRA_RECT_START; i < GAMEPLAY_RECT_COUNT; ++i)
			gameview::gameplayImages[i] = {};
		C3D_TexDelete(&s_extraEnemiesTexture);
		s_extraLoaded = false;
	}
	if (s_bgAnimLoaded)
	{
		C3D_TexDelete(&s_bgAnimTexture);
		s_bgAnimLoaded = false;
	}
	if (s_bgLoaded)
	{
		C3D_TexDelete(&s_bgTexture);
		s_bgLoaded = false;
	}
	stageUnload();
	s_current = STAGE_NONE;
}

StageId stageManagerCurrent()
{
	return s_current;
}

C3D_Tex* stageManagerBgTexture()
{
	return s_bgLoaded ? &s_bgTexture : NULL;
}

C3D_Tex* stageManagerBgAnimTexture()
{
	return s_bgAnimLoaded ? &s_bgAnimTexture : NULL;
}

