#pragma once

#include "lighting.h"
#include "space_internal.h"
#include "space_lights.h"

namespace space {

inline void addSpriteLight(lighting::BeamColor& color, const SpaceSpriteLight& light,
                           float dx, float dy, unsigned mask, bool mirror = false)
{
	if (!(light.mask & mask))
		return;
	constexpr int size = SPACE_LIGHT_GRADIENT_SIZE;
	const float u = (0.5f + (dx - (mirror ? -light.x : light.x)) * (0.5f / light.rx)) * size;
	const float v = (0.5f + (dy - light.y) * (0.5f / light.ry)) * size;
	if (u < 0.0f || u >= size || v < 0.0f || v >= size)
		return;
	const float strength = spaceLightSamples[0][int(v) * size + int(u)] / 255.0f;
	for (int i = 0; i < 3; ++i)
		color.rgb[i] += strength * light.rgb[i];
}

inline u32 spriteLightTint(const lighting::BeamColor& light, float ambient, u8 alpha = 255)
{
	return (scaledLightTint(ambient + light.rgb[0], ambient + light.rgb[1], ambient + light.rgb[2]) &
	        0x00FFFFFFu) | (u32(alpha) << 24);
}

}
