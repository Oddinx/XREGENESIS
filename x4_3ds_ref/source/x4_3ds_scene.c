/* Synthetic scene for the Nintendo 3DS frontend.
 *
 * The flow glue that drives the game screen lives in the decomp tree and is
 * not part of the shared core yet, so this module produces a small test
 * picture through the very same core entry points the game uses:
 * x4_video_begin, x4_video_tile, x4_video_quad and x4_video_order.
 *
 * It therefore validates the whole top screen path - the tile atlas upload,
 * the painter order, the Gouraud quads, the transparency and the fade -
 * without depending on any game content.
 *
 * The picture reacts to the pad: the D-pad walks a marker through the view,
 * A toggles the translucent band, B steps the background pattern, X shows
 * and hides the marker and Y switches the screen fade on and off.
 *
 * When the flow glue is linked in it replaces the picture: it draws the real
 * game screen into a 256 by 192 buffer, which is then split into tiles and
 * handed to the core.
 */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "x4_3ds_scene.h"
#include "x4_3ds_input.h"
#include "x4_video.h"
#include "x4_flow.h"
#include "x4_save.h"
#include "x4_audio.h"
#include "x4_controls.h"

#define MMX4_ROOT      "sdmc:/mmx4"
#define MMX4_SD_PROBE  "sdmc:/mmx4/content/CAPCOM.ARC"
/* A CIA carries the same tree inside its RomFS. */
#define MMX4_CONTENT_SD   "sdmc:/mmx4/content"
#define MMX4_MUSIC_SD     "sdmc:/mmx4/music"
#define MMX4_SFX_SD       "sdmc:/mmx4/sfx"
#define MMX4_CONTENT_ROM  "romfs:/mmx4/content"
#define MMX4_MUSIC_ROM    "romfs:/mmx4/music"
#define MMX4_SFX_ROM      "romfs:/mmx4/sfx"

static int flow_error;
static unsigned previous_input;

/* The core limits a tile to sixteen by sixteen pixels. */
#define TILE_SIZE     16
#define TILE_STRIDE   (TILE_SIZE / 2)
#define PALETTE_SIZE  16
/* The game view is 320 by 240 pixels. */
#define VIEW_WIDTH    320
#define VIEW_HEIGHT   240

/* The core colour format keeps red in bits 0-4, green in bits 5-9 and blue
 * in bits 10-14. A zero entry is transparent. */
static uint16_t make_color(unsigned r, unsigned g, unsigned b)
{
	return (uint16_t)((r & 31u) | ((g & 31u) << 5) | ((b & 31u) << 10));
}

/* ------------------------------------------------------------------ */
/* The synthetic picture.                                               */
/* ------------------------------------------------------------------ */

/* Two tile patterns and their palette. The buffers are static because the
 * core keys its tile cache on the source pointer. */
static uint8_t checker_tile[TILE_SIZE * TILE_STRIDE];
static uint8_t stripe_tile[4][TILE_SIZE * TILE_STRIDE];
static uint8_t marker_tile[TILE_SIZE * TILE_STRIDE];
static uint16_t palette[PALETTE_SIZE];

/* The interactive state of the picture. */
static int player_x, player_y;
static int band_visible = 1;
static int marker_visible = 1;
static int fade_enabled = 1;
static unsigned phase_step;

/* Write one pixel into a four bit pattern. The low nibble of a byte holds
 * the pixel with the even column, the high nibble the one with the odd
 * column. */
static void put_pixel(uint8_t* tile, unsigned x, unsigned y, unsigned index)
{
	unsigned offset = y * TILE_STRIDE + (x >> 1);
	unsigned shift = (x & 1u) * 4u;
	tile[offset] = (uint8_t)((tile[offset] & ~(0xFu << shift)) |
	                         ((index & 15u) << shift));
}

