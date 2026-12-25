// Checks the coach's own parts, on GitHub's machine.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/figure.h"
#include "../src/font.h"
#include "../src/font_data.h"
#include "../src/moves.h"
#include "../src/plan.h"
#include "../src/pulse.h"
#include "../src/put.h"
#include "../src/session.h"
#include "../src/store.h"
#include "../src/thud.h"

static unsigned passed;
static unsigned failed;

static void check(bool good, const char *what)
{
	if (good) {
		passed++;
		return;
	}
	failed++;
	printf("FAIL: %s\n", what);
}

static float farthest_joint(const Skeleton *a, const Skeleton *b)
{
	float most = vec_length(vec_sub(a->skull, b->skull));
	for (int side = LEFT; side <= RIGHT; side++) {
		most = fmaxf(most, vec_length(vec_sub(a->wrist[side], b->wrist[side])));
		most = fmaxf(most, vec_length(vec_sub(a->elbow[side], b->elbow[side])));
		most = fmaxf(most, vec_length(vec_sub(a->knee[side], b->knee[side])));
		most = fmaxf(most, vec_length(vec_sub(a->toe[side], b->toe[side])));
	}
	return most;
}

// Every move, all the way through: hands and feet reach where they are put, nothing goes through the floor, and
// nothing jumps from one moment to the next, the last to the first among them.
static void test_moves(void)
{
	enum { STEPS = 240 };
	char what[160];
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const Move *const move = move_get((MoveId)id);
		check(move->name && move->cue && move->tip && move->pose && move->seconds > 0.0f, move_key((MoveId)id));
		check(move_find(move_key((MoveId)id)) == (MoveId)id, "a move is found by its key");
		// As the workout's screen and a workout's own page set them (src/screens.c).
		(void)put(what, sizeof what, "%s%s", move->name, move->sided ? " \xC2\xB7 right" : "");
		check(font_width(FONT_HEAD, what) <= 480.0f, what);
		check(draw_text_lines(FONT_BODY, 470.0f, move->cue) <= 2 && font_width(FONT_SMALL, move->cue) <= 620.0f, move->cue);
		check(draw_text_lines(FONT_SMALL, 470.0f, move->tip) <= 2, move->tip);
		for (int side = LEFT; side <= (move->sided ? RIGHT : LEFT); side++) {
			float short_by = 0.0f;
			float lowest = 1.0f;
			float jump = 0.0f;
			float short_at = 0.0f;
			float low_at = 0.0f;
			float jump_at = 0.0f;
			Skeleton before;
			Pose pose;
			move_pose((MoveId)id, 0.0f, side, &pose);
			figure_solve(&pose, &before);
			for (int step = 1; step <= STEPS; step++) {
				const float t = (float)step / STEPS;
				Skeleton skeleton;
				move_pose((MoveId)id, t, side, &pose);
				figure_solve(&pose, &skeleton);
				if (skeleton.short_by > short_by) {
					short_by = skeleton.short_by;
					short_at = t;
				}
				if (figure_lowest(&skeleton) < lowest) {
					lowest = figure_lowest(&skeleton);
					low_at = t;
				}
				// Metres a second.
				const float speed = farthest_joint(&before, &skeleton) * STEPS / move->seconds;
				if (speed > jump) {
					jump = speed;
					jump_at = t;
				}
				before = skeleton;
			}
			(void)put(what, sizeof what, "%s: a hand or foot falls %.0f mm short at %.2f", move->name,
				(double)(short_by * 1000.0f), (double)short_at);
			check(short_by < 0.025f, what);
			(void)put(what, sizeof what, "%s: %.0f mm under the floor at %.2f", move->name, (double)(-lowest * 1000.0f),
				(double)low_at);
			check(lowest > -0.030f, what);
			(void)put(what, sizeof what, "%s: something moves %.1f m/s at %.2f", move->name, (double)jump, (double)jump_at);
			check(jump < 9.0f, what);
		}
	}
}

