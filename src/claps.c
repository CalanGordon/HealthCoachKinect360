#include "claps.h"

#include <math.h>
#include <string.h>

enum {
	A_SECOND = CLAPS_RATE / CLAPS_FRAME,
	TENTH = A_SECOND / 10,
	// A sharp sound is held against so many frames before it. It is loudest within so many from its beginning, the next one
	// begins no sooner, and it is judged once so many have passed, when there is hardly anything left of a clap.
	BEFORE = 5,
	TOP_WITHIN = 8,
	JUDGED_AFTER = 70,
	// The filters need so many frames to forget a gap in the sound.
	SETTLES = 2,
	// Two claps of a pair are so far apart, at the most less so where the exercise claps.
	APART_LEAST = 80,
	APART_MOST = 350,
	APART_MOST_CLAPPING = 250,
	// And alone: for so long before the first, and after the second for so long or as long as the next clap of a row would
	// take, with something to spare.
	ALONE_BEFORE = 500,
	ALONE_BEFORE_CLAPPING = 800,
	ALONE_AFTER = 250,
	ALONE_AFTER_CLAPPING = 500,
	// A clap itself takes so many frames from its top on, and may begin so many before it is noticed.
	CLAP_FRAMES = 15,
	NOTICED_WITHIN = 2,
};
_Static_assert(ALONE_BEFORE_CLAPPING + APART_MOST + ALONE_AFTER_CLAPPING + BEFORE + JUDGED_AFTER < CLAPS_FRAMES,
	"all that a pair is judged by is still remembered");

// Two frames together so many times as loud as those before them are the beginning of a sharp sound; its top must be so many
// times as loud.
static const float BEGINS = 20.0f;
static const float STANDS_OUT = 15.0f;
// 18 dB.
static const float OVER_CALM = 63.0f;
// Whoever stamps or knocks makes more of a low sound than so many times their high one.
static const float LOW_MOST = 16.0f;
// What may be left of a clap 50 to 70 ms after it began, and 110 to 140 ms: more is left of a word, a bark or a glass.
static const float LEFT_SOON = 0.4f;
static const float LEFT_LATER = 0.2f;
// One clap of a pair is at the most so many times as loud as the other.
static const float ALIKE = 5.0f;
// Whatever else is heard about them is no louder than this share of the fainter one; and what may still be left of each in a
// room that echoes falls by this a frame, 60 dB in 1.3 s.
static const float ELSE_MOST = 0.125f;
static const float ECHO_FALLS = 0.97904f;
// So little that nothing is as calm.
static const float NOTHING = 1e-12f;

// Two poles and two zeros. `b1` is left out where it is 0.
typedef struct {
	float b0, b1, b2, a1, a2;
} Shape;

// Above 2 kHz, and an octave and a half about 200 Hz, both at 16 kHz (tests/claps_test.c works them out again).
static const Shape HIGH_PASS = { 0.5690356f, -1.1380712f, 0.5690356f, -0.9428090f, 0.3333333f };
static const Shape LOW_BAND = { 0.0553129f, 0.0f, -0.0553129f, -1.8835499f, 0.8893742f };

static const char *const fates[CLAPS_FATES] = { "nothing yet", "it came too slowly", "it was too faint", "it was mostly low",
	"it lasted", "a clap", "a clap, but not like the one before", "two claps, but not alone", "two claps" };

void claps_start(Claps *claps)
{
	const float over = claps->over;
	const float least = claps->least;
	memset(claps, 0, sizeof *claps);
	claps->over = over > 0.0f ? over : OVER_CALM;
	claps->least = least;
	for (uint32_t i = 0; i < CLAPS_CALMS; i++)
		claps->tenths[i] = 1.0f;
	claps->calm = NOTHING;
}

const char *claps_why(const Claps *claps)
{
	return fates[claps->fate];
}

static float passed(const Shape *shape, ClapsFilter *filter, float in)
{
	const float out = shape->b0 * in + filter->one;
	filter->one = shape->b1 * in - shape->a1 * out + filter->two;
	filter->two = shape->b2 * in - shape->a2 * out;
	return out;
}

static float mean(const float level[CLAPS_FRAMES], uint32_t from, uint32_t count)
{
	float sum = 0.0f;
	for (uint32_t i = from; i < from + count; i++)
		sum += level[i % CLAPS_FRAMES];
	return sum / (float)count;
}

static void watch_calm(Claps *claps, uint32_t now)
{
	claps->tenth += claps->high[now % CLAPS_FRAMES] / TENTH;
	if (now % TENTH != TENTH - 1)
		return;
	claps->tenths[now / TENTH % CLAPS_CALMS] = claps->tenth;
	claps->tenth = 0.0f;
	claps->calm = claps->tenths[0];
	for (uint32_t i = 1; i < CLAPS_CALMS; i++)
		claps->calm = fminf(claps->calm, claps->tenths[i]);
}

