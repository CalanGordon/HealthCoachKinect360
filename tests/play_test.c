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
#include "../src/form.h"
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

typedef struct {
	uint32_t triangles;
	float x0, y0, x1, y1;
} Extent;

// Where the letters of the one list stand that the other doesn't have, of those between two heights.
static Extent more_letters(const DrawList *one, const DrawList *other, float top, float low)
{
	Extent all = { 0, 1e9f, 1e9f, -1e9f, -1e9f };
	for (uint32_t i = 0; i + 3 <= one->letter_count; i += 3) {
		if (one->letters[i].y < top || one->letters[i].y >= low || same_letters(one, i, other))
			continue;
		all.triangles++;
		for (uint32_t k = i; k < i + 3; k++) {
			all.x0 = fminf(all.x0, one->letters[k].x);
			all.x1 = fmaxf(all.x1, one->letters[k].x);
			all.y0 = fminf(all.y0, one->letters[k].y);
			all.y1 = fmaxf(all.y1, one->letters[k].y);
		}
	}
	return all;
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
	const Extent all = more_letters(&list, &without, 0.0f, DRAW_HEIGHT);
	(void)put(what, sizeof what, "%s: %u triangles of letters more, from %.0f, %.0f to %.0f, %.0f", where, (unsigned)all.triangles,
		(double)all.x0, (double)all.y0, (double)all.x1, (double)all.y1);
	check(all.triangles >= 2 * 15 && list.letter_count == without.letter_count + 3 * all.triangles, what);
	// Beside what the buttons do, on the lowest line, and in a pause under its menu as well.
	bool alone = true;
	for (int low = 0; low < 2; low++) {
		const Extent line = more_letters(&list, &without, low ? 640.0f : 0.0f, low ? DRAW_HEIGHT : 640.0f);
		for (uint32_t i = 0; line.triangles > 0 && i < without.letter_count; i++) {
			const DrawLetter *const letter = &without.letters[i];
			alone = alone && !(letter->x > line.x0 - 8.0f && letter->x < line.x1 + 8.0f && letter->y > line.y0 && letter->y < line.y1);
		}
	}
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
	look("settings, the camera picked");
	check(!coach.store.camera, "the Kinect's camera is off until somebody turns it on");
	forget();
	press(PAD_A);
	check(coach.store.camera && kept, "A turns it on");
	look("settings, the camera on");
	press(PAD_RIGHT);
	check(!coach.store.camera, "and right turns it off again");
	press(PAD_DOWN);
	look("settings, the view picked");
	forget();
	press(PAD_A);
	check(!coach.store.view && kept, "A turns the camera's view off");
	press(PAD_LEFT);
	check(coach.store.view, "and left turns it on again");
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
	player_set(&player, &(PlayerTask){ .move = MOVE_NONE, .side = LEFT, .sight = true });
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
	view.misses = 0;
	view.missed_on_end = 0;
	view.holds = false;
	view.held = 0.0f;
	view.say = NULL;
}

// The same for one that wasn't one, the nth on end, or for a pose that is held for so long and lacks something, or nothing.
static void miss(uint32_t on_end, const char *say)
{
	view.misses++;
	view.missed_on_end = on_end;
	view.say = say;
}

