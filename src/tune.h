// Numbers the live link can change while the app runs, to try something without a new build. Read them as often as
// wanted, from any thread.

#ifndef APP_TUNE_H
#define APP_TUNE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
	// How many times as fast as real time a workout's clock runs, for checking one from the Mac.
	TUNE_SPEED,
	// How often the sensor's accelerometer is read, times a second; 0 for never.
	TUNE_TILT_HZ,
	TUNES,
} Tune;

uint32_t tune(Tune which);
const char *tune_name(Tune which);
// False for a name it doesn't know or a number out of the setting's range.
bool tune_set(const char *name, uint32_t value);

#endif
