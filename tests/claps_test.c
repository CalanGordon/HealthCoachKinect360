// Tests src/claps.c, which hears two claps in the sound of one microphone, on GitHub's machine: hours of made-up sound
// (tests/noises.c), with claps in rooms that echo, over music, talk and a fan, and with whatever else is sharp and isn't two
// claps: jumping jacks, steps, knocks, barks, bottles, and the coach's own music and signals (src/synth.c).
//
//	claps_test [how many times shorter]
//
// Shorter, for the sanitizers' sake, nothing is held against what must be heard.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../src/claps.h"
#include "../src/put.h"
#include "../src/synth.h"
#include "noises.h"

enum {
	PROCESSES = 4,
	PAIRS_MOST = 1000,
	// Eight times all four of the tune's bars, at 124 beats a minute, and what goes over from its end into its beginning.
	TUNE = 990968,
	SEAM = NOISES_RATE / 10,
	CUE = 5 * NOISES_RATE / 2,
	TAPS = 63,
	FINER = SYNTH_RATE / NOISES_RATE,
	// Of a level: there is none of it, or now this much and now that.
	NONE = 1000,
	ANY = 1001,
};

static const float TAU = 6.28318531f;
// A clap is heard as one that was made if the first of the two is no farther off than this, seconds.
static const double SAME = 0.05;

typedef struct Case {
	const char *what;
	void (*plan)(const struct Case *of, double from, double to);
	float minutes;
	// The seconds the room takes to lose 60 dB of a sound, and how far away they are, metres.
	float echoes, away;
	// How far under a clap, dB, what is always there is, and the clap of the coach's tune, which may be left out, and talk.
	float hiss, tune;
	bool tune_claps;
	float talk;
	// One piece in so many is lost.
	uint32_t lost;
	// Whether the coach's exercise has them clap.
	bool clapping;
	// What must be heard of 100 pairs, and the most that may be heard that weren't there.
	uint32_t least, most;
} Case;

typedef struct {
	bool done;
	uint32_t pairs, heard, wrong;
	uint32_t fates[CLAPS_FATES];
} Outcome;

static Outcome *outcomes;
static unsigned passed;
static unsigned failed;

static Synth synth;
static float fine[(TUNE + SEAM) * FINER + TAPS + SYNTH_BLOCK];
static float tunes[2][TUNE];
static float cues[SOUNDS][CUE];
static Noises noises;
static Claps claps;
static double truth[PAIRS_MOST];
static uint32_t pairs;
// How loud a clap is where it is loudest, as src/claps.c measures it, that clap of the tune, and talk.
static float clap_top;
static float tune_top;
static float talk_top;

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	printf("%s: claps: %s\n", good ? "PASS" : "FAIL", what);
}

static float roll(void)
{
	return noises_roll(&noises);
}

static float bell(void)
{
	return noises_bell(&noises);
}

static float decibels(float dB)
{
	return powf(10.0f, dB / 20.0f);
}

// Who makes the sounds ------------------------------------------------------------------------------------------------

static NoisesBody flat_hands(void)
{
	return (NoisesBody){ { 700.0f + 800.0f * roll(), 1600.0f + 1900.0f * roll() }, { 1.5f + 2.5f * roll(), 1.5f + 2.5f * roll() },
		{ 0.15f + 0.25f * roll(), 0.6f + 0.8f * roll(), 0.4f + 0.8f * roll() } };
}

static NoisesBody cupped_hands(void)
{
	return (NoisesBody){ { 500.0f + 350.0f * roll(), 1400.0f + 900.0f * roll() }, { 1.5f + 2.5f * roll(), 1.5f + 2.5f * roll() },
		{ 0.06f + 0.08f * roll(), 0.8f + 0.6f * roll(), 0.1f + 0.2f * roll() } };
}

static void pair(double at, const NoisesBody *hands)
{
	const float apart = fminf(fmaxf(0.34f + 0.09f * bell(), 0.20f), 0.66f);
	noises_strike(&noises, at, hands, 1.0f);
	noises_strike(&noises, at + (double)apart, hands, decibels(1.5f * bell()));
	truth[pairs++] = at;
}

