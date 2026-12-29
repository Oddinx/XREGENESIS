#include <algorithm>
#include <citro2d.h>

#include "audio.h"
#include "dialog.h"
#include "game_state.h"
#include "dialog_data.h"
#include "tex_loader.h"

namespace {

constexpr float CHARS_PER_TICK = 20.0f / 60.0f;
constexpr int TEXT_SFX_TICKS = 5;
constexpr int ARROW_VISIBLE_TICKS = 32;
constexpr int ARROW_CYCLE_TICKS = 44;
constexpr u8 ZERO_TICKS[5] = { 1, 7, 7, 3, 7 };

C3D_Tex s_texture;
Tex3DS_SubTexture s_sub[DLG_RECT_COUNT + DIALOG_FONT_LAST - DIALOG_FONT_FIRST + 1];
C2D_Image s_wolfPortrait[2];

const DialogLine* s_lines;
const LocDialogPage* s_page;
unsigned s_pageIndex;
int s_count, s_line, s_ticks, s_openTicks;
float s_progress;
bool s_active, s_finished;

bool opening()
{
	return s_openTicks < DIALOG_FIRST_LINE_TICK;
}

bool typing()
{
	return s_active && !opening() && s_page && int(s_progress) < s_page->characters;
}

C2D_Image image(int id)
{
	return { &s_texture, &s_sub[id] };
}

u32 speakerColor(int speaker)
{
	switch (speaker)
	{
		case DLG_ZERO: return C2D_Color32(240, 80, 8, 255);
		case DLG_ARSON: return C2D_Color32(232, 95, 100, 255);
		case DLG_BOG: return C2D_Color32(149, 165, 80, 255);
		case DLG_TUNDRION: return C2D_Color32(110, 185, 225, 255);
		case DLG_SUBTERRA: return C2D_Color32(230, 190, 95, 255);
		case DLG_RAIL_RACCOON: return C2D_Color32(220, 114, 105, 255);
		case DLG_SKYBLADE: return C2D_Color32(87, 174, 171, 255);
		case DLG_HYDRO: return C2D_Color32(90, 205, 203, 255);
		case DLG_STELLAR: return C2D_Color32(114, 195, 95, 255);
		case DLG_SIGMA: return C2D_Color32(177, 105, 242, 255);
		case DLG_SIGMA_WOLF: return C2D_Color32(177, 105, 242, 255);
		case DLG_VILE: return C2D_Color32(176, 100, 226, 255);
		case DLG_CAIN: return C2D_Color32(124, 235, 255, 255);
		default: return C2D_Color32(69, 126, 255, 255);
	}
}

int mugshotRect(int speaker)
{
	const bool talk = typing() && (s_ticks / 6) % 2 == 1;
	switch (speaker)
	{
		case DLG_VILE: return DLG_RECT_VILE;
		case DLG_ARSON: return talk ? DLG_RECT_ARSON_TALK : DLG_RECT_ARSON_IDLE;
		case DLG_BOG: return typing() && (s_ticks / 15) % 2 ? DLG_RECT_BOG_TALK : DLG_RECT_BOG_IDLE;
		case DLG_TUNDRION: return talk ? DLG_RECT_TUNDRION_TALK : DLG_RECT_TUNDRION_IDLE;
		case DLG_SUBTERRA: return talk ? DLG_RECT_SUBTERRA_TALK : DLG_RECT_SUBTERRA_IDLE;
		case DLG_RAIL_RACCOON:
		{
			// railRaccoonMugshot.tres: talk at 4 FPS and an idle blink at 6 FPS.
			if (typing())
				return DLG_RECT_RAIL_0 + (s_ticks / 15) % 2;
			const int t = s_ticks % 149;
			if (t < 120)
				return DLG_RECT_RAIL_0;
			return t >= 128 && t < 141 ? DLG_RECT_RAIL_3 : DLG_RECT_RAIL_2;
		}
		case DLG_CAIN: return talk ? DLG_RECT_CAIN_TALK : DLG_RECT_CAIN_IDLE;
		case DLG_SKYBLADE:
		{
			// skybladeMugshot.tres: alternating talk cels at 6 FPS and an idle blink at 8 FPS.
			if (typing())
				return DLG_RECT_SKYBLADE_0 + ((s_ticks / 10) % 2 == 0);
			const int t = s_ticks % 119;
			if (t < 98)
				return DLG_RECT_SKYBLADE_0;
			return t >= 104 && t < 113 ? DLG_RECT_SKYBLADE_3 : DLG_RECT_SKYBLADE_2;
		}
		case DLG_HYDRO:
		{
			// hydrolotlMugshot.tres uses 7 fps for talk and a four-cel blink at 8 fps.
			if (typing())
				return DLG_RECT_HYDRO_0 + ((s_ticks * 7 / 60) % 2);
			const int t = (s_ticks * 4) % 447;
			return t < 360 ? DLG_RECT_HYDRO_0 :
			       t >= 384 && t < 423 ? DLG_RECT_HYDRO_3 : DLG_RECT_HYDRO_2;
		}
		case DLG_STELLAR:
		{
			// stellarPrimeMugshot.tres: 6 fps talk and a four-cel blink at 8 fps (12, 0.8, 1.3, 0.8).
			if (typing())
				return DLG_RECT_STELLAR_0 + ((s_ticks / 10) % 2);
			const int t = s_ticks % 112;
			return t < 90 ? DLG_RECT_STELLAR_0 :
			       t >= 96 && t < 106 ? DLG_RECT_STELLAR_3 : DLG_RECT_STELLAR_2;
		}
		case DLG_SIGMA:
		{
			const int frame = s_ticks * 8 / 60;
			if (typing())
				return frame % 2 == 0 ? DLG_RECT_SIGMA_3 : DLG_RECT_SIGMA_0;
			const int blink = frame % 28;
			return DLG_RECT_SIGMA_0 + (blink == 26 ? 2 : (blink == 25 || blink == 27 ? 1 : 0));
		}
		case DLG_SIGMA_WOLF: return DLG_RECT_SIGMA_0;
		case DLG_ZERO:
		{
			int t = s_ticks % (ZERO_TICKS[0] + ZERO_TICKS[1] + ZERO_TICKS[2] + ZERO_TICKS[3] + ZERO_TICKS[4]);
			int k = 0;
			while (k < 4 && t >= ZERO_TICKS[k])
				t -= ZERO_TICKS[k++];
			return DLG_RECT_ZERO_0 + k;
		}
		case DLG_X_CLOSED: return talk ? DLG_RECT_X_CLOSED_TALK : DLG_RECT_X_CLOSED;
		default: return talk ? DLG_RECT_X_TALK : DLG_RECT_X_IDLE;
	}
}

void drawStretched(int id, float x, float y, float w, float h, float depth)
{
	C2D_DrawParams params = { { x, y, w, h }, { 0.0f, 0.0f }, depth, 0.0f };
	C2D_DrawImage(image(id), &params, nullptr);
}

constexpr float LINE_HEIGHT = 14.0f;

uint32_t nextCodepoint(const char*& text)
{
	const auto lead = uint8_t(*text++);
	if (lead < 0x80)
		return lead;
	const int bytes = lead >= 0xC2 && lead <= 0xDF ? 2 :
	                  lead >= 0xE0 && lead <= 0xEF ? 3 :
	                  lead >= 0xF0 && lead <= 0xF4 ? 4 : 0;
	if (!bytes)
		return '?';
	uint32_t code = lead & (0x7Fu >> bytes);
	const auto* continuation = reinterpret_cast<const uint8_t*>(text);
	for (int i = 0; i < bytes - 1; ++i)
	{
		const uint8_t byte = continuation[i];
		if ((byte & 0xC0) != 0x80)
			return '?';
		code = (code << 6) | (byte & 0x3F);
	}
	if ((bytes == 3 && code < 0x800) || (bytes == 4 && code < 0x10000) ||
	    (code >= 0xD800 && code <= 0xDFFF) || code > 0x10FFFF)
		return '?';
	text += bytes - 1;
	return code;
}

constexpr bool latinGlyph(uint32_t code)
{
	return code >= DIALOG_FONT_FIRST && code <= DIALOG_FONT_LAST;
}

int glyphAdvance(uint32_t code)
{
	if (latinGlyph(code))
		return DIALOG_GLYPHS[code - DIALOG_FONT_FIRST].advance;
	if (code == '\n')
		return 0;
	const auto* glyph = locFindGlyph(code);
	return glyph ? glyph->advance : DIALOG_GLYPHS['?' - DIALOG_FONT_FIRST].advance;
}

int drawGlyph(uint32_t code, float x, float y, u32 color, float depth = 0.33f)
{
	if (code == '\n')
		return 0;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color, 1.0f);
	if (!latinGlyph(code))
	{
		if (const auto* glyph = locFindGlyph(code))
		{
			Tex3DS_SubTexture rect;
			C2D_DrawImageAt(locGlyphImage(*glyph, rect), x + glyph->offsetX, y + glyph->offsetY, depth, &tint);
			return glyph->advance;
		}
		code = '?';
	}
	const unsigned index = code - DIALOG_FONT_FIRST;
	const DialogGlyph& glyph = DIALOG_GLYPHS[index];
	if (glyph.w)
		C2D_DrawImageAt(image(DLG_RECT_COUNT + index), x + glyph.offsetX, y + glyph.offsetY, depth, &tint);
	return glyph.advance;
}

