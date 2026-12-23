// The live link: a small web server in the app, for its owner's own computer to follow a run and take it over without
// anyone at the console (mac/live.sh). It shows the log, the state and the picture, presses the app's buttons, and
// takes a new build and starts it.
//
// It is off unless link.key lies beside the .xex: the key that the Mac's Keychain also holds, which every request must
// sign with (src/link_proto.h). It answers only addresses of a home network, reaches only this app and the files in
// its own folder, and has no way to read or write memory or to run anything but a whole new build.

#ifndef APP_LINK_H
#define APP_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { LINK_PORT = 8360 };

// What the link may ask the app to do, for the drawing thread to take up between two frames.
typedef enum {
	LINK_ASKS_NOTHING,
	// End, back to Aurora.
	LINK_ASKS_EXIT,
	// Start the same build again.
	LINK_ASKS_RELAUNCH,
	// Start the build that has just arrived (link_image).
	LINK_ASKS_UPDATE,
	// Try the guard: a fault of the app's own, or a frame that never ends.
	LINK_ASKS_FAULT,
	LINK_ASKS_STALL,
} LinkAsk;

typedef struct {
	// Whether there is a key, so the link is on; whether it listens; and the console's address, "" until there is one.
	bool on;
	bool listening;
	char address[16];
	uint32_t requests;
	uint32_t refused;
	// When a signed-in request last came, on clock_seconds, or 0.
	double last_at;
} LinkState;

typedef struct {
	// Fills in the app's part of the state: JSON fields, each after a comma, such as ,"screen":"home".
	size_t (*state)(char *text, size_t bytes);
	// A command of the app's own from POST /do?<name>=<value>; false if there is none of that name.
	bool (*command)(const char *name, const char *value);
} LinkHooks;

void link_start(const char *build, const LinkHooks *hooks);
void link_stop(void);
void link_read(LinkState *state);
// What was last asked, once: the next call gives LINK_ASKS_NOTHING.
LinkAsk link_asked(void);
// The .xex LINK_ASKS_UPDATE is about.
const char *link_image(void);

#endif