static void plan_pairs(const Case *of, double from, double to)
{
	(void)of;
	for (double at = from; at < to; at += 4.5) {
		const NoisesBody hands = flat_hands();
		pair(at + 0.5 * (double)roll(), &hands);
	}
}

static void plan_cupped(const Case *of, double from, double to)
{
	(void)of;
	for (double at = from; at < to; at += 4.5) {
		const NoisesBody hands = cupped_hands();
		pair(at + 0.5 * (double)roll(), &hands);
	}
}

// Sets of 35 s, one clap in ten missed, both feet stamping twice a jack, and two claps two seconds after each set.
static void jump(double from, double to, float least, float most, bool thighs)
{
	for (double at = from; at < to - 41.0;) {
		const NoisesBody hands = flat_hands();
		const float pace = least + (most - least) * roll();
		double now = at;
		for (uint32_t i = 0; i < (uint32_t)(35.0f / pace); i++) {
			now = at + (double)((float)i * pace + 0.02f * bell()) + 0.1;
			if (roll() < 0.9f)
				noises_strike(&noises, now, &hands, decibels(2.5f * bell()));
			noises_stamp(&noises, now - 0.03 + 0.02 * (double)roll(), 6.0f);
			noises_stamp(&noises, now + (double)(0.5f * pace + 0.03f * roll()), 6.0f);
			now += (double)(pace * (0.5f + 0.04f * bell()));
			if (thighs && roll() < 0.6f)
				noises_strike(&noises, now, &(NoisesBody){ { 300.0f + 600.0f * roll(), 900.0f + 1100.0f * roll() }, { 2.0f, 2.0f },
					{ 0.1f, 1.0f, 0.5f } }, decibels(-4.0f + 4.0f * bell()));
		}
		at = now + 2.0 + 0.6 * (double)roll();
		pair(at, &hands);
		at += 4.0;
	}
}

static void plan_jacks(const Case *of, double from, double to)
{
	(void)of;
	jump(from, to, 0.5f, 2.0f, true);
}

static void plan_step_and_clap(const Case *of, double from, double to)
{
	(void)of;
	jump(from, to, 0.75f, 1.2f, false);
}

static void bottle(double at)
{
	const uint32_t times = 2 + (uint32_t)(4.0f * roll());
	float apart = 0.18f + 0.3f * roll();
	const float less = 0.5f + 0.25f * roll();
	float loud = decibels(-6.0f + 6.0f * bell());
	for (uint32_t i = 0; i < times; i++) {
		noises_strike(&noises, at, &(NoisesBody){ { 500.0f + 900.0f * roll(), 1800.0f + 1500.0f * roll() }, { 4.0f, 4.0f },
			{ 0.2f, 1.0f, 0.8f } }, loud);
		at += (double)apart;
		apart *= less;
		loud *= less;
	}
}

static void put_down(double at)
{
	const uint32_t times = 1 + (roll() < 0.4f);
	const float loud = decibels(-12.0f + 6.0f * bell());
	for (uint32_t i = 0; i < times; i++) {
		noises_strike(&noises, at, &(NoisesBody){ { 1500.0f + 2000.0f * roll(), 4000.0f + 2500.0f * roll() }, { 12.0f, 25.0f },
			{ 0.15f, 1.0f, 1.0f } }, loud * decibels(3.0f * bell()));
		at += (double)(0.15f + 0.5f * roll());
	}
}

static void knock(double at)
{
	const uint32_t times = 2 + (uint32_t)(3.0f * roll());
	const float apart = 0.18f + 0.14f * roll();
	for (uint32_t i = 0; i < times; i++) {
		noises_stamp(&noises, at, 5.0f * decibels(2.0f * bell()));
		noises_strike(&noises, at, &(NoisesBody){ { 300.0f + 300.0f * roll(), 700.0f + 500.0f * roll() }, { 3.0f, 3.0f },
			{ 0.05f, 1.0f, 0.4f } }, decibels(-4.0f + 2.0f * bell()));
		at += (double)(apart * (0.95f + 0.1f * roll()));
	}
}

