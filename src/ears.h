// The Kinect's four microphones, by the call of xam's that games use (src/ears.c says where its shape comes from). It asks
// for nothing until it is told to, and keeps no sound: only how loud each microphone is, and whether somebody has clapped twice
// (src/claps.h).

#ifndef APP_EARS_H
#define APP_EARS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What xam gives: the sensor's own mix of its microphones, then each of the four from the left.
enum { EARS_SOUNDS = 5 };

typedef enum {
	EARS_OFF,
	// Whether the console has the microphones, which only asks; then one piece of 16 ms; then one after another. Each does
	// what is before it first.
	EARS_ASK,
	EARS_ONCE,
	EARS_ON,
	EARS_STEPS,
} EarsStep;

typedef struct {
	// Whether xam has the calls; what the thread is to do, and what it does.
	bool known;
	EarsStep goal;
	EarsStep step;
	// What xam says of the microphones, all ones until it was asked, and what it last answered to a request for sound.
	uint32_t there;
	uint32_t result;
	// A request hasn't come back: nothing more is asked until the app starts again.
	bool stuck;
	// The pieces that came, those lost in between by the times they bear, and how long the last one took to come, us.
	uint32_t pieces;
	uint32_t lost;
	uint32_t took_us;
	// How loud each is, smoothed, and the most it was of late, as shares of the loudest there can be.
	float loud[EARS_SOUNDS];
	float peak[EARS_SOUNDS];
	// Whether claps are heard: the sound flows, and a microphone gives some. How often somebody has clapped twice since the app
	// began, when the first clap of the last two was, by clock_seconds, and what became of the last sharp sound.
	bool hears;
	uint32_t pairs;
	double pair_at;
	const char *why;
} EarsState;

void ears_open(void);
// Has the thread rest, and waits a moment for what it has asked for to come back.
void ears_close(void);
void ears_go(EarsStep to);
// Whether the coach's exercise has the player clap, so that two claps need more quiet about them.
void ears_clapping(bool on);
// The same for the live link: "ears" and "off", "ask", "once" or "on". False for anything else.
bool ears_command(const char *name, const char *value);
void ears_read(EarsState *state);
// The state as the inside of a JSON object; the length.
size_t ears_describe(char *text, size_t bytes);

#endif