/* Fill the patterns. */
static void build_tiles(void)
{
	memset(checker_tile, 0, sizeof checker_tile);
	memset(stripe_tile, 0, sizeof stripe_tile);
	memset(marker_tile, 0, sizeof marker_tile);

	for (unsigned y = 0; y < TILE_SIZE; ++y)
	{
		for (unsigned x = 0; x < TILE_SIZE; ++x)
		{
			/* The checker alternates between two opaque entries and
			 * keeps the transparent entry out of the pattern, so the
			 * background shows through. */
			put_pixel(checker_tile, x, y, ((x + y) & 1u) ? 2u : 1u);

			/* The stripe pattern walks a blue ramp along the diagonal.
			 * Every phase is a separate pattern, so the animation
			 * really changes the picture and not just the order of
			 * the commands. */
			for (unsigned phase = 0; phase < 4; ++phase)
			{
				unsigned step = (x + y + phase * 4u) & 15u;
				put_pixel(stripe_tile[phase], x, y,
				          4u + (step * 10u) / 16u);
			}

			/* The marker is a diamond with a bright core. The rest of
			 * the tile stays transparent, so the tiles underneath it
			 * remain visible. */
			unsigned distance = (x > 7u ? x - 7u : 7u - x) +
			                    (y > 7u ? y - 7u : 7u - y);
			if (distance <= 4u) put_pixel(marker_tile, x, y, 15u);
			else if (distance <= 6u) put_pixel(marker_tile, x, y, 14u);
		}
	}
}

/* Build the palette. Entry zero stays transparent, the core swaps the
 * opaque entries around it on its own. */
static void build_palette(void)
{
	memset(palette, 0, sizeof palette);
	palette[1] = make_color(31, 0, 0);
	palette[2] = make_color(0, 31, 0);
	palette[3] = make_color(0, 0, 31);
	palette[4] = make_color(0, 0, 8);
	palette[5] = make_color(0, 0, 12);
	palette[6] = make_color(0, 0, 16);
	palette[7] = make_color(4, 8, 20);
	palette[8] = make_color(8, 12, 24);
	palette[9] = make_color(12, 16, 28);
	palette[10] = make_color(16, 20, 30);
	palette[11] = make_color(20, 24, 31);
	palette[12] = make_color(24, 27, 31);
	palette[13] = make_color(31, 31, 31);
	palette[14] = make_color(31, 24, 0);
	palette[15] = make_color(8, 8, 8);
}

/* Submit a Gouraud quad with four corner colours. */
static void draw_quad(const int* x, const int* y, const uint16_t* colors, int semi)
{
	x4_video_quad(x, y, colors, semi);
}

/* The background, the band, the marker and the player square. */
static void draw_synthetic(unsigned frame)
{
	/* The clear colour is the background of the view. */
	x4_video_begin(make_color(0, 0, 4));

	/* The ordering table is drawn from the highest order to the lowest
	 * one, so the lowest order ends up on top. The tiles carry the
	 * highest order and sit behind everything else. */
	x4_video_order(3);
	for (unsigned row = 0; row < VIEW_HEIGHT / TILE_SIZE; ++row)
	{
		for (unsigned column = 0; column < VIEW_WIDTH / TILE_SIZE; ++column)
		{
			unsigned offset = (column + row + frame) & 3u;
			int x = (int)(column * TILE_SIZE);
			int y = (int)(row * TILE_SIZE);
			if (offset == 0u)
			{
				x4_video_tile(checker_tile, TILE_STRIDE, 4, palette,
				              PALETTE_SIZE, x, y, TILE_SIZE, TILE_SIZE,
				              0, 0, 0x1000u);
			}
			else
			{
				unsigned phase = (offset + phase_step) & 3u;
				x4_video_tile(stripe_tile[phase], TILE_STRIDE, 4, palette,
				              PALETTE_SIZE, x, y, TILE_SIZE, TILE_SIZE,
				              0, 0, 0x2000u + phase);
			}
		}
	}

	/* A translucent band across the middle shows that the semi transparent
	 * path blends with the tiles underneath it. */
	x4_video_order(2);
	if (band_visible)
	{
		int x[4] = {32, VIEW_WIDTH - 32, VIEW_WIDTH - 32, 32};
		int y[4] = {96, 96, 144, 144};
		uint16_t colors[4];
		colors[0] = make_color(0, 0, 31);
		colors[1] = make_color(31, 0, 0);
		colors[2] = make_color(31, 31, 0);
		colors[3] = make_color(0, 31, 0);
		draw_quad(x, y, colors, 1);
	}

	/* The marker is a tile that the D-pad walks through the view. It
	 * carries transparent pixels, so the background stays visible around
	 * the diamond. */
	x4_video_order(1);
	if (marker_visible)
	{
		x4_video_tile(marker_tile, TILE_STRIDE, 4, palette, PALETTE_SIZE,
		              player_x, player_y, TILE_SIZE, TILE_SIZE,
		              0, 0, 0x3000u);
	}

	/* A small Gouraud square on top of the marker proves that the painter
	 * order and the vertex colours work. It carries the lowest order, so
	 * it is drawn last and ends up on top. */
	x4_video_order(0);
	{
		int left = player_x + 4;
		int top = player_y + 4;
		int x[4] = {left, left + 8, left + 8, left};
		int y[4] = {top, top, top + 8, top + 8};
		uint16_t colors[4];
		colors[0] = make_color(31, 31, 31);
		colors[1] = make_color(16, 16, 16);
		colors[2] = make_color(0, 0, 0);
		colors[3] = make_color(8, 8, 8);
		draw_quad(x, y, colors, 0);
	}

	/* The fade pulls the whole picture towards black, like the original
	 * screen fade. */
	x4_video_fade(fade_enabled ? ((frame % 120u) < 60u ? 0u : 64u) : 0u);
}

