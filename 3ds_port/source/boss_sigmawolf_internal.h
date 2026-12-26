#pragma once

#include "boss_sigmawolf.h"
#include "audio.h"
#include "collision_rect.h"
#include "enemy_shot.h"
#include "sigma4_boss_sprite.h"

namespace sigma4 {

enum class WolfEvent { IntroEnd, Electricity, Orb, DownFire, Idle, Hold };
struct WolfCel { short x, y, clip; signed char frame; unsigned char shade; };
struct WolfSequence { int start, duration, firstCue, endCue; };
struct WolfCue { int tick; WolfEvent event; SfxId boltSound; };
struct WolfTile { int x, y, first, end; };
struct WolfTileFrame { int rect, endTick; };
struct WolfBox { float x, y, halfW, halfH; };
struct WolfSummon { float x, y, cutoff; bool greater; };
struct WolfLight { float x, y, rx, ry, r, g, b; unsigned mask, profile; };
struct WolfShotStart { int frame; float progress; };

namespace wolf {

extern BossAtlas atlas;
void bindEnemies();
void clearEnemies();
void defeatEnemies();
void summonEnemies(const Player& player, bool flying);
void updateShots(const Player& player, float dt);
void touchShots(Player& player);
void drawAttacks(float ox, float oy);
void drawFlashes(float ox, float oy);
void submitShotLights();
void submitLight(const WolfLight& light, float x, float y, bool flipY = false);
void spawnOrb(float x, float y, int direction);
void spawnBolt(float x, float y, bool flip);
void playBoltSound(SfxId sound, float x, float y);
void spawnFire(float x, float y);
void spawnClaw(float x, float y);

} // namespace wolf
} // namespace sigma4