// Returns one row without copying it or splitting a UTF-8 sequence.
struct LabelRow { const char* next; int pixels, count, consumed; };

LabelRow labelRow(const char* start, int limit)
{
	const char* end = start;
	const char* space = nullptr;
	int pixels = 0, count = 0, beforeSpace = 0, countBeforeSpace = 0;
	while (*end && *end != '\n')
	{
		const char* next = end;
		const uint32_t code = nextCodepoint(next);
		if (code == ' ')
		{
			space = next;
			beforeSpace = pixels;
			countBeforeSpace = count;
		}
		const int advance = glyphAdvance(code);
		if (pixels + advance > limit && end != start)
		{
			if (space && countBeforeSpace > 0)
				return { space, beforeSpace, countBeforeSpace, countBeforeSpace + 1 };
			break;
		}
		pixels += advance;
		++count;
		end = next;
	}
	const bool newline = *end == '\n';
	return { end + newline, pixels, count, count + newline };
}

}

int dialogLabelWidth(const char* text)
{
	int width = 0;
	while (*text)
		width += glyphAdvance(nextCodepoint(text));
	return width;
}

int dialogLabelLength(const char* text)
{
	int count = 0;
	while (*text)
	{
		nextCodepoint(text);
		++count;
	}
	return count;
}

