#include "mirror.h"

#include <math.h>
#include <string.h>

#include "four.h"

enum {
	// How far the smoothing reaches, places each way.
	REACH = 2,
	// Pieces of the skin smaller than this are put together, pixels; at most so many places of it each way.
	PIECE_LEAST = 3,
	COARSEST = 4,
	// The player's own picture lies on every second place of the skin, or every fourth if that would be more squares than this.
	SQUARES_MOST = 1200,
};

// What one picture says of a place counts by so much against those before it.
static const float FRESH = 0.55f;
// A place that is so much nearer or farther than a picture ago shows something else, millimetres.
static const float ELSEWHERE = 150.0f;
// Where the skin begins to show, and where it is all there: shares of the smoothed places that are the player's.
static const float EDGE_FROM = 0.34f;
static const float EDGE_TO = 0.66f;
// The view from above, as src/stage.c has it: 0.17 radians.
static const float VIEW_COS = 0.98558f;
static const float VIEW_SIN = 0.16918f;
// Towards the light.
static const Vec LIGHT = { -0.4243f, 0.5657f, 0.7071f };

void mirror_start(MirrorMaker *maker)
{
	memset(maker, 0, sizeof *maker);
	maker->first_column = DEPTH_COLUMNS;
	maker->first_row = DEPTH_ROWS;
}

static uint32_t least_of(uint32_t a, uint32_t b)
{
	return a < b ? a : b;
}

static uint32_t most_of(uint32_t a, uint32_t b)
{
	return a > b ? a : b;
}

static bool any_in(const Outline *outline, uint32_t row)
{
	Sixteen any = sixteen_all(0);
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16)
		any |= sixteen_load(&outline->player[row * DEPTH_COLUMNS + column]);
	return sixteen_any(any);
}

// The part of the picture that the player is in, with room for the smoothing. False if they aren't in it at all.
static bool find_part(const Outline *outline, uint32_t part[4])
{
	_Alignas(16) uint8_t columns[DEPTH_COLUMNS];
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
		Sixteen any = sixteen_all(0);
		for (uint32_t row = 0; row < DEPTH_ROWS; row++)
			any |= sixteen_load(&outline->player[row * DEPTH_COLUMNS + column]);
		sixteen_store(any, &columns[column]);
	}
	part[0] = 0;
	while (part[0] < DEPTH_COLUMNS && !columns[part[0]])
		part[0]++;
	if (part[0] == DEPTH_COLUMNS)
		return false;
	part[1] = DEPTH_COLUMNS - 1;
	while (!columns[part[1]])
		part[1]--;
	part[2] = 0;
	while (!any_in(outline, part[2]))
		part[2]++;
	part[3] = DEPTH_ROWS - 1;
	while (!any_in(outline, part[3]))
		part[3]--;
	part[0] -= least_of(part[0], REACH);
	part[1] = least_of(part[1] + REACH, DEPTH_COLUMNS - 1);
	part[2] -= least_of(part[2], REACH);
	part[3] = least_of(part[3] + REACH, DEPTH_ROWS - 1);
	return true;
}

// Four places with their neighbours along one way, the nearer ones the more.
static inline Four smooth(Four second_before, Four before, Four here, Four after, Four second_after)
{
	return here * four_all(0.375f) + (before + after) * four_all(0.25f) + (second_before + second_after) * four_all(0.0625f);
}

static inline Four smooth_across(Four before, Four here, Four after)
{
	return smooth(four_slid(before, here, 2), four_slid(before, here, 3), here, four_slid(here, after, 1),
		four_slid(here, after, 2));
}

static inline Four smooth_down(const float *here)
{
	return smooth(four_load(here - 2 * DEPTH_COLUMNS), four_load(here - DEPTH_COLUMNS), four_load(here),
		four_load(here + DEPTH_COLUMNS), four_load(here + 2 * DEPTH_COLUMNS));
}

