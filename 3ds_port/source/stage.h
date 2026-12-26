/* The stage of the game: the tiles of the Intro Stage and the collision
 * they carry.
 *
 * The stage comes out of the extracted Godot project of the original game:
 *
 *   Regenesisresources/scenes/Levels/intro_level.tscn
 *       The scene of the stage.  It carries the tile map layers.
 *   Regenesisresources/resources/Tilesets/intro_level_tileset.tres
 *       The tileset of the stage.  It carries the atlases and the polygons
 *       that give the tiles their collision.
 *
 * The tool tools/make_stage_assets.py turns that pair into two files in the
 * RomFS:
 *
 *   romfs/intro_stage.bin
 *       The map: the size of the map in tiles, the place where X starts,
 *       one grid of tile numbers for every layer, one grid that holds the
 *       number of the shape of the collision of every cell and the table
 *       of the shapes of the collision.
 *   romfs/stage_tiles.t3x
 *       The texture with the tiles the stage uses.  Every tile of the stage
 *       is copied out of its atlas, turned the way the scene turns it, and
 *       the tiles that look the same are baked only once.
 *
 * The collision of a tile is a picture of sixteen by sixteen pixels: every
 * pixel that lies inside the polygon of the tile, or on its edge, is solid.
 * The picture is kept as a mask of sixteen columns, one bit for every row,
 * so a shape takes thirty two bytes.  The shapes that are the same are kept
 * only once, and the grid of the collision holds the number of the shape of
 * every cell of the map.
 *
 * Everything is read once, when the game starts, so nothing is allocated
 * while the game runs.
 */
#pragma once

#include <citro2d.h>

/* The size of a tile of the stage in pixels. */
#define STAGE_TILE_SIZE   16

/* The biggest map the stage code can hold. */
#define STAGE_MAX_WIDTH   1024
#define STAGE_MAX_HEIGHT  256
#define STAGE_MAX_CELLS   (1024 * 128)

/* Maximum number of tile layers in a loaded stage. */
#define STAGE_LAYER_COUNT 8

/* The biggest number of the shapes of the collision the stage code can
 * hold.  The shape 0 is the empty shape: a cell that carries it is free.
 * The masks of the shapes live in the memory of the port, so nothing is
 * allocated while the game runs. */
#define MAX_COLLISION_SHAPES 256

/* The answer of stageColumnFloor and stageColumnCeiling when the column
 * holds no floor and no ceiling.  The rows of the world may be negative,
 * so the answer cannot be the -1. */
#define STAGE_NO_ROW 0x7FFFFFF

/* The biggest atlas the stage code can hold: 64 tiles in a row and 32 rows
 * of tiles. */
#define STAGE_ATLAS_MAX_TILES 2048

/* One layer of the map. */
typedef struct
{
	/* The number of the tile of every cell of the map, 0xFFFF when the
	 * cell is empty. */
	unsigned short* grid;
	/* The shade the layer is drawn in. */
	unsigned char red;
	unsigned char green;
	unsigned char blue;
} StageLayer;

typedef struct
{
	/* The size of the map in tiles. */
	int width;
	int height;
	/* The tile of the map that stands at the origin of the world. */
	int originX;
	int originY;
	/* The place where X stands when the stage starts, in world pixels. */
	int spawnX;
	int spawnY;
	/* The layers of the map, from the back to the front. */
	int layerCount;
	StageLayer layers[STAGE_LAYER_COUNT];
	/* The layer that carries the collision. */
	int collisionLayer;
	/* The tiles of the atlas in a row, and the size of the texture. */
	int atlasColumns;
	int atlasWidth;
	int atlasHeight;
} Stage;

/* Read the stage from the RomFS and the texture of its tiles. */
bool stageLoad(void);

/* Same, for another map and tile texture, with optional tile animations. */
bool stageLoadFrom(const char* mapPath, const char* tilesPath, bool animated);

/* Free the tile texture.  Safe to call twice or after a failed load. */
void stageUnload(void);

/* The stage, NULL when it could not be read. */
const Stage* stageGet(void);

// The caller owns the alternate map and its shape table until restored or unloaded.
void stageSetCollisionOverride(const unsigned char* grid,
                               const unsigned short (*shapes)[STAGE_TILE_SIZE], int shapeCount);

/* The picture of a tile of the atlas. */
C2D_Image stageTileImage(int number);

void stageResetTileAnimations();
void stageAdvanceTileAnimations();

/* Is the pixel of the world at the place (x, y) solid? */
int stageSolidPixel(int x, int y);

/* Is there a solid pixel in the column of the world x between the rows y0
 * and y1?  The row y1 is not counted. */
int stageColumnSolid(int x, int y0, int y1);

/* The place of the ground in the column of the world x: the row where the
 * first solid part below the row y begins, -1 when there is none. */
int stageColumnFloor(int x, int y);

/* The lowest solid row of the column of the world x that lies between the
 * rows y0 and y1, -1 when there is none.  This is the place where the head
 * of X stops when it rises into a block. */
int stageColumnCeiling(int x, int y0, int y1);

/* Does the box touch any solid part of the stage? */
int stageBoxSolid(float x0, float y0, float x1, float y1);
