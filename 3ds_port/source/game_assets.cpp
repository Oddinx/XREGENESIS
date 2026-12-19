/* The gameplay atlas (HUD, enemies, pickups) and the load/free of every top-screen texture. */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <array>
#include <math.h>
#include <string.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "boss_hud.h"
#include "boss_intro.h"
#include "boss_vile.h"
#include "camera.h"
#include "dialog.h"
#include "enemies.h"
#include "fire_entities.h"
#include "fire_progression.h"
#include "game_view.h"
#include "gameplay_anims.h"
#include "intro_progression.h"
#include "menu.h"
#include "pause_menu.h"
#include "pickups.h"
#include "player.h"
#include "props.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_manager.h"
#include "tex_loader.h"
#include "vfx.h"
#include "weapons.h"

namespace gameview {

static C3D_Tex s_gameplayTexture;
static Tex3DS_SubTexture s_gameplaySubTextures[GAMEPLAY_RECT_COUNT];
C2D_Image gameplayImages[GAMEPLAY_RECT_COUNT];

void setupGameplayRects(C3D_Tex& sheet, int first, int end)
{
	for (int i = first; i < end; ++i)
	{
		const GameplayRect& rect = gameplayRects[i];
		float size = (float)GAMEPLAY_ATLAS_SIZE;
		Tex3DS_SubTexture& sub = s_gameplaySubTextures[i];
		sub.width = rect.w;
		sub.height = rect.h;
		sub.left = rect.x / size;
		sub.right = (rect.x + rect.w) / size;
		sub.top = 1.0f - rect.y / size;
		sub.bottom = 1.0f - (rect.y + rect.h) / size;
		gameplayImages[i] = { &sheet, &sub };
	}
}

static bool loadGameplaySheet(const char* path, C3D_Tex& sheet, int first, int end)
{
	if (!texLoad(path, sheet, TextureMemory::Vram))
		return false;
	setupGameplayRects(sheet, first, end);
	return true;
}

bool assetsLoad()
{
	if (!spritesLoad())
		return false;
	return loadGameplaySheet("romfs:/gameplay_sheet.t3x", s_gameplayTexture, 0, ENEMIES_EXTRA_RECT_START) &&
	       bossHud::loadWarning();
}

void assetsFree()
{
	bossHud::freeWarning();
	C3D_TexDelete(&s_gameplayTexture);
	spritesFree();
}

} // namespace gameview
