/* Lifecycle of the stage-specific textures.
 *
 * Global assets (X, effects, HUD/gameplay sheet, dialogue UI, audio) are
 * loaded once at boot by main.cpp and freed on exit.  Everything that
 * belongs to one stage is loaded here, strictly on stage init, switch or
 * exit, never inside the 60 FPS loop:
 *
 *   STAGE_INTRO: stage_tiles.t3x + intro_stage.bin, intro_bg.t3x,
 *                enemies_extra.t3x, stage_props.t3x, boss_beeblader.t3x,
 *                boss_intro.t3x, boss_vile.t3x
 *   STAGE_FIRE:  fire_tiles.t3x + fire_stage.bin, fire_bg.t3x
 *   STAGE_SWAMP: swamp_tiles.t3x + swamp_stage.bin, swamp_bg.t3x, swamp_bg_detail.t3x,
 *                enemies_extra.t3x, fire_entities.t3x, swamp_enemies.t3x, swamp_gimmicks.t3x
 *   STAGE_SNOW:  snow_tiles.t3x + snow_stage.bin, snow_bg.t3x, snow_bg_detail.t3x
 *   STAGE_DESERT: desert_tiles.t3x + desert_stage.bin, desert_bg.t3x, desert_bg_detail.t3x
 *   STAGE_TRAIN: train_tiles.t3x + train_stage.bin, train_bg.t3x, train_bg_detail.t3x
 *   STAGE_AIR: air_tiles.t3x + air_stage.bin and Air parallax/prop atlases
 *   STAGE_WATER: water_tiles.t3x + water_stage.bin, parallax and lightmap
 *   STAGE_SPACE: space_tiles.t3x + space_stage.bin and Space parallax/prop atlases
 *   STAGE_SIGMA1: sigma1_tiles.t3x + sigma1_stage.bin and Sigma 1 parallax/prop atlases
 *   STAGE_SIGMA2: sigma2_tiles.t3x + sigma2_stage.bin and Sigma 2 parallax/prop atlases
 *   STAGE_SIGMA3: sigma3_tiles.t3x + sigma3_stage.bin and Sigma 3 parallax/prop atlases
 */
#pragma once

#include <citro3d.h>

enum StageId : int
{
	STAGE_NONE = -1,
	STAGE_INTRO = 0,
	STAGE_FIRE,
	STAGE_SWAMP,
	STAGE_SNOW,
	STAGE_DESERT,
	STAGE_TRAIN,
	STAGE_AIR,
	STAGE_WATER,
	STAGE_SPACE,
	STAGE_SIGMA1,
	STAGE_SIGMA2,
	STAGE_SIGMA3,
	STAGE_SIGMA4,
	STAGE_COUNT
};

/* Unloads the current stage, then loads the given one.  On failure nothing
 * stays loaded and false is returned. */
bool stageManagerLoad(StageId id);

/* Load on stage entry, or when the pause menu enables the test swap. */
bool stageManagerLoadZeroAssets();
bool stageManagerZeroAssetsLoaded();

/* Frees every stage texture.  Safe to call when nothing is loaded. */
void stageManagerUnload();

/* The loaded stage, STAGE_NONE when none. */
StageId stageManagerCurrent();

/* Textures owned by the stage manager, NULL while unloaded. */
C3D_Tex* stageManagerBgTexture();
C3D_Tex* stageManagerBgAnimTexture();
