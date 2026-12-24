/* Nintendo 3DS Intro Stage.
 *
 * The top screen carries the game picture: a 384x216 viewport centred in the
 * 400x240 panel with a black border all around it.  The picture shows the
 * Intro Stage of the original game, the highway, and X walks around in it
 * with the movement of the original game.  The camera follows X and the
 * stage is drawn tile by tile, only the tiles that are on the screen are
 * drawn.
 *
 * The bottom screen carries the console with the state of X, his position,
 * the place of the camera, the number of the tiles that were drawn and the
 * measured frame rate.
 *
 *   Left / Right   walk to the left or to the right
 *   B              jump, the height of the jump depends on how long it is held
 *   A or R         dash
 *   Y              shoot, holding the button charges the shot
 *   START          pause or resume the stage
 *
 * The sprite sheet of X is a single 512x512 RGBA5551 texture in the RomFS.
 * Every frame is a rectangle inside that texture, so one texture and a table
 * of rectangles are all the viewer needs.  The shots, the effects of the
 * movement and the aura of the charged shot live in a second texture of
 * 512x512. The HUD and enemies use two gameplay textures.
 */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <stdio.h>

#include "audio.h"
#include "boss_death.h"
#include "camera.h"
#include "collectibles.h"
#include "dialog.h"
#include "enemies.h"
#include "enemy_system.h"
#include "game_state.h"
#include "game_view.h"
#include "menu.h"
#include "pause_menu.h"
#include "player.h"
#include "ladder.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_manager.h"
#include "vfx.h"
#include "weapon_obtain.h"
#include "weapons.h"
#include "upgrade_pod.h"


using namespace gameview;
using namespace gameflow;
using namespace pausemenu;

enum AppState { APP_TITLE, APP_STAGE_SELECT, APP_PLAYING, APP_WEAPON_OBTAIN };

/* Everything the main loop carries from one frame to the next. */
struct Game
{
	C3D_RenderTarget* top;
	AppState appState;
	Player player;
	PauseText pauseText;
	C2D_TextBuf pauseBuffer;

	int activeCheckpoint;
	int animIndex, frameIndex;
	float frameTimer;

	bool paused;
	int pauseSelection, warpSelection, warpRequest;
	bool returnToSelect;
	bool quit;

	int previousCircleDirection, previousCircleDx;
	u64 lastTime, fpsStart;
	unsigned fpsFrames;
	int fps;
};

/* The buttons and the pad of one frame. */
struct Pad
{
	u32 down, held;
	circlePosition circle;
	int circleMove;
};

static PrintConsole* s_console = NULL;
static float s_msUpdate, s_msAudio, s_msConsole;

static constexpr unsigned CONSOLE_REFRESH_FRAMES = 8;
static constexpr float WATER_CONSOLE_DEADLINE_MS = 1000.0f / 60.0f - 3.0f;

struct WaterConsole
{
	u64 drawStarted;
	unsigned framesSinceRefresh;
	float windowAudioPeak, displayedAudioPeak;
};

static WaterConsole s_waterConsole;

static float tickMs(u64 from)
{
	return (float)(svcGetSystemTick() - from) * 1000.0f / SYSCLOCK_ARM11;
}

