#include "tex_loader.h"

#include <stdio.h>

Tex3DS_Texture texLoadAtlas(const char* path, C3D_Tex& texture, TextureMemory memory)
{
	FILE* file = fopen(path, "rb");
	if (!file)
	{
		printf("%s is missing\n", path);
		return nullptr;
	}

	Tex3DS_Texture atlas = Tex3DS_TextureImportStdio(file, &texture, nullptr,
	                                                memory == TextureMemory::Vram);
	fclose(file);
	if (!atlas)
	{
		printf("%s could not be read\n", path);
		return nullptr;
	}

	C3D_TexSetFilter(&texture, GPU_NEAREST, GPU_NEAREST);
	return atlas;
}

bool texLoad(const char* path, C3D_Tex& texture, TextureMemory memory)
{
	Tex3DS_Texture atlas = texLoadAtlas(path, texture, memory);
	if (!atlas)
		return false;
	Tex3DS_TextureFree(atlas);
	return true;
}
