/* Nintendo 3DS frontend for the native Mega Man X4 engine.
 *
 * The top screen carries the game picture, drawn with a plain citro3d
 * orthographic compositor, and the bottom screen carries the lower panel,
 * drawn with citro2d from the buffer the shared core renders.
 *
 * Both screens are filled inside a single citro3d frame: the panel is drawn
 * first because citro2d overwrites the shader program, the attribute
 * information and the texture environment, so the game screen re-binds its
 * own state afterwards.
 *
 * The frame is synchronised by C3D_FRAME_SYNCDRAW, which waits for the
 * vertical blank inside the driver. The loop never waits for a vertical
 * blank itself, so the CPU work and the GPU work overlap and the frontend
 * runs at the full sixty frames per second.
 */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <stdio.h>
#include <string.h>

#include "x4_3ds_gpu.h"
#include "x4_3ds_hud.h"
#include "x4_3ds_input.h"
#include "x4_3ds_audio.h"
#include "x4_3ds_platform.h"
#include "x4_3ds_scene.h"
#include "x4_audio.h"
#include "x4_controls.h"
#include "x4_flow.h"

extern int x4_3ds_armor_cycle(void);

/* The top screen is a 400 by 240 panel and the bottom one a 320 by 240
 * panel. Both are stored rotated, so the frame buffers are 240 pixels wide
 * and 400 or 320 pixels tall. */
#define TOP_WIDTH      240
#define TOP_HEIGHT     400
#define BOTTOM_WIDTH   240
#define BOTTOM_HEIGHT  320