/* Show the state of X on the bottom screen. */
static void updateConsole(const Player* player, const char* animName, int fps,
                          int activeCheckpoint)
{
	/* The console writes into the frame buffer of the bottom screen, which
	 * the CPU draws into, so the buffer is flushed by hand. */
	printf("\x1b[1;1HState: %-14s", playerStateName(player->state));
	/* The name of the animation is padded, so that a shorter name does not
	 * leave the letters of the longer name before it on the screen. */
	printf("\x1b[2;1HAnim : %-26s", animName);
	printf("\x1b[3;1HPos  : %5d,%5d", (int)player->x, (int)player->y);
	printf("\x1b[4;1HCam  : %5d,%5d", camPixelX, camPixelY);
	printf("\x1b[5;1HVel  : %3d,%3d    ", (int)player->vx, (int)player->vy);
	printf("\x1b[6;1HGrnd : %c  Wall: %c%c", player->onGround ? 'Y' : '.',
	       player->onLeftWall ? 'L' : '-', player->onRightWall ? 'R' : '-');
	printf("\x1b[7;1HTiles: %5d", tilesDrawn);
	printf("\x1b[8;1HShots: %2d/%2d  Vfx: %2d", weaponsShotCount(),
	       weaponsShotLimit(), vfxCount());
	printf("\x1b[9;1HFPS:%3d C%4.1f G%4.1f", fps, C3D_GetProcessingTime(), C3D_GetDrawingTime());
	const bool waterStage = stageManagerCurrent() == STAGE_WATER;
	if (waterStage)
		printf("\x1b[16;1HU%4.1f A%4.1f K%4.1f Amax%4.1f",
		       s_msUpdate, s_msAudio, s_msConsole, s_waterConsole.displayedAudioPeak);
	else
		printf("\x1b[16;1HU%4.1f A%4.1f K%4.1f", s_msUpdate, s_msAudio, s_msConsole);
	const int enemyCount = waterStage ? enemySystemActiveCount() : enemiesActiveCount();
	printf("\x1b[10;1HHP: %2d/%d  Enm: %2d", player->hp, player->maxHp, enemyCount);
	printf("\x1b[11;1HAudio: %-3s", audioIsEnabled() ? "ON" : "OFF");
	printf("\x1b[12;1HCP: %d  WAKE: %.2f   ", activeCheckpoint, wakeDark);
	printf("\x1b[13;1HLives: %2d  Hearts: %02X  Chips: %3d   ", gameState.lives,
	       gameState.heartsCollected, gameStateChipsAvailable());
	printf("\x1b[14;1HGodmode: %-3s  InfJump: %-3s", gameState.debugInvincible ? "ON" : "OFF",
	       gameState.debugInfJump ? "ON" : "OFF");
	printf("\x1b[15;1HSpent: %3d  Buster+: %s", gameState.chipsSpent,
	       gameState.upgradesUnlocked & UPGRADE_BUSTER ? "YES" : "NO ");

	GSPGPU_FlushDataCache(s_console->frameBuffer, BOTTOM_BYTES);
	gfxScreenSwapBuffers(GFX_BOTTOM, false);
}

static void refreshConsole(const Game& g, const char* animName)
{
	const u64 started = svcGetSystemTick();
	updateConsole(&g.player, animName, g.fps, g.activeCheckpoint);
	s_msConsole = tickMs(started);
}

static void updateWaterConsole(const Game& g, const char* animName)
{
	auto& console = s_waterConsole;
	if (s_msAudio > console.windowAudioPeak)
		console.windowAudioPeak = s_msAudio;
	if (console.framesSinceRefresh < CONSOLE_REFRESH_FRAMES)
		++console.framesSinceRefresh;
	if (console.framesSinceRefresh < CONSOLE_REFRESH_FRAMES || !console.drawStarted)
		return;

	// The last draw, this iteration's update, and audio have already used
	// part of the interval between VBlanks. Try again next frame if it is full.
	if (tickMs(console.drawStarted) >= WATER_CONSOLE_DEADLINE_MS)
		return;
	refreshConsole(g, animName);
	console.framesSinceRefresh = 0;
}

static void clearBottomScreen()
{
	consoleClear();
	GSPGPU_FlushDataCache(s_console->frameBuffer, BOTTOM_BYTES);
	gfxScreenSwapBuffers(GFX_BOTTOM, false);
}

