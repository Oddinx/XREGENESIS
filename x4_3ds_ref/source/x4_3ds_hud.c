/* Bottom screen panel for the Nintendo 3DS backend.
 *
 * The shared core renders the lower panel into a DS style 4bpp indexed tile
 * buffer with a sixteen entry palette. This backend unpacks that buffer into
 * an RGBA texture and shows it on the bottom screen with citro2d, so the
 * panel looks exactly like the DSi build instead of re-implementing the
 * layout, the font and the touch zones.
 */
#include <3ds.h>
#include <citro2d.h>
#include <string.h>

#include "x4_3ds_hud.h"
#include "x4_lower_ui.h"
#include "x4_flow.h"
#include "x4_3ds_font.h"

/* The panel texture is a power of two square. The panel occupies the top
 * 192 rows; the remaining rows stay transparent. */
#define TEXTURE_SIZE   256
#define BLOCK_BYTES    (8 * 8 * 4)
#define BLOCKS_X      (TEXTURE_SIZE / 8)

/* Where the icon atlas is looked for. The RomFS copy is the placeholder
 * that ships with the frontend; the SD card copy is the real asset. */
#define ATLAS_ROMS    "romfs:/ui/lower-ui.dat"
#define ATLAS_SDMC    "sdmc:/mmx4/ui/lower-ui.dat"

/* The flow glue that feeds the panel lives in the decomp tree and is not
 * part of the shared core yet, so the entry points are declared weak: the
 * panel still builds and simply stays in its idle state. */

static C3D_Tex texture;
static Tex3DS_SubTexture subtexture;
static C2D_Image image;
static X4PlayerPanel current_panel;
static X4Radar current_radar;
static int panel_valid;
static int atlas_loaded;
static unsigned muted_state;
static unsigned current_mode, current_selection;
static unsigned update_count;
static int force_update;
static int armor_seen = -2;
extern int x4_3ds_armor_state(void);

/* Texel index inside an 8x8 block: x takes the even bits, y the odd ones.
 * The layout matches tex3ds, verified by native/3ds/tools/verify_swizzle.py. */
static inline unsigned morton(unsigned x, unsigned y)
{
	return (x & 1u) | ((y & 1u) << 1) | ((x & 2u) << 1) | ((y & 2u) << 2) |
	       ((x & 4u) << 2) | ((y & 4u) << 3);
}

/* Write one texel of the panel texture. The texture is stored in the
 * native swizzled layout, so the texel index follows the same block
 * order as the panel unpack. */
static void set_texel(uint32_t* base, unsigned x, unsigned y, uint32_t color)
{
	unsigned bx = x / 8u, by = y / 8u;
	uint32_t* dest = base + (by * BLOCKS_X + bx) * 64u + morton(x & 7u, y & 7u);
	*dest = color;
}

/* Paint a stand-in for the panel. Without the icon atlas the core cannot
 * pick a single colour, so the panel itself would be invisible. The
 * placeholder shows the shape of the lower screen and marks the missing
 * atlas with a red header. */
static void paint_placeholder(void)
{
	uint32_t* base = (uint32_t*)texture.data;
	for (unsigned y = 0; y < X4_3DS_HUD_HEIGHT; ++y)
	{
		for (unsigned x = 0; x < X4_3DS_HUD_WIDTH; ++x)
			set_texel(base, x, y, 0x1a1a26ffu);
	}
	/* The header bar. */
	for (unsigned x = 0; x < X4_3DS_HUD_WIDTH; ++x)
	{
		for (unsigned y = 0; y < 10; ++y)
			set_texel(base, x, y, 0xe04030ffu);
	}
	/* The three tabs. */
	for (unsigned tab = 0; tab < 3; ++tab)
	{
		for (unsigned x = tab * 85u; x < tab * 85u + 85u && x < X4_3DS_HUD_WIDTH; ++x)
		{
			for (unsigned y = X4_3DS_HUD_HEIGHT - 24; y < X4_3DS_HUD_HEIGHT; ++y)
				set_texel(base, x, y, 0xe08020ffu);
		}
	}
	/* The nine empty weapon cards. */
	for (unsigned card = 0; card < 9; ++card)
	{
		unsigned left = (card % 3u) * 85u + 1u;
		unsigned top = 24u + (card / 3u) * 32u + 1u;
		for (unsigned x = left; x < left + 83u; ++x)
		{
			for (unsigned y = top; y < top + 30u; ++y)
				set_texel(base, x, y, 0x30304affu);
		}
	}
}

