#include "water_internal.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game_state.h"
#include "game_view.h"
#include "stage.h"
#include "water_buster_lights.h"
#include "weapons_internal.h"

namespace waterstage {
namespace {

using namespace gameview;
constexpr int COLUMNS = (VIEW_WIDTH + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr int ROWS = (VIEW_HEIGHT + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;

struct BusterLight
{
	float x, y, radiusX, radiusY;
	const WaterBusterGradient* gradient;
	BusterLightColor color;
};

BusterLightColor s_terrain[COLUMNS * ROWS];
BusterLight s_spriteLights[MAX_PLAYER_SHOTS];
int s_spriteCount, s_viewTileX, s_viewTileY;
bool s_terrainVisible;

const WaterBusterShotLights* lightsFor(ShotKind kind)
{
	switch (kind)
	{
		case SHOT_LEMON: return &waterBusterShotLights[0];
		case SHOT_CHARGE1: return &waterBusterShotLights[1];
		case SHOT_CHARGE2: return &waterBusterShotLights[2];
		case SHOT_CHARGE_BEAM: return &waterBusterShotLights[3];
		default: return nullptr;
	}
}

BusterLight shotLight(const PlayerShot& shot, const WaterBusterLightDef& light, int period)
{
	const int age = std::max(0, weapons::s_frame - shot.bornFrame);
	const bool beam = shot.kind == SHOT_CHARGE_BEAM;
	const bool initial = beam ? !shot.flying || age < period : age < period;
	const bool lowFirst = shot.kind == SHOT_LEMON;
	const bool low = beam ? shot.spawnedNext : (((age / period) % 2 != 0) == lowFirst);
	const float energy = initial ? light.energy.initial : low ? light.energy.low : light.energy.high;
	const auto& placement = light.geometry;
	return { shot.x + (shot.flip ? placement.leftX : placement.x), shot.y + shot.drawOffsetY + placement.y,
	         placement.radiusX, placement.radiusY, &waterBusterGradients[light.gradient],
	         {{ energy * light.color[0], energy * light.color[1], energy * light.color[2] }} };
}

bool intersectsView(const BusterLight& light)
{
	return light.x + light.radiusX >= camPixelX && light.x - light.radiusX <= camPixelX + VIEW_WIDTH &&
	       light.y + light.radiusY >= camPixelY && light.y - light.radiusY <= camPixelY + VIEW_HEIGHT;
}

void addSample(BusterLightColor& out, const BusterLight& light, float x, float y)
{
	const float u = (x - light.x + light.radiusX) / (2.0f * light.radiusX);
	const float v = (y - light.y + light.radiusY) / (2.0f * light.radiusY);
	if (u < 0 || u >= 1 || v < 0 || v >= 1)
		return;
	const WaterBusterGradient& gradient = *light.gradient;
	const int column = std::min(static_cast<int>(u * gradient.width), gradient.width - 1);
	const int row = std::min(static_cast<int>(v * gradient.height), gradient.height - 1);
	const float value = gradient.samples[row * gradient.width + column] / 255.0f;
	for (int channel = 0; channel < 3; ++channel)
		out.rgb[channel] += value * light.color.rgb[channel];
}

void addTerrainLight(const BusterLight& light)
{
	if (!intersectsView(light))
		return;
	if (!s_terrainVisible)
	{
		std::memset(s_terrain, 0, sizeof(s_terrain));
		s_terrainVisible = true;
	}
	const int firstX = std::max(s_viewTileX, static_cast<int>(std::ceil((light.x - light.radiusX) / STAGE_TILE_SIZE)));
	const int lastX = std::min(s_viewTileX + COLUMNS - 1, static_cast<int>(std::floor((light.x + light.radiusX) / STAGE_TILE_SIZE)));
	const int firstY = std::max(s_viewTileY, static_cast<int>(std::ceil((light.y - light.radiusY) / STAGE_TILE_SIZE)));
	const int lastY = std::min(s_viewTileY + ROWS - 1, static_cast<int>(std::floor((light.y + light.radiusY) / STAGE_TILE_SIZE)));
	for (int y = firstY; y <= lastY; ++y)
		for (int x = firstX; x <= lastX; ++x)
			addSample(s_terrain[(y - s_viewTileY) * COLUMNS + x - s_viewTileX], light,
			          x * STAGE_TILE_SIZE, y * STAGE_TILE_SIZE);
}

} // namespace

void prepareBusterLights()
{
	s_terrainVisible = false;
	s_spriteCount = 0;
	if (!gameState.lightsEnabled)
		return;
	s_viewTileX = static_cast<int>(std::floor(camPixelX / float(STAGE_TILE_SIZE)));
	s_viewTileY = static_cast<int>(std::floor(camPixelY / float(STAGE_TILE_SIZE)));
	for (int i = 0; i < MAX_PLAYER_SHOTS; ++i)
	{
		const PlayerShot* shot = weaponsShotAt(i);
		if (!shot || shot->weapon != WEAPON_BUSTER || (shot->kind == SHOT_CHARGE_BEAM && shot->hit))
			continue;
		const WaterBusterShotLights* lights = lightsFor(shot->kind);
		if (!lights)
			continue;
		addTerrainLight(shotLight(*shot, lights->world, lights->period));
		const BusterLight sprite = shotLight(*shot, lights->self, lights->period);
		if (intersectsView(sprite))
			s_spriteLights[s_spriteCount++] = sprite;
	}
}

const BusterLightColor* busterTerrainVertex(int layer, int tileX, int tileY)
{
	if (!s_terrainVisible || !waterBusterWorldLayers[layer])
		return nullptr;
	const int x = tileX - s_viewTileX, y = tileY - s_viewTileY;
	if (x < 0 || x >= COLUMNS || y < 0 || y >= ROWS)
		return nullptr;
	return &s_terrain[y * COLUMNS + x];
}

BusterLightColor busterSpriteLight(float x, float y)
{
	BusterLightColor color = {};
	for (int i = 0; i < s_spriteCount; ++i)
		addSample(color, s_spriteLights[i], x, y);
	return color;
}

} // namespace waterstage
