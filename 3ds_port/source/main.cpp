/* Nintendo 3DS Intro Stage.
 *
 * The top screen carries the game picture: a 384x216 viewport centred in the
 * 400x240 panel with a black border all around it.  The picture shows the
 * Intro Stage of the original game, the highway, and X walks around in it
 * with the movement of the original game.  The camera follows X and the
 * stage is drawn tile by tile, only the tiles that are on the screen are
 * drawn.
 *
 * The optional bottom console shows the state of X, his position,
 * the place of the camera, the number of the tiles that were drawn and the
 * measured frame rate.
 *
 *   Left / Right   walk to the left or to the right
 *   B              jump, the height of the jump depends on how long it is held
 *   A or R         dash
 *   Y              shoot, holding the button charges the shot
 *   START          pause or resume the stage
 *   SELECT         swap X/Zero while standing still once Zero is available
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
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "achievements.h"
#include "achievements_menu.h"
#include "audio.h"
#include "boot_log.h"
#include "boss_death.h"
#include "boss_title.h"
#include "boss_vile.h"
#include "camera.h"
#include "character_swap.h"
#include "collectibles.h"
#include "dialog.h"
#include "debug_config.h"
#include "bottom_hud.h"
#include "enemies.h"
#include "enemy_system.h"
#include "game_state.h"
#include "loc.h"
#include "game_ending.h"
#include "game_intro.h"
#include "game_view.h"
#include "main_menu.h"
#include "menu.h"
#include "options_menu.h"
#include "pause_menu.h"
#include "player.h"
#include "player_afterimage.h"
#include "player_zero_sprites.h"
#include "ladder.h"
#include "results_menu.h"
#include "save_slots_menu.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_manager.h"
#include "stage_respawn.h"
#include "vfx.h"
#include "weapon_obtain.h"
#include "weapons.h"
#include "weapons_zero.h"
#include "upgrade_pod.h"


using namespace gameview;
using namespace gameflow;
using namespace pausemenu;

static FILE* s_bootLog;
static u64 s_bootStart;
static unsigned s_bootFrame;
static constexpr unsigned BOOT_TRACE_FRAMES = 3;

bool bootLogActive() { return s_bootLog != nullptr; }
unsigned bootLogFrame() { return s_bootLog ? s_bootFrame : 0; }

void bootLog(const char* format, ...)
{
	if (!s_bootLog)
		return;
	fprintf(s_bootLog, "%llu ms ", static_cast<unsigned long long>(osGetTime() - s_bootStart));
	va_list args;
	va_start(args, format);
	vfprintf(s_bootLog, format, args);
	va_end(args);
	fputc('\n', s_bootLog);
	fflush(s_bootLog);
}

static void openBootLog()
{
	s_bootStart = osGetTime();
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/XRegenesis", 0777);
	s_bootLog = fopen("sdmc:/3ds/XRegenesis/boot.log", "w");
	bootLog("main: entered, build %s %s", __DATE__, __TIME__);
}

static void closeBootLog()
{
	if (s_bootLog)
		fclose(s_bootLog);
	s_bootLog = nullptr;
}

enum AppState
{
	APP_GAME_INTRO, APP_SAVE_SLOTS_MENU, APP_MAIN_MENU, APP_OPTIONS_MENU, APP_ACHIEVEMENTS_MENU,
	APP_STAGE_SELECT, APP_BOSS_TITLE, APP_PLAYING, APP_WEAPON_OBTAIN, APP_RESULTS_MENU, APP_ENDING
};

/* Everything the main loop carries from one frame to the next. */
struct Game
{
	C3D_RenderTarget* top;
	C3D_RenderTarget* bottom;
	AppState appState;
	StageId finishedStage;
	StageId pendingStage;
	Player player;
	PauseText pauseText;
	C2D_TextBuf pauseBuffer;

	int activeCheckpoint;
	int animIndex, frameIndex;
	float frameTimer;

