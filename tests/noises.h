// Makes up what a microphone hears in a living room, for tests/claps_test.c: claps, steps, knocks, bottles and talk, each with
// what the walls throw back. Nothing in it was recorded.

#ifndef TESTS_NOISES_H
#define TESTS_NOISES_H

#include <stdint.h>

enum { NOISES_RATE = 16000, NOISES_MOST = 120000, NOISES_AHEAD = 1024 };

// What something sounds like that is struck: two resonances, their pitches, Hz, and how long each rings, and how much there is
// of the stroke itself and of each of them.
typedef struct {
	float pitch[2];
	float rings[2];
	float share[3];
} NoisesBody;

typedef struct {
	uint32_t at;
	uint32_t kind;
	float how[8];
} Noise;

// A resonance: its numbers and what it holds.
typedef struct {
	float b0, a1, a2;
	float one, two;
} NoisesRing;

typedef struct {
	uint32_t seed;
	// How the room answers: the seconds until 60 dB of a sound are gone, by which it falls a sample, and how much of a stroke
	// comes back from all sides at once, for whoever is so far away.
	float falls;
	float comes_back;
	Noise noise[NOISES_MOST];
	uint32_t count;
	uint32_t next;
	uint32_t now;
	// What is about to come, by the sample: strokes and the beginnings of their echo, high and low.
	float stroke[NOISES_AHEAD], echo[NOISES_AHEAD];
	float stamp[NOISES_AHEAD], rumble[NOISES_AHEAD];
	float echoing, rumbling;
	NoisesRing struck[2];
	float share[3];
	NoisesRing floor;
	// Somebody's voice: the samples left of a vowel and those gone, its pitch and strength, and where in its wave it is; how
	// much is left of a p, t or k; the samples left of an s and those gone, and the noise before.
	NoisesRing mouth[2];
	uint32_t vowel, vowel_gone;
	float pitch, wave, voice;
	float burst;
	uint32_t hiss, hiss_gone;
	float hiss_loud, hiss_before;
} Noises;

// `echoes`: the seconds until 60 dB of a sound are gone, 0.5 with carpet and curtains. `away`: metres from the microphone.
void noises_start(Noises *noises, uint32_t seed, float echoes, float away);
// 0 to 1, evenly; and about 0, mostly within 1.
float noises_roll(Noises *noises);
float noises_bell(Noises *noises);
// Things to come, `at` so many seconds from the beginning, in any order until the first is made.
void noises_strike(Noises *noises, double at, const NoisesBody *body, float strength);
void noises_stamp(Noises *noises, double at, float strength);
void noises_vowel(Noises *noises, double at, float seconds, float pitch, const float mouth[2], float strength);
void noises_burst(Noises *noises, double at, float strength);
void noises_hiss(Noises *noises, double at, float seconds, float strength);
// Puts them in order; then makes the next samples of them all.
void noises_ready(Noises *noises);
void noises_make(Noises *noises, float *samples, uint32_t count);

#endif
