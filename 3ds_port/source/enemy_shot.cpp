/* Enemy shot pool shared by every stage.  See enemy_shot.h. */
#include <string.h>
#include <algorithm>

#include "enemy_shot.h"

namespace {

Shot s_shots[MAX_WATER_ENEMY_SHOTS];
int s_capacity = MAX_ENEMY_SHOTS;
const ShotDef* s_extraDefs;
const ShotDef* s_extraOwner;
int s_firstExtra, s_extraCount;

const ShotDef& shotDef(const ShotDef* defs, EnemyShotKind kind)
{
	const int index = (int)kind - s_firstExtra;
	if (index >= 0 && index < s_extraCount && (!s_extraOwner || s_extraOwner == defs))
		return s_extraDefs[index];
	return defs[kind];
}

}

void enemyShotsReset(int capacity)
{
	memset(s_shots, 0, sizeof(s_shots));
	s_capacity = std::min(capacity, MAX_WATER_ENEMY_SHOTS);
}

void enemyShotsBindExtra(EnemyShotKind first, const ShotDef* defs, int count, const ShotDef* owner)
{
	s_firstExtra = first;
	s_extraDefs = defs;
	s_extraCount = count;
	s_extraOwner = owner;
}

bool enemyShotSpawn(const Shot& shot)
{
	for (int i = 0; i < s_capacity; ++i)
	{
		Shot& s = s_shots[i];
		if (s.active)
			continue;
		s = shot;
		s.active = true;
		return true;
	}
	return false;
}

void enemyShotsUpdate(const ShotDef* defs, float dt)
{
	for (int i = 0; i < s_capacity; ++i)
	{
		Shot& s = s_shots[i];
		if (!s.active)
			continue;
		const ShotDef& def = shotDef(defs, s.kind);
		if (!def.update)
			continue;
		if (--s.life <= 0 || !enemyNearView(s.x, s.y, def.margin))
		{
			if (def.onExpire)
				def.onExpire(s);
			s.active = false;
			continue;
		}
		def.update(s, dt);
	}
}

void enemyShotsTouch(const ShotDef* defs, Player* player)
{
	for (int i = 0; i < s_capacity; ++i)
	{
		Shot& s = s_shots[i];
		if (s.active)
		{
			const ShotDef& def = shotDef(defs, s.kind);
			if (def.touch)
				def.touch(s, player);
		}
	}
}

void enemyShotsDraw(const ShotDef* defs, const C2D_Image* images, float ox, float oy)
{
	for (int i = 0; i < s_capacity; ++i)
	{
		const Shot& s = s_shots[i];
		if (s.active)
		{
			const ShotDef& def = shotDef(defs, s.kind);
			if (def.draw)
				def.draw(s, images, ox, oy);
		}
	}
}

Shot& enemyShotAt(int index)
{
	return s_shots[index];
}

int enemyShotsCapacity()
{
	return s_capacity;
}