	bool paused;
	bool optionsFromStageSelect;
	int pauseSelection, warpSelection, warpRequest;
	int respawnTick = -1;
	int entryTick = -1, entryReadyAge = -1;
	bool respawnGameOver;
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
	touchPosition touch;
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
	const bool waterStage = stageManagerCurrent() == STAGE_WATER;
	const bool showFps = gameStateOptions().displayFps;
	if (showFps)
		printf("\x1b[9;1HFPS:%3d C%4.1f G%4.1f", fps, C3D_GetProcessingTime(), C3D_GetDrawingTime());
	if (showFps && waterStage)
		printf("\x1b[16;1HU%4.1f A%4.1f K%4.1f Amax%4.1f",
		       s_msUpdate, s_msAudio, s_msConsole, s_waterConsole.displayedAudioPeak);
	else if (showFps)
		printf("\x1b[16;1HU%4.1f A%4.1f K%4.1f", s_msUpdate, s_msAudio, s_msConsole);
	const int enemyCount = waterStage ? enemySystemActiveCount() : enemiesActiveCount();
	printf("\x1b[10;1HHP: %2d/%d  Enm: %2d", player->hp, player->maxHp, enemyCount);
	printf("\x1b[11;1HAudio: %-3s", audioIsEnabled() ? "ON" : "OFF");
	printf("\x1b[12;1HCP: %d  WAKE: %.2f   ", activeCheckpoint, wakeDark);
	printf("\x1b[13;1HLives: %2d  Hearts: %02X  Chips: %3d   ", gameState.lives,
	       gameState.heartsCollected, gameStateChipsAvailable());
	printf("\x1b[14;1HGodmode: %-3s  All Wpn: %-3s", gameState.debugInvincible ? "ON" : "OFF",
	       gameState.debugAllWeapons ? "ON" : "OFF");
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

static void clearBottomScreen(const Game& g)
{
	if (SHOW_BOTTOM_DEBUG_CONSOLE)
	{
		if (s_console)
		{
			consoleClear();
			GSPGPU_FlushDataCache(s_console->frameBuffer, BOTTOM_BYTES);
			gfxScreenSwapBuffers(GFX_BOTTOM, false);
		}
	}
	else if (g.bottom && C3D_FrameBegin(C3D_FRAME_SYNCDRAW))
	{
		C2D_Prepare();
		C2D_TargetClear(g.bottom, C2D_Color32(0, 0, 0, 255));
		C2D_SceneBegin(g.bottom);
		C3D_FrameEnd(0);
	}
}

static bool openStageSelect(Game& g)
{
	if (!menuLoad())
		return false;
	g.appState = APP_STAGE_SELECT;
	menuShow(MENU_STAGE_SELECT);
	return true;
}

static bool openSaveSlots(Game& g)
{
	clearBottomScreen(g);
	if (!saveSlotsMenu::load())
		return false;
	g.appState = APP_SAVE_SLOTS_MENU;
	return true;
}

static bool openMainMenu(Game& g, bool continuing)
{
	if (!mainMenu::load(continuing))
		return false;
	clearBottomScreen(g);
	g.appState = APP_MAIN_MENU;
	return true;
}

static bool initSystems(Game& g)
{
	bootLog("romfsInit: begin");
	const Result romfsResult = romfsInit();
	bootLog("romfsInit: Result=0x%08lX", static_cast<unsigned long>(static_cast<u32>(romfsResult)));
	if (R_FAILED(romfsResult))
		return false;

	/* The boot configuration assigns the bottom screen one owner. */
	bootLog("gfxInitDefault: begin");
	gfxInitDefault();
	const bool topBufferReady = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, nullptr, nullptr) != nullptr;
	const bool bottomBufferReady = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, nullptr, nullptr) != nullptr;
	bootLog("gfxInitDefault: returned, top_buffer=%d bottom_buffer=%d linear_free=%lu vram_free=%lu",
	        topBufferReady, bottomBufferReady,
	        static_cast<unsigned long>(linearSpaceFree()), static_cast<unsigned long>(vramSpaceFree()));
	if (!topBufferReady || !bottomBufferReady)
		return false;

	/* The top screen is drawn with citro2d. */
	bootLog("C3D_Init: begin");
	const bool c3dReady = C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	bootLog("C3D_Init: ok=%d", c3dReady);
	if (!c3dReady)
		return false;
	bootLog("C2D_Init: begin");
	const bool c2dReady = C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
	bootLog("C2D_Init: ok=%d", c2dReady);
	if (!c2dReady)
		return false;
	bootLog("C2D_Prepare: begin");
	C2D_Prepare();
	bootLog("C2D_Prepare: returned");

	bootLog("C2D_CreateScreenTarget(top): begin");
	g.top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	bootLog("C2D_CreateScreenTarget(top): ok=%d", g.top != nullptr);
	if (!g.top)
		return false;
	if (SHOW_BOTTOM_DEBUG_CONSOLE)
		s_console = consoleInit(GFX_BOTTOM, nullptr);
	else
	{
		g.bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
		bootLog("C2D_CreateScreenTarget(bottom): ok=%d", g.bottom != nullptr);
		if (!g.bottom || !bottomHud::load())
			return false;
	}
	bootLog("assetsLoad: begin");
	const bool assetsReady = assetsLoad();
	bootLog("assetsLoad: ok=%d", assetsReady);
	if (!assetsReady)
		return false;
	bootLog("dialogLoad: begin");
	const bool dialogReady = dialogLoad();
	bootLog("dialogLoad: ok=%d", dialogReady);
	if (!dialogReady)
		return false;

	bootLog("loadPauseText: begin");
	g.pauseBuffer = loadPauseText(g.pauseText);
	bootLog("loadPauseText: ok=%d", g.pauseBuffer != nullptr);
	if (!g.pauseBuffer)
		return false;

	bootLog("gameStateReset: begin");
	gameStateReset();
	gameStateLoadLanguage();
	achievementsLoad();
	bootLog("gameStateReset: returned");

	bootLog("audioInit: begin");
	audioInit();
	bootLog("audioInit: returned, ndsp_enabled=%d", audioIsEnabled());
	bootLog("initAnimations/initStageFlow: begin");
	initAnimations();
	initStageFlow();
	bootLog("initAnimations/initStageFlow: returned");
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

	g.appState = APP_GAME_INTRO;
	bootLog("game_intro::load: begin");
	const bool introReady = gameIntro::load(g.bottom);
	bootLog("game_intro::load: ok=%d", introReady);
	if (!introReady)
	{
		bootLog("openSaveSlots (intro fallback): begin");
		const bool slotsReady = openSaveSlots(g);
		bootLog("openSaveSlots (intro fallback): ok=%d", slotsReady);
		if (!slotsReady)
			return false;
	}
	bootLog("gameStateStartSaving: begin");
	const bool saveWorkerReady = gameStateStartSaving();
	bootLog("gameStateStartSaving: ok=%d", saveWorkerReady);
	if (!saveWorkerReady)
		return false;
	const bool saveIconReady = saveIndicator::load();
	bootLog("saveIndicator::load: ok=%d", saveIconReady);
	bootLog("stageRespawn::load: ok=%d", stageRespawn::load());
	g.lastTime = osGetTime();
	g.fpsStart = g.lastTime;
	g.fpsFrames = 0;
	g.fps = 60;
	return true;
}