static void walk(double at)
{
	const uint32_t times = 1 + (uint32_t)(8.0f * roll());
	const float apart = 0.45f + 0.2f * roll();
	for (uint32_t i = 0; i < times; i++) {
		noises_stamp(&noises, at, 4.0f * decibels(3.0f * bell()));
		noises_strike(&noises, at, &(NoisesBody){ { 300.0f + 300.0f * roll(), 900.0f + 900.0f * roll() }, { 2.0f, 2.0f },
			{ 0.05f, 1.0f, 0.4f } }, decibels(-14.0f + 4.0f * bell()));
		at += (double)(apart * (0.9f + 0.2f * roll()));
	}
}

static void again_and_again(void (*what)(double at), double from, double to)
{
	for (double at = from; at < to; at += 6.0)
		what(at + (double)roll());
}

static void plan_bottles(const Case *of, double from, double to)
{
	(void)of;
	again_and_again(bottle, from, to);
}

static void plan_put_down(const Case *of, double from, double to)
{
	(void)of;
	again_and_again(put_down, from, to);
}

static void plan_knocks(const Case *of, double from, double to)
{
	(void)of;
	again_and_again(knock, from, to);
}

static void plan_walks(const Case *of, double from, double to)
{
	(void)of;
	again_and_again(walk, from, to);
}

// A few words, a breath, a few words more.
static void talk(double from, double to, float loud)
{
	for (double at = from; at < to - 3.0;) {
		const uint32_t syllables = 1 + (uint32_t)(9.0f * roll());
		const float pitch = 100.0f + 110.0f * roll();
		for (uint32_t i = 0; i < syllables; i++) {
			const float seconds = 0.08f + 0.16f * roll();
			if (roll() < 0.55f)
				noises_burst(&noises, at + 0.05 - (double)(0.03f * roll()), loud * (0.3f + 0.7f * roll()));
			if (roll() < 0.25f)
				noises_hiss(&noises, at, 0.05f + 0.06f * roll(), loud);
			noises_vowel(&noises, at + 0.06, seconds, pitch * (0.85f + 0.3f * roll()),
				(const float[2]){ 300.0f + 500.0f * roll(), 900.0f + 1400.0f * roll() }, loud * (0.4f + 0.6f * roll()));
			at += (double)(seconds + 0.03f + 0.08f * roll());
		}
		at += (double)(roll() < 0.5f ? 0.3f + 0.5f * roll() : 0.8f + 3.0f * roll());
	}
}

// Of one or two or three.
static void plan_barks(const Case *of, double from, double to)
{
	(void)of;
	const float loud = sqrtf(clap_top / talk_top);
	for (double at = from; at < to - 3.0;) {
		const uint32_t times = 1 + (uint32_t)(3.0f * roll());
		const float pitch = 400.0f + 300.0f * roll();
		for (uint32_t i = 0; i < times; i++) {
			const float seconds = 0.11f + 0.1f * roll();
			noises_vowel(&noises, at, seconds, pitch * (0.85f + 0.3f * roll()),
				(const float[2]){ 300.0f + 500.0f * roll(), 900.0f + 1400.0f * roll() }, loud * (0.4f + 0.6f * roll()));
			at += (double)(seconds + 0.1f + 0.25f * roll());
		}
		at += (double)(1.0f + 2.0f * roll());
	}
}

static void plan_nothing(const Case *of, double from, double to)
{
	(void)of;
	(void)from;
	(void)to;
}

