// The Kinect's camera as the app leads it: when it is started and stopped by itself, which is with the app, if the coach's settings
// say so, as soon as the sensor is ready; and what the coach is told of it while no picture comes. No xsdk call in it.

#ifndef APP_LEAD_H
#define APP_LEAD_H

#include <stdbool.h>
#include <stdint.h>

#include "coach.h"

enum {
	// A sensor's first pictures say nothing. Those that say nothing are put down to that for so many of them, 10 s; after that
	// something covers the lens.
	LEAD_FIRST_PICTURES = 300,
	// A camera that has brought no picture for so long doesn't answer. The app begins some 6 s after its own start, a slow start
	// takes 20 s, and there are none in the first 5 s after it.
	LEAD_SILENT_SECONDS = 40,
};

// All zeros to begin with.
typedef struct {
	// Whether the camera was started for the settings' sake.
	bool going;
	// When it last was in order that there was no picture, or there was one.
	double waits_from;
} Lead;

typedef enum { LEAD_NOTHING, LEAD_START, LEAD_STOP } LeadAct;

// What is to be done now, given whether the settings want the camera on and whether the sensor is ready. Says LEAD_START once, not
// again each time the sensor was pulled out: the camera sees to that itself (camera_keep).
LeadAct lead_next(Lead *lead, bool wanted, bool ready);

// What is known of the camera.
typedef struct {
	double now;
	// Whether the settings want it on, and whether the sensor is ready.
	bool wanted;
	bool ready;
	// Whether the kernel has its call, and has finished every request; whether pictures were asked for, by whomever; whether it has
	// come as far as that; whether it has gone farther than is asked for any longer, or is about to; whether it is just being started,
	// or on from there; and whether the sensor sends, whoever has that from it.
	bool answers;
	bool asked;
	bool open;
	bool stops;
	bool starts;
	bool sends;
	// How many pictures have come since its last start, and whether what was made of one of the last second's is at hand.
	uint32_t pictures;
	bool seen;
} LeadCamera;

CoachCamera lead_tell(Lead *lead, const LeadCamera *camera);

#endif
