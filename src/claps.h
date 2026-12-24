// Listens for two claps in the sound of one microphone: two sharp, short sounds, alike, which tower over everything else that is
// to be heard in the two or three seconds about them. No xsdk call in it: src/ears.c hands it the Kinect's sound, and
// tests/claps_test.c what somebody would sound like who claps, talks, jumps or puts down a bottle in a room.

#ifndef APP_CLAPS_H
#define APP_CLAPS_H

#include <stdbool.h>
#include <stdint.h>

enum {
	CLAPS_RATE = 16000,
	// What is taken at a time: 16 ms.
	CLAPS_SAMPLES = 256,
	// The sound is looked at in frames of 2 ms, of which the last four seconds are remembered; and the calm in tenths of a
	// second, of which it is the last ten seconds.
	CLAPS_FRAME = 32,
	CLAPS_FRAMES = 2048,
	CLAPS_CALMS = 100,
};

// What became of a sharp sound: it came too slowly, was too faint or mostly low, or lasted, and so wasn't a clap; it was one; or
// it was the second of two, which weren't alike or not alone, or are a pair.
typedef enum {
	CLAPS_NOTHING,
	CLAPS_SLOW,
	CLAPS_FAINT,
	CLAPS_LOW,
	CLAPS_LASTS,
	CLAPS_ONE,
	CLAPS_UNLIKE,
	CLAPS_NOT_ALONE,
	CLAPS_PAIR,
	CLAPS_FATES,
} ClapsFate;

// When it began and when it was loudest, by the number of the frame, and how loud: the mean square of its high part.
typedef struct {
	uint32_t from, top;
	float loud;
} Clap;

typedef struct {
	float one, two;
} ClapsFilter;

typedef struct {
	// How loud each frame was above 2 kHz, where a clap is, and about 200 Hz, where steps and stamps are.
	float high[CLAPS_FRAMES];
	float low[CLAPS_FRAMES];
	ClapsFilter high_pass;
	ClapsFilter low_band;
	uint32_t frames;
	// How many more bear the loudness of the last one, after a piece that was lost.
	uint32_t settling;
	// The calm: the least that a tenth of a second was loud, and what it is found among.
	float tenths[CLAPS_CALMS];
	float tenth;
	float calm;
	// The frame in which the last sharp sound began; the last clap; and two that will be a pair, if nothing else is heard
	// until then, and how long before them nothing may have been.
	uint32_t sharp;
	Clap last;
	Clap pair[2];
	uint32_t due;
	uint32_t alone;
	// How far above the calm a clap must be, as a ratio of mean squares, and how loud at least; for the owner to set.
	float over;
	float least;
	// The last sharp sound that was looked at and what became of it, for the log: how many there have been, how loud its top
	// was and what it stood out of, how much of it was left 60 ms later and 125 ms later, and what the low part rose by, all
	// in shares of the top but for the first two.
	ClapsFate fate;
	uint32_t looked_at;
	float loud, before, left_soon, left_later, stamp;
	// Seconds from the clap before it to this one; and since the first clap of the last pair.
	float apart;
	float ago;
} Claps;

void claps_start(Claps *claps);
// Takes the next 16 ms, or NULL for as long that was lost. `clapping`: the coach's exercise has them clap, so that a pair needs
// more quiet about it. True once a pair is complete.
bool claps_take(Claps *claps, const float samples[CLAPS_SAMPLES], bool clapping);
// What became of the last sharp sound, in words.
const char *claps_why(const Claps *claps);

#endif
