// Plays the coach through on GitHub's machine: whole workouts, its other screens, a restart half way, and a long while
// of buttons pressed at random, drawing as it goes.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/coach.h"
#include "../src/film.h"
#include "../src/font.h"
#include "../src/font_data.h"
#include "../src/pad.h"
#include "../src/player.h"
#include "../src/put.h"
#include "../src/ui.h"

static unsigned passed;
static unsigned failed;
static Coach coach;
static CoachInput input;
static DrawList list;
// What the Kinect has seen of somebody.
static PlayerView view;
// What the coach last had them do.
static PlayerTask task;
static bool look_again;
// What has been asked for since the last look.
static uint32_t sounds;
static bool kept;
static bool left;
static uint32_t shakes;

static void check(bool good, const char *what)
{
	if (good) {
		passed++;
		return;
	}
	failed++;
	printf("FAIL: %s\n", what);
}

static void forget(void)
{
	sounds = 0;
	kept = false;
	left = false;
	shakes = 0;
}

static CoachOutput frame(uint16_t pressed, double seconds)
{
	input.passed = seconds;
	input.now += seconds;
	input.pressed = pressed;
	input.repeated = pressed & PAD_DIRECTIONS;
	CoachOutput output;
	coach_step(&coach, &input, &output);
	sounds |= output.sounds;
	kept = kept || output.keep;
	left = left || output.leave;
	shakes += output.shake_ms > 0;
	task = output.task;
	look_again = look_again || output.look_again;
	return output;
}

static void press(uint16_t buttons)
{
	(void)frame(buttons, 1.0 / 60.0);
	for (int i = 0; i < 6; i++)
		(void)frame(0, 1.0 / 60.0);
}

// Every letter must stay where a television shows it, and everything must fit the list.
static void look(const char *where)
{
	screens_draw(&coach, &list);
	char what[160];
	(void)put(what, sizeof what, "%s: %u triangles found no room", where, (unsigned)list.dropped);
	check(list.dropped == 0, what);
	float x0 = 640.0f;
	float x1 = 640.0f;
	float y0 = 360.0f;
	float y1 = 360.0f;
	for (uint32_t i = 0; i < list.command_count; i++) {
		// The player's own picture lies among the letters, and may reach beyond.
		const DrawCommand *const command = &list.commands[i];
		const uint32_t end = command->kind == DRAW_LETTERS ? command->first + command->count : command->first;
		for (uint32_t k = command->first; k < end; k++) {
			x0 = fminf(x0, list.letters[k].x);
			x1 = fmaxf(x1, list.letters[k].x);
			y0 = fminf(y0, list.letters[k].y);
			y1 = fmaxf(y1, list.letters[k].y);
		}
	}
	(void)put(what, sizeof what, "%s: letters from %.0f, %.0f to %.0f, %.0f", where, (double)x0, (double)y0, (double)x1, (double)y1);
	check(x0 >= UI_LEFT - 4 && x1 <= UI_RIGHT + 4 && y0 >= 30.0f && y1 <= 690.0f, what);
	for (uint32_t i = 0; i < list.corner_count; i++) {
		if (!isfinite(list.corners[i].x) || !isfinite(list.corners[i].y)) {
			(void)put(what, sizeof what, "%s: a corner is nowhere", where);
			check(false, what);
			break;
		}
	}
}

static void start_over(const char *text)
{
	input = (CoachInput){ .now = 1000.0, .speed = 1, .when = { day_of(2026, 12, 23), 15 * 60 }, .pad_connected = true };
	input.kinect = (CoachKinect){ .known = true, .plugged = true, .ready = true, .threshold = 4.0f };
	coach_open(&coach, text, NULL, &input);
	forget();
}

