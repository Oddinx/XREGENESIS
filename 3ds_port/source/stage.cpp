/* The stage of the game: the tiles of the Intro Stage and the collision
 * they carry.
 *
 * See stage.h for the shape of the data.  Everything is read once, when the
 * game starts, so nothing is allocated while the game runs: the grids live
 * in the buffers below.
 */
#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "stage.h"
#include "intro_tile_animations.h"
#include "fire_tile_animations.h"
#include "swamp_tile_animations.h"
#include "snow_tile_animations.h"
#include "desert_tile_animations.h"
#include "train_tile_animations.h"
#include "air_tile_animations.h"
#include "water_tile_animations.h"
#include "space_tile_animations.h"
#include "sigma1_tile_animations.h"
#include "sigma2_tile_animations.h"
#include "sigma3_tile_animations.h"
#include "sigma4_tile_animations.h"
#include "tex_loader.h"

/* The grids of the layers of the map. */
static unsigned short s_grid[STAGE_LAYER_COUNT][STAGE_MAX_CELLS];

/* The collision of the map: one byte for every cell of the map, the number
 * of the shape of the collision of the tile.  The shape 0 is the empty
 * shape, so a cell that carries it is free. */
static unsigned char s_collision[STAGE_MAX_CELLS];

/* The shapes of the collision: the mask of every shape, one bit for every
 * row of every column of a tile.  The masks live in the memory of the
 * port, so nothing is allocated while the game runs. */
static unsigned short s_shapeMask[MAX_COLLISION_SHAPES][STAGE_TILE_SIZE];
static int s_shapeCount;
static const unsigned char* s_activeCollision = s_collision;
static const unsigned short (*s_activeShapes)[STAGE_TILE_SIZE] = s_shapeMask;
static int s_activeShapeCount;

static Stage s_stage;
static int s_loaded;
static bool s_animated;
static const char* s_tilesPath;

/* The texture with the tiles of the stage and the rectangle of every tile
 * inside it. */
static C3D_Tex s_tileTexture;
static Tex3DS_Texture s_tiles;
static Tex3DS_SubTexture s_tileRect[STAGE_ATLAS_MAX_TILES];

struct StageTilePlayback
{
	int frame, ticksLeft;
};

static constexpr int INTRO_TILE_ANIM_COUNT = sizeof(stageTileAnimations) / sizeof(stageTileAnimations[0]);
static constexpr int FIRE_TILE_ANIM_COUNT = sizeof(fireTileAnimations) / sizeof(fireTileAnimations[0]);
static constexpr int SWAMP_TILE_ANIM_COUNT = sizeof(swampTileAnimations) / sizeof(swampTileAnimations[0]);
static constexpr int SNOW_TILE_ANIM_COUNT = sizeof(snowTileAnimations) / sizeof(snowTileAnimations[0]);
static constexpr int DESERT_TILE_ANIM_COUNT = sizeof(desertTileAnimations) / sizeof(desertTileAnimations[0]);
static constexpr int TRAIN_TILE_ANIM_COUNT = sizeof(trainTileAnimations) / sizeof(trainTileAnimations[0]);
static constexpr int AIR_TILE_ANIM_COUNT = sizeof(airTileAnimations) / sizeof(airTileAnimations[0]);
static constexpr int WATER_TILE_ANIM_COUNT = sizeof(waterTileAnimations) / sizeof(waterTileAnimations[0]);
static constexpr int SPACE_TILE_ANIM_COUNT = sizeof(spaceTileAnimations) / sizeof(spaceTileAnimations[0]);
static constexpr int SIGMA1_TILE_ANIM_COUNT = sizeof(sigma1TileAnimations) / sizeof(sigma1TileAnimations[0]);
static constexpr int SIGMA2_TILE_ANIM_COUNT = sizeof(sigma2TileAnimations) / sizeof(sigma2TileAnimations[0]);
static constexpr int SIGMA3_TILE_ANIM_COUNT = sizeof(sigma3TileAnimations) / sizeof(sigma3TileAnimations[0]);
static constexpr int SIGMA4_TILE_ANIM_COUNT = sizeof(sigma4TileAnimations) / sizeof(sigma4TileAnimations[0]);
static constexpr int MAX_EXISTING_TILE_ANIMATIONS = INTRO_TILE_ANIM_COUNT > FIRE_TILE_ANIM_COUNT
                                                  ? INTRO_TILE_ANIM_COUNT : FIRE_TILE_ANIM_COUNT;
