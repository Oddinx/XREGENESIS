/* Top screen compositor for the Nintendo 3DS backend.
 *
 * Mirrors native/dsi/n06_gpu.c: the shared core submits textured tiles and
 * Gouraud quads through x4_video, and this backend turns that command list
 * into citro3d geometry. The tile atlas is a single GPU_RGBA5551 texture,
 * so all 1024 core slots stay resident and no eviction pass is needed.
 *
 * Colours keep the PS1 convention: the core emits ABGR1555 (blue in bits
 * 10-14, red in bits 0-4, bit 15 marks an opaque entry) while PICA200
 * stores R5G5B5A1, so the conversion happens once per uploaded tile.
 *
 * The atlas lives in linear RAM rather than VRAM: PICA200 textures are read
 * through the same cache path as any other buffer, a CPU side store into
 * uncached VRAM is slow, and GSPGPU_FlushDataCache only applies to the
 * linear heap. Dirty blocks are flushed in runs instead.
 */
#include <3ds.h>
#include <citro3d.h>
#include <math.h>
#include <string.h>

#include "x4_3ds_gpu.h"
#include "x4_video.h"
#include "x4_3ds_shader_shbin.h"

#define ATLAS_WIDTH    1024u
#define ATLAS_HEIGHT   512u
#define TILE_PIXELS    16u
#define ATLAS_COLUMNS  (ATLAS_WIDTH / TILE_PIXELS)
#define ATLAS_BLOCKS_X (ATLAS_WIDTH / 8u)
#define ATLAS_BLOCKS_Y (ATLAS_HEIGHT / 8u)
#define ATLAS_BLOCKS   (ATLAS_BLOCKS_X * ATLAS_BLOCKS_Y)
/* The core keeps 1024 RGBA slots; the tail of the atlas holds a solid white
 * block that flat quads sample. */
#define WHITE_SLOT     X4_VIDEO_RGBA_TILES
/* One quad for the background plus one per core command. */
#define MAX_QUADS      (X4_VIDEO_COMMANDS + 1)
#define MAX_VERTICES   (MAX_QUADS * 6)
/* The DSi backend blends half transparent commands with POLY_ALPHA(16). */
#define SEMI_ALPHA     132u

typedef struct
{
	float x, y, z;
	float u, v;
	uint8_t rgba[4];
} X4Vertex;

static X4Vertex* vertex_buffers[2];
static C3D_BufInfo buf_infos[2];
static uint16_t sorted[X4_VIDEO_COMMANDS];
static uint32_t scratch[X4_VIDEO_COMMANDS];
static C3D_Tex atlas;
static DVLB_s* shader_dvlb;
static shaderProgram_s program;
static int uLoc_projection;
static C3D_Mtx projection;
static C3D_AttrInfo attr_info;
static unsigned vertex_count;
static unsigned frame_index;
/* Horizontal placement of the 320 pixel wide game view on the top panel. */
static int fullscreen = 1;
static float view_scale = (float)X4_3DS_TOP_WIDTH / (float)X4_3DS_VIEW_WIDTH;
static float view_offset;
static unsigned uploaded_tiles, uploaded_flushes;

/* Blend runs. The core flags a sprite as semi-transparent when the PS1 used
 * additive mixing (back + front, clamped) and a polygon when it used the
 * 50/50 average, so sprites get (SRC_ALPHA, ONE) and polygons plain alpha. */
#define MAX_RUNS 1536u
typedef struct { unsigned start; unsigned additive; } BlendRun;
static BlendRun runs[MAX_RUNS];
static unsigned run_count;

static void note_mode(const X4Vertex* base, const X4Vertex* at, unsigned additive)
{
	if (run_count && runs[run_count - 1].additive == additive) return;
	if (run_count >= MAX_RUNS) return;
	runs[run_count].start = (unsigned)(at - base);
	runs[run_count].additive = additive;
	++run_count;
}
static uint16_t dirty_slots[X4_VIDEO_TILES];