static void test_workout(void)
{
	start_over(NULL);
	check(coach.screen == SCREEN_HOME && coach.workout == WORKOUT_WAKE_UP, "the first day begins with a soft workout");
	look("home, new");
	input.pad_connected = false;
	press(0);
	look("home, with the controller off");
	input.pad_connected = true;
	for (int i = 0; i < COACH_LISTED; i++) {
		press(PAD_DOWN);
		look(workout_get(coach.workout)->name);
	}
	check(coach.workout == WORKOUT_WAKE_UP, "the list goes round");
	press(PAD_DOWN);
	press(PAD_A);
	check(coach.screen == SCREEN_DETAIL && coach.workout == WORKOUT_FULL_BODY, "A opens the one picked");
	const uint32_t before = coach.plan.seconds;
	press(PAD_RIGHT);
	press(PAD_RIGHT);
	check(coach.level == 2 && coach.plan.seconds != before, "a level changes the workout");
	look("detail");
	forget();
	press(PAD_A);
	check(coach.screen == SCREEN_PLAYER && kept && coach.store.level[WORKOUT_FULL_BODY] == 2, "A starts it at that level");
	forget();
	// Through all of it, a few times as fast, with a look now and then.
	input.speed = 6;
	uint32_t frames = 0;
	bool rested = false;
	bool drove = false;
	while (coach.screen == SCREEN_PLAYER && frames < 200000) {
		const CoachOutput output = frame(0, 1.0 / 60.0);
		rested = rested || (output.music == MUSIC_DRIVE && output.resting);
		drove = drove || (output.music == MUSIC_DRIVE && !output.resting);
		if (move_get(session_step(&coach.session)->move)->jumps && frames % 40 == 0)
			input.kinect.thuds++;
		if (frames++ % 90 == 0)
			look("player");
	}
	const uint32_t wanted = 1u << SOUND_COUNT | 1u << SOUND_GO | 1u << SOUND_REST | 1u << SOUND_DONE | 1u << SOUND_HALF;
	check((sounds & wanted) == wanted && shakes > 10 && rested && drove, "it sounds, shakes and plays along");
	check(coach.screen == SCREEN_DONE && kept && coach.store.done_count == 1, "it ends, and is kept at once");
	check(coach.store.done[0].whole && coach.store.done[0].feel == FEEL_NONE && coach.store.done[0].moves == coach.session.plan.moves,
		"all of it counts");
	input.speed = 1;
	for (int i = 0; i < 40; i++) {
		(void)frame(0, 0.1);
		look("done");
	}
	press(PAD_RIGHT);
	press(PAD_RIGHT);
	forget();
	press(PAD_A);
	check(coach.screen == SCREEN_HOME && kept && coach.store.done[0].feel == FEEL_HARD && coach.store.level[WORKOUT_FULL_BODY] == 1,
		"too hard makes the next one easier");
	check(coach.advice.workout == WORKOUT_STRETCH && coach.workout == WORKOUT_STRETCH, "and a stretch is next");
	look("home, after a workout");
}

static void test_menu(void)
{
	start_over(NULL);
	press(PAD_A);
	press(PAD_A);
	for (int i = 0; i < 60; i++)
		(void)frame(0, 0.1);
	press(PAD_A);
	const double at = coach.session.elapsed;
	const double stood = coach.stage.shown;
	check(coach.menu_open, "A pauses");
	for (int i = 0; i < 100; i++)
		(void)frame(0, 0.1);
	check(coach.session.elapsed == at && coach.stage.shown == stood, "nothing moves while it stands still");
	look("menu");
	press(PAD_B);
	check(!coach.menu_open && coach.session.elapsed > at, "B carries on");
	const uint32_t step = coach.session.step;
	press(PAD_RIGHT);
	check(coach.session.step == step + 1, "right skips");
	press(PAD_START);
	press(PAD_DOWN);
	press(PAD_A);
	check(coach.session.step == step + 2 && !coach.menu_open, "so does the menu");
	input.guide_open = true;
	press(0);
	check(coach.menu_open, "the Guide pauses it");
	input.guide_open = false;
	press(PAD_UP);
	press(PAD_A);
	check(coach.screen == SCREEN_HOME && coach.store.done_count == 0, "one ended at once doesn't count");
	press(PAD_A);
	press(PAD_A);
	for (int i = 0; i < 600; i++)
		(void)frame(0, 0.1);
	press(PAD_B);
	press(PAD_UP);
	press(PAD_A);
	check(coach.screen == SCREEN_DONE && coach.store.done_count == 1 && !coach.store.done[0].whole, "one ended early counts in part");
	look("done, in part");
	press(PAD_B);
	check(coach.screen == SCREEN_HOME && coach.store.done[0].feel == FEEL_NONE, "B keeps it without a word");

	// "Start this move again" means this one, also when it has only just begun, as it has after a restart.
	CoachOutput output = { .sounds = 0 };
	check(coach_command(&coach, "start", "full-body", &output) && coach_command(&coach, "step", "5", &output), "a move that has just begun");
	press(0);
	press(PAD_A);
	press(PAD_DOWN);
	press(PAD_DOWN);
	press(PAD_A);
	check(coach.session.step == 5 && !coach.menu_open, "it begins again, and not the one before");
	CoachResume resume;
	coach_resume(&coach, &resume);
	coach_open(&coach, NULL, &resume, &input);
	press(PAD_DOWN);
	press(PAD_DOWN);
	press(PAD_A);
	check(coach.session.step == 5 && !coach.menu_open, "nor after a restart");
}

