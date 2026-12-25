// Stands in for the console's kernel where src/camera.c is tested on GitHub's machine (tests/camera_test.c): its driver
// for the Kinect's cameras, as those who have read it say that it behaves (src/pscam.h), and the few other calls that the
// camera's code makes. What nobody knows of it can be had either way.
//
// Time is made up: it goes on only while every thread waits, so that minutes pass in no time and always in the same way,
// and only one thread runs at a time.

#ifndef TESTS_DRIVER_H
#define TESTS_DRIVER_H

#include <stdbool.h>
#include <stdint.h>

enum {
	DRIVER_CODES = 64,
	// In `order`, the message to xam.
	DRIVER_XAM = 0xFFFF,
	DRIVER_ORDER = 256,
};

// How it behaves, for the test to change.
typedef struct {
	// For a code: the status it is refused with, from the time after `after` such requests; the status that what it began
	// comes to in the end; whether that never ends; and whether the call itself never returns.
	uint32_t refuses[DRIVER_CODES];
	uint32_t after[DRIVER_CODES];
	uint32_t fails[DRIVER_CODES];
	bool never[DRIVER_CODES];
	bool hangs[DRIVER_CODES];
	uint32_t start_ms;
	uint32_t stop_ms;
	// What the question how the sensor is is refused with while there is none; 0 if the answer is PSCAM_ABSENT. And whether
	// the driver says yes to it but writes nothing.
	uint32_t absent_is;
	bool mute;
	// How long after it got ready the sensor gives no depth.
	uint32_t no_depth_ms;
	// Whether a stop, or a sensor that is gone, leaves the requests for pictures where they are, rather than end them.
	bool keeps;
	// How long after the end of a start the sensor begins to send.
	uint32_t sends_ms;
	// Only every so many requests for a picture come to what `fails` says; 0 for every one.
	uint32_t fails_every;
	// No picture ever comes to its end, though the sensor sends.
	bool silent;
	// Which eight places of every row of a depth picture say nothing: none, the last, as in a sensor's own, or the first, as in
	// one turned round.
	enum { DRIVER_NO_EDGE, DRIVER_LAST_EDGE, DRIVER_FIRST_EDGE } edge;
	bool one_number;
	uint32_t first_number;
	bool empty_table;
	// What xam answers to the message, and whether it never does.
	uint32_t xam_answers;
	bool xam_hangs;
	// Whether the kernel has the camera's call at all, and how many rooms for pictures it has.
	bool no_call;
	uint32_t rooms;
	// How long the camera's thread takes to get going once it is woken.
	uint32_t late_ms;
	// Where the test has it noted that something is tried that might stop the console: the first question of all, a start, a stop or a
	// word to xam without that is wrong. NULL if nobody notes it.
	const bool *marked;
} DriverHabits;

// What has happened, by the pictures' kinds: colour, then depth.
typedef struct {
	uint32_t asked[DRIVER_CODES];
	uint32_t reads[2];
	// The codes in the order they came, but for the state's.
	uint16_t order[DRIVER_ORDER];
	uint32_t ordered;
	// Whether xam has been told that the app uses the Kinect, and how often it was told so.
	bool told;
	uint32_t told_times;
	// The requests for pictures that were out at the last stop.
	uint32_t out_at_stop;
	// The pictures given, those that found no request waiting, and the raw number that the last depth picture is full of.
	uint32_t given[2];
	uint32_t missed[2];
	uint32_t last_raw;
	// What the console mightn't have forgiven; each is printed.
	uint32_t wrong;
} DriverSeen;

extern DriverHabits habits;
extern DriverSeen seen;

// Has the sensor be in one of the states PSCAM_ABSENT to PSCAM_READY; ready since `ms` ago.
void driver_sensor(uint32_t state, uint32_t ms);
uint32_t driver_state(void);
// How many requests for pictures the driver has.
uint32_t driver_out(void);
// How many of the app's blocks it has at all, a start's or a stop's too: were the app to end now, the kernel would call
// back into memory that is gone.
uint32_t driver_left(void);
// The distance that its table has for a raw number, millimetres.
uint16_t driver_mm(uint32_t raw);

// Lets time go on for everyone else.
void driver_wait(uint32_t ms);
// Since the test began.
uint32_t driver_ms(void);

#endif
