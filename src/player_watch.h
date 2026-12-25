// The player, watched on a thread of its own: it takes one small depth picture after another from the Kinect's camera
// (src/camera.h), has src/player.c make of it what the coach is to know, and hands that over. Where the live link asks for
// it the pictures are those of somebody drawn (src/film.h), which tries all of this out, on the console and at its own
// speed, without a request to the camera.

#ifndef APP_PLAYER_WATCH_H
#define APP_PLAYER_WATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "player.h"

void player_watch_start(void);
void player_watch_stop(void);

// What to look for from the next picture on, and to learn the room and the floor again.
void player_watch_set(const PlayerTask *task);
void player_watch_forget_room(void);
// What the last picture says, for the drawing thread alone: it stays as it is until the next call. NULL while none come.
const PlayerView *player_watch_see(void);
// Whether that is of somebody drawn, rather than of whoever stands before the Kinect.
bool player_watch_drawn(void);

// For the live link: "drawn", on, off, or badly for somebody drawn who goes only a little of the coach's way; "own-colours", on,
// off or again: whether the player is seen in their own colours, off at first, and that how the two lenses lie is to be found
// anew; and "drawn-colours", on or off: whether somebody drawn has colours, too. False for anything else.
bool player_watch_command(const char *name, const char *value);
// The state as JSON's fields, without the braces; the length.
size_t player_watch_describe(char *text, size_t bytes);

#endif
