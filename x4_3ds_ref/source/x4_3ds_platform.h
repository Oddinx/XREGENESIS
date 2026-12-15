/* Platform services for the Nintendo 3DS frontend.
 *
 * The shared core talks to the platform through a small ABI that the DSi
 * build implements in native/dsi/n05_platform.c. The 3DS build provides the
 * same entry points here so the core needs no changes, and it owns the
 * filesystem roots that the game content, the music and the sound effects
 * are read from.
 */
#ifndef X4_3DS_PLATFORM_H
#define X4_3DS_PLATFORM_H

/* The game content lives on the SD card. libctru mounts it as sdmc:, so no
 * custom device driver is needed. The RomFS copy holds the assets that ship
 * inside the application and is used as the fallback. */
#define X4_3DS_CONTENT_ROOT  "sdmc:/mmx4"
#define X4_3DS_CONTENT_FALLBACK "romfs:/"
#define X4_3DS_MUSIC_ROOT    "sdmc:/mmx4/music"
#define X4_3DS_SFX_ROOT      "sdmc:/mmx4/sfx"
#define X4_3DS_SAVE_ROOT     "sdmc:/mmx4"

/* Prepare the filesystem roots and the audio services. Returns 0 when the
 * frontend can run and -1 when the audio service is unavailable. */
int x4_3ds_platform_init(void);
/* Release everything the platform owns. */
void x4_3ds_platform_close(void);

/* True when the game content root exists on the SD card. */
int x4_3ds_platform_has_content(void);

/* Request a music track. A negative selection stops the playback. */
void x4_3ds_music_request(int selection, unsigned gain);
/* Stop the music playback. */
void x4_3ds_music_stop(void);
/* True while a music track is loaded. */
int x4_3ds_music_playing(void);

#endif
