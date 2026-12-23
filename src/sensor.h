// The Kinect as far as an app without Microsoft's library can read it: whether it is plugged in and ready, which way
// its accelerometer says is down, and its motor's angle. Its cameras' pictures are out of reach (CLAUDE.md, "This
// app: Kinect research"). Everything here runs on a thread of its own, so a call that never returns holds up nothing
// else, and only calls this console has answered are made.

#ifndef APP_SENSOR_H
#define APP_SENSOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
	// Whether XAM has the calls, and has been asked yet.
	bool known;
	// Plugged in, and ready to use.
	bool plugged;
	bool ready;
	uint32_t camera_status;
	uint32_t tilt_status;
	uint32_t microphone_status;
	uint32_t bits;
	// The accelerometer's x, y and z as XAM gives them, about 800 for the Earth's pull; the motor's flags and angle.
	int32_t gravity[3];
	uint32_t motor_flags;
	int32_t angle;
	// What the accelerometer's call last answered.
	uint32_t tilt_result;
	// How often the accelerometer was read, how often it said something new, and how long a read took, us.
	uint32_t reads;
	uint32_t changes;
	uint32_t read_us;
	uint32_t slowest_us;
	// How much the readings jump about lately: the mean step between one and the next.
	float shake;
	// Landings felt since the app began, when the last one was, ms from then, and how strong at its most; how far the last
	// reading strayed from rest, and what counts as a landing, all in the accelerometer's counts.
	uint32_t thuds;
	uint32_t thud_at_ms;
	float strength;
	float stray;
	float threshold;
	// How often the plug's state has changed.
	uint32_t plug_changes;
} SensorState;

void sensor_start(void);
void sensor_stop(void);
void sensor_read(SensorState *state);
// How far the readings strayed of late, up to `most` of them, the oldest first; how many there were.
uint32_t sensor_strays(float *to, uint32_t most);
// The readings of late as lines of text, "ms,x,y,z,us", oldest first, from the first after since_ms; the length.
size_t sensor_trace(char *text, size_t bytes, uint32_t since_ms);

#endif
