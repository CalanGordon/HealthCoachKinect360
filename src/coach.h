// The coach itself: which screen is up, what the buttons do there and what comes of it. It knows nothing of the
// console: once a frame src/main.c tells it the time, the buttons and what the Kinect says, and does what it asks for;
// src/screens.c draws it. No xsdk call in it, so GitHub's machine plays it through (tests/coach_test.c).

#ifndef APP_COACH_H
#define APP_COACH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "draw.h"
#include "plan.h"
#include "player.h"
#include "pulse.h"
#include "session.h"
#include "stage.h"
#include "store.h"
#include "synth.h"

typedef enum {
	SCREEN_HOME,
	SCREEN_DETAIL,
	SCREEN_PLAYER,
	SCREEN_DONE,
	SCREEN_PULSE,
	SCREEN_PROGRESS,
	SCREEN_SETTINGS,
	SCREEN_KINECT,
	SCREENS,
} Screen;

// What the Kinect says, as far as an app like this one may ask it.
typedef struct {
	// Asked yet, plugged in, and ready.
	bool known;
	bool plugged;
	bool ready;
	int32_t angle;
	uint32_t reads;
	// Landings its accelerometer has felt since the app began; how far it strays from rest now, and what counts as one.
	uint32_t thuds;
	float stray;
	float threshold;
	// How far it strayed of late, the oldest first.
	const float *strays;
	uint32_t stray_count;
} CoachKinect;

// What the Kinect's microphones hear: whether they listen for claps; how often somebody has clapped twice since the app began;
// and when the first clap of the last two was, on the clock of `now`.
typedef struct {
	bool on;
	uint32_t pairs;
	double began;
} CoachClaps;

// How far the Kinect's camera has come, for the words that stand where its picture isn't: it is off; it sends, but nobody asks for
// its pictures; it is on its way back to being off; it has been asked for them, but none has come yet, or only the first ones, in
// which there is nothing for some seconds; they came and have stopped; or it doesn't answer.
typedef enum {
	COACH_CAMERA_OFF,
	COACH_CAMERA_IDLE,
	COACH_CAMERA_STOPPING,
	COACH_CAMERA_STARTING,
	COACH_CAMERA_STOPPED,
	COACH_CAMERA_SILENT,
	COACH_CAMERAS,
} CoachCamera;

typedef struct {
	// Seconds since the last frame; on a clock that only goes forward; and how many times as fast a workout runs, for
	// trying one out.
	double passed;
	double now;
	uint32_t speed;
	When when;
	// PAD_* bits: gone down since the last frame, and the directions again and again while held.
	uint16_t pressed;
	uint16_t repeated;
	bool pad_connected;
	bool guide_open;
	CoachKinect kinect;
	CoachClaps claps;
	// What the Kinect's cameras see, or NULL while no pictures come, and how far the camera is then; whether that is somebody drawn;
	// and whether the player isn't to be seen in their own colours now, as this frame leaves the console.
	const PlayerView *player;
	CoachCamera camera;
	bool drawn;
	bool pale;
	// Whether the live link is on, and in use.
	bool link_on;
	bool link_used;
} CoachInput;

typedef struct {
	// A bit for each SOUND_* to play, and the music to be heard.
	uint32_t sounds;
	Music music;
	bool resting;
	// The motors, 0 to 1, for so long.
	float shake_low;
	float shake_high;
	uint32_t shake_ms;
	// The store has changed; the user wants to leave.
	bool keep;
	bool leave;
	// Two claps did what Start does; and whether the exercise under way has the player clap.
	bool clapped;
	bool clapping;
	// What the player is to be watched for; and whether the Kinect should look at the room as if for the first time.
	PlayerTask task;
	bool look_again;
} CoachOutput;

// What a run hands to the next one, if the app has to start again.
typedef struct {
	uint32_t magic;
	uint32_t screen;
	uint32_t workout;
	int32_t level;
	uint32_t step;
	uint32_t worked;
	uint32_t choice;
	uint32_t practice;
	uint32_t reps;
} CoachResume;

typedef enum { MENU_CARRY_ON, MENU_SKIP, MENU_AGAIN, MENU_END, MENU_ITEMS } MenuItem;
typedef enum { SETTING_MUSIC, SETTING_SOUNDS, SETTING_RUMBLE, SETTING_CAMERA, SETTING_VIEW, SETTING_KINECT, SETTINGS } Setting;

enum {
	COACH_MOVES_MAX = 16,
	COACH_NOTE_BYTES = 80,
};
// What is counted on the Kinect's own page.
#define COACH_TRIED MOVE_SQUAT

