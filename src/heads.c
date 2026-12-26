#include "heads.h"

#include <math.h>
#include <string.h>

enum {
	// Every so manyth place of every so manyth row is looked at, and so many of them must say it for a head to be one.
	APART = 2,
	SAY_LEAST = 3,
	// The heads that are told apart in one picture.
	FOUND_MAX = 12,
	// From here on a head is so few places that a vase looks the same, millimetres.
	FARTHEST = 4000,
	// What lies on a head is no farther from its middle's distance than this, and what is behind it no nearer than that.
	ROUND = 100,
	BEHIND = 150,
	// What is nearer by more than this hides what would be there.
	BEFORE = 300,
	// At the level of its middle a head has ended after so much on either side, together with an arm that is held up beside it.
	SIDE_MOST = 250,
	// Of the shoulders and the trunk below: arms and knees are before them, and whoever leans has them farther back.
	KNEES = 350,
	LEANS = 250,
	// The trunk is no more than so much nearer than the head, or farther.
	TRUNK_NEARER = 160,
	TRUNK_FARTHER = 220,
	// How far the trunk goes on to the one side and to the other, with somebody else right beside them there; a sofa goes on
	// farther. What isn't as far off as it by more than so much is something else.
	SHOULDER_MOST = 330,
	COMPANY_MOST = 750,
	TRUNK_THICK = 150,
	TRUNK_DEEP = 120,
	// A place no farther from the head's middle's distance is the head's own when its edges are measured.
	DEEP = 130,
	// Before it has been measured more often than this nothing is known of how a head is as a rule.
	FIRST_LOOKS = 3,
	// It moves once it has been elsewhere in so many looks on end; and one that isn't seen for so many is gone.
	MOVES_LEAST = 2,
	MISSED_MOST = 5,
};

// How much a new look counts, against the last few and, in the end, against how it is as a rule, which goes after it slowly: a
// sensor that gets warm sees all of the room a little farther off.
static const float NOW_SHARE = 0.25f;
static const float USUAL_SHARE = 0.02f;
// It is elsewhere once its edges both are so much farther to one side, millimetres, but no fewer places than this; or it is so much
// nearer or farther: half of the sensor's own step, which grows with the square of the distance, but no less than 6 mm. In real
// pictures the edges of furniture go to and fro by a place, each by itself, and the mean of its distances by 2 mm.
static const float ASIDE_LEAST = 12.0f;
static const float PLACES_LEAST = 0.8f;
static const float NEARER_LEAST = 6.0f;
static const float HALF_STEP = 1.53e-6f;
// Once it is so many places from where it was looked at, it is looked at there.
static const float GONE_LEAST = 2.5f;

typedef enum { OUTSIDE, SILENT, NEARER, HERE, FARTHER } Look;

// What is at a place, for something that is so far off, millimetres, and as much nearer or farther as given.
static inline Look look(const uint16_t *mm, int32_t column, int32_t row, uint32_t far, uint32_t nearer, uint32_t farther)
{
	if (column < 0 || row < 0 || column >= DEPTH_COLUMNS || row >= DEPTH_ROWS)
		return OUTSIDE;
	const uint32_t there = mm[(uint32_t)(row * DEPTH_COLUMNS + column)];
	return !there ? SILENT : there + nearer < far ? NEARER : there > far + farther ? FARTHER : HERE;
}

// Whether at the level of a head's middle it ends on both sides, as a cupboard doesn't.
static bool ends_beside(const uint16_t *mm, int32_t column, int32_t row, uint32_t far)
{
	const int32_t most = heads_places(SIDE_MOST, far);
	for (int32_t way = -1; way <= 1; way += 2) {
		int32_t i = 1;
		while (i <= most && look(mm, column + way * i, row, far, BEFORE, BEHIND) == HERE)
			i++;
		if (i > most)
			return false;
	}
	return true;
}

// How many places to one side the trunk is to be seen, up to so many; and how many it goes on, whatever hides a place or two of
// it.
static int32_t reaches(const uint16_t *mm, int32_t column, int32_t row, uint32_t far, int32_t way)
{
	const int32_t most = heads_places(260, far);
	int32_t end = 0;
	uint32_t silent = 0;
	for (int32_t i = 1; i <= most && silent <= 2; i++) {
		const Look there = look(mm, column + way * i, row, far, KNEES, LEANS);
		if (there == OUTSIDE || there == FARTHER)
			break;
		silent = there == SILENT ? silent + 1 : 0;
		if (there == HERE)
			end = i;
	}
	return end;
}

