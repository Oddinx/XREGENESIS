#include "tex_loader.h"

#include <3ds.h>
#include <errno.h>
#include <stdio.h>

#include "boot_log.h"

Tex3DS_Texture texLoadAtlas(const char* path, C3D_Tex& texture, TextureMemory memory)
{
	const bool trace = bootLogActive();
	if (trace)
		bootLog("texture %s: fopen begin", path);
	FILE* file = fopen(path, "rb");
	if (!file)
	{
		if (trace)
			bootLog("texture %s: fopen failed, errno=%d", path, errno);
		printf("%s is missing\n", path);
		return nullptr;
	}

	if (trace)
		bootLog("texture %s: fopen ok, import begin, memory=%s linear_free=%lu vram_free=%lu",
		        path, memory == TextureMemory::Vram ? "VRAM" : "linear",
		        static_cast<unsigned long>(linearSpaceFree()), static_cast<unsigned long>(vramSpaceFree()));
	Tex3DS_Texture atlas = Tex3DS_TextureImportStdio(file, &texture, nullptr,
	                                                memory == TextureMemory::Vram);
	fclose(file);
	if (trace)
		bootLog("texture %s: import ok=%d", path, atlas != nullptr);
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
