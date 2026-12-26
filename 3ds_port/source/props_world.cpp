/* Prop world collision: the extra solids and the combined stage, Fire and prop queries. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "boss_beeblader_data.h"
#include "camera.h"
#include "fire_entities.h"
#include "intro_props.h"
#include "pickups.h"
#include "props.h"
#include "props_internal.h"
#include "stage.h"
#include "vfx.h"
#include "weapons.h"

namespace propsys {
namespace {

constexpr int MAX_EXTRA_SOLIDS = 16;
struct ExtraSolid { bool active, climbable; float left, top, right, bottom; };
ExtraSolid s_extraSolids[MAX_EXTRA_SOLIDS];
struct SolidSet { const collision::Rect* rects; int count; };
SolidSet s_solidSets[3]; // Stage gimmicks, the shared upgrade pod, and active boss pistons.
const StageDeck* s_stageDecks;
int s_stageDeckCount;
const StageDeck* s_bossDecks;
int s_bossDeckCount;
bool s_ignoreStageSolids;

int solidCount(const SolidSet& set)
{
	return s_ignoreStageSolids && &set == &s_solidSets[0] ? 0 : set.count;
}

bool stageSolidColumn(const collision::Rect& box, int x)
{
	return x >= box.left && x < box.right && box.top < box.bottom;
}

bool inExtraColumn(const ExtraSolid& box, int x)
{
	return box.active && x >= (int)floorf(box.left) && x < (int)floorf(box.right);
}

} // namespace
} // namespace propsys

using namespace propsys;

void worldBindStageSolids(const collision::Rect* solids, int count)
{
	s_solidSets[0] = { solids, count };
}

void worldBindPodSolids(const collision::Rect* solids, int count)
{
	s_solidSets[1] = { solids, count };
}

void worldBindBossSolids(const collision::Rect* solids, int count)
{
	s_solidSets[2] = { solids, count };
}

void worldBindStageDecks(const StageDeck* decks, int count)
{
	s_stageDecks = decks;
	s_stageDeckCount = count;
}

void worldBindBossDecks(const StageDeck* decks, int count)
{
	s_bossDecks = decks;
	s_bossDeckCount = count;
}

void worldIgnoreStageSolids(bool ignore)
{
	s_ignoreStageSolids = ignore;
}

void propsSetExtraSolid(int slot, bool active, float left, float top, float right, float bottom, bool climbable)
{
	if (slot >= 0 && slot < MAX_EXTRA_SOLIDS)
		s_extraSolids[slot] = { active, climbable, left, top, right, bottom };
}

static bool columnSolid(int x, int y0, int y1, bool climbableOnly)
{
	if (stageColumnSolid(x, y0, y1))
		return true;
	for (const ExtraSolid& box : s_extraSolids)
		if (inExtraColumn(box, x) && (!climbableOnly || box.climbable) &&
		    y0 < (int)floorf(box.bottom) && y1 > (int)floorf(box.top) && y0 < y1)
			return true;
	if (feColumnSolid(x, y0, y1))
		return true;
	for (const SolidSet& set : s_solidSets)
	for (int i = 0; i < solidCount(set); ++i)
	{
		const auto& box = set.rects[i];
		if (stageSolidColumn(box, x) && y0 < box.bottom && y1 > box.top && y0 < y1)
			return true;
	}
	uint32_t mask = slotsAt(x);
	while (mask)
	{
		const Prop& prop = s_props[popSlot(mask)];
		int top, end;
		if (columnSpan(prop, x, top, end) && y0 < end && y1 > top && y0 < y1)
			return true;
	}
	return false;
}

bool worldColumnSolid(int x, int y0, int y1)
{
	return columnSolid(x, y0, y1, false);
}

bool worldClimbableColumn(int x, int y0, int y1)
{
	return columnSolid(x, y0, y1, true);
}

bool worldSolidPixel(int x, int y)
{
	return worldColumnSolid(x, y, y + 1);
}

int worldColumnFloor(int x, int y)
{
	int best = feColumnFloor(x, y, stageColumnFloor(x, y));
	for (const SolidSet& set : s_solidSets)
	for (int i = 0; i < solidCount(set); ++i)
	{
		const auto& box = set.rects[i];
		if (stageSolidColumn(box, x) && y < box.bottom)
		{
			const int floor = y >= box.top ? y : (int)box.top;
			if (floor < best)
				best = floor;
		}
	}
	for (const ExtraSolid& box : s_extraSolids)
	{
		const int end = (int)floorf(box.bottom);
		if (!inExtraColumn(box, x) || y >= end)
			continue;
		const int top = (int)floorf(box.top);
		const int floor = top > y ? top : y;
		if (floor < best)
			best = floor;
	}
	uint32_t mask = slotsAt(x);
	while (mask)
	{
		const Prop& prop = s_props[popSlot(mask)];
		int top, end;
		if (columnSpan(prop, x, top, end) && y < end)
		{
			int floor = top > y ? top : y;
			if (floor < best)
				best = floor;
		}
	}
	return best;
}

int worldColumnCeiling(int x, int y0, int y1)
{
	int best = feColumnCeiling(x, y0, y1, stageColumnCeiling(x, y0, y1));
	for (const SolidSet& set : s_solidSets)
	for (int i = 0; i < solidCount(set); ++i)
	{
		const auto& box = set.rects[i];
		if (stageSolidColumn(box, x) && y0 < box.bottom && y1 >= box.top && y0 <= y1)
		{
			const int ceiling = y1 < box.bottom ? y1 : (int)box.bottom - 1;
			if (best == STAGE_NO_ROW || ceiling > best)
				best = ceiling;
		}
	}
	for (const ExtraSolid& box : s_extraSolids)
	{
		const int end = (int)floorf(box.bottom), top = (int)floorf(box.top);
		if (!inExtraColumn(box, x) || y0 >= end || y1 < top || y0 > y1)
			continue;
		const int ceiling = end - 1 < y1 ? end - 1 : y1;
		if (best == STAGE_NO_ROW || ceiling > best)
			best = ceiling;
	}
	uint32_t mask = slotsAt(x);
	while (mask)
	{
		const Prop& prop = s_props[popSlot(mask)];
		int top, end;
		if (columnSpan(prop, x, top, end) && y0 < end && y1 >= top && y0 <= y1)
		{
			int ceiling = end - 1 < y1 ? end - 1 : y1;
			if (best == STAGE_NO_ROW || ceiling > best)
				best = ceiling;
		}
	}
	return best;
}

bool worldBoxSolid(float x0, float y0, float x1, float y1)
{
	if (stageBoxSolid(x0, y0, x1, y1) || feBoxSolid(x0, y0, x1, y1))
		return true;
	const collision::Rect query = { x0, y0, x1, y1 };
	for (const SolidSet& set : s_solidSets)
	for (int i = 0; i < solidCount(set); ++i)
		if (set.rects[i].top < set.rects[i].bottom && collision::overlap(query, set.rects[i]))
			return true;
	for (const ExtraSolid& box : s_extraSolids)
		if (box.active && x0 < box.right && x1 > box.left && y0 < box.bottom && y1 > box.top)
			return true;
	int first = (int)floorf(x0);
	int last = (int)ceilf(x1);
	int top = (int)floorf(y0);
	int bottom = (int)ceilf(y1);
	uint32_t mask = slotsAcross(x0, x1);
	while (mask)
	{
		const Prop& prop = s_props[popSlot(mask)];
		Bounds box = propBounds(prop);
		int left = (int)ceilf(box.left - 0.5f);
		int right = (int)ceilf(box.right - 0.5f);
		int begin = first > left ? first : left;
		int end = last < right ? last : right;
		if (begin >= end || top >= (int)ceilf(box.bottom) || bottom <= (int)ceilf(box.top))
			continue;
		if (kind(prop) != PROP_CAR)
			return true;
		for (int x = begin; x < end; ++x)
		{
			int propTop, propEnd;
			if (columnSpan(prop, x, propTop, propEnd) && top < propEnd && bottom > propTop)
				return true;
		}
	}
	return false;
}

static float stageDeckRideDelta(const StageDeck& deck, float left, float right, float feet)
{
	const float delta = deck.top - deck.previousTop;
	if (delta <= 0.0f)
		return delta;

	// Sweep the carried feet before the player starts their own movement.
	// A descending block can keep moving through the floor after its rider lands.
	float stop = feet + delta;
	const int row = (int)floorf(feet);
	const int end = (int)ceilf(right);
	for (int column = (int)floorf(left); column < end; ++column)
	{
		const int floor = worldColumnFloor(column, row);
		if (floor < stop && !worldSolidPixel(column, floor - 1))
			stop = (float)floor;
	}
	return fmaxf(0.0f, stop - feet);
}

float propsRideDelta(float left, float right, float feet, bool pixelAligned)
{
	for (int i = 0; i < s_stageDeckCount; ++i)
	{
		const StageDeck& deck = s_stageDecks[i];
		if (right > deck.left && left < deck.right && fabsf(feet - deck.previousTop) < 0.5f)
			return stageDeckRideDelta(deck, left, right, feet);
	}
	for (int i = 0; i < s_bossDeckCount; ++i)
	{
		const StageDeck& deck = s_bossDecks[i];
		if (right > deck.left && left < deck.right && fabsf(feet - deck.previousTop) < 0.5f)
			return stageDeckRideDelta(deck, left, right, feet);
	}
	uint32_t mask = slotsAcross(left, right);
	while (mask)
	{
		const Prop& prop = s_props[popSlot(mask)];
		if (!movingDeck(prop) || prop.currTopY == prop.prevTopY)
			continue;
		Bounds box = propBounds(prop);
		float previousTop = pixelAligned ? ceilf(prop.prevTopY) : prop.prevTopY;
		float currentTop = pixelAligned ? ceilf(prop.currTopY) : prop.currTopY;
		if (right > box.left && left < box.right && fabsf(feet - previousTop) < 0.5f)
			return currentTop - previousTop;
	}
	return 0.0f;
}

bool propsMovingDeckLanding(float left, float right, float prevFeetY, float currFeetY,
                            bool falling, float& topY)
{
	bool found = false;
	for (int i = 0; i < s_stageDeckCount; ++i)
	{
		const StageDeck& deck = s_stageDecks[i];
		if (right > deck.left && left < deck.right && prevFeetY <= deck.previousTop &&
		    currFeetY >= deck.top && (falling || deck.top < deck.previousTop) &&
		    (!found || deck.top < topY))
		{
			topY = deck.top;
			found = true;
		}
	}
	for (int i = 0; i < s_bossDeckCount; ++i)
	{
		const StageDeck& deck = s_bossDecks[i];
		if (right > deck.left && left < deck.right && prevFeetY <= deck.previousTop &&
		    currFeetY >= deck.top && (falling || deck.top < deck.previousTop) &&
		    (!found || deck.top < topY))
		{
			topY = deck.top;
			found = true;
		}
	}
	uint32_t mask = slotsAcross(left, right);
	while (mask)
	{
		const Prop& prop = s_props[popSlot(mask)];
		if (!movingDeck(prop) || prevFeetY > prop.prevTopY + 2.0f)
			continue;
		Bounds box = propBounds(prop);
		if (right <= box.left || left >= box.right)
			continue;
		bool descendingOntoDeck = falling && currFeetY >= prop.currTopY - 2.0f;
		bool deckRoseIntoFeet = prop.currTopY < prop.prevTopY && currFeetY >= prop.currTopY;
		if ((descendingOntoDeck || deckRoseIntoFeet) && (!found || prop.currTopY < topY))
		{
			topY = prop.currTopY;
			found = true;
		}
	}
	return found;
}

void propsConstrainDoors(Player& player)
{
	for (const Prop& prop : s_props)
	{
		if (!prop.placement || (kind(prop) != PROP_DOOR && kind(prop) != PROP_TALL_DOOR) || !solid(prop))
			continue;
		bossDoorConstrain(player, prop.placement->x, propBounds(prop));
	}
}