// Going from any move to any other: it starts as the one and ends as the other, and its bones keep their length.
static void test_between(void)
{
	float worst = 0.0f;
	float apart = 0.0f;
	float lowest = 1.0f;
	for (int from = MOVE_NONE + 1; from < MOVES; from++) {
		for (int to = MOVE_NONE + 1; to < MOVES; to++) {
			Pose pose;
			Skeleton a;
			Skeleton b;
			move_pose((MoveId)from, 0.3f, LEFT, &pose);
			figure_solve(&pose, &a);
			move_pose((MoveId)to, 0.1f, RIGHT, &pose);
			figure_solve(&pose, &b);
			for (int i = 0; i <= 10; i++) {
				Skeleton made;
				figure_between(&a, &b, (float)i / 10.0f, &made);
				for (int side = LEFT; side <= RIGHT; side++) {
					worst = fmaxf(worst, fabsf(vec_length(vec_sub(made.knee[side], made.hip[side])) - 0.420f));
					worst = fmaxf(worst, fabsf(vec_length(vec_sub(made.elbow[side], made.shoulder[side])) - 0.280f));
				}
				lowest = fminf(lowest, figure_lowest(&made));
				if (i == 0)
					apart = fmaxf(apart, farthest_joint(&a, &made));
				if (i == 10)
					apart = fmaxf(apart, farthest_joint(&b, &made));
			}
		}
	}
	printf("between moves: bones off by %.1f mm, ends by %.1f mm, lowest %.0f mm\n", (double)worst * 1000.0,
		(double)apart * 1000.0, (double)lowest * 1000.0);
	check(worst < 0.002f, "bones keep their length between two moves");
	check(apart < 0.012f, "it starts and ends where the moves are");
	check(lowest > -0.032f, "it stays above the floor in between");
}

static void test_font(void)
{
	check(font_open(font_data, font_data_bytes()), "the lettering reads");
	check(!font_open(font_data, font_data_bytes() - 1), "a cut file is refused");
	check(font_open(font_data, font_data_bytes()), "the lettering reads again");
	check(font_width(FONT_BODY, "Health") > font_width(FONT_BODY, "Heal"), "more letters are wider");
	check(font_cap(FONT_TITLE) > font_cap(FONT_BODY), "a title is taller than a body");
	const char *text = "\xC2\xB0x";
	check(font_next(&text) == 0xB0 && font_next(&text) == 'x' && font_next(&text) == 0, "UTF-8 is read");
	check(font_glyph(FONT_HUGE, '7')->advance > 0.0f, "the huge face has digits");
}

static void test_plans(void)
{
	char what[160];
	for (int id = WORKOUT_NONE + 1; id < WORKOUTS; id++) {
		const Workout *const workout = workout_get((WorkoutId)id);
		check(workout->name && workout->line && workout->about && workout->argb >> 24 == 0xFF, workout_key((WorkoutId)id));
		// As the first screen's panel and the workout's own page set them.
		check(font_width(FONT_TITLE, workout->name) <= 620.0f, workout->name);
		check(draw_text_lines(FONT_BODY, 310.0f, workout->line) <= 3, workout->line);
		check(draw_text_lines(FONT_SMALL, 500.0f, workout->about) <= 4, workout->about);
		check(workout_find(workout_key((WorkoutId)id)) == (WorkoutId)id, "a workout is found by its key");
		uint32_t before = 0;
		for (int level = LEVEL_LOWEST; level <= LEVEL_HIGHEST; level++) {
			Plan plan;
			plan_make((WorkoutId)id, level, &plan);
			(void)put(what, sizeof what, "%s at level %d", workout->name, level);
			check(plan.count > 1 && plan.count < PLAN_STEPS_MAX && plan.moves > 0, what);
			check(plan.steps[0].kind == STEP_READY && plan.steps[plan.count - 1].kind == STEP_WORK, what);
			uint32_t seconds = 0;
			uint32_t work = 0;
			for (uint32_t i = 0; i < plan.count; i++) {
				const Step *const step = &plan.steps[i];
				seconds += step->seconds;
				work += step->kind == STEP_WORK ? step->seconds : 0;
				check(step->move > MOVE_NONE && step->move < MOVES, what);
				check(step->seconds >= 5 && step->seconds <= 200, what);
				// A move and a pause take turns, and the pause names the move after it.
				check(i == 0 || (step->kind == STEP_WORK) != (plan.steps[i - 1].kind == STEP_WORK), what);
				check(step->kind == STEP_WORK || (i + 1 < plan.count && plan.steps[i + 1].move == step->move &&
					plan.steps[i + 1].side == step->side), what);
			}
			check(seconds == plan.seconds && work == plan.work_seconds, what);
			check(seconds >= 100 && seconds <= 25 * 60, what);
			check(work >= before, "a higher level is no less work");
			before = work;
		}
		Plan low;
		Plan lowest;
		plan_make((WorkoutId)id, -100, &low);
		plan_make((WorkoutId)id, LEVEL_LOWEST, &lowest);
		check(low.seconds == lowest.seconds && low.level == LEVEL_LOWEST, "a level out of range is brought into it");
	}
	check(workout_find("nonsense") == WORKOUT_NONE && move_find("nonsense") == MOVE_NONE, "nonsense isn't found");
}

