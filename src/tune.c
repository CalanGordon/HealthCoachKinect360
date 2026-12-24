#include "tune.h"

#include <string.h>

static struct {
	const char *name;
	volatile uint32_t value;
	uint32_t least;
	uint32_t most;
} tunes[TUNES] = {
	[TUNE_SPEED] = { "speed", 1, 1, 60 },
	[TUNE_TILT_HZ] = { "tilt_hz", 100, 0, 100 },
	[TUNE_CLAP_OVER] = { "clap_over", 18, 6, 60 },
	[TUNE_CLAP_LEAST] = { "clap_least", 99, 0, 99 },
};

uint32_t tune(Tune which)
{
	return tunes[which].value;
}

const char *tune_name(Tune which)
{
	return tunes[which].name;
}

bool tune_set(const char *name, uint32_t value)
{
	for (uint32_t i = 0; i < TUNES; i++) {
		if (strcmp(tunes[i].name, name) == 0 && value >= tunes[i].least && value <= tunes[i].most) {
			tunes[i].value = value;
			return true;
		}
	}
	return false;
}