// Smooths a row of the picture along itself: which share of its places is the player's, and how far off these are, together.
static void smooth_row(MirrorMaker *maker, const Outline *outline, uint32_t row)
{
	const Four none = four_all(0.0f);
	const Four one = four_all(1.0f);
	// How far off the player's places are, and 0 for the others and for four beyond the row.
	_Alignas(16) float line[DEPTH_COLUMNS + 4];
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
		const uint32_t place = row * DEPTH_COLUMNS + column;
		const Sixteen player = sixteen_load(&outline->player[place]);
		const Eight first = eight_load(&outline->mm[place]) & eight_more(sixteen_first(player), eight_all(0));
		const Eight last = eight_load(&outline->mm[place + 8]) & eight_more(sixteen_last(player), eight_all(0));
		four_store(four_from_whole(eight_first(first)), &line[column]);
		four_store(four_from_whole(eight_last(first)), &line[column + 4]);
		four_store(four_from_whole(eight_first(last)), &line[column + 8]);
		four_store(four_from_whole(eight_last(last)), &line[column + 12]);
	}
	four_store(none, &line[DEPTH_COLUMNS]);
	float *const share = &maker->share[(row + REACH) * DEPTH_COLUMNS];
	float *const sum = &maker->sum[(row + REACH) * DEPTH_COLUMNS];
	Four before = none;
	Four here = four_load(line);
	Four theirs_before = none;
	Four theirs = four_only(one, four_more(here, none));
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 4) {
		const Four after = four_load(&line[column + 4]);
		const Four theirs_after = four_only(one, four_more(after, none));
		four_store(smooth_across(theirs_before, theirs, theirs_after), &share[column]);
		four_store(smooth_across(before, here, after), &sum[column]);
		before = here;
		here = after;
		theirs_before = theirs;
		theirs = theirs_after;
	}
}

// Takes what the picture says of four places into what is known of them, which fades where the player has gone from. Returns of
// which it is known how far off they are.
static inline FourBits take_four(MirrorMaker *maker, uint32_t place, Four share, Four sum)
{
	const Four little = four_all(0.01f);
	const Four was_solid = four_load(&maker->solid[place]);
	const Four before = four_load(&maker->far[place]);
	const FourBits says = four_more(share, little);
	const Four far = sum * four_over(four_most(share, little));
	const Four moved = far - before;
	const FourBits same = four_more(was_solid, four_all(0.05f)) & four_more(four_all(ELSEWHERE), four_size(moved));
	const Four now = four_pick(same, before + four_all(FRESH) * moved, far);
	four_store(four_pick(says, now, before), &maker->far[place]);
	const Four fading = was_solid + four_all(FRESH) * (share - was_solid);
	const Four solid = four_but(fading, four_more(little, fading));
	four_store(solid, &maker->solid[place]);
	return says | four_more(solid, four_all(0.0f));
}

// Places beside the player, where nothing is known of how far off they are, get it from their neighbours: the skin's edge runs
// out over them. In a row those after a known one get it from that; and where the row begins without one, from the row above, whose
// places have theirs from the one numbered `from` on. Returns where that is in this row; `end` if nothing is known yet.
static uint32_t fill_row(float *far, const float *known, uint32_t first, uint32_t end, uint32_t from)
{
	uint32_t at = first;
	while (at < from && known[at] == 0.0f)
		at++;
	if (at == end)
		return end;
	float carried = known[at] > 0.0f ? far[at] : far[(int32_t)at - DEPTH_COLUMNS];
	for (uint32_t column = first; column < at; column++)
		far[column] = carried;
	for (uint32_t column = at; column < end; column++) {
		carried = known[column] > 0.0f ? far[column] : carried;
		far[column] = carried;
	}
	return at;
}

