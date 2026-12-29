#include "boss_title.h"

#include <citro2d.h>
#include <math.h>

#include "audio.h"
#include "audio_manifest.h"
#include "game_view.h"
#include "tex_loader.h"

namespace bossTitle {
namespace {

struct TitleRect { u16 x, y, w, h; };
struct TitleLayer { s16 x, y; u8 opacity; };
struct TitleFrame
{
	bool white;
	u8 shade, portraitOpacity;
	u16 portrait;
	s16 portraitX, portraitY;
	TitleLayer bar, triangle, logo, name;
};
struct TitleEvent { u16 tick; u8 kind; };
struct TitleCard
{
	const char* path;
	const TitleRect* rects;
	const TitleFrame* frames;
	int duration;
	const TitleEvent* events;
	size_t eventCount;
	int stars, spirals;
	u16 artwork[4];
};

#include "boss_title_data.h"

static_assert(sizeof(titleCards) / sizeof(*titleCards) == STAGE_SPACE - STAGE_FIRE + 1,
              "one title per Maverick");
constexpr int FADE_TICKS = 21;
const TitleCard* s_card;
C3D_Tex s_texture;
int s_tick, s_exitTick, s_lightTick;

void sprite(u16 index, float x, float y, u8 alpha, u8 shade)
{
	if (!alpha)
		return;
	const TitleRect& rect = s_card->rects[index];
	const float width = s_texture.width, height = s_texture.height;
	const Tex3DS_SubTexture sub = {
		rect.w, rect.h, rect.x / width, 1.0f - rect.y / height,
		(rect.x + rect.w) / width, 1.0f - (rect.y + rect.h) / height
	};
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(shade, shade, shade, alpha), 1.0f);
	C2D_DrawImageAt({ &s_texture, &sub }, floorf(x - rect.w * 0.5f + 0.5f),
	                floorf(y - rect.h * 0.5f + 0.5f), 0.0f, &tint);
}

void drawLayer(int index, const TitleLayer& layer, u8 shade = 255)
{
	sprite(s_card->artwork[index], VIEW_CENTER_X + layer.x, VIEW_CENTER_Y + layer.y, layer.opacity, shade);
}

// Lightweight radial streaks replace the Godot GPU particle emitters.
void drawStreaks()
{
	if (s_tick < s_card->stars)
		return;
	const int age = s_tick - s_card->stars;
	for (int i = 0; i < 54; ++i)
	{
		const int distance = (i * 79 + age * (3 + i % 4)) % 224;
		const float angle = i * 2.3999632f + (s_tick >= s_card->spirals ? 0.0018f * distance : 0.0f);
		const float dx = cosf(angle), dy = sinf(angle);
		const float x = VIEW_CENTER_X + dx * distance, y = VIEW_CENTER_Y + dy * distance;
		if (x < VIEW_X || x >= VIEW_RIGHT || y < VIEW_Y || y >= VIEW_BOTTOM)
			continue;
		const float tail = distance < 28 ? distance * 0.3f : 8.0f + distance * 0.08f;
		const u32 color = i % 3 == 0 ? C2D_Color32(87, 224, 240, 170) : C2D_Color32(153, 93, 246, 160);
		C2D_DrawLine(x - dx * tail, y - dy * tail, color & 0x00ffffffu, x, y, color, 1.0f, 0.0f);
	}
}

} // namespace

bool load(StageId stage)
{
	if (stage < STAGE_FIRE || stage > STAGE_SPACE)
		return false;
	const auto& card = titleCards[stage - STAGE_FIRE];
	if (!texLoad(card.path, s_texture, TextureMemory::Ram))
		return false;
	s_card = &card;
	s_tick = s_exitTick = s_lightTick = 0;
	audioSetBgm(-1);
	return true;
}

void unload()
{
	if (s_texture.data)
	{
		C3D_FrameSync();
		C3D_TexDelete(&s_texture);
		s_texture = {};
	}
	s_card = nullptr;
}

bool update(u32 down)
{
	if (s_exitTick)
		return ++s_exitTick >= FADE_TICKS;
	if (s_lightTick)
		--s_lightTick;
	if (++s_tick >= s_card->duration || (down & (KEY_A | KEY_B | KEY_START)))
	{
		s_tick = s_tick < s_card->duration ? s_tick : s_card->duration - 1;
		s_exitTick = 1;
		audioSetBgm(-1);
		return false;
	}
	for (size_t i = 0; i < s_card->eventCount; ++i)
	{
		const TitleEvent& event = s_card->events[i];
		if (event.tick != s_tick)
			continue;
		switch (event.kind)
		{
			case 0: audioSetBgm(BOSS_TITLE_BGM_TRACK); break;
			case 1: audioPlaySfx(SFX_UPGRADE_BOLT); break;
			case 2: audioPlaySfx(SFX_PUNCH_KICK); break;
			case 3: s_lightTick = 5; break;
		}
	}
	return false;
}

void draw(C3D_RenderTarget* target)
{
	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	C2D_TargetClear(target, C2D_Color32(0, 0, 0, 255));
	C2D_Prepare();
	C2D_SceneBegin(target);
	const TitleFrame& frame = s_card->frames[s_tick];
	if (frame.white)
		C2D_DrawRectSolid(VIEW_X, VIEW_Y, 0.0f, VIEW_WIDTH, VIEW_HEIGHT, C2D_Color32(255, 255, 255, 255));
	drawStreaks();
	C2D_SetTintMode(C2D_TintMult);
	drawLayer(0, frame.bar, s_lightTick ? 155 : 255);
	drawLayer(1, frame.triangle);
	drawLayer(2, frame.logo);
	sprite(frame.portrait, VIEW_CENTER_X + frame.portraitX, VIEW_CENTER_Y + frame.portraitY,
	       frame.portraitOpacity, frame.shade);
	drawLayer(3, frame.name);
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
	if (s_exitTick)
		C2D_DrawRectSolid(0, 0, 0.0f, TOP_WIDTH, TOP_HEIGHT,
		                  C2D_Color32(0, 0, 0, 255 * s_exitTick / FADE_TICKS));
	C2D_DrawRectSolid(0, 0, 0.0f, TOP_WIDTH, VIEW_Y, C2D_Color32(0, 0, 0, 255));
	C2D_DrawRectSolid(0, VIEW_BOTTOM, 0.0f, TOP_WIDTH, TOP_HEIGHT - VIEW_BOTTOM, C2D_Color32(0, 0, 0, 255));
	C2D_DrawRectSolid(0, VIEW_Y, 0.0f, VIEW_X, VIEW_HEIGHT, C2D_Color32(0, 0, 0, 255));
	C2D_DrawRectSolid(VIEW_RIGHT, VIEW_Y, 0.0f, TOP_WIDTH - VIEW_RIGHT, VIEW_HEIGHT, C2D_Color32(0, 0, 0, 255));
	C2D_Flush();
	C3D_FrameEnd(0);
}

} // namespace bossTitle
