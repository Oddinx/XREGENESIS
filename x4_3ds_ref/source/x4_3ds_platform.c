/* Platform services for the Nintendo 3DS frontend.
 *
 * This file implements the platform ABI that the shared core expects:
 * x4_n05_platform.h drives the music requests and reports the platform
 * status, and x4_arm7_audio.h exposes the mute switch. The DSi build
 * implements the same entry points on top of the DS sound hardware, so the
 * core stays free of platform details.
 */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "x4_3ds_platform.h"
#include "x4_3ds_audio.h"
#include "x4_n05_platform.h"
#include "x4_arm7_audio.h"
#include "x4_audio.h"

/* The music request is delivered through the platform ABI: the core polls it
 * once per frame and opens or closes the stream. */
static int music_selection = -1;
static unsigned music_volume = 128;
static int music_pending;
static int music_active;
static unsigned missing_sfx;
static int platform_error;

static int directory_exists(const char* path)
{
	struct stat info;
	if (!path || !path[0]) return 0;
	if (stat(path, &info) != 0) return 0;
	return (info.st_mode & S_IFMT) == S_IFDIR;
}

int x4_3ds_platform_has_content(void)
{
	return directory_exists(X4_3DS_CONTENT_ROOT);
}

int x4_3ds_platform_init(void)
{
	platform_error = 0;
	missing_sfx = 0;
	music_selection = -1;
	music_volume = 128;
	music_pending = 0;
	music_active = 0;

	/* The core keeps the music and the sound effects in separate roots. */
	x4_audio_init(X4_3DS_MUSIC_ROOT, X4_3DS_SFX_ROOT);

	/* The sound service is optional: a unit without a usable DSP stays
	 * silent instead of refusing to start. */
	if (x4_3ds_audio_init() != 0) platform_error = -1;

	/* The platform ABI mirrors the DSi build: the root is stored so the
	 * flow glue can open the game content later on. */
	x4_n05_platform_init(x4_3ds_platform_has_content() ? X4_3DS_CONTENT_ROOT
	                                                    : X4_3DS_CONTENT_FALLBACK);
	return platform_error;
}

void x4_3ds_platform_close(void)
{
	x4_3ds_audio_exit();
	x4_audio_close();
	x4_n05_platform_close();
	music_pending = 0;
	music_active = 0;
}

void x4_3ds_music_request(int selection, unsigned gain)
{
	if (gain > 128) gain = 128;
	music_selection = selection;
	music_volume = gain;
	music_pending = 1;
}

void x4_3ds_music_stop(void)
{
	x4_3ds_music_request(-1, 0);
}

int x4_3ds_music_playing(void)
{
	return music_active;
}

/* ------------------------------------------------------------------ */
/* Platform ABI expected by the shared core.                           */
/* ------------------------------------------------------------------ */

/* These entry points are weak so the DSi implementation in
 * native/dsi/n05_platform.c can be linked in during the later phase
 * without producing duplicate symbol errors. A strong definition
 * always wins over a weak one. */
__attribute__((weak)) void x4_n05_platform_init(const char* content_root)
{
	(void)content_root;
	platform_error = 0;
	missing_sfx = 0;
}

__attribute__((weak)) void x4_n05_platform_close(void)
{
	music_pending = 0;
	music_active = 0;
}

__attribute__((weak)) int x4_n05_platform_error(void)
{
	return platform_error;
}

__attribute__((weak)) unsigned x4_n05_missing_sfx(void)
{
	return missing_sfx;
}

__attribute__((weak)) int x4_n05_music_request(int* selection, unsigned* volume)
{
	if (!music_pending) return 0;
	if (selection) *selection = music_selection;
	if (volume) *volume = music_volume;
	music_pending = 0;
	return 1;
}

__attribute__((weak)) unsigned x4_n05_music_gain(void)
{
	return music_volume;
}

__attribute__((weak)) void x4_n05_music_status(int playing)
{
	music_active = playing ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Audio ABI expected by the shared core.                              */
/* ------------------------------------------------------------------ */

/* The mute switch is weak for the same reason as the platform ABI above. */
__attribute__((weak)) void x4_arm7_audio_init(void)
{
	x4_3ds_audio_init();
}

__attribute__((weak)) void x4_arm7_audio_mute(int muted)
{
	x4_3ds_audio_mute(muted);
}
