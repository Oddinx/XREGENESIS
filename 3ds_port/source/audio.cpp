#include <3ds.h>
#include <atomic>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include "audio.h"
#include "audio_manifest.h"
#include "boot_log.h"

namespace {

constexpr int BGM_CHANNEL = 0;
constexpr int FIRST_SFX_CHANNEL = 1;
constexpr int SFX_VOICES = 12;
constexpr int CHARGE_START_CHANNEL = FIRST_SFX_CHANNEL + SFX_VOICES;
constexpr int CHARGE_CHANNEL = CHARGE_START_CHANNEL + 2;
constexpr int LOOP_CHANNEL = CHARGE_CHANNEL + 2;
constexpr int LOOP_COUNT = 4;
constexpr int LAST_CHANNEL = LOOP_CHANNEL + LOOP_COUNT - 1;
static_assert(LAST_CHANNEL < 24, "NDSP provides 24 hardware channels");
constexpr float BGM_GAIN = 0.65f;
constexpr float PAUSED_BGM_GAIN = 0.23f;
constexpr size_t BGM_BUFFER_BYTES = 32 * 1024;
constexpr size_t BGM_REFILL_STACK_BYTES = 8 * 1024;
constexpr u32 BGM_SYSTEM_CPU_PERCENT = 20;
constexpr size_t BGM_READ_BYTES_PER_FRAME = 4 * 1024;
static_assert(BGM_BUFFER_BYTES % BGM_READ_BYTES_PER_FRAME == 0, "BGM refills use whole chunks");
static_assert(ATOMIC_INT_LOCK_FREE == 2, "BGM dispatch must not block audioUpdate");

struct Clip
{
	void* pcm;
	u32 samples;
	float gain;
};

bool audioEnabled;
bool s_paused;
Clip s_clips[SFX_COUNT];
ndspWaveBuf s_voices[SFX_VOICES][2];
u8 s_voiceBuf[SFX_VOICES];
SfxId s_voiceSfx[SFX_VOICES];
ndspWaveBuf s_chargeStartWave[2];
u8 s_chargeStartBuf;
ndspWaveBuf s_chargeLoop[2];
u8 s_chargeLoopBuf;
int s_nextVoice;
bool s_chargeStartActive;
bool s_chargeLoopActive;
ndspWaveBuf s_loopWaves[LOOP_COUNT][2];
u8 s_loopBuf[LOOP_COUNT];
bool s_loopActive[LOOP_COUNT];

int s_bgmFile = -1;
size_t s_bgmBytes;
size_t s_bgmLoopOffset;
bool s_bgmLoop = true;
size_t s_bgmRemaining;
void* s_bgmPcm[2];
ndspWaveBuf s_bgmBuffers[2];
int s_nextBgmBuffer;
size_t s_bgmWritten;
bool s_bgmPlaying;
int s_bgmTrack;
float s_bgmGain = 1.0f;

enum class BgmRefill : unsigned { Idle, Pending, Ready, Failed, Exit };
std::atomic<BgmRefill> s_bgmRefill{BgmRefill::Idle};
Thread s_bgmWorker;
LightEvent s_bgmWork;
LightEvent s_bgmDone;
u32 s_previousCpuLimit;
bool s_changedCpuLimit;

void setGain(int channel, float gain)
{
	float mix[12] = { gain, gain };
	ndspChnSetMix(channel, mix);
}

void applyBgmGain()
{
	setGain(BGM_CHANNEL, s_bgmPlaying ? s_bgmGain * (s_paused ? PAUSED_BGM_GAIN : BGM_GAIN) : 0.0f);
}

void configureChannel(int channel, float gain)
{
	ndspChnReset(channel);
	ndspChnSetInterp(channel, NDSP_INTERP_LINEAR);
	ndspChnSetRate(channel, AUDIO_SAMPLE_RATE);
	ndspChnSetFormat(channel, NDSP_FORMAT_MONO_PCM16);
	setGain(channel, gain);
}

int openPcm(const char* path, size_t& bytes)
{
	int file = open(path, O_RDONLY);
	if (file < 0)
		return -1;

	off_t length = lseek(file, 0, SEEK_END);
	if (length <= 0 || length % sizeof(s16) != 0 || lseek(file, 0, SEEK_SET) < 0)
	{
		close(file);
		return -1;
	}
	bytes = (size_t)length;
	return file;
}

// Use the RomFS file descriptor directly so streaming needs no stdio buffer.
bool readPcm(int file, void* pcm, size_t bytes)
{
	char* cursor = static_cast<char*>(pcm);
	while (bytes > 0)
	{
		ssize_t count = read(file, cursor, bytes);
		if (count < 0 && errno == EINTR)
			continue;
		if (count <= 0)
			return false;
		cursor += count;
		bytes -= (size_t)count;
	}
	return true;
}

void loadSfx(const AudioSfxAsset& asset)
{
	size_t bytes;
	int file = openPcm(asset.path, bytes);
	if (file < 0)
		return;

	void* pcm = linearAlloc(bytes);
	bool loaded = pcm && readPcm(file, pcm, bytes) &&
	              R_SUCCEEDED(DSP_FlushDataCache(pcm, bytes));
	close(file);
	if (loaded)
		s_clips[asset.id] = { pcm, (u32)(bytes / sizeof(s16)), asset.gain };
	else if (pcm)
		linearFree(pcm);
}

void releaseBgm()
{
	if (s_bgmFile >= 0)
		close(s_bgmFile);
	s_bgmFile = -1;
	for (void*& pcm : s_bgmPcm)
	{
		if (pcm)
			linearFree(pcm);
		pcm = nullptr;
	}
}

bool readBgmPcm(char* cursor, size_t left)
{
	while (left > 0)
	{
		if (s_bgmRemaining == 0)
		{
			if (!s_bgmLoop)
			{
				memset(cursor, 0, left);
				return true;
			}
			if (lseek(s_bgmFile, (off_t)s_bgmLoopOffset, SEEK_SET) < 0)
				return false;
			s_bgmRemaining = s_bgmBytes - s_bgmLoopOffset;
		}

		size_t chunk = left < s_bgmRemaining ? left : s_bgmRemaining;
		if (!readPcm(s_bgmFile, cursor, chunk))
			return false;
		cursor += chunk;
		left -= chunk;
		s_bgmRemaining -= chunk;
	}
	return true;
}

bool flushBgmBuffer(int index)
{
	return R_SUCCEEDED(DSP_FlushDataCache(s_bgmPcm[index], BGM_BUFFER_BYTES));
}

void bgmRefillWorker(void*)
{
	for (;;)
	{
		LightEvent_Wait(&s_bgmWork);
		const BgmRefill state = s_bgmRefill.load(std::memory_order_acquire);
		if (state == BgmRefill::Exit)
			return;
		if (state != BgmRefill::Pending)
			continue;

		// The game owns NDSP queues. This thread only fills the free PCM
		// buffer and publishes it after flushing the cache.
		const int slot = s_nextBgmBuffer;
		const bool ready = readBgmPcm(static_cast<char*>(s_bgmPcm[slot]), BGM_BUFFER_BYTES) &&
		                   flushBgmBuffer(slot);
		s_bgmRefill.store(ready ? BgmRefill::Ready : BgmRefill::Failed, std::memory_order_release);
		LightEvent_Signal(&s_bgmDone);
	}
}

void restoreBgmCpuLimit()
{
	if (s_changedCpuLimit)
	{
		APT_SetAppCpuTimeLimit(s_previousCpuLimit);
		s_changedCpuLimit = false;
	}
}

void startBgmRefillWorker()
{
	LightEvent_Init(&s_bgmWork, RESET_ONESHOT);
	LightEvent_Init(&s_bgmDone, RESET_ONESHOT);
	s_bgmRefill.store(BgmRefill::Idle, std::memory_order_relaxed);

	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	if (priority < 0x3F)
		++priority;
	if (R_SUCCEEDED(APT_GetAppCpuTimeLimit(&s_previousCpuLimit)))
	{
		if (s_previousCpuLimit < BGM_SYSTEM_CPU_PERCENT)
			s_changedCpuLimit = R_SUCCEEDED(APT_SetAppCpuTimeLimit(BGM_SYSTEM_CPU_PERCENT));
		if (s_previousCpuLimit || s_changedCpuLimit)
			s_bgmWorker = threadCreate(bgmRefillWorker, nullptr, BGM_REFILL_STACK_BYTES, priority, 1, false);
	}
	if (!s_bgmWorker)
	{
		restoreBgmCpuLimit();
		s_bgmWorker = threadCreate(bgmRefillWorker, nullptr, BGM_REFILL_STACK_BYTES, priority, 0, false);
	}
}

void drainBgmRefill()
{
	// Wait only at a track change or shutdown, before resetting the slot,
	// closing the file or touching the PCM from the game thread.
	while (s_bgmRefill.load(std::memory_order_acquire) == BgmRefill::Pending)
		LightEvent_Wait(&s_bgmDone);
	s_bgmRefill.store(BgmRefill::Idle, std::memory_order_relaxed);
}

void stopBgmRefillWorker()
{
	if (!s_bgmWorker)
		return;
	drainBgmRefill();
	s_bgmRefill.store(BgmRefill::Exit, std::memory_order_release);
	LightEvent_Signal(&s_bgmWork);
	threadJoin(s_bgmWorker, U64_MAX);
	threadFree(s_bgmWorker);
	s_bgmWorker = nullptr;
	restoreBgmCpuLimit();
}

bool waveBusy(const ndspWaveBuf& wave)
{
	// NDSP updates the status on its audio thread.
	const volatile u8& status = wave.status;
	u8 current = status;
	return current == NDSP_WBUF_QUEUED || current == NDSP_WBUF_PLAYING;
}

void finishBgmRefill(bool ready)
{
	if (ready)
	{
		ndspChnWaveBufAdd(BGM_CHANNEL, &s_bgmBuffers[s_nextBgmBuffer]);
		s_nextBgmBuffer ^= 1;
	}
	else
	{
		ndspChnWaveBufClear(BGM_CHANNEL);
		s_bgmPlaying = false;
	}
}

void updateBgm()
{
	if (!s_bgmPlaying)
		return;

	if (s_bgmWorker)
	{
		const BgmRefill state = s_bgmRefill.load(std::memory_order_acquire);
		if (state == BgmRefill::Pending)
			return;
		if (state == BgmRefill::Ready || state == BgmRefill::Failed)
		{
			finishBgmRefill(state == BgmRefill::Ready);
			s_bgmRefill.store(BgmRefill::Idle, std::memory_order_relaxed);
		}
		if (s_bgmPlaying && !waveBusy(s_bgmBuffers[s_nextBgmBuffer]))
		{
			s_bgmRefill.store(BgmRefill::Pending, std::memory_order_release);
			LightEvent_Signal(&s_bgmWork);
		}
		return;
	}

	// Keep music available if neither core could start the refill thread.
	if (waveBusy(s_bgmBuffers[s_nextBgmBuffer]))
		return;
	char* dst = static_cast<char*>(s_bgmPcm[s_nextBgmBuffer]) + s_bgmWritten;
	if (!readBgmPcm(dst, BGM_READ_BYTES_PER_FRAME))
	{
		finishBgmRefill(false);
		return;
	}
	s_bgmWritten += BGM_READ_BYTES_PER_FRAME;
	if (s_bgmWritten == BGM_BUFFER_BYTES)
	{
		s_bgmWritten = 0;
		finishBgmRefill(flushBgmBuffer(s_nextBgmBuffer));
	}
}

void queueClip(int channel, ndspWaveBuf& wave, const Clip& clip, bool looping)
{
	wave = {};
	wave.data_vaddr = clip.pcm;
	wave.nsamples = clip.samples;
	wave.looping = looping;
	setGain(channel, clip.gain);
	ndspChnWaveBufAdd(channel, &wave);
}

void stopChargeStart()
{
	if (s_chargeStartActive)
	{
		const int ch = CHARGE_START_CHANNEL + s_chargeStartBuf;
		setGain(ch, 0.0f);
		ndspChnWaveBufClear(ch);
		s_chargeStartActive = false;
	}
}

} // namespace