static void answer_held(float seconds, const char *say)
{
	answer(0);
	view.holds = true;
	view.held = seconds;
	view.say = say;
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
		if (page == 0) {
			check(coach_command(&coach, "screen", "kinect", &output), "the Kinect's page");
			press(PAD_A);
			check(coach.mirror_shown, "A shows the mirror there");
		} else {
			check(coach_command(&coach, "start", "full-body", &output) && coach_command(&coach, "step", "5", &output), "squats");
		}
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
			any = any || (list.commands[i].kind >= DRAW_RED && list.commands[i].kind <= DRAW_BLUE);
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

// What the coach says of how they do it, "" for nothing.
static const char *told_now(void)
{
	float share;
	const char *const say = coach_says(&coach, &share);
	return say && share > 0.0f ? say : "";
}

static void pass(double seconds)
{
	for (double left = seconds; left > 0.0; left -= 1.0 / 60.0)
		(void)frame(0, 1.0 / 60.0);
}

// What is missing in how they do it is said for a while, and no longer than it helps.
static void test_form(void)
{
	static const char lower[] = "Go a little lower";
	static const char hips[] = "Lift your hips";
	start_over(NULL);
	input.player = &view;
	CoachOutput output = { .sounds = 0 };
	check(coach_command(&coach, "start", "full-body", &output) && coach_command(&coach, "step", "5", &output), "squats, judged");
	press(0);
	answer(0);
	pass(0.5);
	check(!*told_now(), "nothing is said before anything is wrong");
	forget();
	miss(1, lower);
	press(0);
	check(strcmp(told_now(), lower) == 0 && coach.reps == 0 && !(sounds & 1u << SOUND_TAP), "a squat that wasn't one is told of, and not counted");
	look("a squat too high");
	pass(3.2);
	check(strcmp(told_now(), lower) == 0, "long enough to be read, and still when the next one comes");
	pass(1.5);
	check(!*told_now(), "but not for ever");
	miss(2, lower);
	press(0);
	check(strcmp(told_now(), lower) == 0, "the next one is told of, too");
	const uint32_t misses = view.misses;
	answer(1);
	view.misses = misses;
	press(0);
	check(coach.reps == 1 && !*told_now(), "once one counts, that is all there is to say");
	miss(1, lower);
	press(0);
	press(PAD_RIGHT);
	check(session_step(&coach.session)->kind == STEP_REST && !*told_now(), "nothing is said in the rest");

	// The quick ones: nobody hears of every step.
	check(coach_command(&coach, "start", "cardio", &output) && coach_command(&coach, "step", "7", &output), "a quick exercise, judged");
	press(0);
	check(move_get(session_step(&coach.session)->move)->kind == KIND_CARDIO, "it is a quick one");
	answer(0);
	press(0);
	for (uint32_t i = 1; i <= 3; i++) {
		miss(i, lower);
		press(0);
	}
	check(!*told_now(), "three quick ones on end aren't told of");
	miss(4, lower);
	press(0);
	check(strcmp(told_now(), lower) == 0, "but the fourth is");

	// What is held.
	check(coach_command(&coach, "start", "core", &output) && coach_command(&coach, "step", "5", &output), "a plank, judged");
	press(0);
	check(session_step(&coach.session)->move == MOVE_PLANK, "it is a plank");
	answer_held(5.4f, NULL);
	pass(0.5);
	check(coach.held == 5.4f && !*told_now(), "how long it is held is told, and nothing said");
	look("a plank held");
	answer_held(5.4f, hips);
	pass(8.0);
	check(strcmp(told_now(), hips) == 0, "for as long as something is wrong, it is said");
	look("a plank whose hips hang");
	answer_held(5.5f, NULL);
	pass(1.0);
	check(!*told_now(), "and soon no longer once it is put right");
	answer_held(9.0f, hips);
	press(PAD_A);
	pass(0.1);
	check(!*told_now(), "nothing is said while the workout stands still");

	// Nothing that can be said is too long for its place, beside the coach nor on the Kinect's page.
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		uint32_t count;
		const Want *const wants = form_wants((MoveId)id, &count);
		for (uint32_t i = 0; i < count; i++) {
			char what[160];
			(void)put(what, sizeof what, "\"%s\" is %.0f wide beside the coach", wants[i].say, (double)font_width(FONT_BODY, wants[i].say));
			check(font_width(FONT_BODY, wants[i].say) <= 348.0f, what);
		}
	}
	(void)coach_command(&coach, "screen", "kinect", &output);
	press(0);
	answer(0);
	press(0);
	miss(1, "Bend your knees, not your back");
	pass(0.5);
	check(strcmp(told_now(), "Bend your knees, not your back") == 0, "the Kinect's page says it as well");
	look("the Kinect's page, a bow");
	press(PAD_A);
	look("the Kinect's page, a bow and the mirror");
	press(PAD_A);
	answer(0);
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
	check(length < 860 && state[0] == ',' && strstr(state, "\"screen\":\"player\"") && strstr(state, "\"move\":\"march\"") &&
		strstr(state, "\"view\":true"), "the state says where it is");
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

// The corner that shows what the Kinect sees (src/screens.c), and in it the lines of its words and of the parts' names.
enum {
	CORNER_LEFT = 916,
	CORNER_RIGHT = 1216,
	CORNER_TOP = 40,
	CORNER_LOW = 386,
	FOUND_Y = 301,
	ASKED_Y = 325,
	PARTS_Y = 352,
	PARTS_PITCH = 24,
	// The picture in it goes down to here.
	PICTURE_LOW = 260,
};

// A letter as it stands on the screen: its box, its place in the lettering's picture, by which it can be read, and its colour.
typedef struct {
	float x0, y0, x1, y1;
	float u, v;
	uint32_t argb;
} Written;

// Those of the frame that was drawn last, in the order they were drawn in.
static Written written[DRAW_LETTERS_MAX / 6];
static uint32_t written_count;

// Looks at the screen as it is with what the coach has been told since, and takes down what is written there.
static void read_screen(const char *where)
{
	(void)frame(0, 0.0);
	look(where);
	written_count = 0;
	for (uint32_t i = 0; i < list.command_count; i++) {
		const DrawCommand *const command = &list.commands[i];
		// What the two pictures lie on is among the letters, too.
		if (command->kind != DRAW_LETTERS)
			continue;
		for (uint32_t k = command->first; k < command->first + command->count; k += 6) {
			const DrawLetter *const first = &list.letters[k];
			const DrawLetter *const last = &list.letters[k + 5];
			written[written_count++] = (Written){ first->x, first->y, last->x, last->y, first->u, first->v, command->argb };
		}
	}
}

// Which letter of a face it is, or 0 if it is of another one.
static char letter_of(const Written *letter, FontFace face)
{
	for (char c = '!'; c <= '~'; c++) {
		const FontGlyph *const glyph = font_glyph(face, (uint32_t)c);
		if (glyph->u0 == letter->u && glyph->v0 == letter->v)
			return c;
	}
	return 0;
}

// Where the middle of the countdown is, by its pen and not by its ink, of which a 1 has less on one side; -1 if there is none.
static float countdown_at(void)
{
	float from = -1.0f;
	float to = -1.0f;
	for (uint32_t i = 0; i < written_count; i++) {
		const Written *const letter = &written[i];
		const char c = letter_of(letter, FONT_HUGE);
		if (c != ':' && (c < '0' || c > '9'))
			continue;
		const FontGlyph *const glyph = font_glyph(FONT_HUGE, (uint32_t)c);
		const float scale = (letter->x1 - letter->x0) / (glyph->x1 - glyph->x0);
		const float pen = letter->x0 - glyph->x0 * scale;
		from = to < 0.0f ? pen : from;
		to = pen + glyph->advance * scale;
	}
	return (from + to) / 2.0f;
}

// Whether a text is written somewhere, in one of the faces; it is given without its spaces.
static bool says(FontFace face, const char *text)
{
	static char all[DRAW_LETTERS_MAX / 6 + 1];
	uint32_t count = 0;
	for (uint32_t i = 0; i < written_count; i++) {
		const char c = letter_of(&written[i], face);
		if (c)
			all[count++] = c;
	}
	all[count] = 0;
	return strstr(all, text) != NULL;
}

// Which side of the line from one corner to another a place lies on.
static float side_of(const DrawCorner *from, const DrawCorner *to, float x, float y)
{
	return (to->x - from->x) * (y - from->y) - (to->y - from->y) * (x - from->x);
}

// Whether anything lies over a place that lets next to nothing through, and was drawn after the first `after` commands.
static bool covered(uint32_t after, float x, float y)
{
	for (uint32_t i = after; i < list.command_count; i++) {
		const DrawCommand *const command = &list.commands[i];
		if (command->kind != DRAW_SHAPES)
			continue;
		for (uint32_t k = command->first; k < command->first + command->count; k += 3) {
			const DrawCorner *const corner = &list.corners[k];
			const float a = side_of(&corner[0], &corner[1], x, y);
			const float b = side_of(&corner[1], &corner[2], x, y);
			const float c = side_of(&corner[2], &corner[0], x, y);
			const bool within = (a >= 0.0f && b >= 0.0f && c >= 0.0f) || (a <= 0.0f && b <= 0.0f && c <= 0.0f);
			if (within && corner[0].argb >> 24 > 0xE0 && corner[1].argb >> 24 > 0xE0 && corner[2].argb >> 24 > 0xE0)
				return true;
		}
	}
	return false;
}

// Whether something of just this colour is drawn over the corner's picture.
static bool framed_in(uint32_t argb)
{
	for (uint32_t i = 0; i < list.corner_count; i++) {
		const DrawCorner *const corner = &list.corners[i];
		if (corner->argb == argb && corner->x > CORNER_LEFT && corner->x < CORNER_RIGHT && corner->y > CORNER_TOP &&
			corner->y < PICTURE_LOW)
			return true;
	}
	return false;
}

// A line of what is written in the corner: its letters without the spaces, the colour of each, and from where to where it goes.
typedef struct {
	char text[64];
	uint32_t argb[64];
	uint32_t count;
	float from, to;
} Line;

static Line read_line(FontFace face, float base)
{
	Line line = { .count = 0 };
	for (uint32_t i = 0; i < written_count && line.count + 1 < sizeof line.text; i++) {
		const Written *const letter = &written[i];
		const char c = letter->x0 >= CORNER_LEFT ? letter_of(letter, face) : 0;
		if (c == 0 || fabsf(letter->y0 - font_glyph(face, (uint32_t)c)->y0 - base) > 0.5f)
			continue;
		line.from = line.count ? fminf(line.from, letter->x0) : letter->x0;
		line.to = line.count ? fmaxf(line.to, letter->x1) : letter->x1;
		line.argb[line.count] = letter->argb;
		line.text[line.count++] = c;
	}
	return line;
}

static bool has(const Line *line, const char *part)
{
	return strstr(line->text, part) != NULL;
}

// How many commands there are up to the countdown's own; 0 if it isn't there.
static uint32_t countdown_command(void)
{
	for (uint32_t i = 0; i < list.command_count; i++) {
		const DrawCommand *const command = &list.commands[i];
		if (command->kind != DRAW_LETTERS || command->count == 0)
			continue;
		const DrawLetter *const first = &list.letters[command->first];
		const DrawLetter *const last = first + 5;
		const Written letter = { first->x, first->y, last->x, last->y, first->u, first->v, command->argb };
		if (letter_of(&letter, FONT_HUGE))
			return i + 1;
	}
	return 0;
}

// Every letter stands either in the corner, clear of its edges, or outside of it.
static void look_at_corner(const char *where)
{
	char what[240];
	uint32_t inside = 0;
	for (uint32_t i = 0; i < written_count; i++) {
		const Written *const letter = &written[i];
		const bool outside = letter->x1 <= CORNER_LEFT || letter->x0 >= CORNER_RIGHT || letter->y1 <= CORNER_TOP ||
			letter->y0 >= CORNER_LOW;
		const bool within = letter->x0 >= CORNER_LEFT + 8 && letter->x1 <= CORNER_RIGHT - 8 && letter->y0 >= CORNER_TOP + 4 &&
			letter->y1 <= CORNER_LOW - 2;
		inside += within;
		if (outside || within)
			continue;
		(void)put(what, sizeof what, "%s: a letter from %.1f, %.1f to %.1f, %.1f is neither well in the corner nor outside of it",
			where, (double)letter->x0, (double)letter->y0, (double)letter->x1, (double)letter->y1);
		check(false, what);
		return;
	}
	(void)put(what, sizeof what, "%s: %u letters in the corner", where, (unsigned)inside);
	check(inside >= 25, what);
}

// On the lowest line what the buttons do ends well before what stands at the right, and no words lie over others.
static void look_at_hints(const char *where)
{
	static const Written *low[DRAW_LETTERS_MAX / 6];
	char what[400];
	char text[200] = "";
	uint32_t count = 0;
	for (uint32_t i = 0; i < written_count; i++) {
		const float middle = (written[i].y0 + written[i].y1) / 2.0f;
		if (middle <= 640.0f || middle >= 690.0f)
			continue;
		if (count + 1 < sizeof text)
			text[count] = letter_of(&written[i], FONT_SMALL);
		low[count++] = &written[i];
	}
	(void)put(what, sizeof what, "%s: the last line says \"%s\" with the view %s", where, text, coach.store.view ? "on" : "off");
	check(!input.pad_connected || strstr(text, coach.store.view ? "YHidecamera" : "YShowcamera"), what);

	// What stands at the right is drawn last: dim on a workout's page; during it "to go", and then the time, to the left of that.
	uint32_t right = 0;
	while (right < count && low[right]->argb != UI_DIM && low[right]->argb != UI_TEXT)
		right++;
	if (right >= 4 && right < count && low[right]->argb == UI_TEXT)
		right -= 4;
	float ends = 0.0f;
	float begins = DRAW_WIDTH;
	for (uint32_t i = 0; i < count; i++) {
		if (i < right)
			ends = fmaxf(ends, low[i]->x1);
		else
			begins = fminf(begins, low[i]->x0);
	}
	(void)put(what, sizeof what, "%s: what the buttons do ends at %.1f, and what stands at the right begins at %.1f", where,
		(double)ends, (double)begins);
	check(right > 0 && right < count && ends + 12.0f <= begins, what);

	// Letters that follow each other may lean into one another a little. No others may touch.
	float most = 0.0f;
	float at = 0.0f;
	for (uint32_t i = 0; i < count; i++) {
		for (uint32_t k = i + 2; k < count; k++) {
			const float from = fmaxf(low[i]->x0, low[k]->x0);
			const float by = fminf(low[i]->x1, low[k]->x1) - from;
			if (by > most) {
				most = by;
				at = from;
			}
		}
	}
	(void)put(what, sizeof what, "%s: words on the lowest line lie %.1f over others, at %.1f", where, (double)most, (double)at);
	check(most <= 0.5f, what);
}

// The picture of what the Kinect sees is drawn once, in its three colours, and is the one that `view` has; or it isn't there.
static void look_at_picture(bool there, const char *where)
{
	read_screen(where);
	uint32_t draws[3] = { 0 };
	for (uint32_t i = 0; i < list.command_count; i++) {
		const DrawKind kind = list.commands[i].kind;
		if (kind >= DRAW_SMALL_RED && kind <= DRAW_SMALL_BLUE)
			draws[kind - DRAW_SMALL_RED]++;
	}
	const uint32_t wanted = there ? 1 : 0;
	const uint32_t *const dots = there ? view.sight.dots : NULL;
	char what[240];
	(void)put(what, sizeof what, "%s: what the Kinect sees should be drawn %u times: %u, %u and %u, %s dots", where,
		(unsigned)wanted, (unsigned)draws[0], (unsigned)draws[1], (unsigned)draws[2], list.small == dots ? "its own" : "other");
	check(draws[0] == wanted && draws[1] == wanted && draws[2] == wanted && list.small == dots, what);
}

// Somebody stands well, 2.4 m off, and every part of them is seen.
static void stand_well(void)
{
	input.player = &view;
	input.drawn = false;
	input.camera = COACH_CAMERA_STOPPED;
	input.kinect.known = true;
	input.kinect.plugged = true;
	input.kinect.ready = true;
	view.dark = false;
	view.hidden = false;
	view.stand = PLAYER_WELL;
	view.sight.found = SIGHT_PERSON;
	view.sight.other = false;
	view.sight.away = 2.4f;
	view.sight.box[0] = 50.0f;
	view.sight.box[1] = 20.0f;
	view.sight.box[2] = 110.0f;
	view.sight.box[3] = 110.0f;
	for (uint32_t part = 0; part < PARTS; part++)
		view.sight.part[part] = SURE_SEEN;
}

// Every reason for no picture to come, and what of the words for it, without spaces, tells it from the others.
static const struct {
	bool known, plugged, ready;
	CoachCamera camera;
	const char *word;
} nones[] = {
	{ false, false, false, COACH_CAMERA_SILENT, "Looking" },
	{ true, false, false, COACH_CAMERA_SILENT, "notpluggedin" },
	{ true, true, true, COACH_CAMERA_OFF, "off" },
	{ true, true, true, COACH_CAMERA_IDLE, "Cameraison" },
	{ true, true, true, COACH_CAMERA_STOPPING, "stopping" },
	{ true, true, false, COACH_CAMERA_STARTING, "warmingup" },
	{ true, true, true, COACH_CAMERA_STARTING, "starting" },
	{ true, true, true, COACH_CAMERA_SILENT, "Nopicture" },
	{ true, true, true, COACH_CAMERA_STOPPED, "stopped" },
};
enum { NONES = sizeof nones / sizeof nones[0] };

static void see_none(uint32_t why)
{
	input.player = NULL;
	input.kinect.known = nones[why].known;
	input.kinect.plugged = nones[why].plugged;
	input.kinect.ready = nones[why].ready;
	input.camera = nones[why].camera;
}

// Begins anew and brings a screen up, with somebody there, and lets it settle.
static void show(Screen screen)
{
	start_over(NULL);
	stand_well();
	CoachOutput output = { .sounds = 0 };
	if (screen == SCREEN_PLAYER || screen == SCREEN_DONE) {
		(void)coach_command(&coach, "start", "full-body", &output);
		(void)coach_command(&coach, "step", "5", &output);
	} else {
		(void)coach_command(&coach, "screen", screen_name(screen), &output);
	}
	if (screen == SCREEN_DONE) {
		// For long enough to count; then it is ended.
		for (int i = 0; i < 250; i++)
			(void)frame(0, 0.1);
		press(PAD_B);
		press(PAD_UP);
		press(PAD_A);
	}
	wait_seconds(0.5);
	check(coach.screen == screen, screen_name(screen));
}

// The pages that have the corner: a workout's own, without a step, and what looks different while one is under way.
typedef struct {
	const char *name;
	const char *workout;
	const char *step;
	StepKind kind;
	bool paused;
} Page;

static const Page pages[] = {
	{ "a workout's page", "full-body", NULL, STEP_READY, false },
	{ "getting ready", "full-body", "0", STEP_READY, false },
	{ "squats", "full-body", "5", STEP_WORK, false },
	{ "a rest", "full-body", "8", STEP_REST, false },
	{ "breathing", "breathe", "1", STEP_WORK, false },
	{ "jumping jacks", "cardio", "5", STEP_WORK, false },
	{ "a pause", "full-body", "5", STEP_WORK, true },
};
enum { PAGES = sizeof pages / sizeof pages[0] };

static void open_page(const Page *page)
{
	start_over(NULL);
	stand_well();
	CoachOutput output = { .sounds = 0 };
	bool good = coach_command(&coach, page->step ? "start" : "open", page->workout, &output);
	if (page->step)
		good = good && coach_command(&coach, "step", page->step, &output) && session_step(&coach.session)->kind == page->kind;
	if (page->paused)
		good = good && coach_command(&coach, "pause", "", &output);
	wait_seconds(1.0);
	const Screen screen = page->step ? SCREEN_PLAYER : SCREEN_DETAIL;
	check(good && coach.screen == screen && coach.menu_open == page->paused, page->name);
}

// Y turns the view off and on and has that kept, unless the coach only practises. Whatever else goes on there goes on.
static void test_view_button(void)
{
	char what[240];
	for (uint32_t i = 0; i < 2 * PAGES; i++) {
		const Page *const page = &pages[i % PAGES];
		const bool practising = i >= PAGES;
		const bool running = page->step && !page->paused;
		CoachOutput output = { .sounds = 0 };
		open_page(page);
		if (practising)
			check(coach_command(&coach, "practice", "on", &output), "it practises");
		for (int k = 0; k < 3; k++) {
			const Screen screen = coach.screen;
			const uint32_t step = coach.session.step;
			const double before = coach.session.elapsed;
			forget();
			press(PAD_Y);
			const double later = coach.session.elapsed - before;
			(void)put(what, sizeof what, "%s%s, Y number %d: the view is %s and %s; %s, step %u, %.3f s later, the menu %s",
				page->name, practising ? ", practising" : "", k + 1, coach.store.view ? "on" : "off", kept ? "kept" : "not kept",
				screen_name(coach.screen), (unsigned)coach.session.step, later, coach.menu_open ? "open" : "shut");
			check(coach.store.view == (k == 1) && kept != practising && coach.screen == screen && coach.session.step == step &&
				coach.menu_open == page->paused && (running ? later > 0.1 : later == 0.0), what);
		}
		if (practising)
			check(coach_command(&coach, "practice", "off", &output) && coach.store.view, "what was only tried out is undone");
	}
	// Elsewhere it does what it did before there was a view.
	for (int i = 0; i < SCREENS; i++) {
		const Screen screen = (Screen)i;
		if (screen == SCREEN_DETAIL || screen == SCREEN_PLAYER)
			continue;
		const Screen next = screen == SCREEN_HOME ? SCREEN_PULSE : screen;
		show(screen);
		forget();
		look_again = false;
		press(PAD_Y);
		(void)put(what, sizeof what, "%s: Y leads to %s; the view is %s, %s is kept, and the room is %s", screen_name(screen),
			screen_name(coach.screen), coach.store.view ? "on" : "off", kept ? "something" : "nothing",
			look_again ? "looked at again" : "left alone");
		check(coach.screen == next && coach.store.view && !kept && look_again == (screen == SCREEN_KINECT), what);
	}
}

// Which screens show the picture, and when the tracker is asked to make one.
static void test_view_screens(void)
{
	char where[120];
	for (int i = 0; i < 2 * SCREENS; i++) {
		const Screen screen = (Screen)(i / 2);
		const bool on = i % 2 == 0;
		CoachOutput output = { .sounds = 0 };
		show(screen);
		check(coach_command(&coach, "view", on ? "on" : "off", &output), "the link turns the view on and off");
		(void)frame(0, 1.0 / 60.0);
		// For as long as the corner takes to go it still shows what there is to see.
		(void)put(where, sizeof where, "%s, the view just turned %s: the tracker is %s for a picture", screen_name(screen),
			on ? "on" : "off", task.sight ? "asked" : "not asked");
		check(task.sight, where);
		wait_seconds(0.5);
		(void)put(where, sizeof where, "%s, the view %s for a while: the tracker is %s for a picture", screen_name(screen),
			on ? "on" : "off", task.sight ? "asked" : "not asked");
		check(task.sight == (on || screen == SCREEN_KINECT), where);
		(void)put(where, sizeof where, "%s, the view %s", screen_name(screen), on ? "on" : "off");
		check(coach.view_share == (on ? 1.0f : 0.0f), where);
		// The Kinect's own page is for looking at it, whatever the workouts are to show.
		look_at_picture(screen == SCREEN_KINECT || (on && (screen == SCREEN_DETAIL || screen == SCREEN_PLAYER)), where);
		view.sight.found = SIGHT_OFF;
		(void)put(where, sizeof where, "%s, the view %s, but no picture made yet", screen_name(screen), on ? "on" : "off");
		look_at_picture(false, where);
		view.sight.found = SIGHT_PERSON;
		// The settings show it while its own line is picked, and whatever becomes of the camera beside that one's; never what else
		// they have to say there as well.
		for (int k = 1; screen == SCREEN_SETTINGS && k <= SETTINGS; k++) {
			press(PAD_DOWN);
			wait_seconds(0.5);
			const bool there = (on && k == SETTING_VIEW) || k == SETTING_CAMERA;
			(void)put(where, sizeof where, "settings, the view %s, %d lines down", on ? "on" : "off", k);
			look_at_picture(there, where);
			check(task.sight == (on || k == SETTING_CAMERA), "the tracker is asked for it, too");
			if (there)
				look_at_corner(where);
		}
	}
	show(SCREEN_KINECT);
	for (int i = 0; i < 4; i++) {
		look_at_picture(i % 2 == 0, i % 2 == 0 ? "kinect, what it finds" : "kinect, the mirror");
		press(PAD_A);
	}
	// What is made of distances alone may leave the console; the player in their own colours may not.
	show(SCREEN_PLAYER);
	paint(true);
	look_at_picture(true, "squats, in colour, with the view");
	check(holds_picture(), "both pictures are there");
	input.pale = true;
	look_at_picture(true, "squats, for a picture, with the view");
	uint32_t draws = 0;
	for (uint32_t i = 0; i < list.command_count; i++)
		draws += list.commands[i].kind >= DRAW_RED && list.commands[i].kind <= DRAW_BLUE;
	(void)put(where, sizeof where, "squats, for a picture: the player's own colours are drawn %u times", (unsigned)draws);
	check(draws == 0 && !list.picture, where);
	input.pale = false;
	paint(false);
}

// Whatever the Kinect tells, and whyever it tells nothing, the words for it have room in the corner.
static void look_at_states(const char *page)
{
	char where[160];
	for (uint32_t i = 0; i < 2 * SIGHT_FOUNDS * PLAYER_STANDS; i++) {
		view.stand = (PlayerStand)(i % PLAYER_STANDS);
		view.sight.found = (SightFound)(i / PLAYER_STANDS % SIGHT_FOUNDS);
		view.sight.other = i % 3 == 0;
		input.drawn = i >= SIGHT_FOUNDS * PLAYER_STANDS;
		(void)put(where, sizeof where, "%s, found: %s, stands: %s%s%s", page, sight_found_name(view.sight.found),
			player_stand_name(view.stand), view.sight.other ? ", not alone" : "", input.drawn ? ", drawn" : "");
		read_screen(where);
		look_at_corner(where);
	}
	for (uint32_t i = 0; i < NONES; i++) {
		see_none(i);
		(void)put(where, sizeof where, "%s, no picture: %s", page, nones[i].word);
		read_screen(where);
		look_at_corner(where);
	}
	stand_well();
}

// The corner beside everything else on its pages, and what makes room for it.
static void test_view_pages(void)
{
	char where[160];
	bool claps = false;
	for (uint32_t at = 0; at < PAGES; at++) {
		open_page(&pages[at]);
		// The longest of the hints is an exercise's that has the player clap.
		claps = claps || coach_claps(&coach);
		look_at_states(pages[at].name);
		for (uint32_t i = 0; i < 8; i++) {
			const bool on = i < 4;
			CoachOutput output = { .sounds = 0 };
			(void)coach_command(&coach, "view", on ? "on" : "off", &output);
			input.pad_connected = i % 2 == 0;
			input.claps.on = i / 2 % 2 == 0;
			wait_seconds(0.4);
			(void)put(where, sizeof where, "%s, the view %s, the controller %s%s", pages[at].name, on ? "on" : "off",
				input.pad_connected ? "on" : "off", input.claps.on ? ", listening" : "");
			read_screen(where);
			look_at_hints(where);
			if (!pages[at].step)
				continue;
			const float middle = countdown_at();
			(void)put(where, sizeof where, "%s, the view %s: the middle of the countdown is at %.1f", pages[at].name,
				on ? "on" : "off", (double)middle);
			check(fabsf(middle - (on ? 821.0f : 976.0f)) <= 3.0f, where);
			// Nor does the pause's menu lie over any of it, or over its ring.
			const uint32_t from = countdown_command();
			const float reach = on ? 80.0f : 100.0f;
			(void)put(where, sizeof where, "%s, the view %s: the countdown should be in sight", pages[at].name, on ? "on" : "off");
			check(from > 0 && !covered(from, middle, 232.0f) && !covered(from, middle - reach, 232.0f) &&
				!covered(from, middle, 232.0f + reach), where);
		}
	}
	check(claps, "one of these exercises has the player clap");
}

// The countdown goes aside for it, and back, little by little.
static void test_view_gliding(void)
{
	show(SCREEN_PLAYER);
	read_screen("squats, before the view goes");
	float before = countdown_at();
	for (int way = 0; way < 2; way++) {
		float most = 0.0f;
		for (int i = 0; i < 30; i++) {
			(void)frame(i == 0 ? PAD_Y : 0, 1.0 / 60.0);
			read_screen(way ? "squats, the view comes" : "squats, the view goes");
			const float now = countdown_at();
			most = fmaxf(most, fabsf(now - before));
			before = now;
		}
		char what[200];
		(void)put(what, sizeof what, "the view %s: the countdown moves by up to %.1f a frame, to %.1f, and %.4f of it is there",
			way ? "comes" : "goes", (double)most, (double)before, (double)coach.view_share);
		check(most <= 40.0f && fabsf(before - (way ? 821.0f : 976.0f)) <= 3.0f && coach.view_share == (way ? 1.0f : 0.0f), what);
	}
}

// Whether it is shown can be told and changed over the live link, and outlasts a restart.
static void test_view_kept(void)
{
	static char text[STORE_BYTES];
	static char state[1024];
	char what[240];
	check(coach_knows("view"), "the link knows the view");
	show(SCREEN_PLAYER);
	// Off, off, on and on.
	for (int i = 0; i < 4; i++) {
		const bool on = i >= 2;
		const bool was = coach.store.view;
		CoachOutput output = { .sounds = 0 };
		const bool done = coach_command(&coach, "view", on ? "on" : "off", &output);
		(void)put(what, sizeof what, "the link's view %s, with it %s: %s, it is %s, and that is %s", on ? "on" : "off",
			was ? "on" : "off", done ? "done" : "refused", coach.store.view ? "on" : "off", output.keep ? "kept" : "not kept");
		check(done && coach.store.view == on && output.keep == (was != on), what);
		(void)coach_state(&coach, state, sizeof state);
		check((strstr(state, "\"view\":true") != NULL) == on && (strstr(state, "\"view\":false") != NULL) == !on, state);
		CoachResume resume;
		coach_resume(&coach, &resume);
		(void)store_write(&coach.store, text, sizeof text);
		coach_open(&coach, text, &resume, &input);
		(void)put(what, sizeof what, "the view %s, after a restart: it is %s, %.4f of it at once, on %s", on ? "on" : "off",
			coach.store.view ? "on" : "off", (double)coach.view_share, screen_name(coach.screen));
		check(coach.store.view == on && coach.view_share == (on ? 1.0f : 0.0f) && coach.screen == SCREEN_PLAYER, what);
	}
	static const char *const nonsense[] = { "", "perhaps", "1", "On", "off " };
	for (uint32_t i = 0; i < sizeof nonsense / sizeof nonsense[0]; i++) {
		CoachOutput output = { .sounds = 0 };
		const bool done = coach_command(&coach, "view", nonsense[i], &output);
		(void)put(what, sizeof what, "the link's view \"%s\": %s, it is %s", nonsense[i], done ? "done" : "refused",
			coach.store.view ? "on" : "off");
		check(!done && coach.store.view && !output.keep, what);
	}
	CoachOutput output = { .sounds = 0 };
	check(coach_command(&coach, "practice", "on", &output) && coach_command(&coach, "view", "off", &output) &&
		!coach.store.view && !output.keep, "practising, the link turns it off, too, but not for good");
}

// The two lines of words in the corner, neither of which may be wider than the picture above them.
static void read_words(const char *where, Line *first, Line *second)
{
	read_screen(where);
	*first = read_line(FONT_BODY, FOUND_Y);
	*second = read_line(FONT_SMALL, ASKED_Y);
	char what[320];
	(void)put(what, sizeof what, "%s: \"%s\" is %.1f wide, \"%s\" %.1f", where, first->text, (double)(first->to - first->from),
		second->text, (double)(second->to - second->from));
	check(first->count > 0 && first->to - first->from <= 280.0f && second->to - second->from <= 280.0f, what);
}

// Its words are true: who is there, how far off, and what is asked of them. And no two states are told alike.
static void test_view_words(void)
{
	// What of the words, without spaces, asks it of somebody who doesn't stand well.
	static const char *const asked[PLAYER_STANDS] = { [PLAYER_NEAR] = "Tooclose", [PLAYER_FAR] = "Toofar",
		[PLAYER_ASIDE] = "middle", [PLAYER_HEAD_OUT] = "Head", [PLAYER_FEET_OUT] = "Feet", [PLAYER_LOOKS_LOW] = "Kinectup",
		[PLAYER_LOOKS_HIGH] = "Kinectdown", [PLAYER_SITS] = "Standup", [PLAYER_LEGS_HIDDEN] = "legs" };
	static const char *const from[PLAYER_SIDES] = { [PLAYER_FRONT] = "Fromthefront", [PLAYER_LEFT_SIDE] = "Fromtheleft",
		[PLAYER_BACK] = "Frombehind", [PLAYER_RIGHT_SIDE] = "Fromtheright" };
	static Line told[SIGHT_FOUNDS + NONES];
	char where[120];
	char what[320];
	Line first;
	Line second;
	show(SCREEN_PLAYER);
	const PlayerSide side_was = view.side;
	for (uint32_t i = 0; i < 2 * SIGHT_FOUNDS * PLAYER_STANDS * PLAYER_SIDES; i++) {
		const PlayerStand stand = (PlayerStand)(i % PLAYER_STANDS);
		const SightFound found = (SightFound)(i / PLAYER_STANDS % SIGHT_FOUNDS);
		const bool other = i / (SIGHT_FOUNDS * PLAYER_STANDS) % 2 > 0;
		view.side = (PlayerSide)(i / (2 * SIGHT_FOUNDS * PLAYER_STANDS));
		view.stand = stand;
		view.sight.found = found;
		view.sight.other = other;
		(void)put(where, sizeof where, "found: %s, shows: %s, stands: %s%s", sight_found_name(found), player_side_name(view.side),
			player_stand_name(stand), other ? ", not alone" : "");
		read_words(where, &first, &second);

		const bool person = found == SIGHT_PERSON;
		const bool there = person || found == SIGHT_SOMEBODY;
		(void)put(what, sizeof what, "%s: who is there is told by \"%s\"", where, first.text);
		const bool nobody = found == SIGHT_NOBODY;
		const char *const shows = from[view.side];
		check(has(&first, "2.4m") == there && has(&first, shows ? shows : "Personfound") == person && has(&first, "Nobodyfound") == nobody &&
			has(&first, "found") == ((person && !shows) || nobody) && has(&first, "From") == (person && shows), what);

		const bool well = person && stand == PLAYER_WELL && !other;
		const bool asks = there && asked[stand];
		(void)put(what, sizeof what, "%s: what to do is told by \"%s\" in %08X", where, second.text, (unsigned)second.argb[0]);
		check(has(&second, "That'sagoodspot") == well && (second.argb[0] == UI_GOOD) == well &&
			(!asks || (has(&second, asked[stand]) && second.argb[0] == UI_WARN)), what);
		// The box around them says the same.
		const bool good = there && stand == PLAYER_WELL;
		(void)put(what, sizeof what, "%s: the box around them should be %s", where, good ? "green" : "amber");
		check(framed_in(UI_GOOD) == good, what);

		// Of whoever else is there they hear once nothing is asked of themselves.
		const bool company = has(&second, "Somebodyelse");
		(void)put(what, sizeof what, "%s: whether they are alone is told by \"%s\"", where, second.text);
		check(other ? company || !person || stand != PLAYER_WELL : !company, what);
		if (stand == PLAYER_WELL && !other)
			told[found] = first;
	}
	view.side = side_was;
	for (uint32_t i = 0; i < NONES; i++) {
		see_none(i);
		(void)put(where, sizeof where, "no picture: %s", nones[i].word);
		read_words(where, &first, &second);
		(void)put(what, sizeof what, "%s: it is told by \"%s\" and \"%s\"", where, first.text, second.text);
		check(has(&first, nones[i].word) && second.count > 0 && !has(&first, "found") && !has(&second, "found"), what);
		told[SIGHT_FOUNDS + i] = first;
	}
	for (uint32_t i = 0; i < SIGHT_FOUNDS + NONES; i++) {
		for (uint32_t k = 0; k < i; k++) {
			(void)put(what, sizeof what, "states %u and %u are both told by \"%s\"", (unsigned)k, (unsigned)i, told[i].text);
			check(strcmp(told[i].text, told[k].text) != 0, what);
		}
	}
	// Off as it may have stopped the console: that is said for as long as it is off for that.
	see_none(2);
	coach.camera_blamed = true;
	read_words("off, and blamed", &first, &second);
	check(has(&first, "Cameraisoff") && has(&second, "stoppedthecoach"), second.text);
	coach.camera_blamed = false;
	read_words("off", &first, &second);
	check(has(&first, "Cameraisoff") && has(&second, "settings"), second.text);
}

// A sensor's first pictures, in which there is nothing: nobody is told to step into view, nor that something is over the lens. And
// what is said beside the coach, where the corner may be hidden.
static void test_view_first(void)
{
	Line first;
	Line second;
	show(SCREEN_PLAYER);
	view.dark = true;
	view.stand = PLAYER_NOBODY;
	view.sight.found = SIGHT_DARK;
	input.camera = COACH_CAMERA_STARTING;
	read_words("the first pictures", &first, &second);
	check(has(&first, "Camerastarting") && !says(FONT_SMALL, "Stepintoview") && says(FONT_SMALL, "Thecameraisstarting"), first.text);
	input.camera = COACH_CAMERA_STOPPED;
	read_words("something over the lens", &first, &second);
	check(has(&first, "Itcan'tseeanything") && has(&second, "lens") && !says(FONT_SMALL, "Stepintoview"), first.text);
	// Without the corner nobody makes that picture.
	view.sight.found = SIGHT_OFF;
	input.camera = COACH_CAMERA_STARTING;
	read_screen("the first pictures, the view off");
	check(says(FONT_SMALL, "Thecameraisstarting") && !says(FONT_SMALL, "Stepintoview"), "the camera starts, and the view is off");
	view.dark = false;
	read_screen("nobody there");
	check(says(FONT_SMALL, "Stepintoview") && !says(FONT_SMALL, "Thecameraisstarting"), "nobody is there");
	// Somebody walks past before them, still without the corner: the count stays, unless all of them is hidden.
	view.hidden = true;
	read_screen("all of them hidden");
	check(!says(FONT_SMALL, "Stepintoview") && says(FONT_SMALL, "Something'sintheway"), "all of them is hidden");
	view.stand = PLAYER_WELL;
	read_screen("some of them hidden");
	check(!says(FONT_SMALL, "Stepintoview") && !says(FONT_SMALL, "Something'sintheway"), "only some of them is hidden");
	view.hidden = false;

	// Whoever is there but could stand better sees how many are counted all the same, and what was missing in the last one.
	static const struct {
		PlayerStand stand;
		const char *hint;
	} better[] = {
		{ PLAYER_NEAR, "Stepbackalittle" }, { PLAYER_HEAD_OUT, "Stepbackalittle" }, { PLAYER_FEET_OUT, "Stepbackalittle" },
		{ PLAYER_LOOKS_LOW, "TilttheKinectup" }, { PLAYER_LOOKS_HIGH, "TilttheKinectdown" }, { PLAYER_FAR, "Comealittlecloser" }, { PLAYER_ASIDE, "Cometothemiddle" },
		{ PLAYER_SITS, "Standup,stepback" }, { PLAYER_LEGS_HIDDEN, "Somethinghidesyourlegs" },
	};
	for (uint32_t i = 0; i < sizeof better / sizeof better[0]; i++) {
		view.stand = better[i].stand;
		answer(7);
		read_screen("counted, but not standing well");
		check(says(FONT_TITLE, "7") && says(FONT_SMALL, better[i].hint) && !says(FONT_SMALL, "counted"), better[i].hint);
		miss(1, "Go a little lower");
		read_screen("not counted, nor standing well");
		check(says(FONT_TITLE, "7") && says(FONT_BODY, "Goalittlelower"), better[i].hint);
	}
	answer(0);
	view.stand = PLAYER_WELL;

	// The home page's word for it, and the Kinect's own page before and behind A.
	static const struct {
		SightFound found;
		PlayerStand stand;
		CoachCamera camera;
		bool dark, hidden, drawn;
		const char *chip, *page;
	} looks[] = {
		{ SIGHT_PERSON, PLAYER_WELL, COACH_CAMERA_STOPPED, false, false, false, "Kinectseesyou", "That'sagoodspot" },
		{ SIGHT_PERSON, PLAYER_NEAR, COACH_CAMERA_STARTING, false, false, false, "Kinectseesyou", "" },
		{ SIGHT_PERSON, PLAYER_WELL, COACH_CAMERA_OFF, false, false, true, "Adrawnperson,notyou", "That'sagoodspot" },
		{ SIGHT_PERSON, PLAYER_SITS, COACH_CAMERA_STOPPED, false, false, false, "Kinectseesyou", "Standupandstepback" },
		{ SIGHT_PERSON, PLAYER_LEGS_HIDDEN, COACH_CAMERA_STOPPED, false, false, false, "Kinectseesyou", "Somethinghidesyourlegs" },
		{ SIGHT_SOMEBODY, PLAYER_WELL, COACH_CAMERA_STOPPED, false, false, false, "Kinectseesyou", "lookingforarmsandlegs" },
		{ SIGHT_SOMETHING, PLAYER_WELL, COACH_CAMERA_STOPPED, false, false, false, "Kinectseessomething", "Movealittle" },
		{ SIGHT_HIDDEN, PLAYER_WELL, COACH_CAMERA_STOPPED, false, true, false, "Kinectseessomething", "betweenyouandtheKinect" },
		{ SIGHT_HIDDEN, PLAYER_NOBODY, COACH_CAMERA_STOPPED, false, true, false, "Kinectseessomething", "betweenyouandtheKinect" },
		{ SIGHT_NOBODY, PLAYER_NOBODY, COACH_CAMERA_STOPPED, false, false, false, "Kinectseesnobody", "Nobodythere" },
		{ SIGHT_DARK, PLAYER_NOBODY, COACH_CAMERA_STOPPED, true, false, false, "Kinectseesnothing", "overthelens" },
		{ SIGHT_DARK, PLAYER_NOBODY, COACH_CAMERA_STARTING, true, false, false, "Kinectcamerastarting", "Thecameraisstarting" },
	};
	for (uint32_t i = 0; i < sizeof looks / sizeof looks[0]; i++) {
		char where[120];
		show(SCREEN_HOME);
		for (int k = 0; k < 3; k++) {
			view.sight.found = looks[i].found;
			view.stand = looks[i].stand;
			view.dark = looks[i].dark;
			view.hidden = looks[i].hidden;
			input.camera = looks[i].camera;
			input.drawn = looks[i].drawn;
			(void)put(where, sizeof where, "%s of state %u", k == 0 ? "home" : k == 1 ? "the Kinect's page" : "its mirror", (unsigned)i);
			read_screen(where);
			check(says(FONT_SMALL, k == 0 ? looks[i].chip : looks[i].page), where);
			if (k == 0)
				show(SCREEN_KINECT);
			else
				press(PAD_A);
		}
	}
	stand_well();
}

// Told to leave, the app waits for the camera to come to rest. That is said once it takes long, and no button changes it.
static void test_view_leaving(void)
{
	show(SCREEN_HOME);
	press(PAD_B);
	read_screen("leaving");
	check(says(FONT_HEAD, "BacktoAurora?"), "it asks first");
	forget();
	(void)frame(PAD_A, 1.0 / 60.0);
	(void)frame(0, 0.1);
	read_screen("leaving, just told to");
	check(left && says(FONT_HEAD, "BacktoAurora?") && !says(FONT_HEAD, "Onemoment"), "as a rule it is gone at once");
	wait_seconds(0.5);
	read_screen("leaving, while the camera stops");
	check(says(FONT_HEAD, "Onemoment") && !says(FONT_HEAD, "BacktoAurora?"), "else it says what it waits for");
	forget();
	press(PAD_B);
	press(PAD_BACK);
	press(PAD_A);
	read_screen("leaving, whatever is pressed");
	check(coach.leaving && !left && says(FONT_HEAD, "Onemoment"), "no button brings the page back, or leaves twice");
}

// Which part's colour in the picture a name's is nearest to.
static uint32_t nearest_part(uint32_t argb)
{
	uint32_t nearest = 0;
	int32_t least = INT32_MAX;
	for (uint32_t part = PART_HEAD; part < PARTS; part++) {
		int32_t off = 0;
		for (uint32_t shift = 0; shift < 24; shift += 8) {
			const int32_t by = (int32_t)(argb >> shift & 0xFF) - (int32_t)(sight_colour(part) >> shift & 0xFF);
			off += by * by;
		}
		if (off < least) {
			least = off;
			nearest = part;
		}
	}
	return nearest;
}

// A part's name is bright, and in the part's own colour, while the part is seen, and dim while it is only supposed or isn't found.
static void test_view_parts(void)
{
	// As they stand on the two lines, from left to right.
	static const struct {
		uint32_t part;
		const char *name;
	} signs[2][3] = {
		{ { PART_HEAD, "Head" }, { PART_ARM + LEFT, "Left arm" }, { PART_ARM + RIGHT, "Right arm" } },
		{ { PART_TRUNK, "Body" }, { PART_LEG + LEFT, "Left leg" }, { PART_LEG + RIGHT, "Right leg" } },
	};
	char what[240];
	show(SCREEN_PLAYER);
	// Each part in each of its three states; then all of them seen, but no picture made yet; and then none that comes.
	for (uint32_t k = 0; k < 5; k++) {
		stand_well();
		for (uint32_t part = 0; k < 3 && part < PARTS; part++)
			view.sight.part[part] = (SightSure)((part + k) % 3);
		view.sight.found = k == 3 ? SIGHT_OFF : SIGHT_PERSON;
		input.player = k == 4 ? NULL : &view;
		read_screen("the parts");
		for (uint32_t row = 0; row < 2; row++) {
			const Line line = read_line(FONT_SMALL, (float)(PARTS_Y + PARTS_PITCH * row));
			uint32_t at = 0;
			for (uint32_t i = 0; i < 3; i++) {
				const bool bright = k < 3 && view.sight.part[signs[row][i].part] == SURE_SEEN;
				const uint32_t from = at;
				bool right = true;
				for (const char *c = signs[row][i].name; *c; c++) {
					if (*c == ' ')
						continue;
					const uint32_t ink = line.argb[at];
					right = right && line.text[at] == *c && (bright ? ink >> 24 == 0xFF && nearest_part(ink) == signs[row][i].part
						: ink >> 24 < 0xE0 && (ink & 0x00FFFFFF) == (UI_DIM & 0x00FFFFFF));
					at++;
				}
				(void)put(what, sizeof what, "the parts, %u: \"%s\" should be %s, from letter %u of \"%s\" on, which is in %08X",
					(unsigned)k, signs[row][i].name, bright ? "bright" : "dim", (unsigned)from, line.text,
					(unsigned)line.argb[from]);
				check(right, what);
			}
			(void)put(what, sizeof what, "the parts, %u: \"%s\" should have %u letters", (unsigned)k, line.text, (unsigned)at);
			check(line.count == at, what);
		}
	}
	stand_well();
}

// What the Kinect sees, in a corner of the workouts' screens.
static void test_view(void)
{
	see_somebody(2.7f);
	test_view_button();
	test_view_screens();
	test_view_pages();
	test_view_gliding();
	test_view_kept();
	test_view_words();
	test_view_first();
	test_view_leaving();
	test_view_parts();
	input.player = NULL;
}

// Buttons at random, for hours of the coach's time.
static void test_monkey(void)
{
	start_over(NULL);
	uint32_t seed = 20261223;
	uint32_t seen[SCREENS] = { 0 };
	uint32_t times_left = 0;
	left = false;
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
			// And whatever the corner may be told: anything found, joints far beyond its picture's edges, or no picture and why.
			const uint32_t any = dice / 211 / PLAYER_STANDS;
			input.camera = (CoachCamera)(any % COACH_CAMERAS);
			coach.camera_blamed = any % 7 == 0;
			input.drawn = any / 8 % 3 == 0;
			view.dark = any / 8 % 5 == 0;
			view.hidden = any / 40 % 4 == 0;
			Sight *const sight = &view.sight;
			sight->found = (SightFound)(any % SIGHT_FOUNDS);
			sight->other = any / 8 % 2 == 0;
			sight->away = (float)(any % 60) / 10.0f;
			uint32_t more = seed;
			for (uint32_t k = 0; k < PARTS; k++) {
				more = more * 1664525u + 1013904223u;
				sight->part[k] = (SightSure)((more >> 12) % 3);
			}
			for (uint32_t k = 0; k < JOINTS; k++) {
				more = more * 1664525u + 1013904223u;
				sight->joint[k] = (SightSure)((more >> 12) % 3);
				// Now and then farther off than any picture is wide.
				const float far = (more >> 16) % 8 == 0 ? 500.0f : 1.0f;
				sight->x[k] = ((float)((more >> 19) % 240) - 40.0f) * far;
				more = more * 1664525u + 1013904223u;
				sight->y[k] = ((float)((more >> 19) % 180) - 30.0f) * far;
			}
			for (uint32_t k = 0; k < 4; k++) {
				more = more * 1664525u + 1013904223u;
				sight->box[k] = (float)((more >> 19) % 240) - 40.0f;
			}
		}
		answer(view.turn == task.turn ? view.count + (dice % 53 == 0) : 0);
		if (dice % 499 == 0) {
			input.when.minute = (input.when.minute + 317) % 1440;
			input.when.day += dice % 3;
		}
		(void)frame(pressed, dice % 97 == 0 ? 0.4 : 1.0 / 60.0);
		seen[coach.screen]++;
		// Whoever leaves comes back another day.
		if (left) {
			static char text[STORE_BYTES];
			(void)store_write(&coach.store, text, sizeof text);
			coach_open(&coach, text, NULL, &input);
			left = false;
			times_left++;
		}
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
	check(times_left > 0, "now and then it is left");
	printf("at random: %u workouts, %u pulses; left %u times\n", (unsigned)coach.store.done_count, (unsigned)coach.store.pulse_count,
		(unsigned)times_left);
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
	test_form();
	test_resume();
	test_practice();
	test_view();
	test_monkey();
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