// Two claps come to be known, of which the first was so many seconds ago.
static bool clap_twice(double ago)
{
	input.claps.pairs++;
	input.claps.began = input.now - ago;
	const CoachOutput output = frame(0, 1.0 / 60.0);
	for (int i = 0; i < 6; i++)
		(void)frame(0, 1.0 / 60.0);
	return output.clapped;
}

static void wait_seconds(double seconds)
{
	for (double left_over = seconds; left_over > 0.0; left_over -= 1.0 / 60.0)
		(void)frame(0, 1.0 / 60.0);
}

// Whether a letter's three corners at `at` stand in a list just so.
static bool same_letters(const DrawList *one, uint32_t at, const DrawList *other)
{
	for (uint32_t i = 0; i + 3 <= other->letter_count; i += 3) {
		if (memcmp(&one->letters[at], &other->letters[i], 3 * sizeof(DrawLetter)) == 0)
			return true;
	}
	return false;
}

// The screen says what claps do while somebody listens for them, and only then, and over nothing else that is written there.
static void look_at_claps(const char *where)
{
	static DrawList without;
	char what[160];
	input.claps.on = false;
	(void)frame(0, 0.0);
	screens_draw(&coach, &without);
	input.claps.on = true;
	(void)frame(0, 0.0);
	look(where);
	float x0 = 1e9f;
	float x1 = -1e9f;
	float y0 = 1e9f;
	float y1 = -1e9f;
	uint32_t new = 0;
	for (uint32_t i = 0; i + 3 <= list.letter_count; i += 3) {
		if (same_letters(&list, i, &without))
			continue;
		new++;
		for (uint32_t k = i; k < i + 3; k++) {
			x0 = fminf(x0, list.letters[k].x);
			x1 = fmaxf(x1, list.letters[k].x);
			y0 = fminf(y0, list.letters[k].y);
			y1 = fmaxf(y1, list.letters[k].y);
		}
	}
	(void)put(what, sizeof what, "%s: %u triangles of letters more, from %.0f, %.0f to %.0f, %.0f", where, (unsigned)new,
		(double)x0, (double)y0, (double)x1, (double)y1);
	check(new >= 2 * 15 && list.letter_count == without.letter_count + 3 * new, what);
	bool alone = true;
	for (uint32_t i = 0; i < without.letter_count; i++)
		alone = alone && !(without.letters[i].x > x0 - 8.0f && without.letters[i].x < x1 + 8.0f && without.letters[i].y > y0 &&
			without.letters[i].y < y1);
	(void)put(what, sizeof what, "%s: what claps do is written over something", where);
	check(alone, what);
}

static void test_claps(void)
{
	start_over(NULL);
	input.claps = (CoachClaps){ .on = true, .pairs = 7 };
	coach_open(&coach, NULL, NULL, &input);
	wait_seconds(2.0);
	check(coach.screen == SCREEN_HOME && !clap_twice(0.8) && coach.screen == SCREEN_HOME, "claps do nothing at home");
	CoachOutput output = { .sounds = 0 };
	check(coach_command(&coach, "open", "cardio", &output), "a workout's page");
	press(PAD_RIGHT);
	check(!clap_twice(0.8) && coach.screen == SCREEN_DETAIL, "nor right after a button");
	wait_seconds(3.0);
	look_at_claps("detail, listening");
	check(coach.screen == SCREEN_DETAIL, "nor by themselves");
	check(clap_twice(0.8) && coach.screen == SCREEN_PLAYER && !coach.menu_open, "two claps start the workout");
	check(!clap_twice(0.8) && !coach.menu_open, "two more right after that don't count");
	wait_seconds(2.0);
	look_at_claps("ready, listening");
	check(clap_twice(0.8) && coach.menu_open, "two claps pause it");
	wait_seconds(1.0);
	press(PAD_UP);
	check(coach.menu == MENU_END, "whatever is marked");
	wait_seconds(2.0);
	look_at_claps("menu, listening");
	check(clap_twice(0.8) && coach.screen == SCREEN_PLAYER && !coach.menu_open, "two more carry on");
	wait_seconds(2.0);
	input.claps.on = false;
	check(!clap_twice(0.8) && !coach.menu_open, "none count while nobody listens");
	input.claps.on = true;
	check(!frame(0, 1.0 / 60.0).clapped && !coach.menu_open, "nor later");
	input.guide_open = true;
	wait_seconds(2.0);
	check(!clap_twice(0.8) && coach.menu_open, "nor under the Guide");
	input.guide_open = false;
	press(PAD_B);
	wait_seconds(2.0);
	// The controller is off, and the words for that are longer.
	input.pad_connected = false;
	bool told = false;
	bool right = true;
	for (uint32_t step = 0; step < coach.session.plan.count; step++) {
		char text[16];
		(void)put(text, sizeof text, "%u", (unsigned)step);
		check(coach_command(&coach, "step", text, &output), "a step of it");
		const Step *const now = &coach.session.plan.steps[step];
		const bool claps_there = now->kind == STEP_WORK && (now->move == MOVE_JACKS || now->move == MOVE_STEP_TOUCH);
		right = right && frame(0, 1.0 / 60.0).clapping == claps_there;
		if (claps_there && !told)
			look_at_claps("an exercise that claps, listening");
		told = told || claps_there;
	}
	check(right && told, "it is told which exercises clap");
}

