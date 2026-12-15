/* Audio backend for the Nintendo 3DS.
 *
 * The shared core produces one interleaved stereo stream at 18.9 kHz that
 * already carries the music. The 3DS DSP can only DMA from linear memory,
 * so the stream lives in a ring of linear buffers on channel zero and the
 * core software mixes the sound effects into the same stream.
 */
#ifndef X4_3DS_AUDIO_H
#define X4_3DS_AUDIO_H

/* Start the DSP service. Returns 0 when the audio is running and -1 when
 * the firmware has no DSP, in which case the frontend stays silent. */
int x4_3ds_audio_init(void);
/* Stop the DSP service and release every buffer. */
void x4_3ds_audio_exit(void);
/* True when the DSP is running. */
int x4_3ds_audio_available(void);
/* Result code of the last ndspInit call, 0 on success. */
int x4_3ds_audio_result(void);
/* Refill the music ring and advance the sound effect voices. */
void x4_3ds_audio_update(void);
/* Mute or unmute the master output. */
void x4_3ds_audio_mute(int muted);
/* True while the master output is muted. */
int x4_3ds_audio_muted(void);

#endif