// Takes the picture's part into what is known; `end` is where its columns end, in fours.
static void take_part(MirrorMaker *maker, const Outline *outline, const uint32_t part[4], uint32_t end)
{
	// Above and below the part are neighbours, too, of whom none is the player's.
	for (uint32_t row = part[2] - least_of(part[2], REACH); row <= part[3] + REACH && row < DEPTH_ROWS; row++)
		smooth_row(maker, outline, row);
	uint32_t from = end;
	uint32_t empty = 0;
	for (uint32_t row = part[2]; row <= part[3]; row++) {
		const uint32_t place = row * DEPTH_COLUMNS;
		const uint32_t in_room = place + REACH * DEPTH_COLUMNS;
		_Alignas(16) float known[DEPTH_COLUMNS];
		for (uint32_t column = part[0]; column < end; column += 4) {
			const FourBits which = take_four(maker, place + column, smooth_down(&maker->share[in_room + column]),
				smooth_down(&maker->sum[in_room + column]));
			four_store(four_only(four_all(1.0f), which), &known[column]);
		}
		from = fill_row(&maker->far[place], known, part[0], end, from);
		empty += from == end;
	}
	// The rows above the first of which anything is known have it from that one's end.
	for (uint32_t row = part[2]; from < end && row < part[2] + empty; row++) {
		for (uint32_t column = part[0]; column < end; column++)
			maker->far[row * DEPTH_COLUMNS + column] = maker->far[(part[2] + empty) * DEPTH_COLUMNS + end - 1];
	}
}

// A row of the skin's points: where they are in the room, and how solid each is, 0 to 255; and room for four more, which aren't
// there and so are 0.
typedef struct {
	_Alignas(16) float x[DEPTH_COLUMNS + 4], y[DEPTH_COLUMNS + 4], z[DEPTH_COLUMNS + 4];
	_Alignas(16) uint32_t solid[DEPTH_COLUMNS + 4];
} PointRow;

// What all rows come to: how many points show, and how far off these are, all together, in four sums each; and in which columns and
// rows anything is known to be solid.
typedef struct {
	FourBits shown;
	Four fars;
	_Alignas(16) uint32_t columns[DEPTH_COLUMNS];
	uint32_t first_row, last_row;
} Extent;

static inline Four within(Four share)
{
	return four_least(four_most(share, four_all(0.0f)), four_all(1.0f));
}

// Shares of 0 to 1 as whole numbers up to 255.
static inline FourBits to_bytes(Four share)
{
	return four_whole(within(share) * four_all(255.0f) + four_all(0.5f));
}

// Finds out where the points of a row are and how solid each is.
static void place_row(const MirrorMaker *maker, const Outline *outline, const OutlineColumns *columns, uint32_t row, uint32_t first,
	uint32_t end, PointRow *points, Extent *extent)
{
	const FourBits none = four_whether(false);
	const Vec way = outline_row(outline, row);
	const Four way_x = four_all(way.x);
	const Four way_y = four_all(way.y);
	const Four way_z = four_all(way.z);
	const Four high = four_all(outline->high);
	FourBits shown = extent->shown;
	Four fars = extent->fars;
	FourBits any = none;
	for (uint32_t column = first; column < end; column += 4) {
		const Four far = four_load(&maker->far[row * DEPTH_COLUMNS + column]);
		const Four solid = four_load(&maker->solid[row * DEPTH_COLUMNS + column]);
		four_store(far * (way_x + four_load(&columns->x[column])), &points->x[column]);
		four_store(far * (way_y + four_load(&columns->y[column])) + high, &points->y[column]);
		four_store(far * (way_z + four_load(&columns->z[column])), &points->z[column]);
		const Four t = within((solid - four_all(EDGE_FROM)) * four_all(1.0f / (EDGE_TO - EDGE_FROM)));
		const FourBits shows = to_bytes(t * t * (four_all(3.0f) - four_all(2.0f) * t));
		four_store_bits(shows, &points->solid[column]);
		const FourBits hidden = four_same(shows, none);
		// A yes is as good as less one.
		shown -= ~hidden;
		fars += four_but(far, hidden);
		const FourBits known = four_more(solid, four_all(0.0f));
		four_store_bits(four_load_bits(&extent->columns[column]) | known, &extent->columns[column]);
		any |= known;
	}
	extent->shown = shown;
	extent->fars = fars;
	if (four_any(any)) {
		extent->first_row = least_of(extent->first_row, row);
		extent->last_row = row;
	}
}