static constexpr int MAX_WITH_SWAMP = SWAMP_TILE_ANIM_COUNT > MAX_EXISTING_TILE_ANIMATIONS
                                    ? SWAMP_TILE_ANIM_COUNT : MAX_EXISTING_TILE_ANIMATIONS;
static constexpr int MAX_WITH_SNOW = SNOW_TILE_ANIM_COUNT > MAX_WITH_SWAMP
                                    ? SNOW_TILE_ANIM_COUNT : MAX_WITH_SWAMP;
static constexpr int MAX_WITH_DESERT = DESERT_TILE_ANIM_COUNT > MAX_WITH_SNOW
                                     ? DESERT_TILE_ANIM_COUNT : MAX_WITH_SNOW;
static constexpr int MAX_WITH_TRAIN = TRAIN_TILE_ANIM_COUNT > MAX_WITH_DESERT
                                   ? TRAIN_TILE_ANIM_COUNT : MAX_WITH_DESERT;
static constexpr int MAX_WITH_AIR = AIR_TILE_ANIM_COUNT > MAX_WITH_TRAIN
                                   ? AIR_TILE_ANIM_COUNT : MAX_WITH_TRAIN;
static constexpr int MAX_WITH_WATER = WATER_TILE_ANIM_COUNT > MAX_WITH_AIR
                                     ? WATER_TILE_ANIM_COUNT : MAX_WITH_AIR;
static constexpr int MAX_WITH_SPACE = SPACE_TILE_ANIM_COUNT > MAX_WITH_WATER
                                    ? SPACE_TILE_ANIM_COUNT : MAX_WITH_WATER;
static constexpr int MAX_WITH_SIGMA1 = SIGMA1_TILE_ANIM_COUNT > MAX_WITH_SPACE
                                     ? SIGMA1_TILE_ANIM_COUNT : MAX_WITH_SPACE;
static constexpr int MAX_WITH_SIGMA2 = SIGMA2_TILE_ANIM_COUNT > MAX_WITH_SIGMA1
                                         ? SIGMA2_TILE_ANIM_COUNT : MAX_WITH_SIGMA1;
static constexpr int MAX_WITH_SIGMA3 = SIGMA3_TILE_ANIM_COUNT > MAX_WITH_SIGMA2
                                         ? SIGMA3_TILE_ANIM_COUNT : MAX_WITH_SIGMA2;
static constexpr int MAX_TILE_ANIMATIONS = SIGMA4_TILE_ANIM_COUNT > MAX_WITH_SIGMA3
                                         ? SIGMA4_TILE_ANIM_COUNT : MAX_WITH_SIGMA3;
static StageTilePlayback s_tilePlayback[MAX_TILE_ANIMATIONS];
static const StageTileFrame* s_animFrames = stageTileFrames;
static const StageTileAnimation* s_animTable = stageTileAnimations;
static int s_animCount = INTRO_TILE_ANIM_COUNT;
static int s_animTicksPerFrame = 1;

/* ------------------------------------------------------------------ */
/* Reading the numbers of the file                                    */
/* ------------------------------------------------------------------ */