static void test_others(void)
{
	start_over(NULL);
	press(PAD_B);
	look("leaving");
	press(PAD_B);
	check(!left && !coach.leaving, "B twice stays");
	press(PAD_BACK);
	press(PAD_A);
	check(left, "A leaves");

	start_over(NULL);
	press(PAD_X);
	check(coach.screen == SCREEN_PROGRESS, "X shows the progress");
	look("progress, empty");
	press(PAD_B);
	press(PAD_Y);
	check(coach.screen == SCREEN_PULSE, "Y counts a pulse");
	look("pulse, empty");
	// 75 a minute.
	for (int i = 0; i < PULSE_TAPS_WANTED; i++) {
		(void)frame(PAD_A, 0.05);
		look("pulse");
		for (int more = 0; more < 15; more++)
			(void)frame(0, 0.05);
	}
	check(kept && coach.store.pulse_count == 1 && coach.store.pulses[0].bpm == 75 && !coach.store.pulses[0].after,
		"a pulse is counted and kept");
	press(PAD_B);
	press(PAD_START);
	check(coach.screen == SCREEN_SETTINGS && frame(0, 0.01).music != MUSIC_NONE, "Start opens the settings, and music is heard there");
	look("settings");
	forget();
	press(PAD_RIGHT);
	press(PAD_RIGHT);
	check(coach.store.music == 3 && kept, "right is louder, up to a point");
	press(PAD_DOWN);
	press(PAD_LEFT);
	press(PAD_LEFT);
	press(PAD_LEFT);
	check(coach.store.sounds == 0, "left is quieter, down to nothing");
	press(PAD_DOWN);
	press(PAD_A);
	check(!coach.store.rumble, "A turns the rumble off");
	press(PAD_DOWN);
	press(PAD_A);
	check(coach.screen == SCREEN_KINECT, "the Kinect has a page of its own");
	static float strays[180];
	for (int i = 0; i < 180; i++)
		strays[i] = i % 40 < 3 ? 9.0f : 1.0f;
	input.kinect.strays = strays;
	input.kinect.stray_count = 180;
	input.kinect.thuds += 3;
	press(0);
	look("kinect");
	check(input.kinect.thuds - coach.thuds_from == 3 && sounds & 1u << SOUND_THUD, "landings are counted and heard");
	press(PAD_X);
	check(input.kinect.thuds == coach.thuds_from, "X counts from zero");
	press(PAD_B);
	press(PAD_B);
	check(coach.screen == SCREEN_HOME, "B goes back, and back");
}

// Somebody drawn stands before the Kinect for a second, so far away.
static void see_somebody(float away)
{
	static Film film;
	static Player player;
	static uint16_t mm[OUTLINE_PLACES];
	film_start(&film);
	film.scene.away = away;
	player_start(&player);
	for (int i = 0; i < 30; i++) {
		Skeleton placed;
		film_next(&film, 1.0 / 30.0, mm, &placed);
		player_take(&player, mm, scene_up(&film.scene), 1.0f / 30.0f, &view);
	}
	check(view.stand == PLAYER_WELL && view.body.found, "somebody drawn is seen");
}

// Paints them in colours of their own, as src/skin.c does, or takes those away.
static void paint(bool on)
{
	view.mirror.own = on ? 1.0f : 0.0f;
	view.mirror.coloured = on;
	for (uint32_t i = 0; i < OUTLINE_PLACES; i++)
		view.mirror.rgb[i] = 0x00405060;
	for (uint32_t i = 0; i < MIRROR_DOTS_DOWN * MIRROR_DOTS_ACROSS; i++)
		view.mirror.dots[i] = 0x00405060 + i % 64;
}

// Whether the frame that was drawn last holds their picture, and needs no more of it than the rows that are given to the GPU.
static bool holds_picture(void)
{
	uint32_t parts = 0;
	uint32_t beyond = 0;
	for (uint32_t i = 0; i < list.command_count; i++) {
		const DrawCommand *const command = &list.commands[i];
		if (command->kind != DRAW_RED && command->kind != DRAW_GREEN && command->kind != DRAW_BLUE)
			continue;
		parts++;
		for (uint32_t k = command->first; k < command->first + command->count; k++) {
			const float row = list.letters[k].v * DRAW_PICTURE_HEIGHT;
			beyond += row < (float)list.picture_first + 0.5f || row > (float)list.picture_last - 0.5f;
		}
	}
	return parts == 3 && beyond == 0 && list.picture == view.mirror.dots;
}