static void test_session(void)
{
	Plan plan;
	plan_make(WORKOUT_FULL_BODY, 0, &plan);
	static Session session;
	session_start(&session, &plan);
	uint32_t works = 0;
	uint32_t rests = 0;
	uint32_t counts = 0;
	uint32_t halves = 0;
	uint32_t dones = 0;
	uint32_t frames = 0;
	double share = 0.0;
	while (!session.done && frames < 60 * 60 * 60) {
		const uint32_t events = session_pass(&session, 1.0 / 60.0);
		works += (events & EVENT_WORK) != 0;
		rests += (events & EVENT_REST) != 0;
		counts += (events & EVENT_COUNT) != 0;
		halves += (events & EVENT_HALF) != 0;
		dones += (events & EVENT_DONE) != 0;
		check(session_share(&session) >= share - 1e-9, "a workout only goes forward");
		share = session_share(&session);
		frames++;
	}
	check(works == plan.moves && rests == plan.moves - 1 && dones == 1, "each move and pause begins once");
	check(counts == plan.count * 3, "each step is counted down");
	check(halves > 0, "half ways are told");
	check(session.moves_done == plan.moves, "every move is counted");
	check(fabs(session.worked - plan.work_seconds) < 0.5, "the moves' time is counted");
	check(fabs(frames / 60.0 - plan.seconds) < 0.5, "it lasts as long as the plan says");
	check(session_pass(&session, 1.0) == 0 && session_skip(&session) == 0 && session_left(&session) == 0.0,
		"nothing comes after the end");

	// All at once, paused, skipped, and gone back.
	session_start(&session, &plan);
	check(session_pass(&session, 1e6) & EVENT_DONE, "a long while ends it");
	check(session.moves_done == plan.moves, "and leaves out nothing");
	session_start(&session, &plan);
	session.paused = true;
	check(session_pass(&session, 60.0) == 0 && session.elapsed == 0.0, "a pause stands still");
	session.paused = false;
	check(session_skip(&session) == EVENT_WORK && session.step == 1 && session.moves_done == 0, "a skip goes on");
	(void)session_pass(&session, 5.0);
	check(session_back(&session) == EVENT_WORK && session.step == 1 && session.elapsed == 0.0, "back starts a move again");
	(void)session_skip(&session);
	check(session_back(&session) == EVENT_WORK && session.step == 1, "back from a pause's start is the move before");
	check(session_back(&session) != 0 && session.step == 0, "back before the first move is the start");
	check(session_next_work(&session) == &session.plan.steps[1], "the next move is known");
	session_start_at(&session, &plan, 1, 0.0);
	(void)session_pass(&session, session_left(&session) + 0.5);
	check(session.step == 2 && session.moves_done == 1, "a move that was finished counts");
	(void)session_skip(&session);
	(void)session_skip(&session);
	check(session.step == 4 && session_back(&session) == EVENT_WORK && session.step == 3 && session.moves_done == 1,
		"going back to one skipped by mistake takes none away");
	(void)session_back(&session);
	(void)session_pass(&session, session_left(&session) + 0.5);
	check(session.step == 2 && session.moves_done == 1, "one that is done twice counts once");
	(void)session_skip(&session);
	(void)session_pass(&session, 1.0);
	check(session_again(&session) == EVENT_WORK && session.step == 3 && session.elapsed == 0.0, "one that has only just begun can begin again");
	session_start_at(&session, &plan, 6, 100.0);
	check(session.step == 6 && session.moves_done == 3 && session.worked == 100.0, "a workout goes on where it stopped");
	session_start_at(&session, &plan, 1000, 0.0);
	check(session.step == 0, "a step that isn't there is the start");
}