void audioInit()
{
	if (audioEnabled)
		return;
	bootLog("ndspInit: begin");
	const Result dspResult = ndspInit();
	bootLog("ndspInit: Result=0x%08lX", static_cast<unsigned long>(static_cast<u32>(dspResult)));
	if (R_FAILED(dspResult))
		return;
	audioEnabled = true;
	ndspSetOutputMode(NDSP_OUTPUT_STEREO);

	configureChannel(BGM_CHANNEL, BGM_GAIN);
	for (int channel = FIRST_SFX_CHANNEL; channel <= LAST_CHANNEL; ++channel)
		configureChannel(channel, 1.0f);

	bootLog("audioInit: SFX preload begin, linear_free=%lu", static_cast<unsigned long>(linearSpaceFree()));
	for (const AudioSfxAsset& asset : AUDIO_SFX_ASSETS)
		loadSfx(asset);
	bootLog("audioInit: SFX preload returned, linear_free=%lu", static_cast<unsigned long>(linearSpaceFree()));

	for (int i = 0; i < 2; ++i)
	{
		s_bgmPcm[i] = linearAlloc(BGM_BUFFER_BYTES);
		if (!s_bgmPcm[i])
		{
			bootLog("audioInit: BGM buffer %d allocation failed, linear_free=%lu",
			        i, static_cast<unsigned long>(linearSpaceFree()));
			releaseBgm();
			return;
		}
		s_bgmBuffers[i] = {};
		s_bgmBuffers[i].data_vaddr = s_bgmPcm[i];
		s_bgmBuffers[i].nsamples = BGM_BUFFER_BYTES / sizeof(s16);
	}
	bootLog("audioInit: initial BGM open begin");
	s_bgmFile = openPcm(INTRO_BGM_PATH, s_bgmBytes);
	bootLog("audioInit: initial BGM open ok=%d, refill worker begin", s_bgmFile >= 0);
	startBgmRefillWorker();
	bootLog("audioInit: refill worker ok=%d", s_bgmWorker != nullptr);
}