static int32_t goes_on(const uint16_t *mm, int32_t column, int32_t row, uint32_t trunk, int32_t way, int32_t most)
{
	int32_t end = 0;
	for (int32_t i = 1; i <= most && i <= end + 3; i++) {
		const Look there = look(mm, column + way * i, row, trunk, TRUNK_THICK, TRUNK_DEEP);
		if (there == HERE)
			end = i;
		else if (there != SILENT)
			break;
	}
	return end;
}

// Whether below a head there is a trunk about as far off, and shoulders on both sides of it that end there. Whatever is nearer may
// hide some of them, but behind them nothing is to be seen.
static bool on_shoulders(const uint16_t *mm, int32_t column, int32_t row, uint32_t far)
{
	static const int16_t downs[] = { 200, 240, 280, 320, 360 };
	static const int16_t trunk_downs[] = { 200, 250, 310, 380 };
	enum { ENDS_BY = 280 };
	uint32_t farther = 0;
	uint32_t here = 0;
	uint32_t sum = 0;
	for (uint32_t i = 0; i < 4; i++) {
		for (int32_t aside = -70; aside <= 70; aside += 70) {
			const int32_t x = column + heads_places(aside, far);
			const int32_t y = row + heads_places(trunk_downs[i], far);
			const Look there = look(mm, x, y, far, LEANS, LEANS);
			farther += there == FARTHER;
			if (there == HERE) {
				sum += mm[(uint32_t)(y * DEPTH_COLUMNS + x)];
				here++;
			}
		}
	}
	if (farther > 1 || here < 3)
		return false;
	const uint32_t trunk = sum / here;
	if (trunk + TRUNK_NEARER < far || trunk > far + TRUNK_FARTHER)
		return false;
	const int32_t least = heads_places(95, far);
	const int32_t shoulder = heads_places(SHOULDER_MOST, far);
	const int32_t company = heads_places(COMPANY_MOST, far);
	int32_t left = 0;
	int32_t right = 0;
	bool end = false;
	for (uint32_t i = 0; i < sizeof downs / sizeof downs[0]; i++) {
		const int32_t y = row + heads_places(downs[i], far);
		if (look(mm, column, y, far, KNEES, LEANS) == FARTHER)
			continue;
		const int32_t to_left = reaches(mm, column, y, far, -1);
		const int32_t to_right = reaches(mm, column, y, far, 1);
		left = to_left > left ? to_left : left;
		right = to_right > right ? to_right : right;
		if (end || downs[i] > ENDS_BY)
			continue;
		const int32_t one = goes_on(mm, column, y, trunk, -1, company + 1);
		const int32_t other = goes_on(mm, column, y, trunk, 1, company + 1);
		end = (one <= shoulder && other <= company) || (other <= shoulder && one <= company);
	}
	return end && left >= least && right >= least && left + right >= heads_places(290, far);
}

bool heads_is(const uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS], int32_t column, int32_t row)
{
	// Across and down from the middle, millimetres: on the head, and beyond it, but for where the neck is.
	static const int16_t within[][2] = { { 55, 0 }, { 39, 39 }, { 0, 55 }, { -39, 39 }, { -55, 0 }, { -39, -39 }, { 0, -55 },
		{ 39, -39 } };
	static const int16_t around[][2] = { { 130, 75 }, { 148, 26 }, { 148, -26 }, { 130, -75 }, { 96, -115 }, { 51, -141 },
		{ -51, -141 }, { -96, -115 }, { -130, -75 }, { -148, -26 }, { -148, 26 }, { -130, 75 } };
	const uint32_t far = mm[(uint32_t)(row * DEPTH_COLUMNS + column)];
	if (!far || far > FARTHEST)
		return false;
	// Most places are done with here: right above them is more of the same.
	const Look above = look(mm, column, row - heads_places(150, far), far, BEFORE, BEHIND);
	if (above != SILENT && above != FARTHER)
		return false;
	uint32_t here = 0;
	uint32_t other = 0;
	for (uint32_t i = 0; i < sizeof within / sizeof within[0]; i++) {
		const Look there = look(mm, column + heads_places(within[i][0], far), row + heads_places(within[i][1], far), far, ROUND, ROUND);
		here += there == HERE;
		other += there == NEARER || there == FARTHER;
	}
	if (here < 5 || other > 1)
		return false;
	// A raised arm may be beside it.
	uint32_t free = 0;
	for (uint32_t i = 0; i < sizeof around / sizeof around[0]; i++) {
		const Look there = look(mm, column + heads_places(around[i][0], far), row + heads_places(around[i][1], far), far, BEFORE, BEHIND);
		free += there == SILENT || there == FARTHER;
	}
	return free >= 7 && ends_beside(mm, column, row, far) && on_shoulders(mm, column, row, far);
}

