#include "mirror.h"

#include <math.h>
#include <string.h>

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

// The part of the picture that the player is in, with room for the smoothing. False if they aren't in it at all.
static bool find_part(const Outline *outline, uint32_t part[4])
{
	part[0] = DEPTH_COLUMNS;
	part[1] = 0;
	part[2] = DEPTH_ROWS;
	part[3] = 0;
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		const uint8_t *const player = &outline->player[row * DEPTH_COLUMNS];
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
			if (!player[column])
				continue;
			part[0] = least_of(part[0], column);
			part[1] = most_of(part[1], column);
			part[2] = least_of(part[2], row);
			part[3] = row;
		}
	}
	if (part[0] > part[1])
		return false;
	part[0] -= least_of(part[0], REACH);
	part[1] = least_of(part[1] + REACH, DEPTH_COLUMNS - 1);
	part[2] -= least_of(part[2], REACH);
	part[3] = least_of(part[3] + REACH, DEPTH_ROWS - 1);
	return true;
}

// Each place with its neighbours along one way, `step` places apart, the nearer ones the more. Beyond the edge is nothing.
static void smooth_line(const float *from, float *to, uint32_t count, uint32_t step)
{
	static const float weights[REACH + 1] = { 0.375f, 0.25f, 0.0625f };
	for (uint32_t i = 0; i < count; i++) {
		float sum = from[i * step] * weights[0];
		for (uint32_t off = 1; off <= REACH; off++) {
			sum += i >= off ? from[(i - off) * step] * weights[off] : 0.0f;
			sum += i + off < count ? from[(i + off) * step] * weights[off] : 0.0f;
		}
		to[i * step] = sum;
	}
}

static void smooth_part(float *of, const uint32_t part[4])
{
	float line[DEPTH_COLUMNS > DEPTH_ROWS ? DEPTH_COLUMNS : DEPTH_ROWS];
	const uint32_t columns = part[1] - part[0] + 1;
	const uint32_t rows = part[3] - part[2] + 1;
	for (uint32_t row = part[2]; row <= part[3]; row++) {
		float *const places = &of[row * DEPTH_COLUMNS + part[0]];
		smooth_line(places, line, columns, 1);
		memcpy(places, line, columns * sizeof line[0]);
	}
	for (uint32_t column = part[0]; column <= part[1]; column++) {
		float *const places = &of[part[2] * DEPTH_COLUMNS + column];
		for (uint32_t i = 0; i < rows; i++)
			line[i] = places[i * DEPTH_COLUMNS];
		float made[DEPTH_COLUMNS > DEPTH_ROWS ? DEPTH_COLUMNS : DEPTH_ROWS];
		smooth_line(line, made, rows, 1);
		for (uint32_t i = 0; i < rows; i++)
			places[i * DEPTH_COLUMNS] = made[i];
	}
}

// Takes the picture's part into what is known, which fades where the player has gone from.
static void take_part(MirrorMaker *maker, const Outline *outline, const uint32_t part[4])
{
	for (uint32_t row = part[2]; row <= part[3]; row++) {
		for (uint32_t column = part[0]; column <= part[1]; column++) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			const bool theirs = outline->player[place] && outline->mm[place];
			maker->share[place] = theirs ? 1.0f : 0.0f;
			maker->sum[place] = theirs ? (float)outline->mm[place] : 0.0f;
		}
	}
	smooth_part(maker->share, part);
	smooth_part(maker->sum, part);
	for (uint32_t row = part[2]; row <= part[3]; row++) {
		for (uint32_t column = part[0]; column <= part[1]; column++) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			const float share = maker->share[place];
			if (share > 0.01f) {
				const float far = maker->sum[place] / share;
				const float before = maker->far[place];
				const bool same = maker->solid[place] > 0.05f && fabsf(far - before) < ELSEWHERE;
				maker->far[place] = same ? before + FRESH * (far - before) : far;
			}
			maker->solid[place] += FRESH * (share - maker->solid[place]);
			if (maker->solid[place] < 0.01f)
				maker->solid[place] = 0.0f;
		}
	}
}