// What the sharp sound is that began at `from`.
static ClapsFate judge(Claps *claps, uint32_t from, float before, bool clapping)
{
	Clap clap = { .from = from, .top = from, .loud = 0.0f };
	float low = 0.0f;
	for (uint32_t i = from; i < from + TOP_WITHIN; i++) {
		if (claps->high[i % CLAPS_FRAMES] > clap.loud) {
			clap.loud = claps->high[i % CLAPS_FRAMES];
			clap.top = i;
		}
		low = fmaxf(low, claps->low[i % CLAPS_FRAMES]);
	}
	const Clap last = claps->last;
	claps->looked_at++;
	claps->loud = clap.loud;
	claps->before = before;
	claps->left_soon = mean(claps->high, from + 25, 10) / clap.loud;
	claps->left_later = mean(claps->high, from + 55, 15) / clap.loud;
	claps->stamp = (low - mean(claps->low, from - BEFORE, BEFORE)) / clap.loud;
	claps->apart = last.loud > 0.0f ? (float)(from - last.from) / A_SECOND : 0.0f;
	if (clap.loud < STANDS_OUT * before)
		return CLAPS_SLOW;
	if (clap.loud < claps->over * claps->calm || clap.loud < claps->least)
		return CLAPS_FAINT;
	if (claps->stamp > LOW_MOST)
		return CLAPS_LOW;
	if (claps->left_soon > LEFT_SOON || claps->left_later > LEFT_LATER)
		return CLAPS_LASTS;
	claps->last = clap;
	const uint32_t apart = from - last.from;
	if (last.loud <= 0.0f || apart < APART_LEAST || apart > (clapping ? APART_MOST_CLAPPING : APART_MOST))
		return CLAPS_ONE;
	if (clap.loud > ALIKE * last.loud || last.loud > ALIKE * clap.loud)
		return CLAPS_UNLIKE;
	claps->pair[0] = last;
	claps->pair[1] = clap;
	claps->alone = clapping ? ALONE_BEFORE_CLAPPING : ALONE_BEFORE;
	claps->due = from + (clapping ? ALONE_AFTER_CLAPPING : apart * 7 / 5 > ALONE_AFTER ? apart * 7 / 5 : ALONE_AFTER);
	return CLAPS_ONE;
}

// Whether nothing but the two claps was heard from long enough before them until now.
static bool alone(const Claps *claps, uint32_t now)
{
	const Clap *const pair = claps->pair;
	const float most = ELSE_MOST * fminf(pair[0].loud, pair[1].loud);
	float echo = 0.0f;
	for (uint32_t i = pair[0].from > claps->alone + BEFORE ? pair[0].from - claps->alone : BEFORE; i <= now; i++) {
		echo *= ECHO_FALLS;
		for (uint32_t k = 0; k < 2; k++)
			echo += i == pair[k].top ? pair[k].loud : 0.0f;
		if ((i + NOTICED_WITHIN >= pair[0].from && i < pair[0].top + CLAP_FRAMES) ||
			(i + NOTICED_WITHIN >= pair[1].from && i < pair[1].top + CLAP_FRAMES))
			continue;
		const float loud = claps->high[i % CLAPS_FRAMES];
		if (loud > most + echo || (loud > most && loud >= 2.0f * BEFORE * mean(claps->high, i - BEFORE, BEFORE)))
			return false;
	}
	return true;
}

// Looks at the sound once another frame has come.
static bool look(Claps *claps, uint32_t now, bool clapping)
{
	watch_calm(claps, now);
	const uint32_t from = now - JUDGED_AFTER;
	// The first second only shows how calm it is.
	if (now >= A_SECOND + JUDGED_AFTER && from >= claps->sharp + TOP_WITHIN) {
		const float before = mean(claps->high, from - BEFORE, BEFORE);
		if (claps->high[from % CLAPS_FRAMES] + claps->high[(from + 1) % CLAPS_FRAMES] >= BEGINS * before) {
			claps->sharp = from;
			claps->fate = judge(claps, from, before, clapping);
		}
	}
	if (!claps->due || now < claps->due)
		return false;
	claps->due = 0;
	const bool pair = alone(claps, now);
	claps->fate = pair ? CLAPS_PAIR : CLAPS_NOT_ALONE;
	claps->looked_at++;
	claps->ago = (float)(now - claps->pair[0].from) / A_SECOND;
	return pair;
}

bool claps_take(Claps *claps, const float samples[CLAPS_SAMPLES], bool clapping)
{
	bool pair = false;
	if (!samples)
		claps->settling = SETTLES;
	for (uint32_t i = 0; i < CLAPS_SAMPLES / CLAPS_FRAME; i++) {
		const uint32_t now = claps->frames++;
		float high = NOTHING;
		float low = 0.0f;
		for (uint32_t k = 0; samples && k < CLAPS_FRAME; k++) {
			const float in = samples[i * CLAPS_FRAME + k];
			const float above = passed(&HIGH_PASS, &claps->high_pass, in);
			const float about = passed(&LOW_BAND, &claps->low_band, in);
			high += above * above / CLAPS_FRAME;
			low += about * about / CLAPS_FRAME;
		}
		// What was lost is taken to have been as loud as what came before it, so that it is neither calm nor sharp.
		if ((!samples || claps->settling > 0) && now > 0) {
			high = claps->high[(now - 1) % CLAPS_FRAMES];
			low = claps->low[(now - 1) % CLAPS_FRAMES];
			claps->settling -= samples != NULL;
		}
		claps->high[now % CLAPS_FRAMES] = high;
		claps->low[now % CLAPS_FRAMES] = low;
		pair = look(claps, now, clapping) || pair;
	}
	return pair;
}
