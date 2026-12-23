// Checks the coach's own parts, on GitHub's machine.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/figure.h"
#include "../src/font.h"
#include "../src/font_data.h"
#include "../src/moves.h"
#include "../src/put.h"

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
		check(font_width(FONT_TITLE, move->name) <= 620.0f, move->name);
		check(font_width(FONT_BODY, move->cue) <= 640.0f, move->cue);
		check(font_width(FONT_SMALL, move->tip) <= 640.0f, move->tip);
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

int main(void)
{
	test_font();
	test_moves();
	printf("coach_test: %u passed, %u failed\n", passed, failed);
	return failed ? 1 : 0;
}