void dialogDrawLabel(const char* text, int x, int y, float depth, u32 color, int shown)
{
	for (int i = 0; *text && (shown < 0 || i < shown); ++i)
		x += drawGlyph(nextCodepoint(text), x, y, color, depth);
}

int dialogLabelRows(const char* text, int width)
{
	int rows = 0;
	while (*text)
	{
		text = labelRow(text, width).next;
		++rows;
	}
	return rows;
}

void dialogDrawParagraph(const char* text, int x, int y, int width, int stride, float depth,
                         u32 color, bool center, int shown)
{
	while (*text && shown != 0)
	{
		const auto row = labelRow(text, width);
		const int visible = shown < 0 ? row.count : std::min(shown, row.count);
		dialogDrawLabel(text, x + (center ? (width - row.pixels) / 2 : 0), y, depth, color, visible);
		if (shown > 0)
			shown = std::max(0, shown - row.consumed);
		text = row.next;
		y += stride;
	}
}

void dialogDrawAchievementPanel(int frame, int x, int y, float depth)
{
	const auto& range = dialogPopupFrames[frame];
	for (int i = range.first; i < range.first + range.count; ++i)
	{
		const auto& piece = dialogPopupPieces[i];
		const auto sprite = image(piece.rect);
		C2D_DrawImageAt(sprite, x + piece.x, y + piece.y, depth, nullptr,
		                float(piece.width) / sprite.subtex->width, 1.0f);
	}
}

