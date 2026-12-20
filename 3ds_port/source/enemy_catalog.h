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
void drawIntroAnimation(const C2D_Image* images, const SpriteAnim& anim, float x, float y,
                        bool flip, const C2D_ImageTint* tint);

}

namespace fireEnemy {

extern const EnemyDef SWAMP_METALL_DEF;
extern const EnemyDef BAR_DEF;
// The callbacks dispatch SHOT_METALL and SHOT_WALL_CANNON by Shot::kind.
const ShotDef& metallShotDef();
void spawnFeShot(bool cannon, float x, float y, float vx, float vy);

}

// Fire's existing sheet also contains Metall and its projectile.
bool feLoadAtlas(TextureMemory memory);

namespace desert::enemies {

extern const EnemyDef SPINE_DEF;
void setShotDefs(ShotDef* shots);

}

namespace snow::enemies {

extern const EnemyDef RIDE_ARMOR_DEF;
extern const EnemyDef STORK_DEF;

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
extern const ShotDef COPTER_BOMB_DEF;

}
