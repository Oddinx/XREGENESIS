#pragma once

#include <citro2d.h>

namespace bossHud {

struct WarningFrame
{
	C2D_Image image;
	int centerX2;
	int centerY2;
};

using WarningFrameAt = WarningFrame (*)(int frame);

bool updateWarning(int ticks);
bool updateBarFill(int ticks, int maxHp, int& shownHp);
void drawWarning(int ticks, float x, float y, float width, float height, WarningFrameAt frameAt);
void drawBar(int shownHp, float viewX, float viewY, float viewWidth,
             C2D_Image bar, C2D_Image pip, C2D_Image pip2);
void drawBarAt(int shownHp, float x, float y, C2D_Image bar, C2D_Image pip, C2D_Image pip2);

} // namespace bossHud