/* The reserved block is a solid white tile. The flat quads sample its
 * centre, so every texel has to be white and not only the first one: a
 * partially filled tile would make the sampled texel transparent and the
 * Gouraud quads would disappear. */
static uint16_t white_tile[TILE_PIXELS * TILE_PIXELS];

static void fill_white_tile(void)
{
	for (unsigned i = 0; i < TILE_PIXELS * TILE_PIXELS; ++i)
		white_tile[i] = 0xffff;
}

/* PS1 COLOR is ABGR1555; PICA200 wants R5G5B5A1. A zero entry stays zero
 * without a branch because every field of it is zero. */
static inline uint16_t to_rgba5551(uint16_t ps1)
{
	return (uint16_t)(((ps1 & 0x001Fu) << 11) | ((ps1 & 0x03E0u) << 1) |
	                 ((ps1 & 0x7C00u) >> 9) | (ps1 >> 15));
}

/* Texel index inside an 8x8 block: x takes the even bits, y the odd ones.
 * The layout matches tex3ds, verified by native/3ds/tools/verify_swizzle.py.
 * The two tables hold the spread bits of each coordinate. */
static const uint8_t morton_x[8] = {0x00, 0x01, 0x04, 0x05, 0x10, 0x11, 0x14, 0x15};
static const uint8_t morton_y[8] = {0x00, 0x02, 0x08, 0x0A, 0x20, 0x22, 0x28, 0x2A};

/* PICA200 samples v=1 at the first stored row, so a top-down row offset
 * maps to 1 - row / height. This matches the tex3ds subtexture convention
 * (top = 1 - y / height) and keeps the tiles upright. */
static inline float atlas_v(unsigned row)
{
	return (float)(ATLAS_HEIGHT - row) / (float)ATLAS_HEIGHT;
}

/* Fade a five bit channel the way the DSi backend does, then widen it. */
static inline unsigned fade_channel(unsigned channel, unsigned gain)
{
	unsigned faded = channel * gain / 255u;
	return faded * 255u / 31u;
}

/* Stable descending ordering-table order, using a bounded radix sort.
 * The command list is drawn back to front, so the lowest order ends up on
 * top, exactly like the DSi command list. */
static void sort_commands(const X4VideoCommand* commands, unsigned count)
{
	unsigned low[256] = {0}, high[256] = {0};
	for (unsigned i = 0; i < count; ++i)
	{
		unsigned key = (uint16_t)commands[i].order ^ 0x7fff;
		++low[key & 255];
		++high[key >> 8];
	}
	unsigned l = 0, h = 0;
	for (unsigned i = 0; i < 256; ++i)
	{
		unsigned a = low[i], b = high[i];
		low[i] = l;
		high[i] = h;
		l += a;
		h += b;
	}
	for (unsigned i = 0; i < count; ++i)
	{
		unsigned key = (uint16_t)commands[i].order ^ 0x7fff;
		scratch[low[key & 255]++] = ((key & 0xff00) << 8) | i;
	}
	for (unsigned i = 0; i < count; ++i)
	{
		unsigned entry = scratch[i];
		sorted[high[entry >> 16]++] = (uint16_t)entry;
	}
}

/* Horizontal edge of the view in panel pixels. Snapping the scaled edge to a
 * whole pixel gives neighbouring tiles the very same integer edge, so the
 * 1.25x stretch cannot leave a gap or an overlap between them. */
static inline float snap_x(float x)
{
	return floorf(x * view_scale + 0.5f) + view_offset;
}

/* Keep texture sampling a fraction of a texel inside the tile so that a
 * neighbouring tile of the atlas can never be sampled at an edge. */
#define UV_INSET 0.1f