static bool initSystems(Game& g)
{
	romfsInit();

	/* The console owns the bottom screen, so it is set up before the
	 * graphics stack takes over the top screen.  The console keeps the
	 * single buffered setup it brings up itself. */
	gfxInitDefault();
	s_console = consoleInit(GFX_BOTTOM, NULL);

	/* The top screen is drawn with citro2d. */
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
	C2D_Prepare();

	g.top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	if (!g.top)
	{
		printf("the top screen could not be created\n");
		return false;
	}
	if (!assetsLoad() || !dialogLoad())
		return false;

	g.pauseBuffer = loadPauseText(g.pauseText);
	if (!g.pauseBuffer)
		return false;

	gameStateReset();

	audioInit();
	clearBottomScreen();
	initAnimations();

	initStageFlow();
	g.activeCheckpoint = 0;
	g.animIndex = idleAnimation;
	g.frameIndex = 0;
	g.frameTimer = 0.0f;
	g.paused = false;
	g.pauseSelection = PAUSE_RESUME;
	g.warpSelection = 0;
	g.warpRequest = -1;
	g.returnToSelect = false;
	g.quit = false;
	g.previousCircleDirection = 0;
	g.previousCircleDx = 0;

	if (!menuLoad())
		return false;
	g.appState = APP_TITLE;
	menuShow(MENU_TITLE);
	g.lastTime = osGetTime();
	g.fpsStart = g.lastTime;
	g.fpsFrames = 0;
	g.fps = 60;
	return true;
}

static void shutdownSystems(Game& g)
{
	weaponobtain::unload();
	audioExit();
	C3D_FrameSync();
	C2D_TextBufDelete(g.pauseBuffer);
	C2D_Fini();
	stageManagerUnload();
	menuUnload();
	dialogExit();
	assetsFree();
	C3D_Fini();
	gfxExit();
	romfsExit();
}

static Pad readPad(Game& g)
{
	Pad pad;
	hidScanInput();
	pad.down = hidKeysDown();
	pad.held = hidKeysHeld();

	/* The cross and the stick of the circle pad both move X. */
	hidCircleRead(&pad.circle);
	const int circleDirection = (pad.circle.dy < -45) - (pad.circle.dy > 45);
	pad.circleMove = circleDirection != g.previousCircleDirection ? circleDirection : 0;
	g.previousCircleDirection = circleDirection;
	return pad;
}

/* The time since the last frame in milliseconds, kept below 100. */
static float frameElapsed(Game& g, u64& now)
{
	now = osGetTime();
	float elapsed = (float)(now - g.lastTime);
	g.lastTime = now;
	return elapsed > 100.0f ? 100.0f : elapsed;
}

static void backToMenu(Game& g)
{
	stageManagerUnload();
	menuLoad();
	menuShow(MENU_STAGE_SELECT);
	g.appState = APP_STAGE_SELECT;
}

static void beginPlaying(Game& g, int animIndex)
{
	s_waterConsole = {};
	g.warpSelection = 0;
	g.activeCheckpoint = 0;
	g.warpRequest = -1;
	g.paused = false;
	resetStage(g.player, 0);
	camPixelX = cameraLeft();
	camPixelY = cameraTop();
	g.animIndex = animIndex;
	g.frameIndex = 0;
	g.frameTimer = 0.0f;
	updateChargeAura(0.0f);
	g.appState = APP_PLAYING;
}

static void launchStage(Game& g, StageId stage)
{
	menuUnload();
	int animation;
	if (!startStage(stage, animation))
	{
		backToMenu(g);
		return;
	}
	beginPlaying(g, animation);
}

/* The title and the stage select, drawn instead of the stage. */
static void updateMenus(Game& g, const Pad& pad)
{
	const int mdx = (pad.circle.dx > 60 && g.previousCircleDx <= 60) -
	                (pad.circle.dx < -60 && g.previousCircleDx >= -60);
	g.previousCircleDx = pad.circle.dx;
	MenuEvent event = menuUpdate(pad.down, mdx, pad.circleMove);
	if (event == MENU_EVENT_OPEN_SELECT)
	{
		g.appState = APP_STAGE_SELECT;
		menuShow(MENU_STAGE_SELECT);
	}
	else if (event == MENU_EVENT_OPEN_TITLE)
	{
		g.appState = APP_TITLE;
		menuShow(MENU_TITLE);
	}
	else
	{
		const StageId stage = stageForMenuEvent(event);
		if (stage != STAGE_NONE)
			launchStage(g, stage);
	}

	audioUpdate();
	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	C2D_TargetClear(g.top, C2D_Color32(0, 0, 0, 255));
	C2D_Prepare();
	C2D_SceneBegin(g.top);
	if (g.appState != APP_PLAYING)
		menuDraw();
	C2D_Flush();
	C3D_FrameEnd(0);
}

