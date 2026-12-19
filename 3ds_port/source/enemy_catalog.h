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
const ShotDef& hunterShotDef();
void drawIntroAnimation(const C2D_Image* images, const SpriteAnim& anim, float x, float y,
                        bool flip, const C2D_ImageTint* tint);

}

namespace fireEnemy {

extern const EnemyDef SWAMP_METALL_DEF;
extern const EnemyDef BAR_DEF;
const ShotDef& metallShotDef();

}

// Fire's existing sheet also contains Metall and its projectile.
bool feLoadAtlas(TextureMemory memory);

namespace desert::enemies {

extern const EnemyDef SPINE_DEF;

}

namespace snow::enemies {

extern const EnemyDef RIDE_ARMOR_DEF;

}