static void emit_quad(X4Vertex* out, float x0, float y0, float x1, float y1,
                       float u0, float v0, float u1, float v1,
                       const uint8_t rgba[4])
{
	out[0].x = x0; out[0].y = y0; out[0].z = 0.0f; out[0].u = u0; out[0].v = v0;
	out[1].x = x1; out[1].y = y0; out[1].z = 0.0f; out[1].u = u1; out[1].v = v0;
	out[2].x = x1; out[2].y = y1; out[2].z = 0.0f; out[2].u = u1; out[2].v = v1;
	out[3].x = x0; out[3].y = y1; out[3].z = 0.0f; out[3].u = u0; out[3].v = v1;
	for (unsigned i = 0; i < 4; ++i)
	{
		out[i].rgba[0] = rgba[0];
		out[i].rgba[1] = rgba[1];
		out[i].rgba[2] = rgba[2];
		out[i].rgba[3] = rgba[3];
	}
	out[4] = out[0];
	out[5] = out[2];
}

/* Copy one 16x16 tile into the atlas. The atlas is stored in the native
 * swizzled layout, so every 8x8 block is written in Morton order. Texels 2n
 * and 2n+1 of a row are neighbours in that order, so they go out as one
 * 32 bit store. */
typedef uint32_t __attribute__((may_alias)) alias32;

/* A row of tiles is two block rows, which is one contiguous 32 KiB span.
 * The touched blocks of each tile row are tracked on their own, so a few
 * tiles in far apart rows never drag the whole 1 MiB atlas into a flush. */
#define TILE_ROWS (ATLAS_HEIGHT / TILE_PIXELS)
static unsigned row_first[TILE_ROWS], row_last[TILE_ROWS];
static unsigned dirty_rows;

static void atlas_store(unsigned slot, const uint16_t* pixels)
{
	uint16_t* base = (uint16_t*)atlas.data;
	unsigned tx = slot % ATLAS_COLUMNS, ty = slot / ATLAS_COLUMNS;
	for (unsigned by = 0; by < 2; ++by)
	{
		for (unsigned bx = 0; bx < 2; ++bx)
		{
			unsigned block = (ty * 2u + by) * ATLAS_BLOCKS_X + (tx * 2u + bx);
			uint16_t* dest = base + block * 64u;
			const uint16_t* source = pixels + by * 8u * TILE_PIXELS + bx * 8u;
			for (unsigned y = 0; y < 8; ++y, source += TILE_PIXELS)
			{
				const unsigned row = morton_y[y];
				for (unsigned x = 0; x < 8; x += 2)
				{
					uint32_t pair = (uint32_t)to_rgba5551(source[x]) |
					                ((uint32_t)to_rgba5551(source[x + 1]) << 16);
					*(alias32*)(dest + (row | morton_x[x])) = pair;
				}
			}
		}
	}
	/* The two block rows of this tile row, first and last touched block. */
	unsigned first = (ty * 2u) * ATLAS_BLOCKS_X + tx * 2u;
	unsigned last = (ty * 2u + 1u) * ATLAS_BLOCKS_X + tx * 2u + 1u;
	if (!(dirty_rows & (1u << ty)))
	{
		dirty_rows |= 1u << ty;
		row_first[ty] = first;
		row_last[ty] = last;
	}
	else
	{
		if (first < row_first[ty]) row_first[ty] = first;
		if (last > row_last[ty]) row_last[ty] = last;
	}
}

/* Write back what was touched. Neighbouring dirty tile rows are merged into
 * one call, so the cost follows the number of touched regions and not the
 * size of the atlas. A block is 128 bytes, so every span is 32 byte aligned. */
static void atlas_flush(void)
{
	unsigned row = 0;
	while (row < TILE_ROWS)
	{
		if (!(dirty_rows & (1u << row))) { ++row; continue; }
		unsigned first = row_first[row], last = row_last[row];
		while (++row < TILE_ROWS && (dirty_rows & (1u << row)))
		{
			if (row_first[row] < first) first = row_first[row];
			if (row_last[row] > last) last = row_last[row];
		}
		GSPGPU_FlushDataCache((uint8_t*)atlas.data + first * 128u, (last - first + 1u) * 128u);
		++uploaded_flushes;
	}
	dirty_rows = 0;
}