static Done done_on(int32_t day, WorkoutId workout, uint32_t seconds)
{
	return (Done){ .when = { day, 600 }, .workout = workout, .seconds = seconds, .moves = 9, .whole = true, .feel = FEEL_GOOD };
}

static void test_store(void)
{
	check(day_of(1970, 1, 1) == 0 && day_of(2000, 3, 1) == 11017 && day_of(2026, 12, 23) == 20810, "dates are days");
	check(day_weekday(day_of(2026, 12, 23)) == 2 && day_weekday(day_of(1970, 1, 1)) == 3, "days are weekdays");
	for (int32_t day = -1000; day < 60000; day += 37) {
		int year;
		int month;
		int date;
		day_date(day, &year, &month, &date);
		check(day_of(year, month, date) == day, "a day is its date's");
	}
	static Store store;
	static Store again;
	static char text[STORE_BYTES];
	const int32_t today = day_of(2026, 12, 23);
	const When now = { today, 15 * 60 };
	store_reset(&store);
	Advice advice;
	advice_for(&store, now, &advice);
	check(advice.workout == WORKOUT_WAKE_UP, "the first workout is a soft one");
	check(store_streak(&store, today) == 0 && store_longest_streak(&store) == 0, "no days, no streak");
	for (int32_t day = today - 9; day <= today - 1; day++) {
		if (day == today - 5)
			continue;
		const Done done = done_on(day, day % 2 ? WORKOUT_CORE : WORKOUT_FULL_BODY, 600);
		store_add_done(&store, &done);
	}
	check(store_streak(&store, today) == 4, "a streak holds until the day is over");
	check(store_longest_streak(&store) == 4, "the longest streak is found");
	const Done done = done_on(today, WORKOUT_FULL_BODY, 700);
	store_add_done(&store, &done);
	check(store_streak(&store, today) == 5 && store_streak(&store, today + 2) == 0, "today lengthens it, two days end it");
	check(store_seconds_on(&store, today) == 700 && store_seconds_on(&store, today + 1) == 0, "a day's seconds add up");
	advice_for(&store, now, &advice);
	check(advice.workout == WORKOUT_STRETCH, "a stretch follows a hard one");
	advice_for(&store, (When){ today + 1, 15 * 60 }, &advice);
	check(workout_get(advice.workout)->effort < 3, "the day after a hard one is easier");
	advice_for(&store, (When){ today + 9, 15 * 60 }, &advice);
	check(advice.workout == WORKOUT_GENTLE, "after a while away it starts gently");
	advice_for(&store, (When){ today + 2, 15 * 60 }, &advice);
	check(advice.workout == WORKOUT_CARDIO, "the one never done has its turn");
	advice_for(&store, (When){ today + 2, 22 * 60 }, &advice);
	check(workout_get(advice.workout)->effort == 0, "late in the evening it is quiet");

	store.level[WORKOUT_CORE] = 3;
	store.music = 0;
	store.rumble = false;
	store.camera = true;
	store.view = false;
	store_add_pulse(&store, &(Pulse){ { today, 601 }, 64, false });
	store_add_pulse(&store, &(Pulse){ { today, 700 }, 131, true });
	check(store_resting_pulse(&store) && store_resting_pulse(&store)->bpm == 64, "the resting pulse is the resting one");
	const size_t length = store_write(&store, text, sizeof text);
	check(length > 100 && length < sizeof text - 1, "it fits its file");
	check(store_parse(&again, text), "it reads its own file");
	check(memcmp(&store, &again, sizeof store) == 0, "and gets back what it wrote");
	check(!store_parse(&again, "Something else\n") && again.done_count == 0, "another file is refused");
	check(store_parse(&again, "Health Coach 1\r\nlevel core 99\npulse 2026-13-01 10:00 70 rest\ndone rubbish\nset music 9 sounds 1 rumble 1") &&
		again.level[WORKOUT_CORE] == 0 && again.pulse_count == 0 && again.done_count == 0 && again.music == 3,
		"lines that make no sense are left out");
	check(store_parse(&again, "Health Coach 1\nset music 1 sounds 3 rumble 0\n") && again.music == 1 && again.sounds == 3 && !again.rumble &&
		again.view && !again.camera, "a file from before the camera and its view reads as ever: the camera is off, its view on");
	for (int i = 0; i < STORE_DONE_MAX + 40; i++) {
		const Done more = done_on(today + i, WORKOUT_GENTLE, 24 * 3600);
		store_add_done(&store, &more);
	}
	for (int i = 0; i < STORE_PULSES_MAX + 40; i++)
		store_add_pulse(&store, &(Pulse){ { today, 601 }, 240, false });
	check(store.done_count == STORE_DONE_MAX && store.done[STORE_DONE_MAX - 1].when.day == today + STORE_DONE_MAX + 39,
		"a full store lets go of its oldest");
	check(store_write(&store, text, sizeof text) < sizeof text - 1, "and still fits its file");
	check(level_after(0, FEEL_EASY, true) == 1 && level_after(0, FEEL_HARD, true) == -1 && level_after(2, FEEL_GOOD, true) == 2 &&
		level_after(0, FEEL_EASY, false) == 0 && level_after(LEVEL_HIGHEST, FEEL_EASY, true) == LEVEL_HIGHEST &&
		level_after(LEVEL_LOWEST, FEEL_HARD, true) == LEVEL_LOWEST, "a level follows how it felt");
}