// Places beside the player, where nothing is known of how far off they are, get it from their neighbours: the skin's edge
// runs out over them.
static void fill_beside(MirrorMaker *maker, const uint32_t part[4])
{
	// What is known holds a share of 1 from here on.
	for (uint32_t row = part[2]; row <= part[3]; row++) {
		for (uint32_t column = part[0]; column <= part[1]; column++) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			const bool known = maker->share[place] > 0.01f || maker->solid[place] > 0.0f;
			const uint32_t from = known ? place : column > part[0] && maker->share[place - 1] == 1.0f ? place - 1
				: row > part[2] && maker->share[place - DEPTH_COLUMNS] == 1.0f ? place - DEPTH_COLUMNS : OUTLINE_PLACES;
			maker->share[place] = from < OUTLINE_PLACES ? 1.0f : 0.0f;
			if (from < OUTLINE_PLACES)
				maker->far[place] = maker->far[from];
		}
	}
	for (uint32_t row = part[3] + 1; row-- > part[2];) {
		for (uint32_t column = part[1] + 1; column-- > part[0];) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			if (maker->share[place] == 1.0f)
				continue;
			const uint32_t from = column < part[1] && maker->share[place + 1] == 1.0f ? place + 1
				: row < part[3] && maker->share[place + DEPTH_COLUMNS] == 1.0f ? place + DEPTH_COLUMNS : OUTLINE_PLACES;
			if (from == OUTLINE_PLACES)
				continue;
			maker->share[place] = 1.0f;
			maker->far[place] = maker->far[from];
		}
	}
}

static uint8_t to_byte(float share)
{
	return share <= 0.0f ? 0 : share >= 1.0f ? 255 : (uint8_t)(share * 255.0f + 0.5f);
}

// How the light falls on a point, by its neighbours. Those that aren't the player's have no say.
static uint8_t light_at(const Mirror *mirror, uint32_t column, uint32_t row)
{
	const MirrorPoint *const here = &mirror->points[row * mirror->columns + column];
	const MirrorPoint *const left = column > 0 && here[-1].solid ? here - 1 : here;
	const MirrorPoint *const right = column + 1 < mirror->columns && here[1].solid ? here + 1 : here;
	const MirrorPoint *const above = row > 0 && here[-(int32_t)mirror->columns].solid ? here - mirror->columns : here;
	const MirrorPoint *const below = row + 1 < mirror->rows && here[mirror->columns].solid ? here + mirror->columns : here;
	// The sensor's columns run to the player's left, as they face it; so the one before is farther to the right.
	const Vec across = vec_sub(left->at, right->at);
	const Vec upward = vec_sub(above->at, below->at);
	const Vec out = vec_unit(vec_cross(across, upward), vec(0.0f, 0.0f, 1.0f));
	const float lit = vec_dot(out, LIGHT);
	// What faces away from the sensor's side lies in a little shade, which draws the edges of what is in front.
	return to_byte(0.20f + 0.62f * fmaxf(lit, 0.0f) + 0.18f * fmaxf(out.z, 0.0f));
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
	take_part(maker, outline, whole);
	fill_beside(maker, whole);
	mirror->first_column = whole[0];
	mirror->first_row = whole[2];
	mirror->columns = whole[1] - whole[0] + 1;
	mirror->rows = whole[3] - whole[2] + 1;
	find_ahead(outline, whole, mirror);
	uint32_t shown = 0;
	float far = 0.0f;
	maker->first_column = DEPTH_COLUMNS;
	maker->last_column = 0;
	maker->first_row = DEPTH_ROWS;
	maker->last_row = 0;
	for (uint32_t row = whole[2]; row <= whole[3]; row++) {
		for (uint32_t column = whole[0]; column <= whole[1]; column++) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			MirrorPoint *const point = &mirror->points[(row - whole[2]) * mirror->columns + column - whole[0]];
			const float t = (maker->solid[place] - EDGE_FROM) / (EDGE_TO - EDGE_FROM);
			point->solid = to_byte(t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t));
			point->at = outline_place(outline, column, row, maker->far[place]);
			shown += point->solid != 0;
			far += point->solid ? maker->far[place] : 0.0f;
			if (maker->solid[place] <= 0.0f)
				continue;
			maker->first_column = least_of(maker->first_column, column);
			maker->last_column = most_of(maker->last_column, column);
			maker->first_row = least_of(maker->first_row, row);
			maker->last_row = row;
		}
	}
	for (uint32_t row = 0; row < mirror->rows; row++) {
		for (uint32_t column = 0; column < mirror->columns; column++) {
			MirrorPoint *const point = &mirror->points[row * mirror->columns + column];
			point->light = point->solid ? light_at(mirror, column, row) : 0;
		}
	}
	far = shown ? far / (float)shown : 0.0f;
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
