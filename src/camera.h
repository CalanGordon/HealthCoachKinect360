// The Kinect's two cameras, asked for their pictures as games ask: through the kernel's own driver (src/pscam.h). The
// requests go one after another, in the games' order and up to the step asked for, each named in the log before it is
// made and again with its answer, so that a console that stands still says which one it was. Until camera_go nothing is
// asked at all. It all runs on a thread of its own, so a request that never returns holds up nothing else.

#ifndef APP_CAMERA_H
#define APP_CAMERA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "depth.h"

typedef enum {
	CAMERA_OFF,
	// Whether the sensor is there and ready, which xam asks the same way; changes nothing.
	CAMERA_STATE,
	// Tells xam that the app uses the Kinect, as every game does; nobody knows whether the camera cares.
	CAMERA_TITLE,
	CAMERA_START,
	// How far away each raw number is; pictures as the sensor packs them; its version; how its two cameras lie to each
	// other; and its timing.
	CAMERA_TABLE,
	CAMERA_PACKED,
	CAMERA_VERSION,
	CAMERA_REGISTRATION,
	CAMERA_TIMING,
	// The pictures themselves, from here on again and again.
	CAMERA_DEPTH,
	CAMERA_COLOUR,
	CAMERA_STEPS,
} CameraStep;

typedef struct {
	uint32_t pictures;
	// Those the driver numbered but that never came, and requests that came to nothing.
	uint32_t lost;
	uint32_t failed;
	// What the last one held, bytes, and the time from one to the next, smoothed.
	uint32_t bytes;
	uint32_t gap_us;
} CameraStream;

typedef struct {
	// Whether the kernel has the call; how far the app has gone, and how far it was asked to go.
	bool known;
	CameraStep step;
	CameraStep goal;
	// Whether xam has taken it that the app uses the Kinect.
	bool told;
	// A request that was never finished: no more are made.
	bool stuck;
	// What the driver last said of the sensor, one of PSCAM_ABSENT to PSCAM_READY, and what it last answered.
	uint32_t state;
	uint32_t result;
	CameraStream depth;
	CameraStream colour;
	// Whether the sensor's own table of distances is in use.
	bool own_table;
	// The places of the last small picture that say something, and how long it took to make, us.
	uint32_t said;
	uint32_t work_us;
} CameraState;

// Finds the kernel's call and starts the thread; asks the camera nothing.
void camera_open(void);
// Stops the pictures, if they come, and the thread.
void camera_close(void);

// How far to go. A step before the pictures' also ends the pictures.
void camera_go(CameraStep step);
const char *camera_step_name(CameraStep step);
bool camera_step_named(const char *name, CameraStep *step);

void camera_read(CameraState *state);
// The state as JSON's fields, without the braces; the length.
size_t camera_describe(char *text, size_t bytes);
// The last small depth picture, millimetres (src/depth.h); its number, or 0 if there is none yet.
uint32_t camera_depth(uint16_t to[DEPTH_ROWS * DEPTH_COLUMNS]);

typedef enum { CAMERA_LOOK_DEPTH, CAMERA_LOOK_COLOUR } CameraLook;

// For the live link: a copy of the next whole picture to come, as the sensor sent it, or false if none came in time.
// camera_look_done gives it back. The table is the one that turns its raw numbers into distances.
bool camera_look(CameraLook what, uint32_t timeout_ms, const uint8_t **picture, uint32_t *bytes, DepthTable *table);
void camera_look_done(void);

#endif