/* The transfer that copies a render target into the display. */
#define DISPLAY_TRANSFER_FLAGS \
	(GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
	 GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
	 GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

/* The clear colour is 0xRRGGBBAA, so an opaque black is 0x000000FF. */
#define CLEAR_COLOR    0x000000FFu

/* Per-frame profiler: each stage is timed with the ARM11 tick counter and
 * the numbers are shown over the top margin of the bottom screen. The peak
 * covers the last 60 frames. L + R + START toggles the overlay. */
enum { P_TICK, P_DRAW, P_AUDIO, P_HUD, P_TOTAL, P_COUNT };
static double prof_ms[P_COUNT], prof_max[P_COUNT], prof_peak[P_COUNT];
static unsigned prof_frames;
/* Worst frame, held for five seconds so it can be read after a pause. */
static double worst[P_COUNT];
static unsigned worst_age;
static int prof_show = 0;

static inline double ticks_to_ms(u64 ticks) { return (double)ticks * 1000.0 / (double)SYSCLOCK_ARM11; }

extern double x4_3ds_dbg_ms[5], x4_3ds_dbg_worst[5];
extern int x4_3ds_dbg_audio[3];

static void prof_commit(const u64* t, u64 total)
{
	for (unsigned i = 0; i < P_COUNT; ++i)
	{
		double v = ticks_to_ms(i == P_TOTAL ? total : t[i]);
		prof_ms[i] = v;
		if (v > prof_peak[i]) prof_peak[i] = v;
	}
	for (unsigned i = 0; i < P_COUNT; ++i) x4_3ds_dbg_ms[i] = prof_ms[i];
	x4_3ds_dbg_audio[0] = x4_3ds_audio_available();
	x4_3ds_dbg_audio[1] = x4_3ds_audio_result();
	x4_3ds_dbg_audio[2] = x4_3ds_audio_muted();
	if (worst_age) --worst_age;
	if (prof_ms[P_TOTAL] >= worst[P_TOTAL] || !worst_age)
	{
		for (unsigned i = 0; i < P_COUNT; ++i) worst[i] = prof_ms[i];
		worst_age = 300;
	}
	for (unsigned i = 0; i < P_COUNT; ++i) x4_3ds_dbg_worst[i] = worst[i];
	if (++prof_frames >= 60)
	{
		for (unsigned i = 0; i < P_COUNT; ++i) { prof_max[i] = prof_peak[i]; prof_peak[i] = 0; }
		prof_frames = 0;
	}
}

static void prof_draw(C2D_TextBuf buf)
{
	char line[2][96];
	snprintf(line[0], sizeof line[0], "tick %.1f  draw %.1f  audio %.1f  hud %.1f",
	         prof_ms[P_TICK], prof_ms[P_DRAW], prof_ms[P_AUDIO], prof_ms[P_HUD]);
	snprintf(line[1], sizeof line[1], "W: t=%.1f d=%.1f a=%.1f h=%.1f tot=%.1f",
	         worst[P_TICK], worst[P_DRAW], worst[P_AUDIO], worst[P_HUD], worst[P_TOTAL]);
	C2D_TextBufClear(buf);
	for (unsigned i = 0; i < 2; ++i)
	{
		C2D_Text text;
		C2D_TextParse(&text, buf, line[i]);
		C2D_TextOptimize(&text);
		C2D_DrawText(&text, C2D_WithColor, 2.0f, 1.0f + 11.0f * (float)i, 0.5f, 0.38f, 0.38f,
		             prof_ms[P_TOTAL] > 16.7 ? 0xff4040ffu : 0xffffffffu);
	}
}

int main(int argc, char** argv)
{
	(void)argc;
	(void)argv;

	/* The clock boost gives the engine more headroom than the default. */
	osSetSpeedupEnable(true);

	/* libctru's NDSP thread runs on the second core, which a CIA only
	 * gets after the application asks for a share of it. */
	APT_SetAppCpuTimeLimit(30);

	/* The RomFS holds the assets that ship with the application. */
	romfsInit();

	gfxInitDefault();
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS);

	/* The render targets replace the frame buffers that gfxInitDefault
	 * allocated, so the picture is composed in citro3d and copied into
	 * the display. */
	C3D_RenderTarget* top = C3D_RenderTargetCreate(TOP_WIDTH, TOP_HEIGHT,
	                                               GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTarget* bottom = C3D_RenderTargetCreate(BOTTOM_WIDTH, BOTTOM_HEIGHT,
	                                                   GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	if (!top || !bottom)
	{
		C2D_Fini();
		C3D_Fini();
		romfsExit();
		gfxExit();
		return 1;
	}
	C3D_RenderTargetSetOutput(top, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);
	C3D_RenderTargetSetOutput(bottom, GFX_BOTTOM, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);

	/* The platform services bring up the audio and the content roots. A
	 * unit without a usable DSP stays silent instead of refusing to run. */
	x4_3ds_platform_init();

	/* The backends: the tile atlas, the lower panel and the test scene. */
	x4_3ds_gpu_init();
	x4_3ds_hud_init();
	x4_3ds_scene_init();

	unsigned frame = 0;
	C2D_TextBuf prof_buf = C2D_TextBufNew(512);
	u64 frame_start = svcGetSystemTick();
	unsigned previous_chord = 0;
	while (aptMainLoop())
	{
		/* The pad and the touch screen are read once per frame. */
		u64 stamp[P_COUNT] = {0};
		u64 now = svcGetSystemTick();
		x4_3ds_input_scan();

		unsigned held = x4_3ds_input_held();
		unsigned pressed = x4_3ds_input_pressed();

		/* L + R + SELECT switches between the stretched and the 4:3 view
		 * once per press. */
		const unsigned chord_mask = X4_NDS_L | X4_NDS_R | X4_NDS_SELECT;
		unsigned chord = (held & chord_mask) == chord_mask;
		if (chord && !previous_chord)
			x4_3ds_gpu_set_fullscreen(!x4_3ds_gpu_fullscreen());
		const unsigned prof_mask = X4_NDS_L | X4_NDS_R | X4_NDS_START;
		static unsigned prof_prev;
		unsigned prof_chord = (held & prof_mask) == prof_mask;
		if (prof_chord && !prof_prev) prof_show = !prof_show;
		prof_prev = prof_chord;
		previous_chord = chord;

		/* The core produces the music stream and the sound effects are
		 * mixed into it, so both updates belong together. */
		u64 a0 = svcGetSystemTick();
		x4_audio_update();
		x4_3ds_audio_update();
		stamp[P_AUDIO] = svcGetSystemTick() - a0;

		/* The panel follows the core state and the touch screen. */
		u64 h0 = svcGetSystemTick();
		x4_3ds_hud_update(x4_3ds_audio_muted());
		/* A tap counts once, on the frame the stylus lands. The weapon the
		 * panel reports is handed to the core, which applies the same checks
		 * and the same weapon change as the L and R buttons. */
		{
			static int touch_prev;
			int touching = x4_3ds_input_touching();
			if (touching && !touch_prev)
			{
				int weapon = x4_3ds_hud_touch(x4_3ds_input_touch_x(), x4_3ds_input_touch_y());
				if (weapon >= 0)
					x4_flow_request_weapon((unsigned)weapon);
				else if (weapon == -5)
					x4_3ds_armor_cycle();
			}
			touch_prev = touching;
		}
		stamp[P_HUD] = svcGetSystemTick() - h0;

		/* The core state that feeds the picture is prepared before the
		 * frame starts, so the GPU only waits for the frame. The scene
		 * steps the flow glue when it is linked in and draws the
		 * synthetic picture otherwise. */
		u64 t0 = svcGetSystemTick();
		x4_3ds_scene_step(held, pressed);
		u64 t1 = svcGetSystemTick();
		x4_3ds_scene_draw(frame);
		x4_3ds_gpu_prepare();
		stamp[P_TICK] = t1 - t0;
		stamp[P_DRAW] = svcGetSystemTick() - t1;

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

			/* The lower panel comes first. citro2d needs its own
			 * preparation on every frame because the game screen
			 * overwrites the shared state. */
			C2D_Prepare();
			C3D_RenderTargetClear(bottom, C3D_CLEAR_ALL, CLEAR_COLOR, 0);
			C2D_SceneBegin(bottom);
			x4_3ds_hud_draw();
			if (prof_show) prof_draw(prof_buf);
			C2D_Flush();

			/* The game screen re-binds its program, its buffers, its
			 * texture and its blend state before it draws. */
			C3D_RenderTargetClear(top, C3D_CLEAR_ALL, CLEAR_COLOR, 0);
			C3D_FrameDrawOn(top);
			u64 d0 = svcGetSystemTick();
			x4_3ds_gpu_draw(top);
			stamp[P_DRAW] += svcGetSystemTick() - d0;

		C3D_FrameEnd(0);
		(void)now;
		{
			u64 end = svcGetSystemTick();
			prof_commit(stamp, end - frame_start);
			frame_start = end;
		}
		++frame;
	}

	x4_3ds_platform_close();
	C2D_Fini();
	C3D_Fini();
	romfsExit();
	gfxExit();
	return 0;
}