// The places that may be the middle of one head, added up.
typedef struct {
	float columns, rows, mms;
	uint32_t places;
} Found;

static Head middle_of(const Found *found)
{
	const float per = 1.0f / (float)found->places;
	return (Head){ found->columns * per, found->rows * per, found->mms * per };
}

static bool near(const Head *one, const Head *other, int32_t aside, int32_t down, float deep)
{
	const uint32_t far = (uint32_t)one->mm;
	return fabsf(one->column - other->column) <= (float)heads_places(aside, far) &&
		fabsf(one->row - other->row) <= (float)heads_places(down, far) && fabsf(one->mm - other->mm) <= deep;
}

static uint32_t gather(const uint16_t *mm, Found found[FOUND_MAX])
{
	uint32_t count = 0;
	for (int32_t row = 0; row < DEPTH_ROWS; row += APART) {
		for (int32_t column = 0; column < DEPTH_COLUMNS; column += APART) {
			if (!heads_is(mm, column, row))
				continue;
			const Head here = { (float)column, (float)row, (float)mm[(uint32_t)(row * DEPTH_COLUMNS + column)] };
			uint32_t i = 0;
			while (i < count) {
				const Head middle = middle_of(&found[i]);
				if (near(&here, &middle, 110, 130, 200.0f))
					break;
				i++;
			}
			if (i == FOUND_MAX)
				continue;
			if (i == count)
				found[count++] = (Found){ .places = 0 };
			found[i].columns += here.column;
			found[i].rows += here.row;
			found[i].mms += here.mm;
			found[i].places++;
		}
	}
	return count;
}

// Whether what looks like a head is a hand or a cushion held before the trunk of somebody whose head is above it.
static bool below_another(const Found *found, uint32_t count, uint32_t one)
{
	const Head low = middle_of(&found[one]);
	for (uint32_t i = 0; i < count; i++) {
		const Head high = middle_of(&found[i]);
		if (i != one && found[i].places >= SAY_LEAST && high.row < low.row && near(&low, &high, 250, 700, 450.0f))
			return true;
	}
	return false;
}

// How far the head goes on from a place to one side, in places, or -1 if that is farther than a head is wide.
static int32_t ends(const uint16_t *mm, int32_t column, int32_t row, uint32_t far, int32_t way)
{
	const int32_t most = heads_places(160, far);
	for (int32_t i = 1; i <= most; i++) {
		if (look(mm, column + way * i, row, far, DEEP, DEEP) != HERE)
			return i - 1;
	}
	return -1;
}