/* The core draws the panel with colours it picks out of the icon atlas
 * palette. Without the atlas the palette is empty, every colour resolves
 * to the transparent index and the whole panel disappears. The frontend
 * therefore builds a stand-in panel whenever the flow glue is not linked
 * in, so the lower screen shows the full layout instead of an empty
 * frame. */
static void synthetic_panel(X4PlayerPanel* panel)
{
	memset(panel, 0, sizeof *panel);
	panel->active = 1;
	panel->character = 0;
	panel->stage = 1;
	panel->area = 0;
	panel->hp = 18;
	panel->max_hp = 24;
	panel->lives = 3;
	panel->weapon = 0;
	/* The first five weapons are owned, the first four armours and the
	 * three tanks are collected as well. */
	panel->weapons = 0x001fu;
	panel->armor = 0x000fu;
	panel->upgrades = 0x700fu;
	for (unsigned i = 0; i < 9; ++i)
		panel->energy[i] = 24u + i * 4u;
	panel->tanks[0] = 24;
	panel->tanks[1] = 16;
	panel->tanks[2] = 8;
}

/* The radar shows a small piece of terrain with a few markers, so the map
 * tab has something to draw. */
static void synthetic_radar(X4Radar* radar)
{
	memset(radar, 0, sizeof *radar);
	radar->active = 1;
	radar->player_x = 96;
	radar->player_y = 64;
	radar->marker_count = 6;
	for (unsigned i = 0; i < radar->marker_count; ++i)
	{
		radar->markers[i].x = (int16_t)(32 + i * 48);
		radar->markers[i].y = (int16_t)(32 + (i % 3u) * 40u);
		radar->markers[i].kind = (uint8_t)((i & 1u) ? 2 : 1);
	}
	for (unsigned y = 0; y < X4_RADAR_ROWS; ++y)
	{
		for (unsigned x = 0; x < X4_RADAR_COLUMNS; ++x)
			radar->cells[y][x] = (uint8_t)(((x + y) & 3u) == 0u ? 1 : 0);
	}
}

/* Widen a five bit channel the way the DS palette scales it. */
static inline unsigned widen(unsigned channel)
{
	return channel * 255u / 31u;
}

/* Unpack the core tile buffer into the texture. The core keeps the panel
 * in DS tile order, four bits per pixel, two pixels per byte, and a tile of
 * the core is the same 8x8 block as a texture block, so tile n lands in
 * block n. Only tiles that changed since the previous panel are converted,
 * and only the touched span of the texture is flushed. */
#define PANEL_TILES  (32 * 24)
static unsigned char previous_tiles[PANEL_TILES * 32];
static unsigned char morton_lut[64];
static int store_valid;

static void store_panel(const unsigned char* tiles)
{
	const unsigned short* palette = x4_lower_palette();
	uint32_t lut[16];
	lut[0] = 0;
	for (unsigned i = 1; i < 16; ++i)
	{
		unsigned entry = palette[i];
		lut[i] = (widen(entry & 31u) << 24) | (widen((entry >> 5) & 31u) << 16) |
		         (widen((entry >> 10) & 31u) << 8) | 0xffu;
	}
	if (!morton_lut[63])
		for (unsigned i = 0; i < 64; ++i) morton_lut[i] = (unsigned char)morton(i & 7u, i >> 3);

	uint32_t* base = (uint32_t*)texture.data;
	unsigned first = PANEL_TILES, last = 0;
	for (unsigned t = 0; t < PANEL_TILES; ++t)
	{
		const unsigned char* in = tiles + t * 32u;
		if (store_valid && !memcmp(in, previous_tiles + t * 32u, 32)) continue;
		uint32_t* out = base + t * 64u;
		for (unsigned row = 0; row < 8; ++row, in += 4)
		{
			const unsigned char* order = morton_lut + row * 8u;
			for (unsigned k = 0; k < 4; ++k)
			{
				unsigned byte = in[k];
				out[order[k * 2]] = lut[byte & 15u];
				out[order[k * 2 + 1]] = lut[byte >> 4];
			}
		}
		if (t < first) first = t;
		last = t;
	}
	memcpy(previous_tiles, tiles, sizeof previous_tiles);
	store_valid = 1;
	if (first <= last)
		GSPGPU_FlushDataCache(base + first * 64u, (last - first + 1u) * 256u);
}

/* Copy the panel into the texture and publish it to the GPU. */
static void publish_panel(void)
{
	if (!atlas_loaded) C3D_TexFlush(&texture);
}

