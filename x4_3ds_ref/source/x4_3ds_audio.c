/* Audio backend for the Nintendo 3DS.
 *
 * The shared core produces one interleaved stereo stream at 18.9 kHz that
 * already carries the music, and it can also drive a sound effect backend
 * that plays cached PCM on dedicated hardware voices.
 *
 * The 3DS DSP can only DMA from linear memory: osConvertVirtToPhys returns
 * zero for the application heap, so the cached PCM that the core allocates
 * with malloc cannot be handed to the DSP. The core already knows how to
 * mix the sound effects into the music stream, so the sound effect backend
 * stays unbound and every effect is software mixed into the same stream.
 * That keeps a single copy of the audio in linear memory and removes the
 * DMA trap without touching the shared core.
 */
#include <3ds.h>
#include <stdlib.h>
#include <string.h>

#include "x4_3ds_audio.h"
#include "x4_audio.h"
#include "x4_sfx.h"

/* The core streams at the rate the original PlayStation mixer used. */
#define X4_3DS_SAMPLE_RATE  18900.0f
#define MUSIC_CHANNEL       0
#define MUSIC_BUFFERS       4
/* One buffer covers about 27 milliseconds. Four of them keep the stream
 * filled without adding a noticeable delay to the sound effects, which are
 * software mixed into the same buffer. */
#define MUSIC_FRAMES        512

typedef struct
{
	ndspWaveBuf buffer;
	int16_t* samples;
	unsigned frames;
} MusicBuffer;

static MusicBuffer music[MUSIC_BUFFERS];
static int dsp_ready;
static int muted;
static unsigned music_cursor;
static int init_result;


static void mix_setup(void)
{
	ndspChnReset(MUSIC_CHANNEL);
	float mix[12];
	memset(mix, 0, sizeof mix);
	mix[0] = 1.0f;
	mix[1] = 1.0f;
	ndspChnSetMix(MUSIC_CHANNEL, mix);
	ndspChnSetInterp(MUSIC_CHANNEL, NDSP_INTERP_LINEAR);
	ndspChnSetRate(MUSIC_CHANNEL, X4_3DS_SAMPLE_RATE);
	ndspChnSetFormat(MUSIC_CHANNEL, NDSP_FORMAT_STEREO_PCM16);
}

int x4_3ds_audio_init(void)
{
	if (dsp_ready) return 0;
	Result rc = ndspInit();
	if (R_FAILED(rc) && R_DESCRIPTION(rc) == RD_NOT_FOUND)
	{
		/* libctru loads the DSP firmware from sdmc:/3ds/dspfirm.cdc or from
		 * the hb:ndsp service and fails with NOT_FOUND when neither exists.
		 * The high level emulated DSP ignores the firmware contents, so a
		 * zero filled stand-in lets it start. Real hardware rejects it and
		 * ndspInit fails cleanly, so a dumped dspfirm.cdc is still needed
		 * there. */
		static const u8 stub[0x2000];
		ndspUseComponent(stub, sizeof stub, 0xff, 0xff);
		rc = ndspInit();
	}
	init_result = (int)rc;
	if (R_FAILED(rc)) return -1;

	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	ndspSetClippingMode(NDSP_CLIP_NORMAL);

	unsigned allocated = 0;
	for (; allocated < MUSIC_BUFFERS; ++allocated)
	{
		music[allocated].samples = (int16_t*)linearAlloc(MUSIC_FRAMES * 2 * sizeof(int16_t));
		if (!music[allocated].samples) break;
		memset(&music[allocated].buffer, 0, sizeof music[allocated].buffer);
		music[allocated].frames = MUSIC_FRAMES;
		music[allocated].buffer.data_pcm16 = music[allocated].samples;
		/* The stereo PCM16 format counts stereo frames, not halfwords. */
		music[allocated].buffer.nsamples = MUSIC_FRAMES;
	}
	if (allocated < MUSIC_BUFFERS)
	{
		for (unsigned j = 0; j < allocated; ++j)
		{
			linearFree(music[j].samples);
			music[j].samples = NULL;
		}
		ndspExit();
		return -1;
	}

	mix_setup();
	ndspSetMasterVol(1.0f);

	/* The sound effect backend stays unbound on purpose: the core mixes the
	 * effects into the stereo stream itself, so the DSP never has to read
	 * the cached PCM that lives in the application heap. */
	x4_sfx_set_backend(NULL);
	/* Decoded effects stay resident and are mixed from RAM, so a hit sound
	 * never opens a file on the main thread after its first play. */
	x4_sfx_set_cache_limit(4u * 1024u * 1024u);
	x4_sfx_set_software_cache(1);

	dsp_ready = 1;
	muted = 0;
	music_cursor = 0;
	return 0;
}

void x4_3ds_audio_exit(void)
{
	if (!dsp_ready) return;
	x4_sfx_set_backend(NULL);
	for (unsigned i = 0; i < MUSIC_BUFFERS; ++i)
	{
		linearFree(music[i].samples);
		music[i].samples = NULL;
	}
	ndspExit();
	dsp_ready = 0;
}

int x4_3ds_audio_available(void) { return dsp_ready; }
int x4_3ds_audio_result(void) { return init_result; }

void x4_3ds_audio_mute(int value)
{
	muted = value ? 1 : 0;
	if (dsp_ready) ndspSetMasterVol(muted ? 0.0f : 1.0f);
}

int x4_3ds_audio_muted(void) { return muted; }

/* Refill the ring. The core mixes the music and the streamed effects into
 * the same buffer, exactly like the DSi frontend does. For the stereo PCM16
 * format the wave buffer counts stereo frames, so one frame occupies four
 * bytes: a left and a right sample. */
static void music_fill(MusicBuffer* buffer)
{
	if (muted) x4_audio_read_muted_stereo(buffer->samples, buffer->frames);
	else x4_audio_read_stereo(buffer->samples, buffer->frames);
	DSP_FlushDataCache(buffer->samples, buffer->frames * 2 * sizeof(int16_t));
}

void x4_3ds_audio_update(void)
{
	if (!dsp_ready) return;

	/* Keep the queue fed. A buffer is reused once the DSP reports it
	 * as finished, which is the same handshake the libctru streaming
	 * example uses. */
	unsigned filled = 0;
	for (unsigned i = 0; i < MUSIC_BUFFERS && filled < 2; ++i)
	{
		MusicBuffer* buffer = &music[music_cursor];
		if (buffer->buffer.status != NDSP_WBUF_DONE &&
		    buffer->buffer.status != NDSP_WBUF_FREE)
		{
			music_cursor = (music_cursor + 1) % MUSIC_BUFFERS;
			continue;
		}
		music_fill(buffer);
		ndspChnWaveBufAdd(MUSIC_CHANNEL, &buffer->buffer);
		music_cursor = (music_cursor + 1) % MUSIC_BUFFERS;
		++filled;
	}
}
