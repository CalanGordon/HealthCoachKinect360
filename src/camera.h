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

// The way to the pictures.
typedef enum {
	CAMERA_OFF,
	// Whether the sensor is there and ready, which xam asks the same way; changes nothing.
	CAMERA_STATE,
	// Tells xam that the app uses the Kinect, as every game does; nobody knows whether the camera cares.
	CAMERA_TITLE,
	CAMERA_START,
	// How far away each raw number is, and pictures as the sensor packs them. If either is refused, pictures come all the
	// same.
	CAMERA_TABLE,
	CAMERA_PACKED,
	// The pictures themselves, from here on again and again.
	CAMERA_DEPTH,
	CAMERA_COLOUR,
	CAMERA_STEPS,
} CameraStep;

// Questions beside that way, each asked once, whatever step the camera is at. Nothing needs their answers, which are
// only logged.
typedef enum {
	CAMERA_ASK_NOTHING,
	// Tells xam, as the step does, should the camera say nothing to an app xam doesn't know of.
	CAMERA_ASK_TITLE,
	// The sensor's version; how its two cameras lie to each other; its timing.
	CAMERA_ASK_VERSION,
	CAMERA_ASK_REGISTRATION,
	CAMERA_ASK_TIMING,
	// What became of the pictures, as the driver counts them, and what it last heard from the sensor.
	CAMERA_ASK_COUNTS,
	CAMERA_ASK_EVENT,
	CAMERA_ASKS,
} CameraAsk;

// Of the pictures since the last start.
typedef struct {
	uint32_t pictures;
	// Those the driver numbered but that never came; those passed over because a newer one had come too; and requests
	// that came to nothing.
	uint32_t lost;
	uint32_t skipped;
	uint32_t failed;
	// What the last one held, bytes, and the time from one to the next, smoothed; 0 if none come.
	uint32_t bytes;
	uint32_t gap_us;
} CameraStream;

typedef struct {
	// Whether the kernel has the call; how far the app has gone, which step it is just taking, the same if none, and how far it was
	// asked to go; whether it is at something that might stop the console (camera_marks); and whether a request has kept the thread for
	// so long that it isn't coming back.
	bool known;
	CameraStep step;
	CameraStep taking;
	CameraStep goal;
	bool trying;
	bool hangs;
	// Whether it begins again by itself, and whether xam has taken it that the app uses the Kinect.
	bool keep;
	bool told;
	// A request wasn't finished in time, so nothing new is asked; and whether it was a start or a stop that the driver may
	// still be at. As long as it is, the camera isn't at rest: it would call back an app that has ended.
	bool stuck;
	bool late;
	// What the driver last said of the sensor, one of PSCAM_ABSENT to PSCAM_READY, or all ones before it was asked; and what
	// it last answered.
	uint32_t state;
	uint32_t result;
	// The requests for pictures that the driver has.
	uint32_t out;
	CameraStream depth;
	CameraStream colour;
	// Whether the sensor's own table of distances is in use, and whether the pictures are turned round.
	bool own_table;
	bool turned;
	// The places of the last small picture that say something, and how long it took to make, us.
	uint32_t said;
	uint32_t work_us;
} CameraState;

// For whoever keeps a mark on the disk while something is done that might stop the console, so that the next run knows. The camera's
// own thread calls `before` right before a run's first question to the kernel's call and before it begins with a start, both of which
// it lets be unless that says yes, before a stop and before a word to xam; and `after` once that has gone well: the question has come
// back, pictures have come for 10 s, or the sensor is at rest again and the driver has nothing of the app's. To be told before
// camera_open; without it nothing is called.
void camera_marks(bool (*before)(void), void (*after)(void));

// Finds the kernel's call and starts the thread; asks the camera nothing.
void camera_open(void);
// Ends the pictures, if they come, and the thread. That can take seconds, and up to half a minute with a sensor that
// answers badly: have camera_off say so first, while the app's own picture still moves.
void camera_close(void);

// How far to go. A step before the pictures' also ends the pictures.
void camera_go(CameraStep step);
// Whether it has come to rest after camera_go(CAMERA_OFF).
bool camera_off(void);
// False if the question before hasn't been taken up yet.
bool camera_ask(CameraAsk what);
// Whether to begin again by itself after a step that didn't work, or when the pictures end: off at first, so that a
// request nobody has seen answered yet is made once and no more. How the sensor is may always be asked again.
void camera_keep(bool on);
// Whether the depth pictures come as a looking-glass would show them, and are turned round: nobody has said for certain which
// way this driver gives them.
void camera_turn(bool on);
// The same by name, for the live link: camera <step>, camera-ask <question>, camera-keep on or off, camera-turn on or off.
// False for anything else.
bool camera_command(const char *name, const char *value);

void camera_read(CameraState *state);
// The state as JSON's fields, without the braces; the length.
size_t camera_describe(char *text, size_t bytes);
// The last small depth picture, millimetres (src/depth.h), unless it is the one numbered `after`; its number, or 0 if there
// is none yet; and when it came, on clock_us's clock.
uint32_t camera_depth(uint16_t to[DEPTH_ROWS * DEPTH_COLUMNS], uint32_t after, uint32_t *came_us);
// For one thread alone: the colour picture that came the nearest to a time (src/colour.h), or NULL if none came within a
// twentieth of a second of it. It stays as it is until the thread asks for another one or says that it is done with it. They
// are kept only for as long as somebody asks for them, so the first call finds none.
const uint8_t *camera_colour(uint32_t came_us);
void camera_colour_done(void);

typedef enum { CAMERA_LOOK_DEPTH, CAMERA_LOOK_COLOUR } CameraLook;

// For the live link: a copy of the next whole picture to come, as the sensor sent it, or false if none came in time.
// camera_look_done gives it back. The table is the one that turns its raw numbers into distances.
bool camera_look(CameraLook what, uint32_t timeout_ms, const uint8_t **picture, uint32_t *bytes, DepthTable *table);
void camera_look_done(void);

#endif
