// Tells a thud, someone landing near the Kinect, from the sensor's own noise, by its accelerometer. No xsdk call in it.

#ifndef APP_THUD_H
#define APP_THUD_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
	bool started;
	// Which way was down of late, and how far readings usually stray from it, the sensor's counts.
	float rest[3];
	float noise;
	// How far the last reading strayed, and what it takes to count.
	float stray;
	float threshold;
	double last_at;
	double thud_at;
	// Still in the last thud.
	bool in;
	uint32_t count;
	// How far the last thud strayed at its most.
	float strength;
} Thud;

// A reading, `now` in seconds; true if a thud begins with it.
bool thud_add(Thud *thud, const int32_t gravity[3], double now);

#endif
