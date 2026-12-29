#pragma once

#include "collision_rect.h"
#include "enemy_def.h"

namespace explodingPlatform {

struct Art
{
	int idleClip, countdownClip, jetClip;
	bool (*advance)(SpriteAnim&);
	void (*spawnDebris)(const Enemy&);
};

void init(Enemy& e, const Art& art);
void update(Enemy& e, const Player& player, const Art& art, u32& blastRng);
int extraContact(const Enemy& e, const Player& player, int part);
bool exploded(const Enemy& e);
bool isSolid(const Enemy& e);
collision::Rect solidBox(const Enemy& e);

} // namespace explodingPlatform