static void shutdownSystems(Game& g)
{
	gameIntro::unload();
	saveSlotsMenu::unload();
	achievementsMenu::unload();
	mainMenu::unload();
	weaponobtain::unload();
	audioExit();
	C3D_FrameSync();
	resultsMenu::unload();
	bossTitle::unload();
	saveIndicator::unload();
	stageRespawn::unload();
	gameEnding::unload();
	bottomHud::unload();
	gameStateStopSaving();
	locExit();
	C2D_TextBufDelete(g.pauseBuffer);
	C2D_Fini();
	stageManagerUnload();
	menuUnload();
	dialogExit();
	assetsFree();
	if (g.bottom)
	{
		C3D_RenderTargetDetachOutput(g.bottom);
		C3D_RenderTargetDelete(g.bottom);
	}
	C3D_Fini();
	gfxExit();
	romfsExit();
}

static Pad readPad(Game& g)
{
	Pad pad = {};
	hidScanInput();
	pad.down = hidKeysDown();
	pad.held = hidKeysHeld();
	if (g.bottom && g.appState == APP_PLAYING && (pad.down & KEY_TOUCH))
		hidTouchRead(&pad.touch);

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

static void beginPlaying(Game& g, int animIndex)
{
	s_waterConsole = {};
	g.warpSelection = 0;
	g.activeCheckpoint = 0;
	g.warpRequest = -1;
	g.respawnTick = -1;
	g.entryTick = stageManagerCurrent() == STAGE_INTRO ? stageRespawn::teleportEndTick()
	                                                 : stageRespawn::RELOAD_TICK;
	g.entryReadyAge = -1;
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

static bool startPlayingStage(Game& g, StageId stage)
{
	int animation;
	if (!startStage(stage, animation))
		return openStageSelect(g);
	beginPlaying(g, animation);
	g.lastTime = osGetTime();
	return true;
}

static bool launchStage(Game& g, StageId stage, bool showTitle = true)
{
	audioSetBgm(-1);
	if (menuLoaded())
	{
		C3D_FrameSync();
		menuUnload();
	}
	if (showTitle && stage >= STAGE_FIRE && stage <= STAGE_SPACE &&
	    !gameStateWasMaverickStageCleared(stage) && bossTitle::load(stage))
	{
		clearBottomScreen(g);
		g.pendingStage = stage;
		g.appState = APP_BOSS_TITLE;
		return true;
	}
	return startPlayingStage(g, stage);
}

static bool enterSelectedGame(Game& g)
{
	if (gameStateIntroCleared())
		return openStageSelect(g);
	if (gameStateDifficulty() == GameDifficulty::Easy && gameState.lives < GAME_LIVES_EASY)
		gameState.lives = GAME_LIVES_EASY;
	return launchStage(g, STAGE_INTRO);
}

static int menuHorizontalMove(Game& g, const Pad& pad)
{
	const int move = (pad.circle.dx > 60 && g.previousCircleDx <= 60) -
	                 (pad.circle.dx < -60 && g.previousCircleDx >= -60);
	g.previousCircleDx = pad.circle.dx;
	return move;
}

static bool updateMainMenu(Game& g, const Pad& pad)
{
	const auto event = mainMenu::update(pad.down, pad.circleMove);
	audioUpdate();
	mainMenu::draw(g.top);
	if (event == mainMenu::Event::None)
		return true;
	if (event == mainMenu::Event::Options)
	{
		g.optionsFromStageSelect = false;
		optionsMenu::open();
		g.appState = APP_OPTIONS_MENU;
		return true;
	}
	if (event == mainMenu::Event::Achievements)
	{
		if (achievementsMenu::load())
			g.appState = APP_ACHIEVEMENTS_MENU;
		else
		{
			audioPlaySfx(SFX_MENU_DENY);
			mainMenu::resume();
		}
		return true;
	}
	mainMenu::unload();
	if (event == mainMenu::Event::Play)
		return enterSelectedGame(g);
	if (event == mainMenu::Event::Slots)
		return openSaveSlots(g);
	return false;
}

static bool updateOptionsMenu(Game& g, const Pad& pad)
{
	const auto event = optionsMenu::update(pad.down, menuHorizontalMove(g, pad), pad.circleMove);
	audioUpdate();
	optionsMenu::draw(g.top);
	if (event == optionsMenu::Event::Slots)
	{
		mainMenu::unload();
		return openSaveSlots(g);
	}
	if (event == optionsMenu::Event::Main)
	{
		if (g.optionsFromStageSelect)
		{
			mainMenu::unload();
			g.optionsFromStageSelect = false;
			return openStageSelect(g);
		}
		mainMenu::resume();
		g.appState = APP_MAIN_MENU;
	}
	return true;
}

static bool updateStageSelect(Game& g, const Pad& pad)
{
	MenuEvent event = menuUpdate(pad.down, menuHorizontalMove(g, pad), pad.circleMove);
	if (event == MENU_EVENT_OPEN_OPTIONS)
	{
		C3D_FrameSync();
		menuUnload();
		if (!mainMenu::load(true))
			return openStageSelect(g);
		clearBottomScreen(g);
		g.optionsFromStageSelect = true;
		optionsMenu::open();
		g.appState = APP_OPTIONS_MENU;
		return true;
	}
	if (event == MENU_EVENT_OPEN_TITLE)
	{
		C3D_FrameSync();
		menuUnload();
		return openMainMenu(g, true);
	}
	const StageId stage = stageForMenuEvent(event);
	if (stage != STAGE_NONE)
		return launchStage(g, stage);

	audioUpdate();
	if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW))
		return true;
	C2D_TargetClear(g.top, C2D_Color32(0, 0, 0, 255));
	C2D_Prepare();
	C2D_SceneBegin(g.top);
	menuDraw();
	saveIndicator::draw();
	C2D_Flush();
	bottomHud::draw(g.bottom, bottomHud::Mode::StageSelect);
	C3D_FrameEnd(0);
	return true;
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
	if (g.pauseSelection == PAUSE_CHIPS && (left || right || (down & KEY_A)))
		gameState.debugAllChips = !gameState.debugAllChips;
	if (g.pauseSelection == PAUSE_HADOUKEN_POD && (left || right || (down & KEY_A)))
		gameStateDebugHadoukenPod = !gameStateDebugHadoukenPod;
	if (g.pauseSelection == PAUSE_LIGHTS && (left || right || (down & KEY_A)))
		gameState.lightsEnabled = !gameState.lightsEnabled;
	if (g.pauseSelection == PAUSE_LEGACY_STAGE_SELECT && (left || right || (down & KEY_A)))
		menuLegacyStageSelect = !menuLegacyStageSelect;
	if (g.pauseSelection == PAUSE_ALL_WEAPONS && (left || right || (down & KEY_A)))
	{
		gameStateSetDebugAllWeapons(!gameState.debugAllWeapons);
		weaponsCancelCharge();
	}
	if (g.pauseSelection == PAUSE_ZERO_SWAP && (left || right || (down & KEY_A)) && !gameStateZeroUnlocked())
	{
		if (gameState.debugZeroSwap)
			gameState.debugZeroSwap = false;
		else
		{
			if (!stageManagerZeroAssetsLoaded())
				C3D_FrameSync();
			gameState.debugZeroSwap = stageManagerLoadZeroAssets();
		}
	}
	const bool optionToggle = g.pauseSelection == PAUSE_INVINCIBLE ||
	                          g.pauseSelection == PAUSE_ALL_WEAPONS ||
	                          g.pauseSelection == PAUSE_ZERO_SWAP || g.pauseSelection == PAUSE_CHIPS ||
	                          g.pauseSelection == PAUSE_HADOUKEN_POD || g.pauseSelection == PAUSE_LIGHTS ||
	                          g.pauseSelection == PAUSE_LEGACY_STAGE_SELECT;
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
			if (stageManagerCurrent() != STAGE_INTRO)
				gameStateSave();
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
	input.secondaryPressed = (pad.down & KEY_X) != 0;
	return input;
}

