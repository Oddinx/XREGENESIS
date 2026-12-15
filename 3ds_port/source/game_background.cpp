/* Parallax backgrounds of the Intro Stage and the Fire Stage. */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <array>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "boss_beeblader.h"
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
#include "vfx.h"
#include "weapons.h"
#include "fire_bg.h"
#include "intro_bg.h"

namespace gameview {

/* The parallax strips and their bottom edge rows share one texture. */
static Tex3DS_SubTexture s_bgStrip[INTRO_BG_LAYER_COUNT];
static Tex3DS_SubTexture s_bgEdge[INTRO_BG_LAYER_COUNT];
static Tex3DS_SubTexture s_fireBgLava;
static Tex3DS_SubTexture s_fireBgLavaPatches[FIRE_BG_LAVA_PATCH_COUNT];
static Tex3DS_SubTexture s_fireBgBack[2];
static Tex3DS_SubTexture s_fireBgBackAnim[2];

u32 fireBgTicks;

/* The texture itself is owned by the stage manager. */
void setupIntroBackground(void)
{
	for (int i = 0; i < INTRO_BG_LAYER_COUNT; ++i)
	{
		const IntroBgLayer* layer = &intro_bg_layers[i];
		Tex3DS_SubTexture* strip = &s_bgStrip[i];
		strip->width = layer->w;
		strip->height = layer->h;
		strip->left = (float)layer->x / INTRO_BG_ATLAS_WIDTH;
		strip->right = (float)(layer->x + layer->w) / INTRO_BG_ATLAS_WIDTH;
		strip->top = 1.0f - (float)layer->y / INTRO_BG_ATLAS_HEIGHT;
		strip->bottom = 1.0f - (float)(layer->y + layer->h) / INTRO_BG_ATLAS_HEIGHT;

		s_bgEdge[i] = *strip;
		s_bgEdge[i].height = 1;
		s_bgEdge[i].top = strip->bottom + 1.0f / INTRO_BG_ATLAS_HEIGHT;
	}
}

static void setFireSub(Tex3DS_SubTexture& sub, const FireBgRect& rect)
{
	sub.width = rect.w;
	sub.height = rect.h;
	sub.left = (float)rect.x / FIRE_BG_ATLAS_WIDTH;
	sub.right = (float)(rect.x + rect.w) / FIRE_BG_ATLAS_WIDTH;
	sub.top = 1.0f - (float)rect.y / FIRE_BG_ATLAS_HEIGHT;
	sub.bottom = 1.0f - (float)(rect.y + rect.h) / FIRE_BG_ATLAS_HEIGHT;
}

void setupFireBackground(void)
{
	setFireSub(s_fireBgLava, fire_bg_lava);
	for (int i = 0; i < FIRE_BG_LAVA_PATCH_COUNT; ++i)
	{
		const FireBgPatch& p = fire_bg_lava_patches[i];
		setFireSub(s_fireBgLavaPatches[i], { p.x, p.y, p.w, p.h });
	}
	setFireSub(s_fireBgBack[0], fire_bg_back[0]);
	setFireSub(s_fireBgBack[1], fire_bg_back[1]);
	setFireSub(s_fireBgBackAnim[0], fire_bg_back_anim[0]);
	setFireSub(s_fireBgBackAnim[1], fire_bg_back_anim[1]);
}

void drawFireBackground(const Player& player)
{
	const Camera* camera = cameraGet();
	C3D_Tex* texture = stageManagerBgTexture();
	if (!texture)
		return;
	const float camX = camera->x - VIEW_WIDTH * 0.5f;
	const float camY = camera->y - VIEW_HEIGHT * 0.5f;

	float x0 = FIRE_BG_LAVA_X - camX * FIRE_BG_SCROLL;
	float y0 = FIRE_BG_LAVA_Y - camY * FIRE_BG_SCROLL;
	x0 -= ceilf(x0 / FIRE_BG_LAVA_REPEAT_X) * FIRE_BG_LAVA_REPEAT_X;
	y0 -= ceilf(y0 / FIRE_BG_LAVA_REPEAT_Y) * FIRE_BG_LAVA_REPEAT_Y;
	C2D_Image lava = { texture, &s_fireBgLava };
	C3D_Tex* animTex = stageManagerBgAnimTexture();
	// SpriteFrames_tbbht: 6 frames at 6.0 FPS (10 ticks per frame at 60 FPS).
	const int lavaFrame = (int)((fireBgTicks / 10u) % 6u);
	const int pStart = fire_bg_lava_anim_start[lavaFrame];
	const int pCount = animTex ? fire_bg_lava_anim_count[lavaFrame] : 0;
	for (float x = x0; x < VIEW_WIDTH; x += FIRE_BG_LAVA_REPEAT_X)
		for (float y = y0; y < VIEW_HEIGHT; y += FIRE_BG_LAVA_REPEAT_Y)
		{
			const float fx = VIEW_X + floorf(x);
			const float fy = VIEW_Y + floorf(y);
			C2D_DrawImageAt(lava, fx, fy, 0.0f);
			for (int i = 0; i < pCount; ++i)
			{
				const int idx = pStart + i;
				const FireBgPatch& p = fire_bg_lava_patches[idx];
				C2D_Image patch = { animTex, &s_fireBgLavaPatches[idx] };
				C2D_DrawImageAt(patch, fx + (float)p.dstX, fy + (float)p.dstY, 0.0f);
			}
		}

	// fire_level.gd _background(): Background2 is only shown while x < -700 and y < 400.
	if (player.x < -700.0f && player.y < 400.0f)
	{
		float bx = FIRE_BG_BACK_X - camX * FIRE_BG_SCROLL;
		const float by = FIRE_BG_BACK_Y - camY * FIRE_BG_SCROLL;
		if (by < VIEW_HEIGHT && by + 500.0f > 0.0f)
		{
			bx -= ceilf(bx / 896.0f) * 896.0f;
			C2D_Image left = { texture, &s_fireBgBack[0] };
			C2D_Image right = { texture, &s_fireBgBack[1] };
			// SpriteFrames_dh4tm: 4 FPS, durations [10, 1, 8, 1] -> [150, 15, 120, 15] ticks.
			const u32 phase = fireBgTicks % 300u;
			const int animPatch = (phase >= 165u && phase < 285u) ? 1 : (phase >= 150u ? 0 : -1);
			for (float x = bx; x < VIEW_WIDTH; x += 896.0f)
			{
				const float fx = VIEW_X + floorf(x);
				const float fy = VIEW_Y + floorf(by);
				C2D_DrawImageAt(left, fx, fy, 0.0f);
				C2D_DrawImageAt(right, fx + 448.0f, fy, 0.0f);
				if (animPatch >= 0)
				{
					C2D_Image patch = { texture, &s_fireBgBackAnim[animPatch] };
					C2D_DrawImageAt(patch, fx + FIRE_BG_BACK_ANIM_X, fy + FIRE_BG_BACK_ANIM_Y, 0.0f);
				}
			}
		}
	}
}

void drawIntroBackground(void)
{
	const Camera* camera = cameraGet();
	float camX = camera->x - VIEW_WIDTH * 0.5f;
	float camY = camera->y - VIEW_HEIGHT * 0.5f;

	for (int i = 0; i < INTRO_BG_LAYER_COUNT; ++i)
	{
		const IntroBgLayer* layer = &intro_bg_layers[i];
		float repeat = (float)layer->repeatWidth;
		float x = (float)layer->baseX - camX * layer->scrollX;
		float y = (float)layer->baseY - camY * layer->scrollY;
		float bottom = y + (float)layer->h;
		float padding = fminf((float)layer->bottomPadding, (float)VIEW_HEIGHT - bottom);
		bool drawStrip = y < VIEW_HEIGHT && bottom > 0.0f;
		bool drawEdge = padding > 0.0f && bottom + padding > 0.0f;
		if (!drawStrip && !drawEdge)
			continue;

		/* Start at the copy covering the left edge, even for negative camera X. */
		x -= ceilf(x / repeat) * repeat;
		C2D_Image strip = { stageManagerBgTexture(), &s_bgStrip[i] };
		C2D_Image edge = { stageManagerBgTexture(), &s_bgEdge[i] };
		for (; x < VIEW_WIDTH; x += repeat)
		{
			if (drawStrip)
				C2D_DrawImageAt(strip, VIEW_X + x, VIEW_Y + y, 0.0f);
			if (drawEdge)
				C2D_DrawImageAt(edge, VIEW_X + x, VIEW_Y + bottom, 0.0f,
				                NULL, 1.0f, padding);
		}
	}
}

} // namespace gameview
