#pragma once

#include "player.h"

enum class WeaponControls;

namespace weaponsZero {

void reset();
void cancel();
void cancelSaber();
void cancelCharge();
void prepare(Player& player, PlayerInput& movement, int direction);
void applySaberMotion(Player& player);
void afterMove(Player& player);
void update(Player& player, const PlayerInput& input, float dt, WeaponControls controls);
void advanceSceneCharge(const Player& player, bool shotHeld);
const char* saberPose();
int saberFrame(const char* pose);
bool hitstop(const PlayerInput& input);
bool diveProtected();
bool suppressesNormalLandingSound();
int chargeLevel();
bool chargePaletteActive();
float chargePulse();

} // namespace weaponsZero