/* One simulation step, paced by C3D_FRAME_SYNCDRAW. */
static void updateGameplay(Game& g, Pad& pad, bool entering = false)
{
	Player& player = g.player;
	if (player.state == PLAYER_DEAD)
	{
		characterSwap::cancel();
		g.entryTick = g.entryReadyAge = -1;
		if (player.deathTimer == PLAYER_DEATH_TICKS)
			audioSetBgm(-1);
		if (player.deathTimer <= PLAYER_DEATH_TICKS - PLAYER_DEATH_POSE_TICKS)
			updateStageAfterPlayerDeath(player, g.activeCheckpoint);
		updateStagePresentation(player, true);
		if (--player.deathTimer == PLAYER_DEATH_TICKS - PLAYER_DEATH_POSE_TICKS)
			audioPlaySfx(SFX_PLAYER_DYING);
		if (player.deathTimer > 0)
			return;
		g.respawnGameOver = gameStateLoseLife();
		if (g.respawnGameOver)
		{
			g.activeCheckpoint = 0;
			gameStateRefillWeaponAmmo();
		}
		gameStateSave();
		g.respawnTick = 0;
		return;
	}
	const int hpBefore = player.hp;
	const float previousX = player.x, previousY = player.y;
	const bool wasDialog = dialogActive();
	if (dialogInput(pad.down))
	{
		pad.down &= ~(u32)(KEY_A | KEY_B);
		pad.held &= ~(u32)(KEY_A | KEY_B);
	}
	dialogUpdate();
	wakeUpdate(g.activeCheckpoint);
	if (bossDeathHitstop())
	{
		characterSwap::cancel();
		bossDeathUpdate(STEP_TIME, player.x, player.y);
		return;
	}
	const bool hasGloves = (gameState.upgradesUnlocked & UPGRADE_ARM) != 0;
	const bool hasKick = (gameState.upgradesUnlocked & UPGRADE_CHEST2) != 0;
	const bool zero = gameStateIsZeroActive();
	PlayerInput input = readPlayerInput(pad, !zero && (hasGloves || hasKick));
	if (zero && !entering && weaponsZero::hitstop(input))
		return;
	if (characterSwap::active())
		input = {};

	StageFrame frame = prepareStagePlayer(input, player, g.frameIndex, entering);
	if (entering)
	{
		updateStagePrePlayer(player, g.activeCheckpoint, 0, frame);
		if (wakeState == 3)
			updateIntroWakeWorld(player);
		if (!wakeState)
			updateStageRespawn(player);
		if (!wakeState && !frame.freezePlayer)
			updateStagePresentation(player, true);
		return;
	}
	if (frame.podCutscene)
	{
		characterSwap::cancel();
		if (!upgradePodPlayerAnim())
			playerUpdate(&player, &input, STEP_TIME, true);
		return;
	}
	const bool moving = input.left || input.right;
	const bool swapping = updateStageCharacterSwap(player, g.frameIndex, !wasDialog && (pad.down & KEY_SELECT),
	                                                frame, moving);
	int hpBeforeMovement = swapping ? player.hp : hpBefore;
	if (swapping)
	{
		input = {};
		frame.controlsLocked = true;
	}
	/* weapons.gd _input_cycle_weapon: L and R step over the unlocked weapons during gameplay. */
	if (!zero && !frame.controlsLocked && !frame.worldFrozen)
	{
		const bool secondaryCombo = (hasGloves && input.upHeld) || (hasKick && input.downHeld);
		if ((pad.down & KEY_L) && !secondaryCombo)
			weaponsCycleWeapon(-1);
		if ((pad.down & KEY_R) && !secondaryCombo)
			weaponsCycleWeapon(1);
	}
	updateStagePrePlayer(player, g.activeCheckpoint, swapping ? 0 : pad.down, frame);
	if (g.bottom && (pad.down & KEY_TOUCH) && !wasDialog && !dialogActive() && player.hp > 0 &&
	    !frame.controlsLocked && !frame.worldFrozen && !bossDeathActive())
	{
		const int beforeTouch = player.hp;
		if (bottomHud::touchGameplay(pad.touch.px, pad.touch.py, player) == bottomHud::Action::Escape)
		{
			if (stageManagerCurrent() != STAGE_INTRO)
				gameStateSave();
			audioPlaySfx(SFX_MENU_CONFIRM);
			g.returnToSelect = true;
			return;
		}
		const int recovered = player.hp - beforeTouch;
		queueHealthRefillSfx(recovered);
		hpBeforeMovement += recovered;
	}
	if (frame.freezePlayer)
	{
		if (!wakeState && !bossDeathActive())
			weaponsAdvanceSceneCharge(player, frame.shotHeld);
		gameStateRecordDamage(hpBeforeMovement, player.hp);
		return;
	}
	playerUpdate(&player, &input, STEP_TIME, frame.controlsLocked);
	constrainStagePlayer(player);
	if (!gameState.debugInvincible && inInstantDeathArea(player))
	{
		playerStartDeath(&player);
		cameraUpdate(player.x, player.y, STEP_TIME);
	}
	gameStateRecordDamage(hpBeforeMovement, player.hp);
	if (player.hp > 0 && !g.returnToSelect)
		updateStagePostPlayer(player, input, g.activeCheckpoint, frame);
	characterSwap::recordMotion(player.x - previousX, player.y - previousY);
}