// The tracker's answer to what the coach asks, as if they had done it so often by now.
static void answer(uint32_t count)
{
	view.turn = task.turn;
	view.counts = task.move != MOVE_NONE && move_get(task.move)->reps > 0;
	view.count = count;
}

static void test_seen(void)
{
	start_over(NULL);
	press(0);
	check(task.move == MOVE_NONE && !task.counting, "nobody is watched for anything at home");
	input.player = &view;
	CoachOutput output = { .sounds = 0 };
	check(coach_command(&coach, "start", "full-body", &output) && coach_command(&coach, "step", "5", &output), "a workout, seen");
	press(0);
	check(task.move == session_step(&coach.session)->move && task.counting, "the move under way is counted");
	const uint32_t first = task.turn;
	answer(0);
	look("seen, before the first");
	forget();
	answer(1);
	press(0);
	check(coach.reps == 1 && sounds & 1u << SOUND_TAP, "a repetition is told, and heard");
	answer(7);
	press(0);
	look("seen, seven times");
	check(coach.reps == 7, "seven of them");
	press(PAD_A);
	check(!task.counting && task.turn == first, "nothing is counted while it stands still");
	look("seen, paused");
	press(PAD_A);
	check(task.counting && task.turn == first && coach.reps == 7, "and then goes on from there");
	// On to the rest, where the next move is got ready for, and the count stands; then the next one, from nothing.
	press(PAD_RIGHT);
	check(session_step(&coach.session)->kind == STEP_REST && !task.counting && task.move == session_step(&coach.session)->move &&
		task.turn == first && coach.reps == 7, "a rest shows what was done");
	look("seen, at rest");
	press(PAD_RIGHT);
	check(task.counting && task.turn != first && coach.reps == 0 && coach.reps_before == 7, "the next move begins at nothing");
	press(0);
	check(coach.reps == 0, "what was counted of the move before isn't this one's");
	answer(3);
	press(0);
	const uint32_t second = task.turn;
	for (int i = 0; i < 30; i++)
		(void)frame(0, 0.1);
	press(PAD_LEFT);
	check(task.turn != second && coach.reps == 0 && coach.reps_before == 10, "the same move from its start is another go");
	for (int i = 0; i < 300; i++)
		(void)frame(0, 0.1);
	(void)coach_command(&coach, "pause", "", &output);
	press(PAD_UP);
	press(PAD_A);
	check(coach.screen == SCREEN_DONE && coach.reps_before + coach.reps == 10, "all of them are told at the end");
	look("seen, done");

	// Every way to stand, on every screen that says so.
	for (int stand = 0; stand < PLAYER_STANDS; stand++) {
		view.stand = (PlayerStand)stand;
		(void)coach_command(&coach, "screen", "kinect", &output);
		for (int i = 0; i < 30; i++)
			(void)frame(0, 1.0 / 60.0);
		look(player_stand_name(view.stand));
		(void)coach_command(&coach, "start", "core", &output);
		(void)coach_command(&coach, "step", "3", &output);
		for (int i = 0; i < 30; i++)
			(void)frame(0, 1.0 / 60.0);
		look(player_stand_name(view.stand));
	}
	view.stand = PLAYER_WELL;
	(void)coach_command(&coach, "screen", "kinect", &output);
	press(0);
	check(task.move == COACH_TRIED && task.counting, "the Kinect's page counts squats");
	answer(4);
	press(0);
	check(coach.reps == 4, "four of them");
	const uint32_t before = task.turn;
	press(PAD_X);
	check(coach.reps == 0 && task.turn != before, "X counts from zero");
	look_again = false;
	press(PAD_Y);
	check(look_again, "Y has it look at the room again");
	look("seen, a note");
	input.player = NULL;
	for (int i = 0; i < 60; i++)
		(void)frame(0, 1.0 / 60.0);
	look("no longer seen");
	input.player = &view;
	for (int linked = 0; linked < 2; linked++) {
		input.link_on = linked == 1;
		(void)coach_command(&coach, "screen", "kinect", &output);
		press(0);
		look(linked ? "kinect, seen and linked" : "kinect, seen");
		(void)coach_command(&coach, "screen", "settings", &output);
		press(0);
		look(linked ? "settings, seen and linked" : "settings, seen");
	}
	input.link_on = false;
	// A restart on the Kinect's page counts there as before.
	(void)coach_command(&coach, "screen", "kinect", &output);
	CoachResume resume;
	coach_resume(&coach, &resume);
	coach_open(&coach, NULL, &resume, &input);
	press(0);
	check(coach.screen == SCREEN_KINECT && task.counting && task.move == COACH_TRIED && task.turn > 0, "a restart goes on counting");
}