static unsigned int readU16(const unsigned char* p)
{
	return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int readU32(const unsigned char* p)
{
	return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
	       ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

/* The division that rounds down, also for the negative numbers. */
static int floorDiv(int value, int divisor)
{
	int quotient = value / divisor;
	if ((value % divisor != 0) && ((value < 0) != (divisor < 0)))
		quotient--;
	return quotient;
}

/* ------------------------------------------------------------------ */
/* Reading the stage                                                   */
/* ------------------------------------------------------------------ */

/* Read the texture with the tiles of the stage. */
static bool loadTileTexture(void)
{
	int columns;
	int rows;
	int number;

	s_tiles = texLoadAtlas(s_tilesPath, s_tileTexture, TextureMemory::Ram);
	if (!s_tiles)
		return false;

	/* The rectangle of every tile of the atlas.  The sheet is stored with
	 * the first row at the top, the texture counts its rows from the
	 * bottom. */
	columns = s_stage.atlasColumns;
	rows = s_stage.atlasHeight / STAGE_TILE_SIZE;
	for (number = 0; number < columns * rows; number++)
	{
		Tex3DS_SubTexture* rect = &s_tileRect[number];
		int column = number % columns;
		int row = number / columns;

		rect->width = STAGE_TILE_SIZE;
		rect->height = STAGE_TILE_SIZE;
		rect->left = (float)(column * STAGE_TILE_SIZE) / (float)s_stage.atlasWidth;
		rect->right = (float)((column + 1) * STAGE_TILE_SIZE) / (float)s_stage.atlasWidth;
		rect->top = 1.0f - (float)(row * STAGE_TILE_SIZE) / (float)s_stage.atlasHeight;
		rect->bottom = 1.0f - (float)((row + 1) * STAGE_TILE_SIZE) / (float)s_stage.atlasHeight;
	}
	return true;
}

bool stageLoad(void)
{
	return stageLoadFrom("romfs:/intro_stage.bin", "romfs:/stage_tiles.t3x", true);
}

struct StageOffsets
{
	unsigned int table;
	unsigned int collision;
	unsigned int fileSize;
	unsigned int shape;
};

static void chooseTileAnimations(const char* mapPath)
{
	s_animTicksPerFrame = 1;
	if (strstr(mapPath, "fire") != NULL)
	{
		s_animFrames = fireTileFrames;
		s_animTable = fireTileAnimations;
		s_animCount = FIRE_TILE_ANIM_COUNT;
	}
	else if (strstr(mapPath, "snow") != NULL)
	{
		s_animFrames = snowTileFrames;
		s_animTable = snowTileAnimations;
		s_animCount = SNOW_TILE_ANIM_COUNT;
	}
	else if (strstr(mapPath, "swamp") != NULL)
	{
		s_animFrames = swampTileFrames;
		s_animTable = swampTileAnimations;
		s_animCount = SWAMP_TILE_ANIM_COUNT;
	}
	else if (strstr(mapPath, "desert") != NULL)
	{
		s_animFrames = desertTileFrames;
		s_animTable = desertTileAnimations;
		s_animCount = DESERT_TILE_ANIM_COUNT;
	}
	else if (strstr(mapPath, "train") != NULL)
	{
		s_animFrames = trainTileFrames;
		s_animTable = trainTileAnimations;
		s_animCount = TRAIN_TILE_ANIM_COUNT;
	}
	else if (strstr(mapPath, "air_stage") != NULL)
	{
		s_animFrames = airTileFrames;
		s_animTable = airTileAnimations;
		s_animCount = AIR_TILE_ANIM_COUNT;
	}
	else if (strstr(mapPath, "water_stage") != NULL)
	{
		s_animFrames = waterTileFrames;
		s_animTable = waterTileAnimations;
		s_animCount = WATER_TILE_ANIM_COUNT;
	}
	else if (strstr(mapPath, "space_stage") != NULL)
	{
		s_animFrames = spaceTileFrames;
		s_animTable = spaceTileAnimations;
		s_animCount = SPACE_TILE_ANIM_COUNT;
		s_animTicksPerFrame = SPACE_TILE_TICKS_PER_FRAME;
	}
	else if (strstr(mapPath, "sigma1_stage") != NULL)
	{
		s_animFrames = sigma1TileFrames;
		s_animTable = sigma1TileAnimations;
		s_animCount = SIGMA1_TILE_ANIM_COUNT;
	}
	else if (strstr(mapPath, "sigma2_stage") != NULL)
	{
		s_animFrames = sigma2TileFrames;
		s_animTable = sigma2TileAnimations;
		s_animCount = SIGMA2_TILE_ANIM_COUNT;
	}
	else if (strstr(mapPath, "sigma3_stage") != NULL)
	{
		s_animFrames = sigma3TileFrames;
		s_animTable = sigma3TileAnimations;
		s_animCount = SIGMA3_TILE_ANIM_COUNT;
	}
	else if (strstr(mapPath, "sigma4_stage") != NULL)
	{
		s_animFrames = sigma4TileFrames;
		s_animTable = sigma4TileAnimations;
		s_animCount = SIGMA4_TILE_ANIM_COUNT;
	}
	else
	{
		s_animFrames = stageTileFrames;
		s_animTable = stageTileAnimations;
		s_animCount = INTRO_TILE_ANIM_COUNT;
	}
}

static bool readHeader(FILE* file, StageOffsets* offsets)
{
	unsigned char header[48];

	if (fread(header, 1, sizeof(header), file) != sizeof(header))
	{
		printf("the stage is broken\n");
		return false;
	}
	if (memcmp(header, "XSTG", 4) != 0)
	{
		printf("the stage is not a stage\n");
		return false;
	}

	memset(&s_stage, 0, sizeof(s_stage));
	s_stage.width = (int)readU16(header + 8);
	s_stage.height = (int)readU16(header + 10);
	s_stage.originX = (int)(short)readU16(header + 12);
	s_stage.originY = (int)(short)readU16(header + 14);
	s_stage.layerCount = (int)readU16(header + 16);
	s_stage.atlasColumns = (int)readU16(header + 18);
	s_stage.atlasWidth = (int)readU16(header + 20);
	s_stage.atlasHeight = (int)readU16(header + 22);
	s_stage.spawnX = (int)readU32(header + 24);
	s_stage.spawnY = (int)readU32(header + 28);
	offsets->table = readU32(header + 32);
	offsets->collision = readU32(header + 36);
	offsets->fileSize = readU32(header + 40);
	offsets->shape = readU32(header + 44);

	if (s_stage.width <= 0 || s_stage.height <= 0 ||
	    s_stage.width > STAGE_MAX_WIDTH || s_stage.height > STAGE_MAX_HEIGHT ||
	    s_stage.width * s_stage.height > STAGE_MAX_CELLS)
	{
		printf("the stage does not fit into the memory of the port\n");
		return false;
	}
	if (s_stage.layerCount <= 0 || s_stage.layerCount > STAGE_LAYER_COUNT)
	{
		printf("the stage has too many layers\n");
		return false;
	}
	return true;
}

/* The table of the layers and the grids of the pictures. */
static bool readLayers(FILE* file, unsigned int tableOffset)
{
	unsigned char entry[16];
	int layer;

	s_stage.collisionLayer = -1;
	for (layer = 0; layer < s_stage.layerCount; ++layer)
	{
		unsigned int gridOffset;
		unsigned int cellCount;

		if (fseek(file, (long)(tableOffset + (unsigned int)layer * 16), SEEK_SET) != 0 ||
		    fread(entry, 1, sizeof(entry), file) != sizeof(entry))
		{
			printf("the table of the layers of the stage is broken\n");
			return false;
		}

		gridOffset = readU32(entry);
		cellCount = readU32(entry + 4);
		if (cellCount > STAGE_MAX_CELLS)
		{
			printf("a layer of the stage does not fit into the memory of the port\n");
			return false;
		}

		s_stage.layers[layer].grid = s_grid[layer];
		s_stage.layers[layer].red = entry[8];
		s_stage.layers[layer].green = entry[9];
		s_stage.layers[layer].blue = entry[10];

		/* The flag that says which layer carries the collision. */
		if (entry[11] & 2)
			s_stage.collisionLayer = layer;

		if (fseek(file, (long)gridOffset, SEEK_SET) != 0 ||
		    fread(s_grid[layer], 2, cellCount, file) != cellCount)
		{
			printf("a layer of the stage could not be read\n");
			return false;
		}
	}
	return true;
}

static bool readCollisionGrid(FILE* file, unsigned int collisionOffset)
{
	const size_t cells = (size_t)(s_stage.width * s_stage.height);

	if (fseek(file, (long)collisionOffset, SEEK_SET) != 0 ||
	    fread(s_collision, 1, cells, file) != cells)
	{
		printf("the collision of the stage could not be read\n");
		return false;
	}
	return true;
}

/* The table of the shapes of the collision: the number of the shapes and
 * then the masks themselves, one bit for every row of every column of a
 * tile. */
static bool readShapes(FILE* file, unsigned int shapeOffset)
{
	unsigned char shape[STAGE_TILE_SIZE * 2];
	int shapeIndex;
	int column;

	if (fseek(file, (long)shapeOffset, SEEK_SET) != 0 ||
	    fread(shape, 1, 2, file) != 2)
	{
		printf("the shapes of the collision could not be read\n");
		return false;
	}
	s_shapeCount = (int)readU16(shape);
	if (s_shapeCount <= 0 || s_shapeCount > MAX_COLLISION_SHAPES)
	{
		printf("the stage has too many shapes of collision\n");
		return false;
	}
	for (shapeIndex = 0; shapeIndex < s_shapeCount; ++shapeIndex)
	{
		if (fread(shape, 1, sizeof(shape), file) != sizeof(shape))
		{
			printf("the shapes of the collision could not be read\n");
			return false;
		}
		for (column = 0; column < STAGE_TILE_SIZE; ++column)
			s_shapeMask[shapeIndex][column] =
			    (unsigned short)readU16(shape + column * 2);
	}
	return true;
}

static bool readStageFile(FILE* file, StageOffsets* offsets)
{
	return readHeader(file, offsets) && readLayers(file, offsets->table) &&
	       readCollisionGrid(file, offsets->collision) &&
	       readShapes(file, offsets->shape);
}

bool stageLoadFrom(const char* mapPath, const char* tilesPath, bool animated)
{
	FILE* file;
	StageOffsets offsets;
	bool ok;

	s_tilesPath = tilesPath;
	s_animated = animated;
	chooseTileAnimations(mapPath);

	file = fopen(mapPath, "rb");
	if (!file)
	{
		printf("the stage is missing\n");
		return false;
	}
	ok = readStageFile(file, &offsets);
	fclose(file);
	if (!ok)
		return false;

	/* The size of the file is only used to catch a broken stage. */
	if (offsets.fileSize < offsets.collision ||
	    offsets.fileSize < offsets.shape + 2 + (unsigned int)s_shapeCount * (STAGE_TILE_SIZE * 2))
	{
		printf("the stage is broken\n");
		return false;
	}

	if (!loadTileTexture())
		return false;

	stageSetCollisionOverride(nullptr, nullptr, 0);
	s_loaded = 1;
	return true;
}

void stageUnload(void)
{
	if (s_tiles)
	{
		Tex3DS_TextureFree(s_tiles);
		s_tiles = NULL;
		C3D_TexDelete(&s_tileTexture);
	}
	s_loaded = 0;
	stageSetCollisionOverride(nullptr, nullptr, 0);
}

const Stage* stageGet(void)
{
	return s_loaded ? &s_stage : NULL;
}

void stageSetCollisionOverride(const unsigned char* grid,
                               const unsigned short (*shapes)[STAGE_TILE_SIZE], int shapeCount)
{
	s_activeCollision = grid ? grid : s_collision;
	s_activeShapes = grid ? shapes : s_shapeMask;
	s_activeShapeCount = grid ? shapeCount : s_shapeCount;
}

C2D_Image stageTileImage(int number)
{
	C2D_Image image;

	image.tex = &s_tileTexture;
	image.subtex = &s_tileRect[number];
	return image;
}

void stageResetTileAnimations()
{
	if (!s_animated)
		return;
	for (int i = 0; i < s_animCount; ++i)
	{
		const StageTileAnimation& anim = s_animTable[i];
		int frame = anim.first;
		int phase = anim.phase;
		while (phase >= s_animFrames[frame].ticks)
			phase -= s_animFrames[frame++].ticks;
		const StageTileFrame& step = s_animFrames[frame];
		s_tilePlayback[i] = { frame, step.ticks - phase };
		s_tileRect[anim.slot] = s_tileRect[step.tile];
	}
}

void stageAdvanceTileAnimations()
{
	if (!s_animated)
		return;
	for (int i = 0; i < s_animCount; ++i)
	{
		StageTilePlayback& playback = s_tilePlayback[i];
		playback.ticksLeft -= s_animTicksPerFrame;
		if (playback.ticksLeft > 0)
			continue;
		const StageTileAnimation& anim = s_animTable[i];
		do
		{
			if (++playback.frame == anim.first + anim.count)
				playback.frame = anim.first;
			playback.ticksLeft += s_animFrames[playback.frame].ticks;
		}
		while (playback.ticksLeft <= 0);
		s_tileRect[anim.slot] = s_tileRect[s_animFrames[playback.frame].tile];
	}
}

/* ------------------------------------------------------------------ */
/* The collision                                                       */
/* ------------------------------------------------------------------ */

/* The number of the shape of the collision of the tile at the given place
 * of the map, -1 when the tile lies outside the map. */
static int tileShape(int tileX, int tileY)
{
	int indexX = tileX - s_stage.originX;
	int indexY = tileY - s_stage.originY;
	int value;

	if (indexX < 0 || indexY < 0 ||
	    indexX >= s_stage.width || indexY >= s_stage.height)
		return -1;

	value = s_activeCollision[indexY * s_stage.width + indexX];
	if (value < 0 || value >= s_activeShapeCount)
		return -1;
	return value;
}

/* The mask of the column lx of the tile at the given place of the map: one
 * bit for every row of the column, the bit of a row is set when the pixel
 * of that row is solid. */
static unsigned short columnMask(int tileX, int tileY, int lx)
{
	int shape = tileShape(tileX, tileY);

	if (shape < 0)
		return 0;
	return s_activeShapes[shape][lx];
}

int stageSolidPixel(int x, int y)
{
	int tileX = floorDiv(x, STAGE_TILE_SIZE);
	int tileY = floorDiv(y, STAGE_TILE_SIZE);
	int lx = x - tileX * STAGE_TILE_SIZE;
	int ly = y - tileY * STAGE_TILE_SIZE;
	unsigned short mask;

	if (lx < 0 || ly < 0 || lx >= STAGE_TILE_SIZE || ly >= STAGE_TILE_SIZE)
		return 0;

	mask = columnMask(tileX, tileY, lx);
	return (int)((mask >> ly) & 1);
}

int stageColumnSolid(int x, int y0, int y1)
{
	int tileX = floorDiv(x, STAGE_TILE_SIZE);
	int lx = x - tileX * STAGE_TILE_SIZE;
	int first = floorDiv(y0, STAGE_TILE_SIZE);
	int last = floorDiv(y1 - 1, STAGE_TILE_SIZE);
	int tileY;

	if (y1 <= y0)
		return 0;

	for (tileY = first; tileY <= last; ++tileY)
	{
		unsigned short mask = columnMask(tileX, tileY, lx);
		int top = tileY * STAGE_TILE_SIZE;
		int row0 = (y0 > top) ? y0 : top;
		int row1 = (y1 - 1 < top + STAGE_TILE_SIZE - 1) ?
		           (y1 - 1) : (top + STAGE_TILE_SIZE - 1);
		int row;

		if (!mask)
			continue;

		/* The rows of the tile that lie between the rows y0 and y1. */
		for (row = row0; row <= row1; ++row)
		{
			if ((mask >> (row - top)) & 1)
				return 1;
		}
	}
	return 0;
}

int stageColumnFloor(int x, int y)
{
	int tileX = floorDiv(x, STAGE_TILE_SIZE);
	int lx = x - tileX * STAGE_TILE_SIZE;
	int last = s_stage.originY + s_stage.height - 1;
	int tileY = floorDiv(y, STAGE_TILE_SIZE);

	for (; tileY <= last; ++tileY)
	{
		unsigned short mask = columnMask(tileX, tileY, lx);
		int top = tileY * STAGE_TILE_SIZE;
		int row0 = (y > top) ? y : top;
		int row1 = top + STAGE_TILE_SIZE - 1;
		int row;

		if (!mask)
			continue;

		/* The first solid row at or below the row y. */
		for (row = row0; row <= row1; ++row)
		{
			if ((mask >> (row - top)) & 1)
				return row;
		}
	}
	return STAGE_NO_ROW;
}

int stageColumnCeiling(int x, int y0, int y1)
{
	int tileX = floorDiv(x, STAGE_TILE_SIZE);
	int lx = x - tileX * STAGE_TILE_SIZE;
	int first = floorDiv(y0, STAGE_TILE_SIZE);
	int last = floorDiv(y1, STAGE_TILE_SIZE);
	int tileY;

	if (y1 < y0)
		return STAGE_NO_ROW;

	for (tileY = last; tileY >= first; --tileY)
	{
		unsigned short mask = columnMask(tileX, tileY, lx);
		int top = tileY * STAGE_TILE_SIZE;
		int row0 = (y0 > top) ? y0 : top;
		int row1 = (y1 < top + STAGE_TILE_SIZE - 1) ?
		           y1 : (top + STAGE_TILE_SIZE - 1);
		int row;

		if (!mask)
			continue;

		/* The lowest solid row between the rows y0 and y1. */
		for (row = row1; row >= row0; --row)
		{
			if ((mask >> (row - top)) & 1)
				return row;
		}
	}
	return STAGE_NO_ROW;
}

int stageBoxSolid(float x0, float y0, float x1, float y1)
{
	int first = (int)floorf(x0);
	int last = (int)floorf(x1 - 0.001f);
	int row0 = (int)floorf(y0);
	int row1 = (int)ceilf(y1);
	int column;

	for (column = first; column <= last; ++column)
	{
		if (stageColumnSolid(column, row0, row1))
			return 1;
	}
	return 0;
}