// An hour as it may be: ten minutes of jacks, twenty of talk, somebody at the door, two bottles, three things put down.
static void plan_usual(const Case *of, double from, double to)
{
	(void)of;
	for (double hour = from; hour < to; hour += 3600.0) {
		const double length = to - hour < 3600.0 ? to - hour : 3600.0;
		jump(hour, hour + length / 6.0, 0.8f, 1.3f, true);
		talk(hour + length / 6.0 + 5.0, hour + length / 2.0, sqrtf(clap_top / talk_top) * decibels(-6.0f));
		for (uint32_t i = 0; i < 4; i++)
			knock(hour + length * (0.55 + 0.4 * (double)roll()));
		for (uint32_t i = 0; i < 2; i++)
			bottle(hour + length * (0.55 + 0.4 * (double)roll()));
		for (uint32_t i = 0; i < 3; i++)
			put_down(hour + length * (0.55 + 0.4 * (double)roll()));
	}
}

// What the television says --------------------------------------------------------------------------------------------

// The coach's sound as a microphone has it: both sides together, 16000 samples a second.
static void hear(float *to, uint32_t count)
{
	static float left[SYNTH_BLOCK];
	static float right[SYNTH_BLOCK];
	static float taps[TAPS];
	for (int i = 0; i < TAPS; i++) {
		const float at = (float)(i - TAPS / 2);
		const float cut = 2.0f * 7000.0f / SYNTH_RATE;
		taps[i] = (i == TAPS / 2 ? cut : sinf(0.5f * TAU * cut * at) / (0.5f * TAU * at)) *
			(0.54f - 0.46f * cosf(TAU * (float)i / (TAPS - 1)));
	}
	for (uint32_t have = 0; have < count * FINER + TAPS; have += SYNTH_BLOCK) {
		synth_fill(&synth, left, right, SYNTH_BLOCK);
		for (uint32_t i = 0; i < SYNTH_BLOCK; i++)
			fine[have + i] = 0.5f * (left[i] + right[i]);
	}
	for (uint32_t i = 0; i < count; i++) {
		to[i] = 0.0f;
		for (uint32_t k = 0; k < TAPS; k++)
			to[i] += taps[k] * fine[i * FINER + k];
	}
}

static void make_television(void)
{
	static float whole[TUNE + SEAM];
	for (uint32_t with = 0; with < 2; with++) {
		synth_start(&synth);
		synth_listen(&synth, !with);
		synth_music(&synth, MUSIC_DRIVE, false);
		hear(whole, 4 * NOISES_RATE);
		hear(whole, TUNE + SEAM);
		memcpy(tunes[with], whole, sizeof tunes[with]);
		for (uint32_t i = 0; i < SEAM; i++)
			tunes[with][i] += (whole[TUNE + i] - whole[i]) * (1.0f - (float)i / SEAM);
	}
	for (int sound = SOUND_NONE + 1; sound < SOUNDS; sound++) {
		synth_start(&synth);
		hear(whole, NOISES_RATE / 4);
		synth_play(&synth, (Sound)sound);
		hear(cues[sound], CUE);
	}
}

// How loud -------------------------------------------------------------------------------------------------------------

// The loudest 2 ms of what has been planned, or of a sound that is there already.
static float loudest(const float *sound, double seconds)
{
	static float samples[CLAPS_SAMPLES];
	claps_start(&claps);
	noises_ready(&noises);
	float top = 0.0f;
	for (uint32_t piece = 0; piece < (uint32_t)(seconds * CLAPS_RATE) / CLAPS_SAMPLES; piece++) {
		noises_make(&noises, samples, CLAPS_SAMPLES);
		(void)claps_take(&claps, sound ? sound + piece * CLAPS_SAMPLES : samples, false);
		for (uint32_t i = 1; i <= CLAPS_SAMPLES / CLAPS_FRAME; i++)
			top = fmaxf(top, claps.high[(claps.frames - i) % CLAPS_FRAMES]);
	}
	return top;
}