// The screen as it is with what the coach has been told since.
static void draw_now(DrawList *to)
{
	(void)frame(0, 0.0);
	screens_draw(&coach, to);
}

static bool same_shapes(const DrawList *one, const DrawList *other)
{
	return one->corner_count == other->corner_count && one->letter_count == other->letter_count &&
		memcmp(one->corners, other->corners, one->corner_count * sizeof one->corners[0]) == 0;
}

// The light behind the player, all that a frame in their colours has of shapes besides, has so many corners.
enum { LIGHT = 48 * 7 * 3 };

// From which corner on a list that has the light differs from one that hasn't.
static uint32_t light_from(const DrawList *own, const DrawList *pale)
{
	uint32_t at = 0;
	while (at < pale->corner_count && memcmp(&own->corners[at], &pale->corners[at], sizeof own->corners[0]) == 0)
		at++;
	return at;
}

// How strong it is, 0 to 255, in a list that has it from its corner `at` on.
static uint32_t light_at(const DrawList *of, uint32_t at)
{
	return of->corners[at].argb >> 24;
}

// It comes before the coach, whose hands may be raised into it, and flares up as a repetition is counted.
static void look_at_light(const DrawList *own, const DrawList *pale, bool beside_coach)
{
	const uint32_t at = light_from(own, pale);
	check(own->corner_count == pale->corner_count + LIGHT && light_at(own, at) > 60, "a light is behind them");
	if (own->corner_count < at + LIGHT)
		return;
	if (beside_coach) {
		static DrawList figure;
		draw_start(&figure);
		stage_draw(&coach.stage, &figure);
		check(figure.corner_count > 1000 && own->corner_count >= at + LIGHT + figure.corner_count &&
			memcmp(&own->corners[at + LIGHT], figure.corners, figure.corner_count * sizeof figure.corners[0]) == 0, "and behind the coach");
	}
	answer(view.count + 1);
	static DrawList counted;
	draw_now(&counted);
	check(light_at(&counted, at) > light_at(own, at) + 50, "it flares up with a repetition");
}

// It comes once it is sure that somebody is there, whether for the first time or again, and goes with them: either little by little.
static void look_at_coming(void)
{
	enum { COMES = 60, GOES = 30 };
	static DrawList own;
	static DrawList pale;
	uint32_t before = 0;
	uint32_t most = 0;
	uint32_t steps = 0;
	for (int i = 0; i < COMES + GOES; i++) {
		view.stand = i < COMES ? PLAYER_WELL : PLAYER_NOBODY;
		(void)frame(0, 1.0 / 60.0);
		paint(false);
		draw_now(&pale);
		paint(true);
		draw_now(&own);
		const uint32_t now = own.corner_count == pale.corner_count + LIGHT ? light_at(&own, light_from(&own, &pale)) : 0;
		const uint32_t by = now > before ? now - before : before - now;
		most = now > most ? now : most;
		steps = by > steps ? by : steps;
		before = now;
	}
	char what[120];
	(void)put(what, sizeof what, "it comes and goes little by little: up to %u, down to %u, by %u a frame at the most", (unsigned)most,
		(unsigned)before, (unsigned)steps);
	check(most > 60 && before == 0 && steps < 20, what);
}

// In their own colours on every page that shows them, but in none that the owner's computer asks a picture of.
static void test_coloured(void)
{
	start_over(NULL);
	// Far enough for the picture's first rows to be without them.
	see_somebody(3.2f);
	check(view.mirror.first_row > 0, "whoever stands farther off begins lower down");
	input.player = &view;
	paint(true);
	CoachOutput output = { .sounds = 0 };
	for (int page = 0; page < 2; page++) {
		if (page == 0)
			check(coach_command(&coach, "screen", "kinect", &output), "the Kinect's page");
		else
			check(coach_command(&coach, "start", "full-body", &output) && coach_command(&coach, "step", "5", &output), "squats");
		for (int i = 0; i < 60; i++)
			(void)frame(0, 1.0 / 60.0);
		look(page ? "squats, in colour" : "kinect, in colour");
		check(holds_picture(), "the player is seen in their own colours");
		static DrawList own;
		own = list;
		input.pale = true;
		(void)frame(0, 0.0);
		look(page ? "squats, for a picture" : "kinect, for a picture");
		bool any = list.picture != NULL;
		for (uint32_t i = 0; i < list.command_count; i++)
			any = any || (list.commands[i].kind != DRAW_SHAPES && list.commands[i].kind != DRAW_LETTERS);
		check(!any, "no picture of the screen has them");
		// Nor does the skin itself: it is as it would be if they had none.
		static DrawList pale;
		draw_now(&pale);
		paint(false);
		draw_now(&list);
		check(pale.corner_count > 3000 && same_shapes(&pale, &list), "nor any of their colours");
		input.pale = false;
		paint(true);
		look_at_light(&own, &pale, page == 1);
		// Until it is sure that somebody is there nothing is drawn of them, nor any light.
		static DrawList nobody;
		view.stand = PLAYER_NOBODY;
		for (int i = 0; i < 30; i++)
			(void)frame(0, 1.0 / 60.0);
		paint(false);
		draw_now(&nobody);
		paint(true);
		draw_now(&list);
		check(same_shapes(&nobody, &list), "nobody's light is there before them");
		look_at_coming();
		view.stand = PLAYER_WELL;
		for (int i = 0; i < 30; i++)
			(void)frame(0, 1.0 / 60.0);
	}
	paint(false);
}