/* The pause menu: moves the selection and applies the chosen option. */
static void updatePauseMenu(Game& g, const Pad& pad, bool& restart)
{
	const u32 down = pad.down;
	if (!g.paused)
	{
		g.paused = true;
		g.pauseSelection = PAUSE_RESUME;
		return;
	}
	if (down & (KEY_START | KEY_B))
	{
		g.paused = false;
		return;
	}
	if ((down & KEY_DUP) || pad.circleMove < 0)
		g.pauseSelection = (g.pauseSelection + PAUSE_OPTION_COUNT - 1) % PAUSE_OPTION_COUNT;
	else if ((down & KEY_DDOWN) || pad.circleMove > 0)
		g.pauseSelection = (g.pauseSelection + 1) % PAUSE_OPTION_COUNT;

	const bool left = (down & KEY_DLEFT) || (down & KEY_CPAD_LEFT);
	const bool right = (down & KEY_DRIGHT) || (down & KEY_CPAD_RIGHT);
	if (g.pauseSelection == PAUSE_WARP)
	{
		if (left)
			g.warpSelection = (g.warpSelection + warpCountNow() - 1) % warpCountNow();
		else if (right)
			g.warpSelection = (g.warpSelection + 1) % warpCountNow();
	}
	if (g.pauseSelection == PAUSE_INVINCIBLE && (left || right || (down & KEY_A)))
		gameState.debugInvincible = !gameState.debugInvincible;
	if (g.pauseSelection == PAUSE_INF_JUMP && (left || right || (down & KEY_A)))
		gameState.debugInfJump = !gameState.debugInfJump;
	if (g.pauseSelection == PAUSE_CHIPS && (left || right || (down & KEY_A)))
		gameState.debugChipBonus = !gameState.debugChipBonus;
	if (g.pauseSelection == PAUSE_LIGHTS && (left || right || (down & KEY_A)))
		gameState.lightsEnabled = !gameState.lightsEnabled;
	if (g.pauseSelection == PAUSE_FIRE_WEAPON && (left || right || (down & KEY_A)))
	{
		/* Unlocks or locks the weapon of Arson Vulpine with full energy, so that both of its
		 * shots can be tried without beating the boss every time. */
		gameStateSetDebugFireWeapon(!gameState.debugFireWeapon);
		weaponsCancelCharge();
	}
	if (g.pauseSelection == PAUSE_SWAMP_WEAPON && (left || right || (down & KEY_A)))
	{
		gameStateSetDebugSwampWeapon(!gameState.debugSwampWeapon);
		weaponsCancelCharge();
	}
	const bool optionToggle = g.pauseSelection == PAUSE_INVINCIBLE ||
	                          g.pauseSelection == PAUSE_INF_JUMP ||
	                          g.pauseSelection == PAUSE_FIRE_WEAPON ||
	                          g.pauseSelection == PAUSE_SWAMP_WEAPON || g.pauseSelection == PAUSE_CHIPS ||
	                          g.pauseSelection == PAUSE_LIGHTS;
	if ((down & KEY_A) && g.pauseSelection == PAUSE_WARP)
	{
		g.activeCheckpoint = warpTarget(g.warpSelection).checkpoint;
		g.warpRequest = g.warpSelection;
		restart = true;
		g.paused = false;
	}
	else if ((down & KEY_A) && !optionToggle)
	{
		if (g.pauseSelection == PAUSE_EXIT)
		{
			g.quit = true;
			return;
		}
		if (g.pauseSelection == PAUSE_STAGE_SELECT)
		{
			g.returnToSelect = true;
			g.paused = false;
			audioSetPaused(false);
		}
		restart = g.pauseSelection == PAUSE_RESTART_CHECKPOINT ||
		          g.pauseSelection == PAUSE_RESTART_STAGE;
		if (g.pauseSelection == PAUSE_RESTART_STAGE)
			g.activeCheckpoint = 0;
		g.paused = false;
	}
}

