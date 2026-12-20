#include "boss_door.h"

#include "audio.h"

namespace {

constexpr int HOLD_TICKS = 78; // goingThroughDoorTimer, 1.3 s.
constexpr int CLEAR_FRAME = 14;
constexpr int OPEN_SOUND_FRAME = 21;

} // namespace

BossDoorCrossing::Transition BossDoorCrossing::step(const BossDoorDef& door, const Player& player,
                                                   bool& open, bool& passed)
{
	const collision::Rect body = collision::playerRect(player);
	const bool approaching = player.hp > 0 && collision::overlap(body, door.trigger);
	const bool beforeDoor = door.vertical ? (body.top + body.bottom) * 0.5f < door.y : player.x < door.x;
	Transition transition = Transition::None;
	if (!open && !passed && approaching)
	{
		open = true;
		direction = beforeDoor ? 1 : -1;
		vertical = door.vertical;
		ticks = 0;
		activeId = door.crossingId;
		transition = Transition::Open;
	}
	else if (open && !approaching)
	{
		open = false;
		if (activeId == door.crossingId)
			*this = {};
		passed = door.vertical ? !beforeDoor : player.x > door.x;
		transition = Transition::Close;
	}
	if (open && activeId == door.crossingId && direction)
		++ticks;
	return transition;
}

bool BossDoorCrossing::active(int* outDirection, bool* walking) const
{
	if (!direction)
		return false;
	*outDirection = direction;
	*walking = ticks >= HOLD_TICKS;
	return true;
}

void BossDoorCrossing::playCloseSound()
{
	audioPlaySfx(SFX_DOOR_CLOSE);
}

void BossDoorCrossing::playOpeningSound(bool open, int previousFrame, int frame)
{
	if (open && frame == OPEN_SOUND_FRAME && previousFrame != OPEN_SOUND_FRAME)
		audioPlaySfx(SFX_DOOR_OPEN);
}

bool bossDoorSolid(bool open, int frame)
{
	return !open || frame < CLEAR_FRAME;
}

void bossDoorConstrain(Player& player, float x, const collision::Rect& bounds)
{
	if (!collision::overlap(collision::playerRect(player), bounds))
		return;
	const float half = PLAYER_HITBOX_WIDTH * 0.5f;
	player.x = player.x < x ? bounds.left - half : bounds.right + half;
	player.vx = 0.0f;
}