static void test_pulse(void)
{
	PulseTaps taps;
	pulse_start(&taps);
	check(pulse_bpm(&taps) == 0, "no taps, no pulse");
	// 72 a minute, by a hand that is up to 40 ms early or late.
	static const double off[] = { 0.0, 0.03, -0.02, 0.04, -0.04, 0.01, 0.02, -0.03 };
	for (int i = 0; i < 20; i++)
		pulse_tap(&taps, 100.0 + i * 60.0 / 72.0 + off[i % 8]);
	check(pulse_settled(&taps) && pulse_bpm(&taps) >= 71 && pulse_bpm(&taps) <= 73, "a steady pulse is counted");
	pulse_start(&taps);
	for (int i = 0; i < 18; i++) {
		if (i != 7)
			pulse_tap(&taps, i * 0.6);
	}
	check(pulse_bpm(&taps) == 100, "a beat missed does no harm");
	pulse_tap(&taps, 18 * 0.6 + 10.0);
	check(taps.count == 1, "a long gap starts again");
	pulse_tap(&taps, 18 * 0.6 + 10.05);
	check(taps.count == 1, "a bounce is no beat");
}

static void test_thud(void)
{
	Thud thud = { .started = false };
	double now = 0.0;
	uint32_t seed = 1;
	uint32_t false_ones = 0;
	// A minute of the noise the console's own sensor showed: a count or so.
	for (int i = 0; i < 60 * 60; i++, now += 1.0 / 60.0) {
		seed = seed * 1664525 + 1013904223;
		const int32_t gravity[3] = { 41 + (int32_t)(seed >> 30 & 1), 790 + (int32_t)(seed >> 28 & 1), 92 - (int32_t)(seed >> 26 & 1) };
		false_ones += thud_add(&thud, gravity, now);
	}
	check(false_ones == 0, "a quiet floor has no thuds");
	// Ten landings, one each 0.6 s, that shake it by eight counts and die down.
	uint32_t felt = 0;
	for (int i = 0; i < 6 * 60; i++, now += 1.0 / 60.0) {
		const int since = i % 36;
		const int32_t shake = since < 12 ? (int32_t)(8.0f * powf(0.72f, (float)since) * (since % 2 ? -1.0f : 1.0f)) : 0;
		const int32_t gravity[3] = { 41, 790 + shake, 92 };
		felt += thud_add(&thud, gravity, now);
	}
	check(felt == 10, "each landing is one thud");
	// Tipped over and left there.
	uint32_t after = 0;
	for (int i = 0; i < 20 * 60; i++, now += 1.0 / 60.0) {
		const int32_t gravity[3] = { 141, 760, 92 };
		after += thud_add(&thud, gravity, now) && i > 60;
	}
	check(after == 0 && !thud.in, "a sensor that was moved settles");
}

int main(void)
{
	test_font();
	test_moves();
	test_between();
	test_plans();
	test_session();
	test_store();
	test_pulse();
	test_thud();
	printf("coach_test: %u passed, %u failed\n", passed, failed);
	return failed ? 1 : 0;
}