static void saveActiveProgress()
{
	if (!gameStateSave())
		printf("No se pudo guardar el progreso en la SD.\n");
}

static void closeStage(Game& g)
{
	playerAfterimagesReset();
	g.returnToSelect = false;
	gameStateDiscardStageClear();
	audioStopLoops();
	C3D_FrameSync();
	stageManagerUnload();
	wakeState = 0;
	dialogReset();
	bossDeathReset();
	collectiblesReset();
}

static bool returnToStageSelect(Game& g)
{
	const StageId stage = stageManagerCurrent();
	closeStage(g);
	// Zero can reach Stage Select from the pause menu before combat is available.
	if (stage == STAGE_INTRO && !gameStateIntroCleared() && !gameStateIsZeroMode())
		return openMainMenu(g, true);
	return openStageSelect(g);
}

static bool beginResults(Game& g)
{
	closeStage(g);
	clearBottomScreen(g);
	g.paused = false;
	if (!resultsMenu::load(g.finishedStage))
		return false;
	g.appState = APP_RESULTS_MENU;
	return true;
}

static bool beginEnding(Game& g)
{
	const bool showZero = gameState.zeroUnlocked;
	if (gameState.totalDeaths == 0)
		achievementsUnlock(AchievementId::Perfection);
	g.activeCheckpoint = 0;
	g.paused = false;
	closeStage(g);
	audioSetBgm(-1);
	clearBottomScreen(g);
	if (!gameEnding::load(showZero))
	{
		achievementsUnlock(AchievementId::Sigma);
		if (!gameStateHasArmorOrTanks())
			achievementsUnlock(AchievementId::Purist);
		gameStateFinishFortress();
		saveActiveProgress();
		return false;
	}
	g.appState = APP_ENDING;
	return true;
}

