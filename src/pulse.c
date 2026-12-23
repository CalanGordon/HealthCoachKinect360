#include "pulse.h"

void pulse_start(PulseTaps *taps)
{
	taps->count = 0;
}

void pulse_tap(PulseTaps *taps, double now)
{
	if (taps->count > 0 && now - taps->taps[taps->count - 1] > 2.0)
		taps->count = 0;
	if (taps->count > 0 && now - taps->taps[taps->count - 1] < 0.2)
		return;
	if (taps->count == PULSE_TAPS_MAX) {
		for (uint32_t i = 1; i < PULSE_TAPS_MAX; i++)
			taps->taps[i - 1] = taps->taps[i];
		taps->count--;
	}
	taps->taps[taps->count++] = now;
}

uint32_t pulse_bpm(const PulseTaps *taps)
{
	if (taps->count < PULSE_TAPS_LEAST)
		return 0;
	// The middle one of the gaps between taps, so a beat missed or tapped twice counts for nothing.
	double gaps[PULSE_TAPS_MAX];
	const uint32_t count = taps->count - 1;
	for (uint32_t i = 0; i < count; i++) {
		const double gap = taps->taps[i + 1] - taps->taps[i];
		uint32_t at = i;
		for (; at > 0 && gaps[at - 1] > gap; at--)
			gaps[at] = gaps[at - 1];
		gaps[at] = gap;
	}
	const double middle = gaps[count / 2];
	// The mean of the gaps near the middle one is finer than that one alone.
	double sum = 0.0;
	uint32_t near = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (gaps[i] > middle * 0.75 && gaps[i] < middle * 1.25) {
			sum += gaps[i];
			near++;
		}
	}
	const double bpm = near ? 60.0 * near / sum : 0.0;
	return bpm < 30.0 || bpm > 240.0 ? 0 : (uint32_t)(bpm + 0.5);
}

bool pulse_settled(const PulseTaps *taps)
{
	return taps->count >= PULSE_TAPS_WANTED && pulse_bpm(taps) != 0;
}
