// The coach's sounds and music, made as they play: no recordings. No xsdk call in it.

#ifndef APP_SYNTH_H
#define APP_SYNTH_H

#include <stdbool.h>
#include <stdint.h>

enum {
	SYNTH_RATE = 48000,
	// The most samples synth_fill makes at once.
	SYNTH_BLOCK = 256,
	SYNTH_NOTES = 40,
	SYNTH_ECHO = 17280,
	SYNTH_WAVE = 4096,
};

typedef enum {
	SOUND_NONE,
	SOUND_MOVE,
	SOUND_PICK,
	SOUND_BACK,
	// The last three seconds, and what they lead to.
	SOUND_COUNT,
	SOUND_GO,
	SOUND_REST,
	SOUND_HALF,
	SOUND_TEN,
	SOUND_DONE,
	// A heartbeat tapped; a landing felt.
	SOUND_TAP,
	SOUND_THUD,
	SOUNDS,
} Sound;

typedef enum {
	MUSIC_NONE,
	// Slow chords; an easy beat; a driving one.
	MUSIC_CALM,
	MUSIC_EASY,
	MUSIC_DRIVE,
	MUSICS,
} Music;

typedef struct {
	bool on;
	uint8_t wave;
	uint8_t bus;
	// Samples until it begins, and then until it dies away.
	uint32_t wait;
	uint32_t hold;
	uint32_t phase;
	uint32_t step;
	// How far above its pitch it still is, as a share of it.
	float sweep;
	float sweep_fall;
	float envelope;
	float rise;
	float fall;
	float left;
	float right;
	float echo;
} Note;

typedef struct {
	Note notes[SYNTH_NOTES];
	// What was asked for, and what is playing.
	Music wanted;
	bool resting;
	bool listening;
	Music playing;
	uint32_t bar;
	uint32_t step;
	double until_step;
	float music_gain;
	float beat_gain;
	// How loud each is, 0 to 1.
	float music_level;
	float sound_level;
	// All of it, faded in at the start and out at the end.
	float master;
	float to_master;
	// The tones make way for the kick.
	float duck;
	uint32_t duck_at;
	float echo_left[SYNTH_ECHO];
	float echo_right[SYNTH_ECHO];
	uint32_t echo_at;
	float damp_left;
	float damp_right;
	uint32_t seed;
} Synth;

void synth_start(Synth *synth);
void synth_play(Synth *synth, Sound sound);
// Music from the next bar on; `resting` leaves out its beat.
void synth_music(Synth *synth, Music music, bool resting);
// Leaves out the music's own clap, while the microphones listen for the player's.
void synth_listen(Synth *synth, bool on);
// 0 to 3 each.
void synth_levels(Synth *synth, uint32_t music, uint32_t sounds);
// Fades everything out, for good, in a tenth of a second.
void synth_hush(Synth *synth);
// Up to SYNTH_BLOCK samples, -1 to 1.
void synth_fill(Synth *synth, float *left, float *right, uint32_t samples);

#endif