static PlayerInput readPlayerInput(const Pad& pad, bool hasSecondary)
{
	PlayerInput input = {};
	input.left  = (pad.held & KEY_LEFT) || pad.circle.dx < -30;
	input.right = (pad.held & KEY_RIGHT) || pad.circle.dx > 30;
	input.upHeld = (pad.held & KEY_UP) != 0;
	input.downHeld = (pad.held & KEY_DOWN) != 0;
	input.upPressed = (pad.down & KEY_UP) != 0;
	input.downPressed = (pad.down & KEY_DOWN) != 0;
	input.jumpPressed = (pad.down & KEY_B) != 0;
	input.jumpHeld = (pad.held & KEY_B) != 0;
	/* The dash sits on A. L and R double as punch/kick buttons with those upgrades installed. */
	input.dashPressed = (pad.down & KEY_A) != 0;
	input.dashHeld = (pad.held & KEY_A) != 0;
	input.shotPressed = (pad.down & KEY_Y) != 0;
	input.shotHeld = (pad.held & KEY_Y) != 0;
	input.secondaryHeld = (pad.held & (KEY_X | (hasSecondary ? (KEY_L | KEY_R) : 0))) != 0;
	return input;
}

/* One simulation step, paced by C3D_FRAME_SYNCDRAW.  Sets restart when X dies. */
static void updateGameplay(Game& g, Pad& pad, bool& restart)
{
	Player& player = g.player;
	if (dialogInput(pad.down))
	{
		pad.down &= ~(u32)(KEY_A | KEY_B);
		pad.held &= ~(u32)(KEY_A | KEY_B);
	}
	dialogUpdate();
	wakeUpdate();
	if (bossDeathHitstop())
	{
		bossDeathUpdate(STEP_TIME, player.x, player.y);
		return;
	}
	const bool hasGloves = (gameState.upgradesUnlocked & UPGRADE_ARM) != 0;
	const bool hasKick = (gameState.upgradesUnlocked & UPGRADE_CHEST2) != 0;
	PlayerInput input = readPlayerInput(pad, hasGloves || hasKick);

	const StageFrame frame = prepareStagePlayer(input, player, g.frameIndex);
	if (frame.podCutscene)
	{
		if (!upgradePodPlayerAnim())
			playerUpdate(&player, &input, STEP_TIME, true);
		return;
	}
	/* weapons.gd _input_cycle_weapon: L and R step over the unlocked weapons during gameplay. */
	if (!frame.controlsLocked && !frame.worldFrozen)
	{
		const bool secondaryCombo = (hasGloves && input.upHeld) || (hasKick && input.downHeld);
		if ((pad.down & KEY_L) && !secondaryCombo)
			weaponsCycleWeapon(-1);
		if ((pad.down & KEY_R) && !secondaryCombo)
			weaponsCycleWeapon(1);
	}
	updateStagePrePlayer(player, g.activeCheckpoint, pad.down, frame);
	if (frame.freezePlayer)
		return;
	playerUpdate(&player, &input, STEP_TIME, frame.controlsLocked);
	constrainStagePlayer(player);
	restart = (!gameState.debugInvincible && inInstantDeathArea(player)) ||
	          (player.hp == 0 && player.deathTimer == 0);
	if (restart && gameStateLoseLife())
	{
		/* Game Over (GameManager._on_died_timer_timeout): back to the Stage Select with fresh lives
		 * and full weapon energy for the next run. */
		restart = false;
		g.activeCheckpoint = 0;
		g.returnToSelect = true;
		gameStateRefillWeaponAmmo();
	}
	if (!restart)
		updateStagePostPlayer(player, input, g.activeCheckpoint, frame);
}

static bool returnToStageSelect(Game& g)
{
	g.returnToSelect = false;
	audioStopLoops();
	stageManagerUnload();
	wakeState = 0;
	dialogReset();
	bossDeathReset();
	collectiblesReset();
	if (!menuLoad())
		return false;
	g.appState = APP_STAGE_SELECT;
	menuShow(MENU_STAGE_SELECT);
	return true;
}

