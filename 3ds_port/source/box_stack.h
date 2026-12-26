#pragma once

#include <algorithm>
#include <cmath>

#include "collision_rect.h"
#include "props.h"
#include "stage.h"

namespace boxStack {

// Resolve horizontal penetration between side-by-side authored RigidBody2D boxes
// (matching GodotPhysics2D's minimum-penetration axis depenetration) so adjacent
// columns sit flush against walls without snagging when a lower box breaks.
template <typename RectFn, typename ShiftXFn>
inline void separateHorizontally(int count, RectFn rectOf, ShiftXFn shiftX)
{
	for (int pass = 0; pass < 4; ++pass)
	{
		bool moved = false;
		for (int i = 0; i < count; ++i)
		{
			for (int j = i + 1; j < count; ++j)
			{
				const collision::Rect a = rectOf(i);
				const collision::Rect b = rectOf(j);
				if (a.left >= a.right || b.left >= b.right)
					continue;
				const float overlapX = fminf(a.right, b.right) - fmaxf(a.left, b.left);
				const float overlapY = fminf(a.bottom, b.bottom) - fmaxf(a.top, b.top);
				if (overlapX <= 0.0f || overlapY <= 0.0f || overlapX >= overlapY)
					continue;
				const bool aLeft = (a.left + a.right) <= (b.left + b.right);
				const int leftIdx = aLeft ? i : j;
				const int rightIdx = aLeft ? j : i;
				const collision::Rect& leftRect = aLeft ? a : b;
				const collision::Rect& rightRect = aLeft ? b : a;
				const bool leftBlocked = stageBoxSolid(leftRect.left - overlapX, leftRect.top,
				                                       leftRect.left, leftRect.bottom);
				const bool rightBlocked = stageBoxSolid(rightRect.right, rightRect.top,
				                                        rightRect.right + overlapX, rightRect.bottom);
				if (!leftBlocked && rightBlocked)
				{
					shiftX(leftIdx, -overlapX);
					moved = true;
				}
				else if (leftBlocked && !rightBlocked)
				{
					shiftX(rightIdx, overlapX);
					moved = true;
				}
				else if (!leftBlocked && !rightBlocked)
				{
					shiftX(leftIdx, -overlapX * 0.5f);
					shiftX(rightIdx, overlapX * 0.5f);
					moved = true;
				}
			}
		}
		if (!moved)
			break;
	}
}

// Highest floor beneath a box from previously solved lower boxes and stage/world solids.
template <typename RectFn>
inline int supportFloor(const collision::Rect& prev, const int* order, int solved, RectFn rectOf)
{
	int floor = STAGE_NO_ROW;
	for (int i = 0; i < solved; ++i)
	{
		const collision::Rect below = rectOf(order[i]);
		if (below.left < below.right && below.top > prev.top && below.bottom > prev.bottom &&
		    below.left < prev.right && below.right > prev.left)
			floor = std::min(floor, int(below.top));
	}
	for (int x = int(prev.left); x < int(prev.right); ++x)
		floor = std::min(floor, worldColumnFloor(x, int(prev.bottom)));
	return floor;
}

} // namespace boxStack