bool dialogLoad()
{
	if (!texLoad("romfs:/ui_dialog.t3x", s_texture, TextureMemory::Vram))
		return false;
	for (unsigned i = 0; i < sizeof(s_sub) / sizeof(*s_sub); ++i)
	{
		const DialogRect r = i < DLG_RECT_COUNT
			? DIALOG_RECTS[i]
			: DialogRect{ DIALOG_GLYPHS[i - DLG_RECT_COUNT].x, DIALOG_GLYPHS[i - DLG_RECT_COUNT].y,
			              DIALOG_GLYPHS[i - DLG_RECT_COUNT].w, DIALOG_GLYPHS[i - DLG_RECT_COUNT].h };
		s_sub[i] = {
			(u16)r.w, (u16)r.h,
			(float)r.x / DIALOG_ATLAS_SIZE, 1.0f - (float)r.y / DIALOG_ATLAS_SIZE,
			(float)(r.x + r.w) / DIALOG_ATLAS_SIZE, 1.0f - (float)(r.y + r.h) / DIALOG_ATLAS_SIZE
		};
	}
	return true;
}

void dialogExit()
{
	C3D_TexDelete(&s_texture);
}

void dialogReset()
{
	s_active = s_finished = false;
	s_wolfPortrait[0] = s_wolfPortrait[1] = {};
	s_lines = nullptr;
	s_page = nullptr;
	s_pageIndex = 0;
	s_count = s_line = s_ticks = 0;
	s_progress = 0.0f;
	s_openTicks = 0;
}

void dialogSetWolfPortrait(C2D_Image idle, C2D_Image talk)
{
	s_wolfPortrait[0] = idle;
	s_wolfPortrait[1] = talk;
}

bool dialogSkipsStory()
{
	// GameManager.skip_dialogs() uses the active character in the story modes.
	return gameStateIsZeroActive();
}

void dialogStart(const DialogLine* lines, int count, int delayTicks)
{
	dialogReset();
	if (!lines || count <= 0)
		return;
	s_lines = lines;
	s_count = count;
	// Godot emits dialog_ended (or pod_dialog_ended) immediately on this path.
	s_finished = dialogSkipsStory();
	if (s_finished)
		return;
	s_page = locDialogPage(s_lines[0].key, 0);
	s_openTicks = -delayTicks;
	s_active = true;
}

bool dialogActive() { return s_active; }
bool dialogFinished() { return s_finished; }
bool dialogFinished(const DialogLine* lines) { return s_finished && s_lines == lines; }
bool dialogSpeakerTalking(int speaker)
{
	return typing() && s_lines && s_line < s_count && s_lines[s_line].speaker == speaker;
}

void dialogUpdate()
{
	if (!s_active)
		return;
	if (opening() && ++s_openTicks < DIALOG_FIRST_LINE_TICK)
		return;
	if (typing())
	{
		if (s_ticks % TEXT_SFX_TICKS == 0)
			audioPlaySfx(SFX_TEXT);
		s_progress += CHARS_PER_TICK;
	}
	++s_ticks;
}

bool dialogInput(u32 down)
{
	if (!s_active || !(down & (KEY_A | KEY_B)))
		return false;
	if (opening())
		return true;
	if (typing())
	{
		s_progress = float(s_page->characters);
		return true;
	}
	s_page = locDialogPage(s_lines[s_line].key, ++s_pageIndex);
	if (!s_page)
	{
		if (++s_line >= s_count)
		{
			s_active = false;
			s_finished = true;
			return true;
		}
		s_pageIndex = 0;
		s_page = locDialogPage(s_lines[s_line].key, 0);
	}
	s_progress = 0.0f;
	s_ticks = 0;
	return true;
}