// Four of the room's directions, or places in it.
typedef struct {
	Four x, y, z;
} WideVec;

static inline WideVec wide_at(const PointRow *row, uint32_t column)
{
	return (WideVec){ four_load(&row->x[column]), four_load(&row->y[column]), four_load(&row->z[column]) };
}

static inline WideVec wide_pick(FourBits which, WideVec yes, WideVec no)
{
	return (WideVec){ four_pick(which, yes.x, no.x), four_pick(which, yes.y, no.y), four_pick(which, yes.z, no.z) };
}

static inline WideVec wide_less(WideVec a, WideVec b)
{
	return (WideVec){ a.x - b.x, a.y - b.y, a.z - b.z };
}

static inline FourBits shown_at(const PointRow *row, uint32_t column)
{
	return ~four_same(four_load_bits(&row->solid[column]), four_whether(false));
}

// How bright the light makes four points, 0 to 1, by the ways between their neighbours.
static inline Four light_on(WideVec across, WideVec upward)
{
	const Four least = four_all(1e-10f);
	const Four x = across.y * upward.z - across.z * upward.y;
	const Four y = across.z * upward.x - across.x * upward.z;
	const Four z = across.x * upward.y - across.y * upward.x;
	const Four square = x * x + y * y + z * z;
	const Four over = four_over_root(four_most(square, least));
	// Where the neighbours don't tell which way the skin looks, it looks towards the sensor.
	const FourBits tells = four_more(square, least);
	const Four towards = x * four_all(LIGHT.x) + y * four_all(LIGHT.y) + z * four_all(LIGHT.z);
	const Four lit = four_pick(tells, towards * over, four_all(LIGHT.z));
	const Four ahead = four_pick(tells, z * over, four_all(1.0f));
	// What faces away from the sensor's side lies in a little shade, which draws the edges of what is in front.
	return four_all(0.20f) + four_all(0.62f) * four_most(lit, four_all(0.0f)) + four_all(0.18f) * four_most(ahead, four_all(0.0f));
}

// How bright a point is and how solid, as the four bytes that come after its place in the room.
static inline FourBits looks_of(FourBits light, FourBits solid)
{
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
	return light << 24 | solid << 16;
#else
	return light | solid << 8;
#endif
}

static inline void store_points(MirrorPoint *points, WideVec at, FourBits looks)
{
	const Four first_xz = four_first(at.x, at.z);
	const Four last_xz = four_last(at.x, at.z);
	const Four first_y = four_first(at.y, (Four)looks);
	const Four last_y = four_last(at.y, (Four)looks);
	four_store(four_first(first_xz, first_y), (float *)&points[0]);
	four_store(four_last(first_xz, first_y), (float *)&points[1]);
	four_store(four_first(last_xz, last_y), (float *)&points[2]);
	four_store(four_last(last_xz, last_y), (float *)&points[3]);
}

