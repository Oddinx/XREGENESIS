#pragma once

#include "player.h"

namespace stageRespawn {

// TransitionScreen's scene swap and teleport keys, at 60 Hz.
constexpr int RELOAD_TICK = 21;
constexpr int BEAM_TICK = 91;
constexpr int READY_TICK = RELOAD_TICK + 72;
constexpr int TELEPORT_END_TICK = BEAM_TICK + 25 + 12;

bool load();
void unload();
int coverAlpha(int tick);
bool playerHidden(int tick);
const char* playerPose(int tick);
bool finished(int tick);
bool readyFinished(int age);
void drawBeam(const Player& player, int tick);
void drawReady(int age);

} // namespace stageRespawn
