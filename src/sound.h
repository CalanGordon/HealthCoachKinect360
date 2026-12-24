// The synthesiser (src/synth.h) on the console: a thread of its own keeps the kernel's audio driver fed. Every call here
// is the drawing thread's.

#ifndef APP_SOUND_H
#define APP_SOUND_H

#include <stdbool.h>
#include <stdint.h>

#include "synth.h"

typedef struct {
	bool on;
	// Frames of 256 samples the kernel has played, and those it had to play as silence for want of one; the fewest that
	// were waiting for it.
	uint32_t played;
	uint32_t silent;
	uint32_t fewest;
	// How long making one takes, of late and at the most, us, of the 5333 there are.
	uint32_t fill_us;
	uint32_t slowest_us;
} SoundState;

void sound_start(void);
// Plays each SOUND_* whose bit is set.
void sound_play(uint32_t sounds);
void sound_music(Music music, bool resting);
// Whether the microphones listen for claps, so that the music leaves out its own.
void sound_listen(bool on);
void sound_levels(uint32_t music, uint32_t sounds);
void sound_read(SoundState *state);
// Fades out and lets the driver go.
void sound_stop(void);

#endif
