#pragma once

#include <tex3ds.h>

enum class TextureMemory { Ram, Vram };

// The caller owns the texture and the returned atlas metadata on success.
Tex3DS_Texture texLoadAtlas(const char* path, C3D_Tex& texture, TextureMemory memory);

// For callers that build sprite rectangles from their own tables.
bool texLoad(const char* path, C3D_Tex& texture, TextureMemory memory);
