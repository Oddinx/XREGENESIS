#pragma once

struct Player;

namespace characterSwap {

void reset(int maxHp);
void cancel();
bool active();
bool update(Player& player, int spriteFrame, bool requested, bool locked);
void recordMotion(float dx, float dy);
const char* animation();
bool playerHidden();
void drawBeams(const Player& player);

} // namespace characterSwap
