#pragma once

#include "collision_rect.h"

struct BossDoorDef
{
	int crossingId;
	float x;
	collision::Rect trigger;
	bool closeSound;
	bool vertical;
	float y;

	constexpr BossDoorDef(int id, float x, collision::Rect trigger, bool closeSound,
	                      bool vertical = false, float y = 0.0f)
		: crossingId(id), x(x), trigger(trigger), closeSound(closeSound), vertical(vertical), y(y) {}
};

// One crossing per stage. Distinct IDs let each door release only its own crossing.
struct BossDoorCrossing
{
	bool active(int* direction, bool* walking) const;
	bool isVertical() const { return vertical; }

	template <typename Play, typename Advance>
	void update(const BossDoorDef& door, const Player& player, bool& open, bool& passed,
	            const int& frame, Play play, Advance advance)
	{
		const Transition transition = step(door, player, open, passed);
		if (transition != Transition::None)
		{
			play(transition == Transition::Open);
			if (transition == Transition::Close && door.closeSound)
				playCloseSound();
		}

		const int previousFrame = frame;
		advance();
		playOpeningSound(open, previousFrame, frame);
	}

private:
	enum class Transition { None, Open, Close };
	Transition step(const BossDoorDef& door, const Player& player, bool& open, bool& passed);
	static void playCloseSound();
	static void playOpeningSound(bool open, int previousFrame, int frame);

	int direction = 0;
	int ticks = 0;
	int activeId = -1;
	bool vertical = false;
};

bool bossDoorSolid(bool open, int frame);
void bossDoorConstrain(Player& player, float x, const collision::Rect& bounds);
