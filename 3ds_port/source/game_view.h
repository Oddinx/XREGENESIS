/* Shared constants and the public side of the top-screen rendering modules:
 * game_assets.cpp, game_sprites.cpp, game_background.cpp, game_lighting.cpp, game_draw.cpp.
 */
#pragma once

#include <3ds.h>
#include <citro2d.h>

#include "gameplay_anims.h"
#include "player.h"

/* The panel of the top screen. */
#define TOP_WIDTH   400
#define TOP_HEIGHT  240

/* The game viewport inside the panel. */
#define VIEW_WIDTH   384
#define VIEW_HEIGHT  216
#define VIEW_X       8
#define VIEW_Y       12
#define VIEW_RIGHT    (VIEW_X + VIEW_WIDTH)
#define VIEW_BOTTOM   (VIEW_Y + VIEW_HEIGHT)
#define VIEW_CENTER_X (VIEW_X + VIEW_WIDTH / 2)
#define VIEW_CENTER_Y (VIEW_Y + VIEW_HEIGHT / 2)

/* The bottom screen is 240 by 320 pixels and is stored rotated. */
#define BOTTOM_WIDTH  240
#define BOTTOM_HEIGHT 320
#define BOTTOM_BYTES  (BOTTOM_WIDTH * BOTTOM_HEIGHT * sizeof(u16))

/* The bars must be opaque in Citro2D's color format. */
static constexpr u32 COLOUR_BLACK = C2D_Color32(0, 0, 0, 255);

/* The length of one step of the game. */
#define STEP_TIME (1.0f / 60.0f)

namespace pausemenu
{
struct PauseText;
}

namespace lighting { struct BeamColor; }

namespace gameview {

// Where the camera is, in world pixels, and how many tiles the last frame drew.
extern int camPixelX, camPixelY;
extern int tilesDrawn;
extern u32 fireBgTicks;

extern C2D_Image gameplayImages[GAMEPLAY_RECT_COUNT];
// Light masks that share the FX atlas pixels with a linear sampler.
extern C2D_Image radialLight, streetlightBeam, spotlight;
extern int idleAnimation;

// game_assets.cpp
bool assetsLoad();
void assetsFree();
void setupGameplayRects(C3D_Tex& sheet, int first, int end);

// game_sprites.cpp
bool spritesLoad();
void spritesFree();
void initAnimations();
int findAnimation(const char* name);
int animIndexOf(const char* name);
int animationLastFrame(int animIndex);
void advanceAnimation(int wanted, float elapsed, int& animIndex, int& frameIndex,
                      float& frameTimer);
void prepareIntroPlayerPalette();
void copyIntroPlayerPalette(C3D_Tex& target, const C3D_Tex& source);
void drawPlayerAfterimages();
void drawXArmorAt(int animIndex, int frameIndex, float x, float y, float depth, const C2D_ImageTint* tint);
void drawSprite(int animIndex, int frameIndex, const Player* player, u32 lightTint, bool waterLight,
                bool scaledLight = false);
void drawShots(void);
void drawSandSpreaderFlashes();
void drawPlayerDeath(const Player& player);
void drawEffects(void);
void updateChargeAura(float dt);
void drawChargeAura(const Player* player, const char* animName);
void queueHealthRefillSfx(int amount);
void updateHealthHud(bool resetRefillSfx);
void drawHealthHud(const Player* player, float offsetY = 0.0f);
void updateWeaponHud(void);
void drawWeaponHud(float offsetY = 0.0f);

// game_background.cpp
void setupIntroBackground(void);
void setupFireBackground(void);
void drawFireBackground(const Player& player);
void drawIntroBackground(void);

// game_lighting.cpp
u32 introPlayerLightTint(const Player& player, bool zero);
void drawIntroBridgePiece(C2D_Image image, float worldX, float worldY, bool flip);
void submitIntroProjectileLights();
void submitFireLights();
u32 introProjectileTint(u32 base, const lighting::BeamColor& beam);
void drawStageLighting();
void submitZeroBusterLights(const Player& player, bool sampledStage);
void drawZeroSaberLights(const Player& player, bool showPlayer);
void drawFireLights();
void drawSigma2Lights();
void drawSigma3Lights();

// game_draw.cpp
void drawRect(float x, float y, float w, float h, u32 colour, float depth = 0.0f);

struct FrameInfo
{
	C3D_RenderTarget* top;
	const Player* player;
	int animIndex;
	int frameIndex;
	const char* animName;
	bool paused;
	const pausemenu::PauseText* pauseText;
	int pauseSelection;
	int warpSelection;
	int respawnTick;
	int readyAge;
	C3D_RenderTarget* bottom;
};

// Draw both panels in one frame and return Water's tick after waiting for VBlank.
u64 renderFrame(const FrameInfo& info);

} // namespace gameview
