// A pulse counted by tapping a button with every beat. No xsdk call in it.

#ifndef APP_PULSE_H
#define APP_PULSE_H

#include <stdbool.h>
#include <stdint.h>

enum {
	PULSE_TAPS_MAX = 40,
	// The taps that settle it.
	PULSE_TAPS_WANTED = 16,
	PULSE_TAPS_LEAST = 5,
};

typedef struct {
	double taps[PULSE_TAPS_MAX];
	uint32_t count;
} PulseTaps;

void pulse_start(PulseTaps *taps);
// Takes a tap; one after a gap of more than two seconds starts the count again.
void pulse_tap(PulseTaps *taps, double now);
// Beats a minute by the taps so far, or 0 while there are too few or they make no pulse.
uint32_t pulse_bpm(const PulseTaps *taps);
bool pulse_settled(const PulseTaps *taps);

#endif
