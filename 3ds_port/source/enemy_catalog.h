#pragma once

#include "enemy_def.h"
#include "enemy_shot.h"
#include "tex_loader.h"

namespace introEnemy {

extern const EnemyDef SMASHER_DEF;
extern const EnemyDef SPIKY_DEF;
extern const EnemyDef BALL_DE_VOUX_DEF;
extern const EnemyDef BIRDY_DEF;
extern const EnemyDef TELLY_DEF;
extern const EnemyDef PHUNTER_DEF;
extern const EnemyDef PUSHER_DEF;
extern const EnemyDef CITY_STORMER_DEF;
void drawIntroAnimation(const C2D_Image* images, const SpriteAnim& anim, float x, float y,
                        bool flip, const C2D_ImageTint* tint);

}

namespace fireEnemy {

extern const EnemyDef SWAMP_METALL_DEF;
extern const EnemyDef BAR_DEF;
extern const EnemyDef CANNON_DEF;
extern const EnemyDef HOGAN_DEF;
struct HoganFlameProfile
{
	float halfWidth, halfHeight, spread;
	float minSpeed, maxSpeed, minScale, maxScale;
	float speedScale, gravityY;
	float minAnimSpeed, maxAnimSpeed;
	int lifetimeTicks, lifetimeVariation, capacity;
	float colorStop, colors[3][4];
};

void hoganFlamesReset();
void hoganFlamesSubmitLights(const float (&rgb)[3], unsigned mask);
void hoganFlamesReset(const HoganFlameProfile& profile);
void hoganFlamesUpdate(float dt);
void hoganFlamesDraw(float ox, float oy);
// The callbacks dispatch SHOT_METALL and SHOT_WALL_CANNON by Shot::kind.
const ShotDef& metallShotDef();
void spawnFeShot(bool cannon, float x, float y, float vx, float vy);

}

// Fire's existing sheet also contains Metall and its projectile.
bool feLoadAtlas(TextureMemory memory);

namespace desert::enemies {

extern const EnemyDef SPINE_DEF;
extern const EnemyDef TURN_CANNON_DEF;
extern const EnemyDef SPIKE_ROLLER_DEF;
void setShotDefs(ShotDef* shots);

}

namespace snow::enemies {

extern const EnemyDef ICE_JUMPER_DEF;
extern const EnemyDef WOLF_DEF;
extern const EnemyDef WOLF_BLOCK_DEF;
extern const EnemyDef FROST_HOGANMER_DEF;
extern const EnemyDef RIDE_ARMOR_DEF;
extern const EnemyDef STORK_DEF;
void setShotDefs(ShotDef (&defs)[SHOT_KIND_COUNT]);
void frostParticlesReset();
void frostParticlesUpdate(float dt);
void frostParticlesDraw(float ox, float oy);

}

namespace swamp::enemies {

extern const EnemyDef HOPPER_DEF;
extern const EnemyDef BAT_DEF;
extern const EnemyDef TOMBORT_DEF;
extern const EnemyDef DRIVER_DEF;
extern const EnemyDef CANNON_DEF;
void setShotDefs(ShotDef (&defs)[SHOT_KIND_COUNT]);

}

namespace train::enemies {

extern const EnemyDef COPTER_DEF;
extern const EnemyDef HEAD_BANGER_DEF;
extern const ShotDef COPTER_BOMB_DEF;
extern const ShotDef CANNON_BALL_DEF;

}

namespace air::enemies {

extern const EnemyDef AIR_CANNON_DEF;
extern const EnemyDef JAMMINGER_DEF;

}

namespace water::enemies {

extern const EnemyDef CLAM_DEF;
extern const EnemyDef PROP_FISH_DEF;
extern const EnemyDef VICTOROID_DEF;
extern const EnemyDef JELLY_FISH_DEF;
extern const ShotDef CLAM_SHOT_DEF;
extern const ShotDef VICTOROID_SHOT_DEF;
void drawClip(const SpriteAnim& anim, float x, float y, bool flip, const C2D_ImageTint* tint);

}