/* ------------------------------------------------------------------ */
/* The public interface.                                               */
/* ------------------------------------------------------------------ */

void x4_3ds_scene_init(void)
{
	build_tiles();
	build_palette();
	player_x = (VIEW_WIDTH - TILE_SIZE) / 2;
	player_y = (VIEW_HEIGHT - TILE_SIZE) / 2;
	band_visible = marker_visible = fade_enabled = 1;
	phase_step = 0;

	/* Same startup as native/dsi/n05_flow_main.c, with the SD card roots. */
	mkdir(MMX4_ROOT, 0777);
	x4_save_set_root(MMX4_ROOT);

	/* Loose files on the SD card win; otherwise use the embedded RomFS. */
	FILE* probe = fopen(MMX4_SD_PROBE, "rb");
	const int on_sd = probe != NULL;
	if (probe) fclose(probe);
	x4_audio_init(on_sd ? MMX4_MUSIC_SD : MMX4_MUSIC_ROM,
	              on_sd ? MMX4_SFX_SD : MMX4_SFX_ROM);
	flow_error = x4_flow_title(on_sd ? MMX4_CONTENT_SD : MMX4_CONTENT_ROM);
	previous_input = 0;
}

void x4_3ds_scene_step(unsigned held, unsigned pressed)
{
	(void)pressed;
	if (flow_error) return;
	/* Giga Attack (the PS1 R2 button) is L + R together, SELECT on its own,
	 * or ZL / ZR. L + R must not also cycle weapons, so both are removed
	 * from what the core sees, together with START so the profiler chord
	 * L + R + START cannot pause the game. SELECT only reaches the core
	 * when it is held alone; L + R + SELECT stays a frontend chord. */
	{
		const unsigned L = X4_NDS_L, R = X4_NDS_R, SEL = X4_NDS_SELECT, ST = X4_NDS_START;
		unsigned game = held & ~X4_3DS_KEY_GIGA;
		const int both = (held & (L | R)) == (L | R);
		const int select_alone = (held & SEL) && !(held & (L | R));
		int giga = (held & X4_3DS_KEY_GIGA) != 0;
		if (both && !(held & (SEL | ST))) giga = 1;
		if (both) game &= ~(L | R | ST);
		game &= ~SEL;
		/* Ultimate Armor code: L1 + R2 + START on Character Select. L + SELECT
		 * sends L together with Giga, and never with R, so it cannot clash
		 * with the L + R + START and L + R + SELECT chords. */
		const int l_select = (held & L) && (held & SEL) && !(held & R);
		if (select_alone || giga || l_select) game |= SEL;
		held = game;
	}
	unsigned input = x4_controls_buttons(held);
	flow_error = x4_flow_step(input, input & ~previous_input);
	previous_input = input;
}

void x4_3ds_scene_draw(unsigned frame)
{
	if (flow_error)
	{
		/* The content is missing or invalid: keep the test picture. */
		draw_synthetic(frame);
		return;
	}
	x4_flow_draw(NULL);
}

int x4_3ds_scene_has_flow(void)
{
	return flow_error == 0;
}
