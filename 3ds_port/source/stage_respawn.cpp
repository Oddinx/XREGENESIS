#include <citro2d.h>

#include "stage_respawn.h"

#include "game_view.h"
#include "tex_loader.h"

namespace stageRespawn {
namespace {

constexpr int COVER_TICK = 18;
constexpr int REVEAL_TICK = 81;
constexpr int UNCOVERED_TICK = 111;
constexpr float BEAM_STEP = 650.0f / 60.0f;
constexpr int LAND_TICK = BEAM_TICK + 25;
// Godot switches to idle on frame 6 of teleportIn.

struct ReadyStep { u16 x, y, w, h, endTick; };
#include "stage_respawn_data.h"

C3D_Tex s_texture;

void draw(const ReadyStep& rect, float x, float y, float depth)
{
	if (!s_texture.data)
		return;
	const Tex3DS_SubTexture sub = {
		rect.w, rect.h,
		rect.x / 128.0f, 1.0f - rect.y / 64.0f,
		(rect.x + rect.w) / 128.0f, 1.0f - (rect.y + rect.h) / 64.0f
	};
	C2D_DrawImageAt({ &s_texture, &sub }, x - 0.5f * rect.w, y - 0.5f * rect.h, depth);
}

} // namespace

bool load()
{
	return texLoad("romfs:/stage_respawn.t3x", s_texture, TextureMemory::Ram);
}

void unload()
{
	if (s_texture.data)
		C3D_TexDelete(&s_texture);
	s_texture = {};
}

int coverAlpha(int tick)
{
	if (tick < 0 || tick >= UNCOVERED_TICK)
		return 0;
	if (tick < COVER_TICK)
		return (255 * tick) / COVER_TICK;
	if (tick <= REVEAL_TICK)
		return 255;
	return (255 * (UNCOVERED_TICK - tick)) / (UNCOVERED_TICK - REVEAL_TICK);
}

bool playerHidden(int tick)
{
	return tick >= RELOAD_TICK && tick < LAND_TICK;
}

const char* playerPose(int tick)
{
	return tick >= LAND_TICK && tick < TELEPORT_END_TICK ? "teleportIn" : nullptr;
}

bool finished(int tick)
{
	return readyFinished(tick - READY_TICK);
}

bool readyFinished(int age)
{
	// level_ready.gd unlocks control when the final blank frame starts.
	constexpr auto lastVisible = sizeof(readySteps) / sizeof(*readySteps) - 2;
	return age >= readySteps[lastVisible].endTick;
}

void drawBeam(const Player& player, int tick)
{
	if (tick < BEAM_TICK || tick >= LAND_TICK)
		return;
	const float x = VIEW_X + player.x + 20.0f - PLAYER_GODOT_X_OFFSET - gameview::camPixelX;
	const float y = VIEW_Y + player.y - 293.0f + (tick - BEAM_TICK) * BEAM_STEP - gameview::camPixelY;
	draw({ 120, 0, 8, 48, 0 }, x, y, 0.1f);
}

void drawReady(int age)
{
	if (age < 0)
		return;
	for (const ReadyStep& step : readySteps)
	{
		if (age >= step.endTick)
			continue;
		if (step.w)
			draw(step, VIEW_CENTER_X, VIEW_CENTER_Y, 0.9f);
		break;
	}
}

} // namespace stageRespawn