// How many letters are on the screen.
static uint32_t letters(void)
{
	screens_draw(&coach, &list);
	return list.letter_count;
}

// What the watch tells late, or after it had to begin anew.
static void test_told_late(void)
{
	start_over(NULL);
	input.player = &view;
	CoachOutput output = { .sounds = 0 };
	check(coach_command(&coach, "start", "full-body", &output) && coach_command(&coach, "step", "5", &output), "squats, seen");
	press(0);
	answer(7);
	press(0);
	answer(0);
	press(0);
	check(coach.reps == 7, "a watch that begins anew takes nothing back");
	forget();
	answer(2);
	press(0);
	check(coach.reps == 9 && sounds & 1u << SOUND_TAP, "and what it counts from then on is added, and heard");
	press(PAD_RIGHT);
	forget();
	answer(3);
	press(0);
	check(coach.reps == 10 && !(sounds & 1u << SOUND_TAP), "one finished just as the move ended counts, but isn't heard in the rest");
	CoachResume resume;
	coach_resume(&coach, &resume);
	coach_open(&coach, NULL, &resume, &input);
	check(coach.reps_before + coach.reps == 10, "a restart loses none of them");

	// A move to be held comes after one that was counted; for a picture or two the watch still speaks of that.
	check(coach_command(&coach, "start", "full-body", &output) && coach_command(&coach, "step", "1", &output), "a move with steps to count");
	press(0);
	answer(3);
	press(0);
	press(PAD_RIGHT);
	press(PAD_RIGHT);
	for (int i = 0; i < 60; i++)
		(void)frame(0, 1.0 / 60.0);
	const uint32_t at_first = letters();
	answer(0);
	check(move_get(task.move)->reps == 0 && at_first == letters(), "it doesn't count from 0 what can't be counted");
	input.player = NULL;
}

static void test_resume(void)
{
	start_over(NULL);
	CoachOutput output = { .sounds = 0 };
	check(coach_command(&coach, "start", "cardio", &output), "the link starts a workout");
	check(coach_command(&coach, "step", "7", &output) && coach.session.step == 7, "and goes to a step");
	for (int i = 0; i < 50; i++)
		(void)frame(0, 0.1);
	CoachResume resume;
	coach_resume(&coach, &resume);
	static char text[STORE_BYTES];
	(void)store_write(&coach.store, text, sizeof text);
	coach_open(&coach, text, &resume, &input);
	check(coach.screen == SCREEN_PLAYER && coach.menu_open && coach.session.step == 7 &&
		coach.session.plan.workout == WORKOUT_CARDIO && coach.note_left > 0.0, "a restart picks the workout up, standing still");
	look("picked up");
	press(PAD_A);
	check(!coach.menu_open, "and A carries on");
	resume.magic = 1;
	coach_open(&coach, text, &resume, &input);
	check(coach.screen == SCREEN_HOME, "something else is no place to go on from");
	resume = (CoachResume){ .magic = 0 };
	for (int screen = 0; screen < SCREENS; screen++) {
		coach_resume(&coach, &resume);
		resume.screen = (uint32_t)screen;
		coach_open(&coach, NULL, &resume, &input);
		look(screen_name((Screen)screen));
	}

	check(coach_knows("skip") && !coach_knows("format"), "the link's commands are known, others aren't");
	check(!coach_command(&coach, "skip", "", &output) || coach.screen == SCREEN_PLAYER, "a skip needs a workout");
	check(!coach_command(&coach, "screen", "nowhere", &output) && !coach_command(&coach, "open", "nothing", &output),
		"nonsense from the link is refused");
	check(coach_command(&coach, "open", "core", &output) && coach_command(&coach, "level", "-2", &output) && coach.level == -2,
		"a page and its level");
	look("detail, by the link");
	static char state[1024];
	check(coach_command(&coach, "start", "full-body", &output), "another one starts");
	(void)frame(0, 0.1);
	const size_t length = coach_state(&coach, state, sizeof state);
	check(length < 840 && state[0] == ',' && strstr(state, "\"screen\":\"player\"") && strstr(state, "\"move\":\"march\""),
		"the state says where it is");
	printf("state: %s\n", state);
}