// Makes the points of a row, with the light on them, by those of the rows above and below. Neighbours that aren't the player's
// have no say.
static void light_row(const PointRow *above, const PointRow *here, const PointRow *below, uint32_t first, uint32_t end,
	MirrorPoint *points)
{
	WideVec now = wide_at(here, first);
	WideVec before = now;
	FourBits shown_before = four_whether(false);
	FourBits shown = shown_at(here, first);
	for (uint32_t column = first; column < end; column += 4) {
		const WideVec after = wide_at(here, column + 4);
		const FourBits shown_after = shown_at(here, column + 4);
		FourBits light = four_whether(false);
		if (four_any(shown)) {
			const WideVec left = { four_slid(before.x, now.x, 3), four_slid(before.y, now.y, 3), four_slid(before.z, now.z, 3) };
			const WideVec right = { four_slid(now.x, after.x, 1), four_slid(now.y, after.y, 1), four_slid(now.z, after.z, 1) };
			// The sensor's columns run to the player's left, as they face it; so the one before is farther to the right.
			const WideVec across = wide_less(wide_pick(four_slid(shown_before, shown, 3), left, now),
				wide_pick(four_slid(shown, shown_after, 1), right, now));
			const WideVec upward = wide_less(wide_pick(shown_at(above, column), wide_at(above, column), now),
				wide_pick(shown_at(below, column), wide_at(below, column), now));
			light = to_bytes(light_on(across, upward)) & shown;
		}
		store_points(&points[column - first], now, looks_of(light, four_load_bits(&here->solid[column])));
		before = now;
		shown_before = shown;
		now = after;
		shown = shown_after;
	}
}

// A measure as it was, unless it has changed by more than a twentieth.
static float held(float before, float now)
{
	return fabsf(now - before) > 0.05f * before ? now : before;
}

// The place that is nearest to `at` in what goes from `first` to `last`, counted from the first.
static uint32_t place_in(float at, uint32_t first, uint32_t last)
{
	return at <= (float)first ? 0 : at >= (float)last ? last - first : (uint32_t)(at - (float)first + 0.5f);
}

// Finds the place that looks the way the view does.
static void find_ahead(const Outline *outline, const uint32_t whole[4], Mirror *mirror)
{
	const Vec ahead = outline_to_lens(outline, vec(0.0f, outline->high - VIEW_SIN, -VIEW_COS));
	float column = DEPTH_COLUMNS / 2.0f;
	float row = DEPTH_ROWS / 2.0f;
	(void)depth_seen(ahead.x, ahead.y, ahead.z, &column, &row);
	mirror->column = place_in(column, whole[0], whole[1]);
	mirror->row = place_in(row, whole[2], whole[3]);
}

void mirror_make(MirrorMaker *maker, const Outline *outline, Mirror *mirror)
{
	uint32_t part[4];
	const bool there = find_part(outline, part);
	// What the picture before had still fades.
	const bool faded = maker->first_column <= maker->last_column && maker->first_row <= maker->last_row;
	mirror->columns = 0;
	mirror->rows = 0;
	mirror->own = 0.0f;
	mirror->coloured = false;
	if (!there && !faded)
		return;
	uint32_t whole[4] = { part[0], part[1], part[2], part[3] };
	if (faded) {
		whole[0] = there ? least_of(part[0], maker->first_column) : maker->first_column;
		whole[1] = there ? most_of(part[1], maker->last_column) : maker->last_column;
		whole[2] = there ? least_of(part[2], maker->first_row) : maker->first_row;
		whole[3] = there ? most_of(part[3], maker->last_row) : maker->last_row;
	}
	// Drawn coarsely, the skin has only every so many places of this part. They must be the same ones of the picture each
	// time, or it shimmers as the part grows and shrinks with the player's edge.
	whole[0] -= whole[0] % COARSEST;
	whole[1] = least_of((whole[1] + COARSEST - 1) / COARSEST * COARSEST, DEPTH_COLUMNS - 1);
	whole[2] -= whole[2] % COARSEST;
	whole[3] = least_of((whole[3] + COARSEST - 1) / COARSEST * COARSEST, DEPTH_ROWS - 1);
	mirror->first_column = whole[0];
	mirror->first_row = whole[2];
	mirror->columns = whole[1] - whole[0] + 1;
	mirror->rows = whole[3] - whole[2] + 1;
	find_ahead(outline, whole, mirror);
	// Four places are worked on at a time, so that up to three beyond the part are as well. None of them is the player's.
	const uint32_t first = whole[0];
	const uint32_t end = whole[1] / 4 * 4 + 4;
	take_part(maker, outline, whole, end);
	OutlineColumns columns;
	outline_columns(outline, &columns);
	Extent extent;
	memset(&extent, 0, sizeof extent);
	extent.first_row = DEPTH_ROWS;
	// Three rows at a time are enough for the light.
	PointRow rows[3];
	memset(rows, 0, sizeof rows);
	PointRow *above = &rows[0];
	PointRow *here = &rows[1];
	PointRow *below = &rows[2];
	place_row(maker, outline, &columns, whole[2], first, end, here, &extent);
	for (uint32_t row = 0; row < mirror->rows; row++) {
		if (row + 1 < mirror->rows)
			place_row(maker, outline, &columns, whole[2] + row + 1, first, end, below, &extent);
		else
			memset(below->solid, 0, sizeof below->solid);
		// In each row but the last what is beyond the part gives way to the row after it.
		light_row(above, here, below, first, end, &mirror->points[row * mirror->columns]);
		PointRow *const spare = above;
		above = here;
		here = below;
		below = spare;
	}
	maker->first_row = extent.first_row;
	maker->last_row = extent.last_row;
	maker->first_column = DEPTH_COLUMNS;
	maker->last_column = 0;
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
		if (extent.columns[column]) {
			maker->first_column = least_of(maker->first_column, column);
			maker->last_column = column;
		}
	}
	const uint32_t shown = four_total(extent.shown);
	_Alignas(16) float fars[4];
	four_store(extent.fars, fars);
	const float far = shown ? (fars[0] + fars[1] + fars[2] + fars[3]) / (float)shown : 0.0f;
	maker->shown = held(maker->shown, (float)shown);
	maker->apart = held(maker->apart, vec_length(vec_sub(outline_place(outline, 1, 0, far), outline_place(outline, 0, 0, far))));
	mirror->shown = maker->shown;
	mirror->apart = maker->apart;
}