static void measure(void)
{
	float sum = 0.0f;
	for (uint32_t i = 0; i < 60; i++) {
		noises_start(&noises, 900 + i, 0.5f, 2.5f);
		const NoisesBody hands = flat_hands();
		noises_strike(&noises, 0.1, &hands, 1.0f);
		sum += log10f(loudest(NULL, 0.5)) / 60.0f;
	}
	clap_top = powf(10.0f, sum);
	noises_start(&noises, 899, 0.5f, 2.5f);
	talk(0.0, 120.0, 1.0f);
	talk_top = loudest(NULL, 120.0);
	noises_start(&noises, 898, 0.5f, 2.5f);
	tune_top = loudest(tunes[1], 29.0);
	const float without = loudest(tunes[0], 29.0);
	printf("above 2 kHz a clap reaches %.1f dB, talk %.1f, the tune %.1f, and %.1f without its clap\n",
		10.0 * log10((double)clap_top), 10.0 * log10((double)talk_top), 10.0 * log10((double)tune_top),
		10.0 * log10((double)without));
}

// The filters ----------------------------------------------------------------------------------------------------------

// How much of a sine's strength a filter of two poles leaves, worked out from what it is meant to be: whatever is above a pitch,
// or what is about it, its width by `narrow`.
static float left_of(float pitch, float about, float narrow, bool above)
{
	const float turn = TAU * about / CLAPS_RATE;
	const float alpha = sinf(turn) / (2.0f * narrow);
	const float half = 0.5f + 0.5f * cosf(turn);
	const float b[3] = { above ? half : alpha, above ? -2.0f * half : 0.0f, above ? half : -alpha };
	const float a[3] = { 1.0f + alpha, -2.0f * cosf(turn), 1.0f - alpha };
	float over[2] = { 0.0f, 0.0f };
	float under[2] = { 0.0f, 0.0f };
	for (uint32_t i = 0; i < 3; i++) {
		const float at = TAU * pitch / CLAPS_RATE * (float)i;
		over[0] += b[i] * cosf(at);
		over[1] += b[i] * sinf(at);
		under[0] += a[i] * cosf(at);
		under[1] += a[i] * sinf(at);
	}
	return (over[0] * over[0] + over[1] * over[1]) / (under[0] * under[0] + under[1] * under[1]);
}

static void test_filters(void)
{
	static const float pitches[] = { 62.5f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 7000.0f };
	bool good = true;
	for (uint32_t i = 0; i < sizeof pitches / sizeof pitches[0]; i++) {
		static float samples[CLAPS_SAMPLES];
		claps_start(&claps);
		uint32_t at = 0;
		for (uint32_t piece = 0; piece < 40; piece++) {
			for (uint32_t k = 0; k < CLAPS_SAMPLES; k++, at++)
				samples[k] = sinf(TAU * pitches[i] * (float)(at % CLAPS_RATE) / CLAPS_RATE);
			(void)claps_take(&claps, samples, false);
		}
		// Over 128 ms, whole waves of all of them.
		float high = 0.0f;
		float low = 0.0f;
		for (uint32_t k = 1; k <= 64; k++) {
			high += claps.high[(claps.frames - k) % CLAPS_FRAMES] / 32.0f;
			low += claps.low[(claps.frames - k) % CLAPS_FRAMES] / 32.0f;
		}
		const float as_high = left_of(pitches[i], 2000.0f, 0.70710678f, true);
		const float as_low = left_of(pitches[i], 200.0f, 0.67f, false);
		good = good && fabsf(high - as_high) < 0.01f * as_high + 1e-6f && fabsf(low - as_low) < 0.01f * as_low + 1e-6f;
	}
	check(good, "what is high and what is low is told by the filters that were meant");
}

// The cases ------------------------------------------------------------------------------------------------------------

