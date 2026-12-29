#define LOC_IMPLEMENTATION
#include "loc.h"

#include <cstring>

#include "tex_loader.h"

namespace {

struct LocFont
{
	const char* path;
	uint16_t width, height;
	const LocGlyph* glyphs;
	unsigned count;
};

#include "loc_fonts.h"

static_assert(sizeof(LOC_FONTS) / sizeof(*LOC_FONTS) == unsigned(LanguageId::Count), "Each locale has a font entry");
LanguageId s_language = LanguageId::EN;
C3D_Tex s_texture;
const LocFont* s_font;
float s_u, s_v;

unsigned indexOf(LanguageId language)
{
	const unsigned index = unsigned(language);
	return index < unsigned(LanguageId::Count) ? index : unsigned(LanguageId::EN);
}

} // namespace

void locExit()
{
	if (s_texture.data)
	{
		C3D_FrameSync();
		C3D_TexDelete(&s_texture);
		s_texture = {};
	}
	s_font = nullptr;
	s_language = LanguageId::EN;
}

bool locSetLanguage(LanguageId language)
{
	const auto requested = LanguageId(indexOf(language));
	if (requested == s_language)
		return true;
	locExit();
	const auto& font = LOC_FONTS[unsigned(requested)];
	if (font.path)
	{
		C3D_Tex texture = {};
		if (!texLoad(font.path, texture, TextureMemory::Ram))
			return false;
		s_texture = texture;
		s_font = &font;
		s_u = 1.0f / font.width;
		s_v = 1.0f / font.height;
	}
	s_language = requested;
	return true;
}

bool locUsesExtraFont() { return s_font != nullptr; }
LanguageId locGetLanguage() { return s_language; }
const char* locGetCode(LanguageId language) { return LOC_CODES[indexOf(language)]; }
const char* locGetCode() { return locGetCode(s_language); }

const char* locGet(LocKey key)
{
	const unsigned index = unsigned(key);
	return index < unsigned(LocKey::Count) ? LOC_TEXT[unsigned(s_language)][index] : "";
}

const char* locTr(const char* key)
{
	if (!key)
		return "";
	unsigned first = 0, last = unsigned(LocKey::Count);
	while (first < last)
	{
		const unsigned middle = first + (last - first) / 2;
		const int order = std::strcmp(key, LOC_KEYS[middle]);
		if (order == 0)
			return locGet(LocKey(middle));
		if (order < 0)
			last = middle;
		else
			first = middle + 1;
	}
	return key;
}

const LocDialogPage* locDialogPage(LocKey key, unsigned page)
{
	const unsigned index = unsigned(key);
	if (index >= unsigned(LocKey::Count) || LOC_DIALOG_INDEX[index] < 0)
		return nullptr;
	const auto& range = LOC_DIALOG_RANGES[unsigned(s_language)][LOC_DIALOG_INDEX[index]];
	return page < range.count ? &LOC_DIALOG_PAGES[range.first + page] : nullptr;
}

const LocGlyph* locFindGlyph(uint32_t codepoint)
{
	if (!s_font)
		return nullptr;
	unsigned first = 0, last = s_font->count;
	while (first < last)
	{
		const unsigned middle = first + (last - first) / 2;
		const auto& glyph = s_font->glyphs[middle];
		if (glyph.code == codepoint)
			return &glyph;
		if (codepoint < glyph.code)
			last = middle;
		else
			first = middle + 1;
	}
	return nullptr;
}

C2D_Image locGlyphImage(const LocGlyph& glyph, Tex3DS_SubTexture& rect)
{
	rect = { glyph.w, glyph.h, glyph.x * s_u, 1.0f - glyph.y * s_v,
	         (glyph.x + glyph.w) * s_u, 1.0f - (glyph.y + glyph.h) * s_v };
	return { &s_texture, &rect };
}
