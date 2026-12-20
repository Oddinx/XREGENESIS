#pragma once

#include <algorithm>
#include <citro2d.h>

namespace waterstage {

template <int Divisions, typename Sample>
void drawLitSprite(C2D_Image image, const C2D_DrawParams& params, Sample sample)
{
	const auto& tex = *image.subtex;
	if (!tex.width || !tex.height)
		return;
	const int columns = std::min<int>(tex.width, Divisions), rows = std::min<int>(tex.height, Divisions);
	const bool flip = params.pos.w < 0.0f;
	const float left = params.pos.x - params.center.x, top = params.pos.y - params.center.y;
	const float du = (tex.right - tex.left) / tex.width, dv = (tex.top - tex.bottom) / tex.height;
	int xs[Divisions + 1], ys[Divisions + 1];
	u32 color[Divisions + 1][Divisions + 1];
	for (int i = 0; i <= columns; ++i)
		xs[i] = i * tex.width / columns;
	for (int j = 0; j <= rows; ++j)
	{
		ys[j] = j * tex.height / rows;
		for (int i = 0; i <= columns; ++i)
			color[j][i] = sample(left + xs[i], top + ys[j]);
	}
	for (int j = 0; j < rows; ++j)
	{
		for (int i = 0; i < columns; ++i)
		{
			const int u0 = flip ? tex.width - xs[i + 1] : xs[i];
			const int u1 = flip ? tex.width - xs[i] : xs[i + 1];
			const Tex3DS_SubTexture part = {
				static_cast<u16>(xs[i + 1] - xs[i]), static_cast<u16>(ys[j + 1] - ys[j]),
				tex.left + u0 * du, tex.top - ys[j] * dv,
				tex.left + u1 * du, tex.top - ys[j + 1] * dv
			};
			C2D_ImageTint tint;
			C2D_SetImageTint(&tint, C2D_TopLeft, color[j][i], 1.0f);
			C2D_SetImageTint(&tint, C2D_TopRight, color[j][i + 1], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotLeft, color[j + 1][i], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotRight, color[j + 1][i + 1], 1.0f);
			C2D_DrawImageAt({ image.tex, &part }, left + xs[i], top + ys[j], params.depth, &tint,
			                flip ? -1.0f : 1.0f);
		}
	}
}

}