void mirror_place(const MirrorView *view, Vec at, float *x, float *y)
{
	const float ahead = at.z - view->centre.z;
	*x = view->x + (at.x - view->centre.x) * view->scale;
	*y = view->y - ((at.y - view->centre.y) * VIEW_COS - ahead * VIEW_SIN) * view->scale;
}

typedef struct {
	const Mirror *mirror;
	const MirrorView *view;
	// The colour at each brightness, worked out once; and how solid all of it is, 0 to 255.
	uint32_t shades[256];
	uint32_t whole;
	// How much of the player's own colours shows.
	float own;
	// It has every so many places of the mirror's, which makes so many across.
	uint32_t step, columns;
} Skin;

static void put_line(const Skin *skin, uint32_t row, DrawCorner *line)
{
	const uint32_t first = row * skin->step * skin->mirror->columns;
	const MirrorPoint *const points = &skin->mirror->points[first];
	const uint32_t *const rgb = &skin->mirror->rgb[first];
	for (uint32_t i = 0; i < skin->columns; i++) {
		const MirrorPoint *const point = &points[i * skin->step];
		mirror_place(skin->view, point->at, &line[i].x, &line[i].y);
		uint32_t shade = skin->shades[point->light];
		if (skin->own > 0.0f && point->solid)
			shade = argb_mix(shade, rgb[i * skin->step], skin->own);
		line[i].argb = shade | (point->solid * skin->whole + 127) / 255 << 24;
	}
}

// Every fourth place of a row, or every second one, as the picture of the player's own colours lies on them.
static void put_picture_line(const Mirror *mirror, const MirrorView *view, uint32_t row, uint32_t step, DrawLetter *line)
{
	const MirrorPoint *const points = &mirror->points[row * step * mirror->columns];
	for (uint32_t i = 0; i * step < mirror->columns; i++) {
		mirror_place(view, points[i * step].at, &line[i].x, &line[i].y);
		// A place's middle is that of its four dots.
		line[i].u = (float)(2 * (mirror->first_column + i * step) + 1) / MIRROR_DOTS_ACROSS;
		line[i].v = (float)(2 * (mirror->first_row + row * step) + 1) / MIRROR_DOTS_DOWN;
	}
}

