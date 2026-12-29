#pragma once

#include <citro2d.h>

#include "collision_rect.h"
#include "game_state.h"
#include "player.h"

constexpr int MAX_PROPS = 32;

struct BusterSweep;

bool propsLoad();
void propsExit();
void propsReset(bool pastBeeBlader);
void propsBreakIntroOpening(const Player& player);
void propsBreakBeeBridge();
bool propsBeeBridgeFalling();
void propsUpdate(Player* player, bool upPressed, bool downPressed, float dt);
void propsUpdateAmbient(const Player& player, float dt);
void propsSetTallDoor(bool closed);
bool propsOverrideInput(PlayerInput& input);
// True while X is held by a boss door; walking is set once the door has had time to open.
bool propsDoorActive(int* direction, bool* walking);
void propsConstrainDoors(Player& player);
void propsCheckIntroGate(const Player& player);
void propsDraw(float offsetX, float offsetY);
void propsDrawWakeLight(float offsetX, float offsetY, int elapsed);
void propsDrawDoors(float offsetX, float offsetY);
void propsDrawAmbient(float offsetX, float offsetY);
void propsDrawBackgroundBees(float offsetX, float offsetY, C2D_Image beam);
void propsDrawSpinningLamps(float offsetX, float offsetY, C2D_Image cone);
void propsDrawSwingingLamps(float offsetX, float offsetY, C2D_Image cone);
C2D_Image propsImage(int index);

// World collision combines the baked tile masks with the live prop bounds.
bool worldSolidPixel(int x, int y);
bool worldColumnSolid(int x, int y0, int y1);
bool worldClimbableColumn(int x, int y0, int y1);
int worldColumnFloor(int x, int y);
int worldColumnCeiling(int x, int y0, int y1);
bool worldBoxSolid(float x0, float y0, float x1, float y1);
// Stage-owned, pixel-aligned live bounds. Empty rectangles make retired slots inert.
void worldBindStageSolids(const collision::Rect* solids, int count);
void worldBindPodSolids(const collision::Rect* solids, int count);
void worldBindBossSolids(const collision::Rect* solids, int count);
// Live platform tops share the player's existing carry and landing sweeps.
struct StageDeck { float left, right, previousTop, top; };
void worldBindStageDecks(const StageDeck* decks, int count);
void worldBindBossDecks(const StageDeck* decks, int count);
// Enemies whose Godot mask lacks the gimmick layer (Swamp spider) walk through the stage solids.
void worldIgnoreStageSolids(bool ignore);
// Stage-owned solid bounds. Non-climbable bounds still block physical movement.
void propsSetExtraSolid(int slot, bool active, float left, float top, float right, float bottom,
                        bool climbable = true);
float propsRideDelta(float left, float right, float feet, bool pixelAligned);
bool propsMovingDeckLanding(float left, float right, float prevFeetY, float currFeetY,
                            bool falling, float& topY);

void propsTraceBuster(BusterSweep& sweep);
int propsBusterHp(int index);
void propsApplyBuster(int index, int damage, WeaponId weapon);