bool audioIsEnabled()
{
	return audioEnabled;
}

void audioPlayBgm()
{
	if (!audioEnabled || !s_bgmPcm[0] || s_bgmFile < 0 || s_bgmPlaying)
		return;

	if (lseek(s_bgmFile, 0, SEEK_SET) < 0)
		return;
	s_bgmRemaining = s_bgmBytes;
	// Prime both buffers before starting channel 0. Refills append the next
	// samples in playback order, even when EOF lands inside a buffer.
	for (int i = 0; i < 2; ++i)
	{
		s_bgmBuffers[i] = {};
		s_bgmBuffers[i].data_vaddr = s_bgmPcm[i];
		s_bgmBuffers[i].nsamples = BGM_BUFFER_BYTES / sizeof(s16);
		if (!readBgmPcm(static_cast<char*>(s_bgmPcm[i]), BGM_BUFFER_BYTES) ||
		    !flushBgmBuffer(i))
			return;
	}
	ndspChnWaveBufAdd(BGM_CHANNEL, &s_bgmBuffers[0]);
	ndspChnWaveBufAdd(BGM_CHANNEL, &s_bgmBuffers[1]);
	s_nextBgmBuffer = 0;
	s_bgmWritten = 0;
	s_bgmPlaying = true;
	applyBgmGain();
}