void x4_3ds_hud_init(void)
{
	if (!C3D_TexInit(&texture, TEXTURE_SIZE, TEXTURE_SIZE, GPU_RGBA8)) return;
	C3D_TexSetFilter(&texture, GPU_NEAREST, GPU_NEAREST);
	C3D_TexSetWrap(&texture, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
	memset(texture.data, 0, TEXTURE_SIZE * TEXTURE_SIZE * 4);

	subtexture.width = X4_3DS_HUD_WIDTH;
	subtexture.height = X4_3DS_HUD_HEIGHT;
	subtexture.left = 0.0f;
	subtexture.right = 1.0f;
	/* The tex3ds convention stores the first row of the image at v = 1. */
	subtexture.top = 1.0f;
	subtexture.bottom = 1.0f - (float)X4_3DS_HUD_HEIGHT / (float)TEXTURE_SIZE;

	image.tex = &texture;
	image.subtex = &subtexture;

	/* The icon atlas carries the palette the core searches for its
	 * colours, so it has to be present before the panel is drawn. */
	atlas_loaded = x4_lower_load_atlas(ATLAS_SDMC) == 0;
	if (!atlas_loaded) atlas_loaded = x4_lower_load_atlas(ATLAS_ROMS) == 0;

	memset(&current_panel, 0, sizeof current_panel);
	memset(&current_radar, 0, sizeof current_radar);
	panel_valid = 0;
}

void x4_3ds_hud_update(int muted)
{
	X4PlayerPanel panel;
	X4Radar radar;
	static unsigned tick;

	/* The snapshot walks the game state and the radar scans the terrain, so
	 * the panel is sampled at 10 Hz instead of every frame, like the DSi
	 * frontend does (every sixth field). The first call always runs. */
	if (panel_valid && !force_update && (++tick % 6u) != 0u) return;
	force_update = 0;

	unsigned mode = x4_lower_mode();
	/* Only the tab on screen needs its snapshot; the other one stays
	 * zeroed, which the renderer ignores. */
	memset(&panel, 0, sizeof panel);
	memset(&radar, 0, sizeof radar);
	if (mode == X4_LOWER_MAP) x4_flow_radar(&radar);
	else x4_flow_player_panel(&panel);

	unsigned selection = x4_lower_selection();
	unsigned muted_flag = muted ? 1u : 0u;

	/* The panel only changes when the snapshot, the selection or the
	 * mute state changes, so the texture is rebuilt sparingly. */
	if (panel_valid && mode == current_mode && selection == current_selection &&
	    muted_flag == muted_state && x4_3ds_armor_state() == armor_seen &&
	    memcmp(&panel, &current_panel, sizeof panel) == 0 &&
	    memcmp(&radar, &current_radar, sizeof radar) == 0)
		return;

	current_panel = panel;
	current_radar = radar;
	current_mode = mode;
	current_selection = selection;
	muted_state = muted_flag;
	armor_seen = x4_3ds_armor_state();
	panel_valid = 1;

	/* Without the atlas the core cannot resolve a single colour, so every
	 * pixel of the panel would be transparent. A stand-in keeps the lower
	 * screen alive and shows the layout. */
	if (!atlas_loaded)
	{
		paint_placeholder();
		publish_panel();
		++update_count;
		return;
	}

	const unsigned char* tiles = x4_lower_render(&panel, &radar, muted_state, x4_3ds_font);
	if (!tiles) return;
	store_panel(tiles);
	publish_panel();
	++update_count;
}

void x4_3ds_hud_draw(void)
{
	C2D_DrawParams params = {0};
	params.pos.x = (float)X4_3DS_HUD_MARGIN_X;
	params.pos.y = (float)X4_3DS_HUD_MARGIN_Y;
	params.pos.w = (float)X4_3DS_HUD_WIDTH;
	params.pos.h = (float)X4_3DS_HUD_HEIGHT;
	C2D_DrawImage(image, &params, NULL);
}

int x4_3ds_hud_touch(int screen_x, int screen_y)
{
	int x = screen_x - X4_3DS_HUD_MARGIN_X;
	int y = screen_y - X4_3DS_HUD_MARGIN_Y;
	if (x < 0 || y < 0 || x >= X4_3DS_HUD_WIDTH || y >= X4_3DS_HUD_HEIGHT)
		return -1;
	int result = x4_lower_touch((unsigned)x, (unsigned)y, &current_panel);
	force_update = 1;
	return result;
}

unsigned x4_3ds_hud_updates(void) { return update_count; }