static void updateFrameRate(Game& g, u64 now)
{
	if (++g.fpsFrames < 30)
		return;
	u64 span = now - g.fpsStart;
	g.fps = span ? (int)((u64)g.fpsFrames * 1000 / span) : 60;
	g.fpsStart = now;
	g.fpsFrames = 0;
	s_waterConsole.displayedAudioPeak = s_waterConsole.windowAudioPeak;
	s_waterConsole.windowAudioPeak = 0.0f;
}

int main(int argc, char** argv)
{
	(void)argc;
	(void)argv;

	Game g;
	if (!initSystems(g))
		return 1;

	while (aptMainLoop())
	{
		Pad pad = readPad(g);
		u64 now;
		const float elapsed = frameElapsed(g, now);

		if (g.appState == APP_WEAPON_OBTAIN)
		{
			weaponobtain::update(pad.down);
			audioUpdate();
			weaponobtain::draw(g.top);
			if (weaponobtain::finished())
			{
				weaponobtain::unload();
				if (!returnToStageSelect(g))
					break;
			}
			continue;
		}

		if (g.appState != APP_PLAYING)
		{
			updateMenus(g, pad);
			continue;
		}

		const bool wasPaused = g.paused;
		const bool menuFrame = g.paused || (pad.down & KEY_START);
		bool restart = false;
		if (menuFrame)
		{
			updatePauseMenu(g, pad, restart);
			if (g.quit)
				break;
		}
		else
		{
			const StageFinish finish = finishStage(pad.down);
			if (finish == StageFinish::WeaponObtain)
			{
				clearBottomScreen();
				g.paused = false;
				g.appState = APP_WEAPON_OBTAIN;
				continue;
			}
			if (finish == StageFinish::StageSelect)
				g.returnToSelect = true;
			else
			{
				weaponsSetPlayerFrame(g.frameIndex);
				const u64 t0 = svcGetSystemTick();
				updateGameplay(g, pad, restart);
				s_msUpdate = tickMs(t0);
			}
		}

		if (g.returnToSelect)
		{
			if (!returnToStageSelect(g))
				break;
			continue;
		}
		if (restart)
		{
			resetStage(g.player, g.activeCheckpoint, g.warpRequest);
			g.warpRequest = -1;
		}
		if (g.paused != wasPaused)
			audioSetPaused(g.paused);
		const u64 tAudio = svcGetSystemTick();
		audioUpdate();
		s_msAudio = tickMs(tAudio);

		camPixelX = cameraLeft();
		camPixelY = cameraTop();
		const char* animName = stagePlayerAnim(g.player);
		if (restart)
		{
			g.animIndex = animIndexOf(animName);
			g.frameIndex = 0;
			g.frameTimer = 0.0f;
			updateChargeAura(0.0f);
		}
		if (!menuFrame)
		{
			if (!restart && !stageDoorFreezesAnimation())
			{
				const bool ladderIdle = g.player.ladder && g.player.ladderPose == LADDER_CLIMB &&
				                        g.player.vy == 0.0f;
				advanceAnimation(animIndexOf(animName), ladderIdle ? 0.0f : elapsed * stageDoorAnimationScale(),
				                 g.animIndex, g.frameIndex, g.frameTimer);
				updateChargeAura(STEP_TIME);
			}
			updateHealthHud();
			updateWeaponHud();
		}

		updateFrameRate(g, now);
		FrameInfo frame = { g.top, &g.player, g.animIndex, g.frameIndex, animName, g.paused,
		                    &g.pauseText, g.pauseSelection, g.warpSelection };
		const bool waterStage = stageManagerCurrent() == STAGE_WATER;
		if (waterStage)
			updateWaterConsole(g, animName);
		const u64 drawStarted = renderFrame(frame);
		if (waterStage)
			s_waterConsole.drawStarted = drawStarted;

		static unsigned consoleTick;
		if (!waterStage && (++consoleTick % CONSOLE_REFRESH_FRAMES) == 0)
			refreshConsole(g, animName);
	}

	shutdownSystems(g);
	return 0;
}