static void upload_dirty_tiles(void)
{
	unsigned count = x4_video_dirty_tiles(dirty_slots);
	for (unsigned i = 0; i < count; ++i)
	{
		unsigned slot = dirty_slots[i];
		if (slot >= X4_VIDEO_RGBA_TILES) continue;
		int dirty = 0;
		const uint16_t* pixels = x4_video_rgba_texture(slot, &dirty);
		if (!dirty || !pixels) continue;
		atlas_store(slot, pixels);
		++uploaded_tiles;
	}
	atlas_flush();
}

void x4_3ds_gpu_init(void)
{
	shader_dvlb = DVLB_ParseFile((u32*)x4_3ds_shader_shbin, x4_3ds_shader_shbin_size);
	shaderProgramInit(&program);
	shaderProgramSetVsh(&program, &shader_dvlb->DVLE[0]);
	uLoc_projection = shaderInstanceGetUniformLocation(program.vertexShader, "projection");

	AttrInfo_Init(&attr_info);
	AttrInfo_AddLoader(&attr_info, 0, GPU_FLOAT, 3);
	AttrInfo_AddLoader(&attr_info, 1, GPU_FLOAT, 2);
	AttrInfo_AddLoader(&attr_info, 2, GPU_UNSIGNED_BYTE, 4);

	/* Two vertex buffers alternate per frame so the GPU never reads a
	 * buffer while the CPU rewrites it. */
	for (unsigned i = 0; i < 2; ++i)
	{
		vertex_buffers[i] = (X4Vertex*)linearAlloc(sizeof(X4Vertex) * MAX_VERTICES);
		BufInfo_Init(&buf_infos[i]);
		BufInfo_Add(&buf_infos[i], vertex_buffers[i], sizeof(X4Vertex), 3, 0x210);
	}

	C3D_TexInit(&atlas, ATLAS_WIDTH, ATLAS_HEIGHT, GPU_RGBA5551);
	C3D_TexSetFilter(&atlas, GPU_NEAREST, GPU_NEAREST);
	C3D_TexSetWrap(&atlas, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

	/* Fill the reserved block with solid white so flat quads can use the
	 * same texture unit and the same texture environment. The core colour
	 * format keeps its opaque flag in bit 15. */
	fill_white_tile();
	atlas_store(WHITE_SLOT, white_tile);
	atlas_flush();

	/* The tilted projection matches the 3DS panel orientation: the frame
	 * buffer is 240x400 for the top screen. */
	Mtx_OrthoTilt(&projection, 0.0f, (float)X4_3DS_TOP_WIDTH,
	              (float)X4_3DS_TOP_HEIGHT, 0.0f, 1.0f, -1.0f, true);

	x4_video_set_indexed(0);
	x4_video_invalidate();
	x4_video_viewport(0, 0, X4_3DS_VIEW_WIDTH, X4_3DS_VIEW_HEIGHT);
	x4_video_enabled = 1;
	x4_3ds_gpu_set_fullscreen(fullscreen);
}

void x4_3ds_gpu_set_fullscreen(int enabled)
{
	fullscreen = enabled ? 1 : 0;
	if (fullscreen)
	{
		view_scale = (float)X4_3DS_TOP_WIDTH / (float)X4_3DS_VIEW_WIDTH;
		view_offset = 0.0f;
	}
	else
	{
		view_scale = 1.0f;
		view_offset = (float)X4_3DS_VIEW_OFFSET;
	}
}

int x4_3ds_gpu_fullscreen(void) { return fullscreen; }

void x4_3ds_gpu_prepare(void)
{
	unsigned count;
	const X4VideoCommand* commands = x4_video_commands(&count);
	const unsigned gain = 255u - x4_video_alpha();
	X4Vertex* out = vertex_buffers[frame_index & 1u];

	/* The white block sits at the start of the atlas row that follows the
	 * tile grid; its centre is a stable sample point. */
	const unsigned white_x = (WHITE_SLOT % ATLAS_COLUMNS) * TILE_PIXELS;
	const unsigned white_y = (WHITE_SLOT / ATLAS_COLUMNS) * TILE_PIXELS;
	const float white_u = ((float)white_x + 8.0f) / (float)ATLAS_WIDTH;
	const float white_v = atlas_v(white_y + 8u);

	/* Background: the game clear colour inside the letterboxed view. */
	unsigned clear = x4_video_clear() & 0x7fffu;
	uint8_t rgba[4];
	rgba[0] = (uint8_t)fade_channel(clear & 31u, gain);
	rgba[1] = (uint8_t)fade_channel((clear >> 5) & 31u, gain);
	rgba[2] = (uint8_t)fade_channel((clear >> 10) & 31u, gain);
	rgba[3] = 255;
	emit_quad(out, view_offset, 0.0f,
	          view_offset + (float)X4_3DS_VIEW_WIDTH * view_scale,
	          (float)X4_3DS_VIEW_HEIGHT, white_u, white_v, white_u, white_v, rgba);
	out += 6;

	run_count = 0;
	note_mode(vertex_buffers[frame_index & 1u], out - 6, 0);
	sort_commands(commands, count);
	for (unsigned i = 0; i < count && out + 6 <= vertex_buffers[frame_index & 1u] + MAX_VERTICES; ++i)
	{
		const X4VideoCommand* c = &commands[sorted[i]];
		const unsigned additive = c->semi && c->textured;
		const unsigned alpha = (c->semi && !additive) ? SEMI_ALPHA : 255u;
		note_mode(vertex_buffers[frame_index & 1u], out, additive);
		if (c->textured)
		{
			/* Textured tiles carry their colour in the atlas; the vertex
			 * colour only carries the fade and the blend factor. */
			unsigned slot = c->tile;
			unsigned tx = (slot % ATLAS_COLUMNS) * TILE_PIXELS;
			unsigned ty = (slot / ATLAS_COLUMNS) * TILE_PIXELS;
			float u0 = ((float)tx + UV_INSET) / (float)ATLAS_WIDTH;
			float u1 = ((float)(tx + c->w) - UV_INSET) / (float)ATLAS_WIDTH;
			float v0 = (float)(ATLAS_HEIGHT - ty) - UV_INSET;
			float v1 = (float)(ATLAS_HEIGHT - ty - c->h) + UV_INSET;
			v0 /= (float)ATLAS_HEIGHT;
			v1 /= (float)ATLAS_HEIGHT;
			/* The flip flags exchange the texture axes of the quad. */
			const float lu = (c->flip & 1u) ? u1 : u0;
			const float ru = (c->flip & 1u) ? u0 : u1;
			const float lv = (c->flip & 2u) ? v1 : v0;
			const float rv = (c->flip & 2u) ? v0 : v1;
			rgba[0] = rgba[1] = rgba[2] = (uint8_t)fade_channel(31u, gain);
			rgba[3] = (uint8_t)alpha;
			/* The DSi backend maps a tile onto x[0]..x[1] and y[0]..y[2]. */
			emit_quad(out,
			          snap_x((float)c->x[0]), (float)c->y[0],
			          snap_x((float)c->x[1]), (float)c->y[2],
			          lu, lv, ru, rv, rgba);
			out += 6;
			continue;
		}
		/* Gouraud quad: every corner keeps its own colour. */
		const float xs[4] = {(float)c->x[0], (float)c->x[1], (float)c->x[2], (float)c->x[3]};
		const float ys[4] = {(float)c->y[0], (float)c->y[1], (float)c->y[2], (float)c->y[3]};
		for (unsigned j = 0; j < 4; ++j)
		{
			unsigned color = c->color[j] & 0x7fffu;
			out[j].rgba[0] = (uint8_t)fade_channel(color & 31u, gain);
			out[j].rgba[1] = (uint8_t)fade_channel((color >> 5) & 31u, gain);
			out[j].rgba[2] = (uint8_t)fade_channel((color >> 10) & 31u, gain);
			out[j].rgba[3] = (uint8_t)alpha;
			out[j].x = snap_x(xs[j]);
			out[j].y = ys[j];
			out[j].z = 0.0f;
			out[j].u = white_u;
			out[j].v = white_v;
		}
		out[4] = out[0];
		out[5] = out[2];
		out += 6;
	}
	vertex_count = (unsigned)(out - vertex_buffers[frame_index & 1u]);
	upload_dirty_tiles();

	/* The vertex buffer lives in the linear heap, so the GPU has to be told
	 * that the CPU side stores are visible. */
	GSPGPU_FlushDataCache(vertex_buffers[frame_index & 1u],
	                      sizeof(X4Vertex) * vertex_count);
}

void x4_3ds_gpu_draw(C3D_RenderTarget* target)
{
	C3D_FrameDrawOn(target);
	C3D_BindProgram(&program);
	C3D_SetAttrInfo(&attr_info);
	C3D_SetBufInfo(&buf_infos[frame_index & 1u]);
	C3D_TexBind(0, &atlas);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_projection, &projection);

	/* One texture environment serves every command: the tile atlas is
	 * multiplied by the vertex colour, which carries the fade, the blend
	 * factor and the Gouraud gradient. */
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
	C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);

	/* citro2d owns the texture environment stages as well, and it leaves
	 * them configured for its own sprite shader. The top screen has to be
	 * independent of whatever the panel did in the same frame, so the
	 * unused stages are reset.
	 *
	 * The reset has to be a pass through and nothing else: stage 0 feeds
	 * the following stages through the previous output, so a stage that
	 * replaces the result with the primary colour would overwrite the
	 * "texture times primary colour" that stage 0 produced and every
	 * textured command would lose its texture. C3D_TexEnvInit already
	 * selects the previous output with a replace operation, which keeps
	 * the stage 0 result intact. */
	for (unsigned stage = 1; stage <= 5; ++stage)
		C3D_TexEnvInit(C3D_GetTexEnv(stage));

	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_ALL);
	C3D_CullFace(GPU_CULL_NONE);

	/* The top screen frame buffer is rotated: it is 240 wide and 400 tall,
	 * and the projection maps the panel's horizontal axis onto the buffer's
	 * vertical one. The scissor therefore limits the buffer rows to the
	 * view span, which keeps wide quads out of the pillarbox bars. It has
	 * to be set after C3D_FrameDrawOn because C3D_SetViewport clears it. */
	if (!fullscreen)
		C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, X4_3DS_VIEW_OFFSET,
		               X4_3DS_TOP_HEIGHT, X4_3DS_VIEW_OFFSET + X4_3DS_VIEW_WIDTH);
	else
		C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, 0, X4_3DS_TOP_HEIGHT, X4_3DS_TOP_WIDTH);

	for (unsigned r = 0; r < run_count; ++r)
	{
		unsigned end = (r + 1 < run_count) ? runs[r + 1].start : vertex_count;
		if (end <= runs[r].start) continue;
		if (runs[r].additive)
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA,
			               GPU_ONE, GPU_SRC_ALPHA, GPU_ONE);
		else
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA,
			               GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
		C3D_DrawArrays(GPU_TRIANGLES, (int)runs[r].start, (int)(end - runs[r].start));
	}
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	++frame_index;
}

unsigned x4_3ds_gpu_vertices(void) { return vertex_count; }
unsigned x4_3ds_gpu_uploads(void) { return uploaded_tiles; }
unsigned x4_3ds_gpu_flushes(void) { return uploaded_flushes; }
