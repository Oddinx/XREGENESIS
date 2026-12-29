#pragma once

#include <citro2d.h>

struct LocDialogPage { const char* rows[4]; int characters; };
struct LocGlyph
{
	uint16_t code, x, y;
	uint8_t w, h;
	int8_t offsetX, offsetY;
	uint8_t advance;
};

#include "loc_data.h"

// Selects English if the requested atlas cannot be loaded.
bool locSetLanguage(LanguageId language);
void locExit();
bool locUsesExtraFont();
LanguageId locGetLanguage();
const char* locGetCode(LanguageId language);
const char* locGetCode();
const char* locGet(LocKey key);
const char* locTr(const char* key);
const LocDialogPage* locDialogPage(LocKey key, unsigned page);
const LocGlyph* locFindGlyph(uint32_t codepoint);
C2D_Image locGlyphImage(const LocGlyph& glyph, Tex3DS_SubTexture& rect);