static const Case cases[] = {
	{ "two claps", plan_pairs, 15, 0.5f, 2.5f, 40, NONE, false, NONE, 0, false, 95, 1 },
	{ "in a room that echoes for 0.8 s", plan_pairs, 15, 0.8f, 2.5f, 40, NONE, false, NONE, 0, false, 80, 1 },
	{ "from 3.5 m away", plan_pairs, 15, 0.5f, 3.5f, 40, NONE, false, NONE, 0, false, 90, 1 },
	{ "with cupped hands", plan_cupped, 15, 0.5f, 2.5f, 40, NONE, false, NONE, 0, false, 90, 1 },
	{ "beside a fan", plan_pairs, 15, 0.5f, 2.5f, 22, NONE, false, NONE, 0, false, 90, 1 },
	{ "while others talk", plan_pairs, 15, 0.5f, 2.5f, 40, NONE, false, 20, 0, false, 90, 1 },
	{ "one piece in 100 lost", plan_pairs, 15, 0.5f, 2.5f, 40, NONE, false, NONE, 100, false, 90, 1 },
	{ "over the music", plan_pairs, 15, 0.5f, 2.5f, 40, 10, false, NONE, 0, false, 80, 1 },
	{ "over loud music", plan_pairs, 15, 0.5f, 2.5f, 40, 5, false, NONE, 0, false, 65, 1 },
	{ "over the music with its own clap", plan_pairs, 15, 0.5f, 2.5f, 40, 10, true, NONE, 0, false, 0, 5 },
	{ "while the exercise claps", plan_pairs, 15, 0.5f, 2.5f, 40, NONE, false, NONE, 0, true, 80, 1 },
	{ "jacks, and two claps after them", plan_jacks, 80, 0.5f, 2.5f, 40, NONE, false, NONE, 0, true, 85, 2 },
	{ "step and clap, and two claps after it", plan_step_and_clap, 60, 0.5f, 2.5f, 40, NONE, false, NONE, 0, true, 85, 1 },
	{ "music and signals, at any loudness", plan_nothing, 60, 0.5f, 2.5f, 40, ANY, false, NONE, 0, false, 0, 0 },
	{ "talk", plan_nothing, 60, 0.5f, 2.5f, 40, NONE, false, 0, 0, false, 0, 1 },
	{ "barks", plan_barks, 12, 0.5f, 2.5f, 40, NONE, false, NONE, 0, false, 0, 1 },
	{ "knocks at the door, 100 times", plan_knocks, 10, 0.5f, 2.5f, 40, NONE, false, NONE, 0, false, 0, 6 },
	{ "steps, 100 times", plan_walks, 10, 0.5f, 2.5f, 40, NONE, false, NONE, 0, false, 0, 2 },
	{ "bouncing bottles, 100 times", plan_bottles, 10, 0.5f, 2.5f, 40, NONE, false, NONE, 0, false, 0, 40 },
	// Four in ten of these are put down twice within 0.65 s, which one microphone can't tell from two claps.
	{ "things put down, 100 times", plan_put_down, 10, 0.5f, 2.5f, 40, NONE, false, NONE, 0, false, 0, 35 },
	{ "six hours as they are", plan_usual, 360, 0.5f, 2.5f, 40, 12, false, NONE, 0, false, 0, 12 },
};
enum { CASES = sizeof cases / sizeof cases[0] };

static void told(Outcome *outcome, double first)
{
	static uint32_t next;
	while (next < pairs && truth[next] < first - SAME)
		next++;
	const bool there = next < pairs && truth[next] < first + SAME;
	outcome->heard += there;
	outcome->wrong += !there;
	next += there;
}