static void drawBox(float x, float y, float scale)
{
	const int left = DIALOG_RECTS[DLG_RECT_BOX_LEFT].w;
	const int right = DIALOG_RECTS[DLG_RECT_BOX_RIGHT].w;
	C2D_DrawRectSolid(x + DIALOG_FILL_X * scale, y + DIALOG_FILL_Y * scale, 0.3f,
	                  DIALOG_FILL_W * scale, DIALOG_FILL_H * scale, C2D_Color32(0, 0, 0, 185));
	C2D_DrawImageAt(image(DLG_RECT_BOX_LEFT), x, y, 0.301f, nullptr, scale, scale);
	drawStretched(DLG_RECT_BOX_MID, x + left * scale, y, (DIALOG_BOX_W - left - right) * scale,
	              DIALOG_BOX_H * scale, 0.301f);
	C2D_DrawImageAt(image(DLG_RECT_BOX_RIGHT), x + (DIALOG_BOX_W - right) * scale, y,
	               0.301f, nullptr, scale, scale);
}

void dialogDraw(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (!s_active)
		return;
	const DialogLine& line = s_lines[s_line];
	const float bw = DIALOG_BOX_W, bh = DIALOG_BOX_H;
	const float bx = viewX + (viewWidth - bw) * 0.5f, by = viewY + viewHeight * 0.32f;
	if (opening())
	{
		if (s_openTicks <= DIALOG_VISIBLE_TICK)
			return;
		const float scale = s_openTicks >= DIALOG_FULL_SIZE_TICK ? 1.0f :
		                    float(s_openTicks - DIALOG_VISIBLE_TICK) /
		                    (DIALOG_FULL_SIZE_TICK - DIALOG_VISIBLE_TICK);
		drawBox(bx + (1.0f - scale) * DIALOG_START_OFFSET_X,
		        by + (1.0f - scale) * DIALOG_START_OFFSET_Y, scale);
		return;
	}
	drawBox(bx, by, 1.0f);

	const bool portraitLeft = line.speaker == DLG_X || line.speaker == DLG_X_CLOSED;
	const float fx = portraitLeft ? bx - 5.0f : bx + bw - 34.0f;
	const float fy = by + 38.0f;
	const C2D_Image portrait = line.speaker == DLG_SIGMA_WOLF && s_wolfPortrait[0].tex
	                         ? s_wolfPortrait[typing() ? (s_ticks * 8 / 60) % 2 : 0]
	                         : image(mugshotRect(line.speaker));
	const float portraitX = fx + 3.0f, portraitY = fy + 2.0f;
	C2D_DrawImageAt(portrait, portraitX, portraitY, 0.31f);
	if (portraitLeft)
		for (const auto& layer : DIALOG_X_ARMOR)
			if (gameState.upgradesUnlocked & layer.upgrade)
				C2D_DrawImageAt(image(layer.rect), portraitX + layer.x2 * 0.5f, portraitY + layer.y2 * 0.5f, 0.31f);
	C2D_DrawImageAt(image(DLG_RECT_FRAME), fx, fy, 0.32f);

	int shown = int(s_progress);
	const u32 color = speakerColor(line.speaker);
	if (s_page)
		for (int row = 0; row < 4 && s_page->rows[row] && shown > 0; ++row)
		{
			float x = portraitLeft && row >= 2 ? fx + DIALOG_RECTS[DLG_RECT_FRAME].w + 5 : bx + 23;
			const char* text = s_page->rows[row];
			for (; *text && shown > 0; --shown)
				x += drawGlyph(nextCodepoint(text), x, by + 8 + row * LINE_HEIGHT, color);
		}

	if (!typing() && s_ticks % ARROW_CYCLE_TICKS < ARROW_VISIBLE_TICKS)
		C2D_DrawImageAt(image(DLG_RECT_ARROW), bx + bw * 0.5f - 3.0f, by + bh - 8.0f, 0.33f);
}