static bool returnFromEnding(Game& g)
{
	C3D_FrameSync();
	gameEnding::unload();
	stageManagerUnload();
	dialogReset();
	gameStateFinishFortress();
	saveActiveProgress();
	return openMainMenu(g, true);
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

static void finishBootFrame(bool submitted)
{
	if (!bootLogActive())
		return;
	bootLog("frame %u: end, submitted=%d", s_bootFrame, submitted);
	if (s_bootFrame == BOOT_TRACE_FRAMES)
		closeBootLog();
}

int main(int argc, char** argv)
{
	(void)argc;
	(void)argv;

	openBootLog();
	Game g = {};
	if (!initSystems(g))
	{
		bootLog("initSystems: failed");
		closeBootLog();
		return 1;
	}

	bootLog("aptMainLoop: before first call");
	while (aptMainLoop())
	{
		if (bootLogActive())
		{
			++s_bootFrame;
			bootLog("aptMainLoop: entered, frame %u begin, state=%s", s_bootFrame,
			        g.appState == APP_GAME_INTRO ? "game_intro" : "save_slots_menu");
		}
		const unsigned traceFrame = bootLogFrame();
		Pad pad = readPad(g);
		u64 now;
		const float elapsed = frameElapsed(g, now);
		saveIndicator::update();
		achievementsUpdate((g.appState == APP_PLAYING && !g.paused && !(pad.down & KEY_START)) ||
		                   g.appState == APP_WEAPON_OBTAIN || g.appState == APP_RESULTS_MENU || g.appState == APP_ENDING);
		if (g.appState == APP_GAME_INTRO)
		{
			gameIntro::update(pad.down, elapsed * 0.001f);
			if (traceFrame)
				bootLog("frame %u: game_intro::update returned, audioUpdate begin", traceFrame);
			audioUpdate();
			if (traceFrame)
				bootLog("frame %u: audioUpdate returned, game_intro::draw begin", traceFrame);
			finishBootFrame(gameIntro::draw(g.top));
			if (gameIntro::finished())
			{
				gameIntro::unload();
				if (!openSaveSlots(g))
					break;
			}
			continue;
		}
		if (g.appState == APP_SAVE_SLOTS_MENU)
		{
			saveSlotsMenu::update(pad.down, menuHorizontalMove(g, pad), pad.circleMove);
			audioUpdate();
			if (traceFrame)
				bootLog("frame %u: save_slots_menu::draw begin", traceFrame);
			finishBootFrame(saveSlotsMenu::draw(g.top));
			if (saveSlotsMenu::finished())
			{
				const bool continuing = saveSlotsMenu::continuing();
				saveSlotsMenu::unload();
				if (!openMainMenu(g, continuing))
					break;
			}
			continue;
		}
		if (g.appState == APP_MAIN_MENU)
		{
			g.previousCircleDx = pad.circle.dx;
			if (!updateMainMenu(g, pad))
				break;
			continue;
		}
		if (g.appState == APP_OPTIONS_MENU)
		{
			if (!updateOptionsMenu(g, pad))
				break;
			continue;
		}
		if (g.appState == APP_ACHIEVEMENTS_MENU)
		{
			const bool leaving = achievementsMenu::update(pad.down, pad.held, pad.circle.dy);
			audioUpdate();
			achievementsMenu::draw(g.top);
			if (leaving)
			{
				achievementsMenu::unload();
				mainMenu::resume();
				g.appState = APP_MAIN_MENU;
			}
			continue;
		}
		if (g.appState == APP_ENDING)
		{
			gameEnding::update(pad.down, pad.held);
			audioUpdate();
			if (gameEnding::finished())
			{
				if (!returnFromEnding(g))
					break;
			}
			else
				gameEnding::draw(g.top);
			continue;
		}

		if (g.appState == APP_WEAPON_OBTAIN)
		{
			weaponobtain::update(pad.down);
			audioUpdate();
			weaponobtain::draw(g.top);
			if (weaponobtain::finished())
			{
				C3D_FrameSync();
				weaponobtain::unload();
				if (!beginResults(g))
					break;
			}
			continue;
		}

		if (g.appState == APP_RESULTS_MENU)
		{
			const auto event = resultsMenu::update(pad.down, pad.circleMove);
			audioUpdate();
			if (event == resultsMenu::Event::None)
				resultsMenu::draw(g.top);
			else
			{
				resultsMenu::unload();
				audioSetBgm(-1);
				const bool opened = event == resultsMenu::Event::Retry ? launchStage(g, g.finishedStage, false)
				                                                       : openStageSelect(g);
				if (!opened)
					break;
			}
			continue;
		}

		if (g.appState == APP_STAGE_SELECT)
		{
			if (!updateStageSelect(g, pad))
				break;
			continue;
		}

		if (g.appState == APP_BOSS_TITLE)
		{
			const bool finished = bossTitle::update(pad.down);
			audioUpdate();
			if (finished)
			{
				bossTitle::unload();
				if (!startPlayingStage(g, g.pendingStage))
					break;
			}
			else
				bossTitle::draw(g.top);
			continue;
		}

		const bool wasPaused = g.paused;
		const bool menuFrame = g.respawnTick < 0 && g.entryTick < 0 && g.player.state != PLAYER_DEAD &&
		                       (g.paused || (pad.down & KEY_START));
		bool restart = false;
		if (g.respawnTick >= 0)
		{
			++g.respawnTick;
			if (g.respawnTick == stageRespawn::RELOAD_TICK)
			{
				g.returnToSelect = g.respawnGameOver;
				restart = !g.respawnGameOver;
			}
			if (g.respawnTick > stageRespawn::RELOAD_TICK)
				updateStageRespawn(g.player);
			else if (g.respawnTick < stageRespawn::RELOAD_TICK)
				updateStageAfterPlayerDeath(g.player, g.activeCheckpoint);
			// Keep the scenery moving through the fade and the READY sequence.
			if (g.respawnTick != stageRespawn::RELOAD_TICK)
				updateStagePresentation(g.player, true);
			if (g.respawnTick == stageRespawn::BEAM_TICK)
				audioPlaySfx(SFX_TELEPORT_OUT);
			if (stageRespawn::finished(g.respawnTick))
				g.respawnTick = -1;
		}
		else if (g.entryTick >= 0)
		{
			if (++g.entryTick == stageRespawn::BEAM_TICK)
				audioPlaySfx(SFX_TELEPORT_OUT);
			updateGameplay(g, pad, true);
			if (stageManagerCurrent() == STAGE_INTRO)
			{
				if (!wakeState)
					g.entryTick = -1;
			}
			else if (g.entryReadyAge >= 0 || (g.entryTick >= stageRespawn::READY_TICK && !stageEntryWaiting()))
			{
				if (stageRespawn::readyFinished(++g.entryReadyAge))
					g.entryTick = g.entryReadyAge = -1;
			}
		}
		else if (menuFrame)
		{
			updatePauseMenu(g, pad, restart);
			if (g.quit)
				break;
		}
		else
		{
			const StageId finishedStage = stageManagerCurrent();
			const StageFinish finish = g.player.state == PLAYER_DEAD ? StageFinish::None : finishStage();
			if (finish != StageFinish::None)
				playerAfterimagesReset();
			if (finish != StageFinish::None)
				g.finishedStage = finishedStage;
			if (finish == StageFinish::Ending)
			{
				if (!beginEnding(g) && !returnToStageSelect(g))
					break;
				continue;
			}
			if (finish == StageFinish::WeaponObtain)
			{
				clearBottomScreen(g);
				g.paused = false;
				g.appState = APP_WEAPON_OBTAIN;
				continue;
			}
			if (finish == StageFinish::Results)
			{
				if (!beginResults(g))
					break;
				continue;
			}
			if (finish == StageFinish::StageSelect)
				g.returnToSelect = true;
			else
			{
				if (!dialogActive() && g.player.state != PLAYER_DEAD)
					gameStateAddStageTime(elapsed * 0.001f);
				weaponsSetPlayerAnimation(g.animIndex, g.frameIndex, g.frameTimer, elapsed);
				const u64 t0 = svcGetSystemTick();
				updateGameplay(g, pad);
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
		const int entryView = g.entryTick >= 0 ? g.entryTick : g.respawnTick;
		const int readyAge = g.entryTick >= 0 ? g.entryReadyAge : g.respawnTick - stageRespawn::READY_TICK;
		if (const char* pose = stageRespawn::playerPose(entryView))
			animName = pose;
		const bool zero = gameStateIsZeroActive();
		if (restart && !zero)
		{
			g.animIndex = animIndexOf(animName);
			g.frameIndex = 0;
			g.frameTimer = 0.0f;
			updateChargeAura(0.0f);
		}
		if (!menuFrame || (zero && restart))
		{
			const bool animate = g.player.state == PLAYER_DEAD || !stageDoorFreezesAnimation();
			const bool ladderIdle = g.player.ladder && g.player.ladderPose == LADDER_CLIMB &&
			                        g.player.vy == 0.0f;
			const bool vileTeleport = stageManagerCurrent() == STAGE_INTRO && vileOutroTeleporting() &&
			                          strcmp(animName, "teleportOut") == 0;
			// The reference Intro outro holds X's 30 ms cels for about 100 ms each.
			const float teleportScale = vileTeleport && !zero ? 0.30f : 1.0f;
			const float animationMs = ladderIdle ? 0.0f : elapsed * stageDoorAnimationScale() * teleportScale;
			if (zero)
			{
				if (animate || restart)
					g.frameIndex = zeroSprites::update(g.player, animName, animationMs, restart);
				updateChargeAura(restart ? 0.0f : STEP_TIME);
			}
			else if (!zero && !restart)
			{
				if (animate)
					advanceAnimation(animIndexOf(animName), animationMs,
					                 g.animIndex, g.frameIndex, g.frameTimer);
				// The door pauses PlayerSprite in Godot, while ChargingAnimation keeps playing.
				updateChargeAura(STEP_TIME);
			}
			if (zero || restart || entryView >= 0 || strncmp(animName, "teleport", 8) == 0)
				playerAfterimagesReset();
			else if (!bossDeathHitstop())
			{
				const bool allowTrail = animate && !dialogActive() && !upgradePodPlayerAnim();
				playerAfterimagesUpdate(g.player, g.animIndex, g.frameIndex, allowTrail);
			}
			if (vileTeleport && animate)
				vileUpdateOutroSprite(g.player, g.frameIndex, zero ? zeroSprites::teleportOutLastFrame()
				                                                  : animationLastFrame(g.animIndex));
			updateHealthHud(restart || entryView >= 0 || g.player.hp <= 0);
			updateWeaponHud();
		}

		updateFrameRate(g, now);
		FrameInfo frame = { g.top, &g.player, g.animIndex, g.frameIndex, animName, g.paused,
		                    &g.pauseText, g.pauseSelection, g.warpSelection, entryView, readyAge, g.bottom };
		const bool waterStage = SHOW_BOTTOM_DEBUG_CONSOLE && stageManagerCurrent() == STAGE_WATER;
		if (waterStage)
			updateWaterConsole(g, animName);
		const u64 drawStarted = renderFrame(frame);
		if (waterStage)
			s_waterConsole.drawStarted = drawStarted;

		static unsigned consoleTick;
		if (SHOW_BOTTOM_DEBUG_CONSOLE && !waterStage && (++consoleTick % CONSOLE_REFRESH_FRAMES) == 0)
			refreshConsole(g, animName);
	}

	if (bootLogActive())
	{
		bootLog("aptMainLoop: exited after %u frame attempts", s_bootFrame);
		closeBootLog();
	}
	shutdownSystems(g);
	return 0;
}
