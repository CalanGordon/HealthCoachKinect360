#include "sound.h"

#include <pthread.h>

#include "app_log.h"
#include "clock.h"
#include "threads.h"
#include "xsdk/audio.h"
#include "xsdk/thread.h"

enum {
	FEED_WAIT_MS = 100,
	// Time for the last frames to fade out and be played.
	FADE_MS = 140,
};
_Static_assert((int)XSDK_AUDIO_FRAME_SAMPLES == (int)SYNTH_BLOCK && (int)XSDK_AUDIO_RATE_HZ == (int)SYNTH_RATE,
	"the synthesiser makes what the driver takes");

static Synth synth;
static pthread_t feeder;
static bool running;

// What the drawing thread asks for, until the feeder takes it.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t wanted_sounds;
static Music wanted_music;
static bool wanted_rest;
static bool wanted_listen;
static uint32_t music_level = 2;
static uint32_t sound_level = 2;
static bool hush;
static volatile uint32_t fill_us;
static volatile uint32_t slowest_us;

static void take_wishes(void)
{
	pthread_mutex_lock(&lock);
	const uint32_t sounds = wanted_sounds;
	wanted_sounds = 0;
	synth_music(&synth, wanted_music, wanted_rest);
	synth_listen(&synth, wanted_listen);
	synth_levels(&synth, music_level, sound_level);
	const bool quiet = hush;
	pthread_mutex_unlock(&lock);
	for (uint32_t i = SOUND_NONE + 1; i < SOUNDS; i++) {
		if (sounds & 1u << i)
			synth_play(&synth, (Sound)i);
	}
	if (quiet)
		synth_hush(&synth);
}

static void *feed(void *context)
{
	(void)context;
	threads_move(THREAD_SOUND, "the sound's");
	static float left[SYNTH_BLOCK];
	static float right[SYNTH_BLOCK];
	for (;;) {
		float *frame;
		const NTSTATUS status = xsdk_audio_next_frame(FEED_WAIT_MS, &frame);
		if (status == STATUS_IO_TIMEOUT)
			continue;
		if (status != STATUS_SUCCESS)
			return NULL;
		const uint32_t before = clock_us();
		take_wishes();
		synth_fill(&synth, left, right, SYNTH_BLOCK);
		volatile float *const out = frame;
		for (uint32_t i = 0; i < SYNTH_BLOCK; i++) {
			out[XSDK_AUDIO_FRONT_LEFT * XSDK_AUDIO_FRAME_SAMPLES + i] = left[i];
			out[XSDK_AUDIO_FRONT_RIGHT * XSDK_AUDIO_FRAME_SAMPLES + i] = right[i];
		}
		for (uint32_t i = XSDK_AUDIO_CENTER * XSDK_AUDIO_FRAME_SAMPLES; i < XSDK_AUDIO_FRAME_FLOATS; i++)
			out[i] = 0.0f;
		xsdk_audio_queue_frame();
		const uint32_t took = clock_us() - before;
		fill_us = (fill_us * 15 + took) / 16;
		if (took > slowest_us)
			slowest_us = took;
	}
}

void sound_start(void)
{
	synth_start(&synth);
	const NTSTATUS status = xsdk_audio_open(0);
	app_check("sound: the kernel's audio driver opens", NT_SUCCESS(status));
	if (!NT_SUCCESS(status)) {
		app_log("sound: xsdk_audio_open failed: 0x%08X", (unsigned)status);
		return;
	}
	running = pthread_create(&feeder, NULL, feed, NULL) == 0;
	if (!running) {
		app_log("sound: pthread_create failed");
		(void)xsdk_audio_close();
	}
}

void sound_play(uint32_t sounds)
{
	if (sounds == 0)
		return;
	pthread_mutex_lock(&lock);
	wanted_sounds |= sounds;
	pthread_mutex_unlock(&lock);
}

void sound_music(Music music, bool resting)
{
	pthread_mutex_lock(&lock);
	wanted_music = music;
	wanted_rest = resting;
	pthread_mutex_unlock(&lock);
}

void sound_listen(bool on)
{
	pthread_mutex_lock(&lock);
	wanted_listen = on;
	pthread_mutex_unlock(&lock);
}

void sound_levels(uint32_t music, uint32_t sounds)
{
	pthread_mutex_lock(&lock);
	music_level = music;
	sound_level = sounds;
	pthread_mutex_unlock(&lock);
}

void sound_read(SoundState *state)
{
	*state = (SoundState){ .on = running };
	if (!running)
		return;
	XsdkAudioStats stats;
	xsdk_audio_stats(&stats);
	state->played = stats.played;
	state->silent = stats.silent;
	state->fewest = stats.fewest_queued;
	state->fill_us = fill_us;
	state->slowest_us = slowest_us;
}

void sound_stop(void)
{
	if (!running)
		return;
	pthread_mutex_lock(&lock);
	hush = true;
	pthread_mutex_unlock(&lock);
	(void)xsdk_thread_sleep(FADE_MS);
	SoundState state;
	sound_read(&state);
	const NTSTATUS status = xsdk_audio_close();
	if (!NT_SUCCESS(status))
		app_log("sound: xsdk_audio_close failed: 0x%08X", (unsigned)status);
	// Closing ends the feeder's wait, and with it the feeder.
	if (NT_SUCCESS(status))
		(void)pthread_join(feeder, NULL);
	running = false;
	app_log("sound: %u frames played, %u silent, at least %u waiting; making one took %u us, at most %u",
		(unsigned)state.played, (unsigned)state.silent, (unsigned)state.fewest, (unsigned)state.fill_us,
		(unsigned)state.slowest_us);
}