typedef struct {
	Store store;
	CoachInput input;
	Screen screen;
	// Since the screen came up, and since the coach began, seconds.
	double screen_age;
	double age;
	Stage stage;
	// The colour of it all, going over to the one wanted.
	uint32_t accent;
	// Home: which workout is picked, 0 for the first, and where the marker is on its way there; what the coach advises.
	uint32_t choice;
	float choice_at;
	Advice advice;
	// Whether it asks if the user really wants to leave; and since when they have said so, on the coach's age, or 0.
	bool leaving;
	double leave_age;
	// A workout's own page: which, how hard, what that comes to, each of its moves once, and the one being shown.
	WorkoutId workout;
	int level;
	Plan plan;
	MoveId moves[COACH_MOVES_MAX];
	uint32_t move_count;
	uint32_t move_at;
	double move_age;
	// The workout under way. Its menu is open while it stands still.
	Session session;
	bool menu_open;
	double menu_age;
	uint32_t menu;
	float menu_at;
	// Landings felt in moves that jump, and when the last one was, on the coach's age.
	uint32_t landings;
	double landing_age;
	uint32_t thuds_before;
	bool breathing_in;
	// How often two claps had been heard a frame ago; and when a button was last pressed or the screen last changed, on the
	// input's clock.
	uint32_t pairs_before;
	double touched;
	// Which go at a move the Kinect counts, and the step it is of and how far that had come, to tell when another begins;
	// the repetitions seen in it, when the last one was, and how many the Kinect last spoke of; and those of the goes before.
	uint32_t turn;
	uint32_t turn_step;
	double turn_elapsed;
	uint32_t reps;
	double rep_age;
	uint32_t counted;
	uint32_t reps_before;
	// For how many seconds the player has held the pose, or kept the exercise up, as it should be; how many tries that weren't one
	// the Kinect last spoke of; and what to tell them, or NULL, until the coach is so old.
	float held;
	uint32_t missed;
	const char *say;
	double say_until;
	// How much of the player's own picture there is, 0 to 1, and the place on the floor it is drawn about; how much of the light
	// behind them, which comes once it is sure that they are there and fades after them, and how much of their bones, which are there only
	// while they are somebody's as far as can be told; how far the picture has gone over to where
	// it is for a move that both lie down for, and farther up for one that the coach reaches up in.
	float seen_share;
	Vec seen_at;
	float there_share;
	float known_share;
	float lying_share;
	float raised_share;
	// How much of the corner that shows what the Kinect sees there is, for which the countdown makes room; whether the Kinect's
	// page shows the player as in a mirror instead; and whether the camera is off as it may have stopped the run before.
	float view_share;
	bool mirror_shown;
	bool camera_blamed;
	// How it went, and how it felt.
	Done result;
	Feel feel;
	// The pulse being counted.
	PulseTaps taps;
	double tap_age;
	bool pulse_after;
	uint32_t pulse_kept;
	uint32_t setting;
	float setting_at;
	// The landings before the Kinect's page was opened or set back.
	uint32_t thuds_from;
	// A word at the top for a few seconds.
	char note[COACH_NOTE_BYTES];
	double note_left;
	// While it practises, nothing is kept: the store as it was before, for afterwards.
	bool practice;
	Store before;
} Coach;

// `kept` is what the store's file holds, or NULL; `resume` what the run before handed over, or NULL.
void coach_open(Coach *coach, const char *kept, const CoachResume *resume, const CoachInput *input);
void coach_step(Coach *coach, const CoachInput *input, CoachOutput *output);
void coach_resume(const Coach *coach, CoachResume *resume);
// Something to do from the live link (mac/live.sh do); coach_knows says whether there is a command of that name at all.
bool coach_command(Coach *coach, const char *name, const char *value, CoachOutput *output);
bool coach_knows(const char *name);
// The coach's part of the app's state as JSON fields, each after a comma.
size_t coach_state(const Coach *coach, char *text, size_t bytes);
const char *screen_name(Screen screen);
// Whether the exercise under way has the player clap.
bool coach_claps(const Coach *coach);
// What to tell the player of how they do the exercise, in few words, and how much of it still shows, 0 to 1; NULL for nothing.
const char *coach_says(const Coach *coach, float *share);
// Whether what the Kinect sees is in a corner of the screen now, or on its way there or away.
bool coach_shows_view(const Coach *coach);

// The workout at a place in the home screen's list.
WorkoutId coach_listed(uint32_t place);
enum { COACH_LISTED = WORKOUTS - 1 };

// src/screens.c: the whole picture.
void screens_draw(const Coach *coach, DrawList *list);

#endif
