#pragma once

#include "enemy_common.h"
#include "ladder.h"

namespace swamp { namespace gimmicks {

struct Point { float x, y; };
struct JetPlacement { float x, y; bool up; };
struct WaterPlacement
{
	float x, y;
	collision::Rect edge, above, below;
	bool swamp, visible;
};
struct AtlasRect { int x, y, w, h; };
struct AnimClip { int start, count; bool loop; };
struct AnimStep { int rect, ticks, centerX2, centerY2; };

void resetEffects();
void beginPlayerStep(const Player& player);
bool active();
void drawFrame(int rect, float x, float y, float ox, float oy, const C2D_ImageTint* tint = nullptr);
void drawAnim(const SpriteAnim& anim, float x, float y, float ox, float oy,
              const C2D_ImageTint* tint = nullptr);
collision::Rect translated(const collision::Rect& bounds, float x, float y);

} } // namespace swamp::gimmicks