void audioSetBgm(int track)
{
	if (!audioEnabled || track == s_bgmTrack)
		return;
	s_bgmTrack = track;
	s_bgmGain = 1.0f;
	setGain(BGM_CHANNEL, 0.0f);
	ndspChnWaveBufClear(BGM_CHANNEL);
	// Reset channel 0 (without pausing it) so the DSP immediately purges any
	// buffered/resampled samples from the previous track instead of holding
	// them frozen until the next track starts.
	configureChannel(BGM_CHANNEL, 0.0f);
	s_bgmPlaying = false;
	drainBgmRefill();
	s_nextBgmBuffer = 0;
	s_bgmWritten = 0;
	if (s_bgmFile >= 0)
		close(s_bgmFile);
	s_bgmFile = -1;
	if (track < 0)
		return;
	s_bgmFile = openPcm(track == CAPSULE_BGM_TRACK ? CAPSULE_BGM_PATH
	                 : track == CAPCOM_BGM_TRACK ? CAPCOM_BGM_PATH
	                 : track == ACHIEVEMENTS_BGM_TRACK ? ACHIEVEMENTS_BGM_PATH
	                 : track == BOSS_TITLE_BGM_TRACK ? BOSS_TITLE_BGM_PATH
	                 : track == INTRO_DIALOG_BGM_TRACK ? INTRO_DIALOG_BGM_PATH
	                 : track == SIGMA_WOLF_BGM_TRACK ? SIGMA_WOLF_BGM_PATH
	                 : track == CREDITS_BGM_TRACK ? CREDITS_BGM_PATH
	                 : track == SIGMA_BATTLE_BGM_TRACK ? SIGMA_BATTLE_BGM_PATH
	                 : track == SIGMA4_BGM_TRACK ? SIGMA4_BGM_PATH
	                 : track == SIGMA3_BGM_TRACK ? SIGMA3_BGM_PATH
	                 : track == FORTRESS_BOSS2_BGM_TRACK ? FORTRESS_BOSS2_BGM_PATH
	                 : track == SIGMA2_BGM_TRACK ? SIGMA2_BGM_PATH
	                 : track == FORTRESS_BOSS1_BGM_TRACK ? FORTRESS_BOSS1_BGM_PATH
	                 : track == SIGMA1_BGM_TRACK ? SIGMA1_BGM_PATH
	                 : track == SPACE_BGM_TRACK ? SPACE_BGM_PATH
	                 : track == WATER_BGM_TRACK ? WATER_BGM_PATH
	                 : track == AIR_BGM_TRACK ? AIR_BGM_PATH
	                 : track == TRAIN_BGM_TRACK ? TRAIN_BGM_PATH
	                 : track == DESERT_BGM_TRACK ? DESERT_BGM_PATH
	                 : track == 12 ? SNOW_BGM_PATH : track == 11 ? SWAMP_BGM_PATH : track == 10 ? WEAPON_OBTAIN_BGM_PATH : track == 9 ? PRE_BOSS_BGM_PATH : track == 8 ? BOSS_DEFEATED_BGM_PATH : track == 7 ? FIRE_BOSS_BGM_PATH : track == 6 ? FIRE_BGM_PATH : track == 5 ? STAGE_SELECT_BGM_PATH : track == 4 ? TITLE_BGM_PATH : track == 3 ? DIALOG_BGM_PATH : track == 2 ? INTRO_BOSS_BGM_PATH : track == 1 ? BOSS_BGM_PATH : INTRO_BGM_PATH, s_bgmBytes);
	s_bgmLoop = track != 8 && track != CAPCOM_BGM_TRACK && track != INTRO_DIALOG_BGM_TRACK &&
	            track != BOSS_TITLE_BGM_TRACK;
	s_bgmLoopOffset = (track == CREDITS_BGM_TRACK && CREDITS_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? CREDITS_BGM_LOOP_OFFSET_BYTES
	                : (track == ACHIEVEMENTS_BGM_TRACK && ACHIEVEMENTS_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? ACHIEVEMENTS_BGM_LOOP_OFFSET_BYTES
	                : (track == 6 && FIRE_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? FIRE_BGM_LOOP_OFFSET_BYTES
	                : (track == 7 && FIRE_BOSS_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? FIRE_BOSS_BGM_LOOP_OFFSET_BYTES
	                : (track == 11 && SWAMP_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? SWAMP_BGM_LOOP_OFFSET_BYTES
	                : (track == 12 && SNOW_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? SNOW_BGM_LOOP_OFFSET_BYTES
	                : (track == DESERT_BGM_TRACK && DESERT_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? DESERT_BGM_LOOP_OFFSET_BYTES
	                : (track == TRAIN_BGM_TRACK && TRAIN_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? TRAIN_BGM_LOOP_OFFSET_BYTES
	                : (track == SIGMA1_BGM_TRACK && SIGMA1_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? SIGMA1_BGM_LOOP_OFFSET_BYTES
	                : (track == FORTRESS_BOSS1_BGM_TRACK && FORTRESS_BOSS1_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? FORTRESS_BOSS1_BGM_LOOP_OFFSET_BYTES
	                : (track == SIGMA2_BGM_TRACK && SIGMA2_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? SIGMA2_BGM_LOOP_OFFSET_BYTES
	                : (track == FORTRESS_BOSS2_BGM_TRACK && FORTRESS_BOSS2_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? FORTRESS_BOSS2_BGM_LOOP_OFFSET_BYTES
	                : (track == SIGMA3_BGM_TRACK && SIGMA3_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? SIGMA3_BGM_LOOP_OFFSET_BYTES
	                : (track == SIGMA4_BGM_TRACK && SIGMA4_BGM_LOOP_OFFSET_BYTES < s_bgmBytes) ? SIGMA4_BGM_LOOP_OFFSET_BYTES : 0;
	if (s_bgmFile >= 0)
		audioPlayBgm();
}

int audioBgmTrack()
{
	return s_bgmTrack;
}

void audioSetBgmGain(float gain)
{
	if (!audioEnabled)
		return;
	s_bgmGain = gain;
	applyBgmGain();
}

void audioSetPaused(bool paused)
{
	if (!audioEnabled)
		return;

	s_paused = paused;
	applyBgmGain();
	if (paused)
		audioStopLoops();
	for (int channel = FIRST_SFX_CHANNEL; channel <= LAST_CHANNEL; ++channel)
		ndspChnSetPaused(channel, paused);
}

void audioUpdate()
{
	updateBgm();
}

static void playSfxAtVolume(SfxId id, float volumeScale, bool restart)
{
	if (!audioEnabled || (unsigned)id >= SFX_COUNT || !s_clips[id].pcm)
		return;
	if (!restart && volumeScale <= 0.0f)
		return;
	if (volumeScale > 1.0f)
		volumeScale = 1.0f;

	if (id == SFX_CHARGE_START || id == SFX_CHARGE_LOOP ||
	    (id >= SFX_ROTOR_LOOP && id < SFX_ROTOR_LOOP + LOOP_COUNT))
		return;

	int voice = -1;
	int freeVoice = s_nextVoice;
	bool foundFree = false;
	for (int i = 0; i < SFX_VOICES; ++i)
	{
		int candidate = (s_nextVoice + i) % SFX_VOICES;
		const bool busy = waveBusy(s_voices[candidate][s_voiceBuf[candidate]]);
		if (restart && busy && s_voiceSfx[candidate] == id)
		{
			voice = candidate;
			break;
		}
		if (!busy && !foundFree)
		{
			freeVoice = candidate;
			foundFree = true;
			if (!restart)
				break;
		}
	}

	if (volumeScale <= 0.0f)
	{
		if (voice >= 0)
			ndspChnWaveBufClear(FIRST_SFX_CHANNEL + voice);
		return;
	}
	if (voice < 0)
	{
		voice = freeVoice;
		s_nextVoice = (voice + 1) % SFX_VOICES;
	}
	int channel = FIRST_SFX_CHANNEL + voice;
	if (waveBusy(s_voices[voice][s_voiceBuf[voice]]))
		ndspChnWaveBufClear(channel);
	s_voiceBuf[voice] ^= 1;
	s_voiceSfx[voice] = id;
	Clip scaled = s_clips[id];
	scaled.gain *= volumeScale;
	queueClip(channel, s_voices[voice][s_voiceBuf[voice]], scaled, false);
}

void audioPlaySfxAtVolume(SfxId id, float volumeScale)
{
	playSfxAtVolume(id, volumeScale, false);
}

void audioRestartExplosionSfx(SfxId id, float volumeScale)
{
	playSfxAtVolume(id, volumeScale, true);
}

void audioPlaySfx(SfxId id)
{
	audioPlaySfxAtVolume(id, 1.0f);
}
void audioPlayChargeStart(bool fast)
{
	if (!audioEnabled)
		return;
	// X's Fire upgrade uses the same chargingShotFast.wav as Zero.
	const Clip& clip = s_clips[fast ? SFX_ZERO_CHARGE_START : SFX_CHARGE_START];
	stopChargeStart();
	if (!clip.pcm)
		return;
	s_chargeStartBuf ^= 1;
	queueClip(CHARGE_START_CHANNEL + s_chargeStartBuf,
	          s_chargeStartWave[s_chargeStartBuf], clip, false);
	s_chargeStartActive = true;
}

void audioSetChargeLoop(bool active, bool restart)
{
	if (!audioEnabled)
		return;

	stopChargeStart();
	if (s_chargeLoopActive && (!active || restart))
	{
		const int ch = CHARGE_CHANNEL + s_chargeLoopBuf;
		setGain(ch, 0.0f);
		ndspChnWaveBufClear(ch);
		s_chargeLoopActive = false;
	}
	if (active && !s_chargeLoopActive)
	{
		const Clip& clip = s_clips[SFX_CHARGE_LOOP];
		if (!clip.pcm)
			return;
		s_chargeLoopBuf ^= 1;
		queueClip(CHARGE_CHANNEL + s_chargeLoopBuf,
		          s_chargeLoop[s_chargeLoopBuf], clip, true);
		s_chargeLoopActive = true;
	}
}

void audioSetLoop(SfxId id, bool active)
{
	const int slot = id - SFX_ROTOR_LOOP;
	if (!audioEnabled || slot < 0 || slot >= LOOP_COUNT || active == s_loopActive[slot])
		return;
	const int channel = LOOP_CHANNEL + slot;
	if (active)
	{
		const Clip& clip = s_clips[id];
		if (!clip.pcm)
			return;
		ndspChnWaveBufClear(channel);
		s_loopBuf[slot] ^= 1;
		queueClip(channel, s_loopWaves[slot][s_loopBuf[slot]], clip, true);
	}
	else
		ndspChnWaveBufClear(channel);
	s_loopActive[slot] = active;
}

void audioSetLoopVolume(SfxId id, float volume)
{
	const int slot = id - SFX_ROTOR_LOOP;
	if (!audioEnabled || slot < 0 || slot >= LOOP_COUNT)
		return;
	setGain(LOOP_CHANNEL + slot, s_clips[id].gain * (volume < 0.0f ? 0.0f : (volume > 1.0f ? 1.0f : volume)));
}

void audioStopLoops()
{
	for (int slot = 0; slot < LOOP_COUNT; ++slot)
		audioSetLoop((SfxId)(SFX_ROTOR_LOOP + slot), false);
}

void audioExit()
{
	if (!audioEnabled)
		return;

	audioEnabled = false;
	s_bgmPlaying = false;
	for (int channel = BGM_CHANNEL; channel <= LAST_CHANNEL; ++channel)
		ndspChnWaveBufClear(channel);
	stopBgmRefillWorker();
	ndspExit();
	releaseBgm();
	for (Clip& clip : s_clips)
	{
		if (clip.pcm)
			linearFree(clip.pcm);
		clip = {};
	}
	s_chargeStartActive = false;
	s_chargeLoopActive = false;
	for (bool& active : s_loopActive)
		active = false;
}