static bool all_solid(const Mirror *mirror, uint32_t row, uint32_t column, uint32_t step)
{
	const MirrorPoint *const above = &mirror->points[row * step * mirror->columns + column * step];
	const MirrorPoint *const below = above + step * mirror->columns;
	return (above[0].solid & above[step].solid & below[0].solid & below[step].solid) == 255;
}

// Lays the picture over every square of the skin that is all there, in the skin's own order.
static void draw_own(DrawList *list, const Mirror *mirror, const MirrorView *view, float share)
{
	uint32_t step = 2;
	while (mirror->shown > (float)(SQUARES_MOST * step * step) && step < COARSEST)
		step *= 2;
	// The last row and column that have a neighbour.
	const uint32_t columns = (mirror->columns - 1) / step;
	const uint32_t rows = (mirror->rows - 1) / step;
	if (columns == 0 || rows == 0)
		return;
	const uint32_t column = least_of((mirror->column + step / 2) / step, columns);
	const uint32_t from = least_of((mirror->row + step / 2) / step, rows);
	DrawLetter lines[2][DEPTH_COLUMNS];
	for (uint32_t down = 0; down < 2; down++) {
		uint32_t now = 0;
		put_picture_line(mirror, view, from, step, lines[now]);
		for (uint32_t i = 1; i <= (down ? rows - from : from); i++) {
			now ^= 1;
			const uint32_t row = down ? from + i : from - i;
			put_picture_line(mirror, view, row, step, lines[now]);
			const DrawLetter *const above = lines[down ? now ^ 1 : now];
			const DrawLetter *const below = lines[down ? now : now ^ 1];
			const uint32_t upper = down ? row - 1 : row;
			for (uint32_t at = column; at < columns; at++) {
				if (all_solid(mirror, upper, at, step))
					draw_picture_strip(list, &above[at], &below[at], 2);
			}
			for (uint32_t at = column; at-- > 0;) {
				if (all_solid(mirror, upper, at, step))
					draw_picture_strip(list, &above[at], &below[at], 2);
			}
		}
	}
	draw_picture(list, mirror->dots, 2 * mirror->first_row, 2 * (mirror->first_row + mirror->rows), share);
}

void mirror_draw(DrawList *list, const Mirror *mirror, const MirrorView *view, uint32_t argb, uint32_t triangles_most)
{
	if (mirror->columns < 2 || mirror->rows < 2 || mirror->shown < 1.0f)
		return;
	Skin skin = { .mirror = mirror, .view = view, .whole = argb >> 24, .own = mirror->coloured && !view->pale ? mirror->own : 0.0f,
		.step = mirror->apart * view->scale < PIECE_LEAST ? 2 : 1 };
	while (mirror->shown * 2.0f / (float)(skin.step * skin.step) > (float)triangles_most && skin.step < COARSEST)
		skin.step *= 2;
	for (uint32_t i = 0; i < 256; i++)
		skin.shades[i] = argb_light(argb, 0.30f + 0.92f * (float)i / 255.0f) & 0x00FFFFFF;
	skin.columns = (mirror->columns + skin.step - 1) / skin.step;
	const uint32_t rows = (mirror->rows + skin.step - 1) / skin.step;
	const uint32_t column = least_of((mirror->column + skin.step / 2) / skin.step, skin.columns - 1);
	const uint32_t from = least_of((mirror->row + skin.step / 2) / skin.step, rows - 1);
	DrawCorner lines[2][DEPTH_COLUMNS];
	// Upwards from the row that looks the way the view does, then downwards; and in each strip to the one side of the place
	// that does, then to the other.
	for (uint32_t down = 0; down < 2; down++) {
		uint32_t now = 0;
		put_line(&skin, from, lines[now]);
		for (uint32_t i = 1; i <= (down ? rows - 1 - from : from); i++) {
			now ^= 1;
			put_line(&skin, down ? from + i : from - i, lines[now]);
			const DrawCorner *const above = lines[down ? now ^ 1 : now];
			const DrawCorner *const below = lines[down ? now : now ^ 1];
			draw_strip(list, &above[column], &below[column], skin.columns - column);
			for (uint32_t at = column; at-- > 0;)
				draw_strip(list, &above[at], &below[at], 2);
		}
	}
	if (skin.own > 0.0f)
		draw_own(list, mirror, view, skin.own * (float)skin.whole / 255.0f);
}

