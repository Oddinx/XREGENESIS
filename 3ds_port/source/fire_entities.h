/* Fire Stage gimmicks: disappearing blocks, moving walls, large boxes,
 * destroyable platforms, boss shutter doors, spikes and pickups.
 *
 * Placements come from generated/fire_entities_data.h (see
 * tools/make_fire_entities_assets.py), the rules from
 * Regenesisresources/scripts/Objects/ (gd scripts).  Everything lives in fixed static
 * pools, nothing is allocated while the game runs.  The Fire enemies
 * (feSpawns) live in fire_enemies.cpp.
 */
#pragma once

#include <citro2d.h>

#include "game_state.h"
#include "player.h"

struct BusterSweep;

/* Stage-lifetime texture (romfs:/fire_entities.t3x).  feExit is null-safe. */
bool feLoad();
void feExit();
C2D_Image feImage(int rect);

/* Put every entity back to its authored state (pickups stay collected). */
void feReset(const Player* player = nullptr);

/* Rebuilds the solid list after an enemy changed it (e.g. a Bar Waying dying). */
void feRefreshSolids();

/* One simulation step before playerUpdate. Keep existing solids during dialogue. */
void feUpdate(Player* player, float dt, int activeCheckpoint, bool worldFrozen);

/* Spike walls. */
void feDamagePlayer(Player* player);

/* The instant-death spike rects of the stage. */
bool feInstantDeath(float left, float right, float top, float feet);

/* Boss shutter doors, same contract as the propsDoor* hooks of the Intro Stage. */
bool feDoorActive(int* direction, bool* walking);
void feConstrainDoors(Player& player);

/* images are the gameplay images (for the energy pickup). */
void feDrawFlowLava(float offsetX, float offsetY);
/* z_index 0 to 2: the lights, the disappearing blocks and the destroyable platforms. */
void feDrawBack(float offsetX, float offsetY);
/* z_index 4 and up: the destroyable boxes, the pickups and the enemies.  The Chips and the
 * Heart Tank (z_index 3) belong between the two calls. */
void feDraw(const C2D_Image* images, float offsetX, float offsetY);
void feDrawDoors(float offsetX, float offsetY);
void feDrawFlames(float offsetX, float offsetY);
void feDrawLights(float offsetX, float offsetY, C2D_Image radialLight);

/* Live solids, combined into the world* queries of props.cpp. */
bool feColumnSolid(int x, int y0, int y1);
int feColumnFloor(int x, int y, int best);
int feColumnCeiling(int x, int y0, int y1, int best);
bool feBoxSolid(float x0, float y0, float x1, float y1);

/* The surfaces a Chip or a Heart Tank rests on (collision_mask 321 / 257 of chip.tscn and
 * heart.tscn) and whether a destroyable box still hides an item; see collectibles.h. */
int feItemColumnFloor(int x, int y);
bool feItemCovered(float left, float top, float right, float bottom);

/* Buster hooks (boxes, platforms and the shot-blocking walls). */
void feTraceBuster(BusterSweep& sweep);
int feBusterHp(int index);
void feApplyBuster(int index, int damage, WeaponId weapon);
