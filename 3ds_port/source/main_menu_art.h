#pragma once

#include "sigma4_boss_sprite.h"

namespace mainMenuArt {

using sigma4::BossClip;
using sigma4::BossPose;
using sigma4::BossRect;
using sigma4::BossStep;

struct MenuPoint { int x, y; };
struct MenuImage { int rect, x, y; };
struct TitleTrail { int x, y, alpha; };
struct TitleChoice { MenuImage normal, active; };
struct OptionArt { MenuImage normal, active; int y; };
struct MenuDust { float x, y, extent, gravity, lifetime; int amount; };
struct TitleBarKey { float start, end, from, to; };
struct TitleBar
{
	TitleBarKey x, scaleMin, scaleMax;
	float y, gravity, start, stop, lifetime, fadePeak;
	int amount;
};

#include "main_menu_data.h"

template<class T, unsigned N> constexpr int countOf(const T (&)[N]) { return N; }

bool beginFrame(C3D_RenderTarget* target);
void endFrame(int fade);
C2D_Image image(int rect);
void draw(const MenuImage& art, float depth, int alpha = 255);
void drawDust(const MenuDust& emitter, float time, u32 seed, u32 color);

} // namespace mainMenuArt