const uint8_t mirror_bones[MIRROR_BONES][2] = {
	{ JOINT_HEAD, JOINT_CHEST }, { JOINT_CHEST, JOINT_WAIST }, { JOINT_WAIST, JOINT_HIPS },
	{ JOINT_CHEST, JOINT_SHOULDER }, { JOINT_SHOULDER, JOINT_ELBOW }, { JOINT_ELBOW, JOINT_HAND },
	{ JOINT_CHEST, JOINT_SHOULDER + 1 }, { JOINT_SHOULDER + 1, JOINT_ELBOW + 1 }, { JOINT_ELBOW + 1, JOINT_HAND + 1 },
	{ JOINT_HIPS, JOINT_HIP }, { JOINT_HIP, JOINT_KNEE }, { JOINT_KNEE, JOINT_ANKLE }, { JOINT_ANKLE, JOINT_TOE },
	{ JOINT_HIPS, JOINT_HIP + 1 }, { JOINT_HIP + 1, JOINT_KNEE + 1 }, { JOINT_KNEE + 1, JOINT_ANKLE + 1 },
	{ JOINT_ANKLE + 1, JOINT_TOE + 1 },
};

// How strongly a joint shows: what the sensor doesn't see is only supposed.
static float strong(const Body *body, uint32_t joint)
{
	return joint < JOINT_SHOULDER ? 1.0f : 0.25f + 0.75f * fminf(body->seen[joint] * 2.0f, 1.0f);
}

void mirror_draw_bones(DrawList *list, const Body *body, const MirrorView *view, float width, uint32_t argb)
{
	float x[JOINTS];
	float y[JOINTS];
	for (uint32_t i = 0; i < JOINTS; i++)
		mirror_place(view, body->joint[i], &x[i], &y[i]);
	for (uint32_t i = 0; i < MIRROR_BONES; i++) {
		const uint32_t from = mirror_bones[i][0];
		const uint32_t to = mirror_bones[i][1];
		const float share = fminf(strong(body, from), strong(body, to));
		draw_line(list, x[from], y[from], x[to], y[to], width, argb_fade(argb, 0.75f * share));
	}
	for (uint32_t i = 0; i < JOINTS; i++) {
		// The spine's own are in the bones already, and so are the toes.
		if (i == JOINT_WAIST || i == JOINT_HIPS || i == JOINT_CHEST || i >= JOINT_TOE)
			continue;
		const float r = i == JOINT_HEAD ? width * 1.9f : width * 1.15f;
		draw_disc(list, x[i], y[i], r, argb_fade(argb, strong(body, i)));
	}
}

void mirror_draw_shadow(DrawList *list, const Body *body, const MirrorView *view)
{
	static const uint8_t over[] = { JOINT_HIPS, JOINT_CHEST, JOINT_KNEE, JOINT_KNEE + 1, JOINT_ANKLE, JOINT_ANKLE + 1,
		JOINT_HAND, JOINT_HAND + 1 };
	for (uint32_t i = 0; i < sizeof over; i++) {
		const Vec at = body->joint[over[i]];
		const float high = fmaxf(at.y, 0.0f);
		float x;
		float y;
		mirror_place(view, vec(at.x, view->centre.y, at.z), &x, &y);
		draw_glow(list, x, y, (0.22f + 0.10f * high) * view->scale, 0.38f, argb_fade(0xFF000000, 0.40f / (1.0f + 2.4f * high)));
	}
}