static void play(const Case *of, uint32_t seed, float shorter, Outcome *outcome)
{
	const double seconds = (double)(of->minutes * 60.0f / shorter) + 10.0;
	noises_start(&noises, seed, of->echoes, of->away);
	of->plan(of, 3.0, seconds - 5.0);
	if (of->talk < NONE)
		talk(1.0, seconds - 5.0, sqrtf(clap_top / talk_top) * decibels(-of->talk));
	noises_ready(&noises);
	claps_start(&claps);
	const float hiss = sqrtf(clap_top * 12.0f / 0.75f) * decibels(-of->hiss);
	const float music = sqrtf(clap_top / tune_top);
	float tune = of->tune < NONE ? music * decibels(-of->tune) : 0.0f;
	uint32_t cue = 0;
	uint32_t cue_at = 0;
	const float *const from = tunes[of->tune_claps];
	uint32_t fates = 0;
	for (uint32_t at = 0; at < (uint32_t)(seconds * NOISES_RATE); at += CLAPS_SAMPLES) {
		static float samples[CLAPS_SAMPLES];
		noises_make(&noises, samples, CLAPS_SAMPLES);
		if (of->tune == ANY) {
			if (at % (CLAPS_SAMPLES * 3000) == 0)
				tune = music * decibels(-25.0f * roll());
			// A signal every five seconds or so. The marker's own, SOUND_MOVE, does sound like a clap: src/coach.c sees to it.
			if (at >= cue_at + CUE && roll() < 0.007f) {
				cue = SOUND_MOVE + 1 + (uint32_t)(roll() * (SOUNDS - SOUND_MOVE - 1));
				cue_at = at;
			}
			for (uint32_t i = 0; cue && at + i < cue_at + CUE && i < CLAPS_SAMPLES; i++)
				samples[i] += tune * cues[cue][at + i - cue_at];
		}
		for (uint32_t i = 0; i < CLAPS_SAMPLES; i++)
			samples[i] += hiss * (roll() - 0.5f) + tune * from[(at + i) % TUNE];
		const bool lost = of->lost && roll() * (float)of->lost < 1.0f;
		if (claps_take(&claps, lost ? NULL : samples, of->clapping))
			told(outcome, (double)(at + CLAPS_SAMPLES) / NOISES_RATE - (double)claps.ago);
		if (claps.looked_at != fates)
			outcome->fates[claps.fate]++;
		fates = claps.looked_at;
	}
	outcome->pairs = pairs;
	outcome->done = true;
}

static void tell(const Case *of, const Outcome *outcome, bool held)
{
	char text[256];
	size_t used = put(text, sizeof text, "%-38s heard %4u of %4u, and %2u that weren't there;", of->what, (unsigned)outcome->heard,
		(unsigned)outcome->pairs, (unsigned)outcome->wrong);
	static const char *const names[CLAPS_FATES] = { "", "slow", "faint", "low", "lasts", "one", "unlike", "not alone", "pair" };
	for (uint32_t i = 1; i < CLAPS_FATES; i++) {
		if (outcome->fates[i])
			used = put_more(text, sizeof text, used, " %s %u", names[i], (unsigned)outcome->fates[i]);
	}
	const bool good = outcome->done && (!held || (outcome->heard * 100 >= of->least * outcome->pairs && outcome->wrong <= of->most));
	if (held && !good)
		(void)put_more(text, sizeof text, used, "; must be %u of 100, and at most %u", (unsigned)of->least, (unsigned)of->most);
	check(good, text);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	const float shorter = argc > 1 ? fmaxf((float)atof(argv[1]), 1.0f) : 1.0f;
	outcomes = mmap(NULL, sizeof(Outcome) * CASES, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (outcomes == MAP_FAILED) {
		perror("mmap");
		return 1;
	}
	make_television();
	measure();
	test_filters();
	for (uint32_t process = 0; process < PROCESSES; process++) {
		const pid_t pid = fork();
		if (pid < 0) {
			perror("fork");
			return 1;
		}
		if (pid)
			continue;
		// The longest is the last: one process has it to itself.
		for (uint32_t i = process; i < CASES; i += process ? PROCESSES - 1 : CASES) {
			const uint32_t which = process ? i - 1 : CASES - 1;
			const pid_t one = fork();
			if (one == 0) {
				play(&cases[which], which + 1, shorter, &outcomes[which]);
				_exit(0);
			}
			if (one > 0)
				(void)waitpid(one, NULL, 0);
		}
		_exit(0);
	}
	while (wait(NULL) > 0)
		;
	for (uint32_t i = 0; i < CASES; i++)
		tell(&cases[i], &outcomes[i], shorter <= 1.0f);
	printf("checks: %u passed, %u failed\n", passed, failed);
	return failed != 0;
}
