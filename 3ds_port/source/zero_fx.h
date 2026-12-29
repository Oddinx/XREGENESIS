#pragma once

#include <citro2d.h>

namespace zeroFx {

enum class Fx { Hit, HitAlt, Wave, ChargeFly, ChargeStart, ChargeBright, Spark, Grain, LandParticle, Count };
struct SaberBox { float x, y, halfW, halfH; };

constexpr int animation(Fx fx) { return -32 - int(fx); }
inline bool owns(int anim) { return anim <= -32 && anim > animation(Fx::Count); }

bool load();
void unload();
const SaberBox& saberBox(int index);
float duration(int anim);
void advance(int anim, int& frame, float& timer, float dt);
void draw(int anim, int frame, float x, float y, bool flip, float alpha, float angle);
void hit(float x, float y, bool flip, unsigned variant);
void saberLand(float x, float y, int facing);
void shotParticle(float x, float y, unsigned phase);
const C2D_Image* hudSlices();
C2D_Image lifeDigit(int lives);
void drawLifePickup(float x, float feet, unsigned ticks);
void drawTeleportBeam(float x, float y);

} // namespace zeroFx
