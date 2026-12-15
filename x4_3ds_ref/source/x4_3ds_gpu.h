/* Top screen compositor for the Nintendo 3DS backend.
 *
 * The shared core submits textured tiles and Gouraud quads through
 * x4_video; this backend turns that command list into citro3d geometry.
 * The tile atlas is a single GPU_RGBA5551 texture, so every core slot stays
 * resident and no eviction pass is required.
 */
#ifndef X4_3DS_GPU_H
#define X4_3DS_GPU_H
#include <3ds.h>
#include <citro3d.h>

/* The PS1 frame is 320x240 and is centred on the 400x240 top panel, which
 * leaves a 40 pixel bar on both sides. */
#define X4_3DS_TOP_WIDTH    400
#define X4_3DS_TOP_HEIGHT   240
#define X4_3DS_VIEW_WIDTH   320
#define X4_3DS_VIEW_HEIGHT  240
#define X4_3DS_VIEW_OFFSET  ((X4_3DS_TOP_WIDTH - X4_3DS_VIEW_WIDTH) / 2)

/* Select the top screen layout: non-zero stretches the 320x240 view over the
 * whole 400x240 panel, zero centres it with a 40 pixel bar on each side. */
void x4_3ds_gpu_set_fullscreen(int enabled);
int x4_3ds_gpu_fullscreen(void);
/* Allocate the atlas, the shader program and the vertex buffers. */
void x4_3ds_gpu_init(void);
/* Upload the dirty tiles and build the geometry for the current frame. */
void x4_3ds_gpu_prepare(void);
/* Submit the prepared geometry to the top screen target. */
void x4_3ds_gpu_draw(C3D_RenderTarget* target);
/* Number of vertices handed to the GPU in the last frame. */
unsigned x4_3ds_gpu_vertices(void);
/* Tiles copied into the atlas since the backend started. */
unsigned x4_3ds_gpu_uploads(void);
/* Texture cache flushes issued since the backend started. */
unsigned x4_3ds_gpu_flushes(void);

#endif