// What is only tried out leaves no trace.
static void test_practice(void)
{
	start_over(NULL);
	CoachOutput output = { .sounds = 0 };
	check(!coach_command(&coach, "practice", "perhaps", &output) && coach_command(&coach, "practice", "on", &output),
		"practising is on or off");
	check(coach_command(&coach, "start", "break", &output), "a workout to try");
	forget();
	input.speed = 20;
	for (int i = 0; i < 4000 && coach.screen == SCREEN_PLAYER; i++)
		(void)frame(0, 1.0 / 60.0);
	press(PAD_A);
	check(coach.screen == SCREEN_HOME && coach.store.done_count == 1 && !kept, "it shows as done, but isn't kept");
	CoachResume resume;
	coach_resume(&coach, &resume);
	coach_open(&coach, NULL, &resume, &input);
	check(coach.practice, "a restart still practises");
	check(coach_command(&coach, "start", "break", &output) && coach_command(&coach, "step", "3", &output), "another try");
	for (int i = 0; i < 4000 && coach.screen == SCREEN_PLAYER; i++)
		(void)frame(0, 1.0 / 60.0);
	check(coach.store.done_count == 1, "it counts for now");
	check(coach_command(&coach, "practice", "off", &output) && coach.store.done_count == 0, "and afterwards it never was");
	forget();
	press(PAD_B);
	press(PAD_START);
	press(PAD_RIGHT);
	check(coach.screen == SCREEN_SETTINGS && kept, "from then on things are kept again");
}

// Buttons at random, for hours of the coach's time.
static void test_monkey(void)
{
	start_over(NULL);
	uint32_t seed = 20261223;
	uint32_t seen[SCREENS] = { 0 };
	static float strays[180];
	input.kinect.strays = strays;
	for (uint32_t i = 0; i < 60000; i++) {
		seed = seed * 1664525u + 1013904223u;
		const uint32_t dice = seed >> 12;
		static const uint16_t buttons[] = { PAD_A, PAD_A, PAD_A, PAD_B, PAD_X, PAD_Y, PAD_START, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT,
			PAD_BACK };
		const uint16_t pressed = dice % 23 == 0 ? buttons[dice / 23 % 12] : 0;
		input.speed = dice % 5 == 0 ? 60 : 1;
		input.guide_open = dice % 977 == 0;
		input.kinect.thuds += dice % 61 == 0;
		input.kinect.stray_count = dice % 181;
		input.kinect.plugged = dice % 311 != 0;
		input.pad_connected = dice % 401 != 0;
		if (dice % 211 == 0) {
			input.player = dice % 3 ? &view : NULL;
			view.stand = (PlayerStand)(dice / 211 % PLAYER_STANDS);
			view.body.found = dice % 5 != 0;
			paint(dice % 2 == 0);
		}
		answer(view.turn == task.turn ? view.count + (dice % 53 == 0) : 0);
		if (dice % 499 == 0) {
			input.when.minute = (input.when.minute + 317) % 1440;
			input.when.day += dice % 3;
		}
		(void)frame(pressed, dice % 97 == 0 ? 0.4 : 1.0 / 60.0);
		seen[coach.screen]++;
		if (i % 50 == 0)
			look(screen_name(coach.screen));
		if (dice % 3001 == 0) {
			CoachResume resume;
			coach_resume(&coach, &resume);
			static char text[STORE_BYTES];
			check(store_write(&coach.store, text, sizeof text) < sizeof text - 1, "the store fits its file");
			coach_open(&coach, text, &resume, &input);
		}
	}
	for (int i = 0; i < SCREENS; i++)
		check(seen[i] > 0, screen_name((Screen)i));
	printf("at random: %u workouts, %u pulses\n", (unsigned)coach.store.done_count, (unsigned)coach.store.pulse_count);
}

int main(void)
{
	check(font_open(font_data, font_data_bytes()), "the lettering reads");
	test_workout();
	test_menu();
	test_claps();
	test_others();
	see_somebody(2.7f);
	test_seen();
	test_coloured();
	test_told_late();
	test_resume();
	test_practice();
	test_monkey();
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