// Measures a head where it was: by its edges, and by all of its middle together, which is ten times as fine as any one place. 0 for
// what can't be measured.
static void measure(const uint16_t *mm, const Head *at, float marks[HEAD_MARKS])
{
	const uint32_t far = (uint32_t)at->mm;
	const int32_t column = (int32_t)(at->column + 0.5f);
	const int32_t row = (int32_t)(at->row + 0.5f);
	const int32_t reach = heads_places(50, far);
	int32_t sums[2] = { 0, 0 };
	int32_t rows[2] = { 0, 0 };
	uint32_t whole = 0;
	uint32_t here = 0;
	for (int32_t y = row - reach; y <= row + reach; y++) {
		for (int32_t x = column - reach; x <= column + reach; x++) {
			if (look(mm, x, y, far, DEEP, DEEP) == HERE) {
				whole += mm[(uint32_t)(y * DEPTH_COLUMNS + x)];
				here++;
			}
		}
		if (look(mm, column, y, far, DEEP, DEEP) != HERE)
			continue;
		for (uint32_t side = 0; side < 2; side++) {
			const int32_t end = ends(mm, column, y, far, side ? 1 : -1);
			sums[side] += end < 0 ? 0 : end;
			rows[side] += end >= 0;
		}
	}
	for (uint32_t side = 0; side < 2; side++) {
		const float out = (float)sums[side] / (float)(rows[side] ? rows[side] : 1);
		marks[side] = rows[side] > reach ? (float)column + (side ? out : -out) : 0.0f;
	}
	const uint32_t all = (uint32_t)((2 * reach + 1) * (2 * reach + 1));
	marks[2] = here * 3 >= all ? (float)whole / (float)here : 0.0f;
}

static void take_marks(HeadSeen *seen, const float marks[HEAD_MARKS])
{
	for (uint32_t i = 0; i < HEAD_MARKS; i++) {
		if (marks[i] <= 0.0f)
			continue;
		const float share = 1.0f / (float)++seen->measured[i];
		seen->now[i] += fmaxf(share, NOW_SHARE) * (marks[i] - seen->now[i]);
		seen->usual[i] += fmaxf(share, USUAL_SHARE) * (marks[i] - seen->usual[i]);
	}
}

static bool known(const HeadSeen *seen, uint32_t mark)
{
	return seen->measured[mark] > FIRST_LOOKS;
}

// Whether it isn't where it is as a rule. What only comes and goes beside it moves one of its edges, and not the other.
static bool is_elsewhere(const HeadSeen *seen)
{
	const float far = seen->usual[2];
	const float left = seen->now[0] - seen->usual[0];
	const float right = seen->now[1] - seen->usual[1];
	const float aside = fmaxf(PLACES_LEAST, ASIDE_LEAST * 144.0f / seen->head.mm);
	return (known(seen, 2) && fabsf(seen->now[2] - far) > fmaxf(NEARER_LEAST, HALF_STEP * far * far)) ||
		(known(seen, 0) && known(seen, 1) && (fminf(left, right) > aside || fmaxf(left, right) < -aside));
}

static void look_again(HeadSeen *seen, const uint16_t *mm, const Head *head)
{
	float marks[HEAD_MARKS];
	measure(mm, &seen->at, marks);
	const bool left = marks[2] <= 0.0f && known(seen, 2);
	take_marks(seen, marks);
	seen->head = *head;
	seen->seen++;
	seen->missed = 0;
	if (left || is_elsewhere(seen)) {
		seen->moves++;
		if (fabsf(head->column - seen->at.column) > GONE_LEAST || fabsf(head->row - seen->at.row) > GONE_LEAST) {
			seen->at = *head;
			memset(seen->measured, 0, sizeof seen->measured);
		}
	} else if (known(seen, 2)) {
		seen->moves = 0;
	}
}

bool heads_stirs(const HeadSeen *seen)
{
	return seen->moves >= MOVES_LEAST;
}

void heads_look(Heads *heads, const uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS])
{
	Found found[FOUND_MAX];
	const uint32_t count = gather(mm, found);
	bool again[HEADS_MAX] = { false };
	for (uint32_t i = 0; i < count; i++) {
		if (found[i].places < SAY_LEAST || below_another(found, count, i))
			continue;
		const Head head = middle_of(&found[i]);
		uint32_t which = 0;
		while (which < heads->count && (again[which] || !near(&head, &heads->one[which].head, 180, 180, 250.0f)))
			which++;
		if (which == HEADS_MAX)
			continue;
		if (which == heads->count)
			heads->one[heads->count++] = (HeadSeen){ .at = head };
		look_again(&heads->one[which], mm, &head);
		again[which] = true;
	}
	uint32_t kept = 0;
	for (uint32_t i = 0; i < heads->count; i++) {
		HeadSeen *const seen = &heads->one[i];
		seen->missed += !again[i];
		if (seen->missed <= MISSED_MOST)
			heads->one[kept++] = *seen;
	}
	heads->count = kept;
}
