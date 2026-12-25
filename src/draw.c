#include "draw.h"

#include <math.h>
#include <string.h>

static const float PI = 3.14159265f;

void draw_start(DrawList *list)
{
	list->corner_count = 0;
	list->letter_count = 0;
	list->command_count = 0;
	list->picture = NULL;
	list->picture_first = 0;
	list->picture_last = 0;
	list->small = NULL;
	list->dropped = 0;
	list->alpha = 1.0f;
	list->dx = 0.0f;
	list->dy = 0.0f;
}

static float clamp(float value, float low, float high)
{
	return value < low ? low : value > high ? high : value;
}

static uint32_t channel(uint32_t argb, uint32_t shift)
{
	return argb >> shift & 0xFF;
}


// These run for every corner of a frame. The console is slow to turn whole numbers into fractions and back, so what is
// all there or not at all is told apart first, and the rest goes by whole numbers.
uint32_t argb_mix(uint32_t from, uint32_t to, float share)
{
	if (share <= 0.0f || from == to)
		return from;
	if (share >= 1.0f)
		return to;
	const int32_t part = (int32_t)(share * 65536.0f);
	uint32_t argb = 0;
	for (uint32_t shift = 0; shift < 32; shift += 8) {
		const int32_t a = (int32_t)channel(from, shift);
		const int32_t b = (int32_t)channel(to, shift);
		argb |= (uint32_t)((a * 65536 + (b - a) * part + 32768) / 65536) << shift;
	}
	return argb;
}

uint32_t argb_fade(uint32_t argb, float share)
{
	if (share >= 1.0f)
		return argb;
	if (share <= 0.0f)
		return argb & 0x00FFFFFF;
	const uint32_t part = (uint32_t)(share * 65536.0f);
	return (argb & 0x00FFFFFF) | ((argb >> 24) * part + 32768) >> 16 << 24;
}

uint32_t argb_light(uint32_t argb, float light)
{
	if (light == 1.0f)
		return argb;
	const uint32_t part = (uint32_t)(clamp(light, 0.0f, 255.0f) * 65536.0f);
	uint32_t made = argb & 0xFF000000;
	for (uint32_t shift = 0; shift < 24; shift += 8) {
		const uint32_t lit = (channel(argb, shift) * part + 32768) >> 16;
		made |= (lit < 255 ? lit : 255) << shift;
	}
	return made;
}

// Room for so many corners more, in the last command if it is of the same kind and colour; NULL if there is none.
static DrawCommand *command_for(DrawList *list, DrawKind kind, uint32_t argb, uint32_t count)
{
	const uint32_t used = kind == DRAW_LETTERS ? list->letter_count : list->corner_count;
	const uint32_t most = kind == DRAW_LETTERS ? DRAW_LETTERS_MAX : DRAW_CORNERS_MAX;
	DrawCommand *last = list->command_count ? &list->commands[list->command_count - 1] : NULL;
	const bool fits = last && last->kind == kind && (kind == DRAW_SHAPES || last->argb == argb);
	if (used + count > most || (!fits && list->command_count == DRAW_COMMANDS_MAX)) {
		list->dropped += count / 3;
		return NULL;
	}
	if (!fits) {
		last = &list->commands[list->command_count++];
		*last = (DrawCommand){ .kind = kind, .first = used, .argb = argb };
	}
	last->count += count;
	return last;
}

typedef struct {
	float x, y;
} Point;

static void add_triangle(DrawList *list, Point a, uint32_t a_argb, Point b, uint32_t b_argb, Point c, uint32_t c_argb)
{
	if (!command_for(list, DRAW_SHAPES, 0, 3))
		return;
	DrawCorner *const corner = &list->corners[list->corner_count];
	corner[0] = (DrawCorner){ a.x + list->dx, a.y + list->dy, argb_fade(a_argb, list->alpha) };
	corner[1] = (DrawCorner){ b.x + list->dx, b.y + list->dy, argb_fade(b_argb, list->alpha) };
	corner[2] = (DrawCorner){ c.x + list->dx, c.y + list->dy, argb_fade(c_argb, list->alpha) };
	list->corner_count += 3;
}

static void add_quad(DrawList *list, Point a, uint32_t a_argb, Point b, uint32_t b_argb, Point c, uint32_t c_argb, Point d,
	uint32_t d_argb)
{
	add_triangle(list, a, a_argb, b, b_argb, c, c_argb);
	add_triangle(list, a, a_argb, c, c_argb, d, d_argb);
}

// How far a corner moves for its two sides to move out by one pixel.
static Point outward(Point before, Point at, Point after, float turn)
{
	Point first = { at.y - before.y, before.x - at.x };
	Point second = { after.y - at.y, at.x - after.x };
	const float first_length = sqrtf(first.x * first.x + first.y * first.y);
	const float second_length = sqrtf(second.x * second.x + second.y * second.y);
	if (first_length < 1e-4f)
		first = second;
	if (second_length < 1e-4f)
		second = first;
	const float a = first_length < 1e-4f ? second_length : first_length;
	const float b = second_length < 1e-4f ? first_length : second_length;
	if (a < 1e-4f || b < 1e-4f)
		return (Point){ 0.0f, 0.0f };
	first = (Point){ first.x / a, first.y / a };
	second = (Point){ second.x / b, second.y / b };
	// A sharp corner's would run far out.
	const float along = fmaxf(1.0f + first.x * second.x + first.y * second.y, 0.35f);
	return (Point){ (first.x + second.x) / along * turn, (first.y + second.y) / along * turn };
}

// A convex shape: its corners in order, each with its colour, about a middle with its own.
static void add_convex(DrawList *list, const Point *points, const uint32_t *argb, uint32_t count, Point middle,
	uint32_t middle_argb)
{
	if (count < 3)
		return;
	float area = 0.0f;
	for (uint32_t i = 0; i < count; i++) {
		const Point a = points[i];
		const Point b = points[(i + 1) % count];
		area += a.x * b.y - b.x * a.y;
	}
	const float turn = area >= 0.0f ? 0.5f : -0.5f;
	Point inner[DRAW_HULL_MAX];
	Point outer[DRAW_HULL_MAX];
	for (uint32_t i = 0; i < count; i++) {
		const Point out = outward(points[(i + count - 1) % count], points[i], points[(i + 1) % count], turn);
		inner[i] = (Point){ points[i].x - out.x, points[i].y - out.y };
		outer[i] = (Point){ points[i].x + out.x, points[i].y + out.y };
	}
	for (uint32_t i = 0; i < count; i++) {
		const uint32_t next = (i + 1) % count;
		add_triangle(list, middle, middle_argb, inner[i], argb[i], inner[next], argb[next]);
		add_quad(list, inner[i], argb[i], outer[i], argb_fade(argb[i], 0.0f), outer[next], argb_fade(argb[next], 0.0f),
			inner[next], argb[next]);
	}
}

void draw_rect(DrawList *list, float x, float y, float width, float height, uint32_t top, uint32_t bottom)
{
	add_quad(list, (Point){ x, y }, top, (Point){ x + width, y }, top, (Point){ x + width, y + height }, bottom,
		(Point){ x, y + height }, bottom);
}

// The points of a circle of radius 1, `steps` of them from the right clockwise, worked out once for each number of steps.
static const Point *circle(uint32_t steps)
{
	enum { KINDS = 12 };
	static struct {
		uint32_t steps;
		Point at[DRAW_HULL_MAX];
	} kept[KINDS];
	uint32_t i = 0;
	while (i < KINDS - 1 && kept[i].steps && kept[i].steps != steps)
		i++;
	if (kept[i].steps != steps) {
		kept[i].steps = steps;
		for (uint32_t step = 0; step < steps; step++) {
			const float angle = 2.0f * PI * (float)step / (float)steps;
			kept[i].at[step] = (Point){ cosf(angle), sinf(angle) };
		}
	}
	return kept[i].at;
}

// The corners of a rectangle with round corners, clockwise from the top left's start.
static uint32_t round_corners(Point *points, float x, float y, float width, float height, float radius)
{
	const float r = clamp(radius, 0.0f, fminf(width, height) / 2.0f);
	const uint32_t steps = r < 1.0f ? 0 : r < 8.0f ? 4 : r < 24.0f ? 8 : 14;
	const Point *const around = steps ? circle(steps * 4) : NULL;
	const Point centres[4] = { { x + r, y + r }, { x + width - r, y + r }, { x + width - r, y + height - r },
		{ x + r, y + height - r } };
	uint32_t count = 0;
	for (uint32_t corner = 0; corner < 4; corner++) {
		for (uint32_t i = 0; i <= steps; i++) {
			// Half way round is the left, where the first corner starts.
			const Point way = steps ? around[(steps * (2 + corner) + i) % (steps * 4)] : (Point){ 0.0f, 0.0f };
			points[count++] = (Point){ centres[corner].x + r * way.x, centres[corner].y + r * way.y };
		}
	}
	return count;
}

void draw_panel(DrawList *list, float x, float y, float width, float height, float radius, uint32_t top, uint32_t bottom)
{
	Point points[DRAW_HULL_MAX];
	uint32_t argb[DRAW_HULL_MAX];
	const uint32_t count = round_corners(points, x, y, width, height, radius);
	for (uint32_t i = 0; i < count; i++)
		argb[i] = argb_mix(top, bottom, (points[i].y - y) / height);
	add_convex(list, points, argb, count, (Point){ x + width / 2.0f, y + height / 2.0f }, argb_mix(top, bottom, 0.5f));
}

// A band along a line of points, faded at both its sides.
static void add_band(DrawList *list, const Point *points, const Point *normals, uint32_t count, bool closed, float thickness,
	uint32_t argb)
{
	const float half = thickness / 2.0f;
	const float at[4] = { -half - 0.5f, -half + 0.5f, half - 0.5f, half + 0.5f };
	const uint32_t clear = argb_fade(argb, 0.0f);
	const uint32_t colours[4] = { clear, argb, argb, clear };
	for (uint32_t i = 0; i + (closed ? 0 : 1) < count; i++) {
		const uint32_t next = (i + 1) % count;
		for (uint32_t side = 0; side < 3; side++) {
			const Point a = { points[i].x + normals[i].x * at[side], points[i].y + normals[i].y * at[side] };
			const Point b = { points[i].x + normals[i].x * at[side + 1], points[i].y + normals[i].y * at[side + 1] };
			const Point c = { points[next].x + normals[next].x * at[side + 1],
				points[next].y + normals[next].y * at[side + 1] };
			const Point d = { points[next].x + normals[next].x * at[side], points[next].y + normals[next].y * at[side] };
			add_quad(list, a, colours[side], b, colours[side + 1], c, colours[side + 1], d, colours[side]);
		}
	}
}

void draw_outline(DrawList *list, float x, float y, float width, float height, float radius, float thickness,
	uint32_t argb)
{
	Point points[DRAW_HULL_MAX];
	Point normals[DRAW_HULL_MAX];
	const float in = thickness / 2.0f;
	const uint32_t count = round_corners(points, x + in, y + in, width - thickness, height - thickness,
		fmaxf(radius - in, 1.0f));
	for (uint32_t i = 0; i < count; i++)
		normals[i] = outward(points[(i + count - 1) % count], points[i], points[(i + 1) % count], 1.0f);
	add_band(list, points, normals, count, true, thickness, argb);
}

static uint32_t circle_steps(float radius)
{
	return radius < 6.0f ? 14 : radius < 20.0f ? 24 : radius < 80.0f ? 44 : 80;
}

void draw_disc(DrawList *list, float x, float y, float radius, uint32_t argb)
{
	Point points[DRAW_HULL_MAX];
	uint32_t colours[DRAW_HULL_MAX];
	const uint32_t steps = circle_steps(radius);
	const Point *const around = circle(steps);
	for (uint32_t i = 0; i < steps; i++) {
		points[i] = (Point){ x + radius * around[i].x, y + radius * around[i].y };
		colours[i] = argb;
	}
	add_convex(list, points, colours, steps, (Point){ x, y }, argb);
}

void draw_glow(DrawList *list, float x, float y, float radius, float flat, uint32_t argb)
{
	enum { RINGS = 5 };
	const uint32_t steps = radius < 90.0f ? 20 : 48;
	// A bell's shape, in a few straight pieces.
	static const float at[RINGS] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
	static const float strong[RINGS] = { 1.0f, 0.82f, 0.42f, 0.11f, 0.0f };
	uint32_t colours[RINGS];
	for (uint32_t ring = 0; ring < RINGS; ring++)
		colours[ring] = argb_fade(argb, strong[ring]);
	const Point *const around = circle(steps);
	for (uint32_t i = 0; i < steps; i++) {
		const Point a = around[i];
		const Point b = around[(i + 1) % steps];
		const Point a_way = { a.x * radius, a.y * radius * flat };
		const Point b_way = { b.x * radius, b.y * radius * flat };
		for (uint32_t ring = 0; ring + 1 < RINGS; ring++) {
			const uint32_t in = colours[ring];
			const uint32_t out = colours[ring + 1];
			const Point inner_a = { x + a_way.x * at[ring], y + a_way.y * at[ring] };
			const Point inner_b = { x + b_way.x * at[ring], y + b_way.y * at[ring] };
			const Point outer_a = { x + a_way.x * at[ring + 1], y + a_way.y * at[ring + 1] };
			const Point outer_b = { x + b_way.x * at[ring + 1], y + b_way.y * at[ring + 1] };
			if (ring == 0)
				add_triangle(list, inner_a, in, outer_a, out, outer_b, out);
			else
				add_quad(list, inner_a, in, outer_a, out, outer_b, out, inner_b, in);
		}
	}
}

void draw_arc(DrawList *list, float x, float y, float radius, float thickness, float from, float to, uint32_t argb)
{
	enum { STEPS_MAX = 120 };
	const float turns = clamp(to - from, 0.0f, 1.0f);
	if (turns <= 0.0005f)
		return;
	const bool closed = turns >= 0.9995f;
	uint32_t steps = (uint32_t)(turns * (float)STEPS_MAX) + 2;
	if (steps > STEPS_MAX)
		steps = STEPS_MAX;
	Point points[STEPS_MAX + 1] = { { 0.0f, 0.0f } };
	Point normals[STEPS_MAX + 1] = { { 0.0f, 0.0f } };
	const uint32_t count = closed ? steps : steps + 1;
	for (uint32_t i = 0; i < count; i++) {
		const float angle = 2.0f * PI * (from + turns * (float)i / (float)steps - 0.25f);
		normals[i] = (Point){ cosf(angle), sinf(angle) };
		points[i] = (Point){ x + normals[i].x * radius, y + normals[i].y * radius };
	}
	add_band(list, points, normals, count, closed, thickness, argb);
	if (!closed) {
		draw_disc(list, points[0].x, points[0].y, thickness / 2.0f, argb);
		draw_disc(list, points[count - 1].x, points[count - 1].y, thickness / 2.0f, argb);
	}
}

void draw_line(DrawList *list, float x0, float y0, float x1, float y1, float width, uint32_t argb)
{
	const DrawDisc ends[2] = { { x0, y0, width / 2.0f }, { x1, y1, width / 2.0f } };
	draw_hull(list, ends, 2, argb, 0.0f);
}

static float cross(Point o, Point a, Point b)
{
	return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

static void sort_points(Point *points, uint32_t count)
{
	for (uint32_t i = 1; i < count; i++) {
		const Point point = points[i];
		uint32_t at = i;
		for (; at > 0 && (points[at - 1].x > point.x || (points[at - 1].x == point.x && points[at - 1].y > point.y)); at--)
			points[at] = points[at - 1];
		points[at] = point;
	}
}

void draw_hull(DrawList *list, const DrawDisc *discs, uint32_t count, uint32_t argb, float relief)
{
	enum { AROUND = 24, POINTS_MAX = AROUND * 6 };
	// A circle's points, worked out once.
	static Point around[AROUND];
	if (around[0].x == 0.0f) {
		for (uint32_t step = 0; step < AROUND; step++) {
			const float angle = 2.0f * PI * ((float)step + 0.5f) / AROUND;
			around[step] = (Point){ cosf(angle), sinf(angle) };
		}
	}
	Point points[POINTS_MAX];
	uint32_t point_count = 0;
	Point middle = { 0.0f, 0.0f };
	for (uint32_t i = 0; i < count && point_count + AROUND <= POINTS_MAX; i++) {
		for (uint32_t step = 0; step < AROUND; step++) {
			points[point_count++] =
				(Point){ discs[i].x + discs[i].r * around[step].x, discs[i].y + discs[i].r * around[step].y };
		}
		middle.x += discs[i].x / (float)count;
		middle.y += discs[i].y / (float)count;
	}
	if (point_count < 3)
		return;
	// Andrew's monotone chain.
	sort_points(points, point_count);
	Point hull[POINTS_MAX + 2];
	uint32_t hull_count = 0;
	for (uint32_t i = 0; i < point_count; i++) {
		while (hull_count >= 2 && cross(hull[hull_count - 2], hull[hull_count - 1], points[i]) <= 0.0f)
			hull_count--;
		hull[hull_count++] = points[i];
	}
	const uint32_t lower = hull_count + 1;
	for (uint32_t i = point_count - 1; i-- > 0;) {
		while (hull_count >= lower && cross(hull[hull_count - 2], hull[hull_count - 1], points[i]) <= 0.0f)
			hull_count--;
		hull[hull_count++] = points[i];
	}
	hull_count--;
	if (hull_count > DRAW_HULL_MAX)
		hull_count = DRAW_HULL_MAX;
	uint32_t colours[DRAW_HULL_MAX];
	for (uint32_t i = 0; i < hull_count; i++) {
		float light = 1.0f;
		if (relief > 0.0f) {
			const Point out = outward(hull[(i + hull_count - 1) % hull_count], hull[i], hull[(i + 1) % hull_count], 1.0f);
			const float length = fmaxf(sqrtf(out.x * out.x + out.y * out.y), 1e-3f);
			// The light stands at the upper left.
			light = 1.0f - relief * (0.45f + 0.55f * (out.x * 0.5f + out.y * 0.866f) / length);
		}
		colours[i] = argb_light(argb, light);
	}
	add_convex(list, hull, colours, hull_count, middle, argb);
}

void draw_shape(DrawList *list, const float (*points)[2], uint32_t count, uint32_t argb)
{
	Point at[DRAW_HULL_MAX];
	uint32_t colours[DRAW_HULL_MAX];
	Point middle = { 0.0f, 0.0f };
	if (count > DRAW_HULL_MAX)
		count = DRAW_HULL_MAX;
	for (uint32_t i = 0; i < count; i++) {
		at[i] = (Point){ points[i][0], points[i][1] };
		colours[i] = argb;
		middle.x += points[i][0] / (float)count;
		middle.y += points[i][1] / (float)count;
	}
	add_convex(list, at, colours, count, middle, argb);
}

void draw_strip(DrawList *list, const DrawCorner *above, const DrawCorner *below, uint32_t count)
{
	for (uint32_t i = 0; i + 1 < count; i++) {
		const DrawCorner *const a = &above[i];
		const DrawCorner *const b = &above[i + 1];
		const DrawCorner *const c = &below[i + 1];
		const DrawCorner *const d = &below[i];
		if ((a->argb | b->argb | c->argb | d->argb) >> 24 == 0)
			continue;
		const Point at[4] = { { a->x, a->y }, { b->x, b->y }, { c->x, c->y }, { d->x, d->y } };
		// Cut from corner to corner where those two are the more alike, so that an edge that runs aslant has no teeth.
		const int32_t one = (int32_t)(a->argb >> 24) - (int32_t)(c->argb >> 24);
		const int32_t other = (int32_t)(b->argb >> 24) - (int32_t)(d->argb >> 24);
		if ((one < 0 ? -one : one) <= (other < 0 ? -other : other)) {
			add_quad(list, at[0], a->argb, at[1], b->argb, at[2], c->argb, at[3], d->argb);
		} else {
			add_quad(list, at[1], b->argb, at[2], c->argb, at[3], d->argb, at[0], a->argb);
		}
	}
}

void draw_picture_strip(DrawList *list, const DrawLetter *above, const DrawLetter *below, uint32_t count)
{
	for (uint32_t i = 0; i + 1 < count; i++) {
		if (list->letter_count + 6 > DRAW_LETTERS_MAX) {
			list->dropped += 2;
			continue;
		}
		const DrawLetter *const from[6] = { &above[i], &above[i + 1], &below[i], &below[i], &above[i + 1], &below[i + 1] };
		DrawLetter *const letter = &list->letters[list->letter_count];
		for (uint32_t k = 0; k < 6; k++)
			letter[k] = (DrawLetter){ from[k]->x + list->dx, from[k]->y + list->dy, from[k]->u, from[k]->v };
		list->letter_count += 6;
	}
}

void draw_picture(DrawList *list, const uint32_t *picture, uint32_t first, uint32_t last, float share)
{
	uint32_t from = 0;
	for (uint32_t i = 0; i < list->command_count; i++) {
		const DrawCommand *const command = &list->commands[i];
		from = command->kind != DRAW_SHAPES ? command->first + command->count : from;
	}
	const uint32_t count = list->letter_count - from;
	const uint32_t argb = argb_fade(0xFFFFFFFF, share * list->alpha);
	if (count == 0)
		return;
	if (list->picture || list->command_count + 3 > DRAW_COMMANDS_MAX || argb >> 24 == 0) {
		list->letter_count = from;
		list->dropped += argb >> 24 ? count / 3 : 0;
		return;
	}
	list->picture = picture;
	list->picture_first = first;
	list->picture_last = last;
	for (uint32_t kind = DRAW_RED; kind <= DRAW_BLUE; kind++)
		list->commands[list->command_count++] = (DrawCommand){ .kind = (DrawKind)kind, .first = from, .count = count, .argb = argb };
}

void draw_small(DrawList *list, const uint32_t *small, float x, float y, float width, float height, float share)
{
	const uint32_t argb = argb_fade(0xFFFFFFFF, share * list->alpha);
	if (argb >> 24 == 0)
		return;
	if (list->small || list->command_count + 3 > DRAW_COMMANDS_MAX || list->letter_count + 6 > DRAW_LETTERS_MAX) {
		list->dropped += 2;
		return;
	}
	const uint32_t from = list->letter_count;
	draw_picture_strip(list, (const DrawLetter[2]){ { x, y, 0.0f, 0.0f }, { x + width, y, 1.0f, 0.0f } },
		(const DrawLetter[2]){ { x, y + height, 0.0f, 1.0f }, { x + width, y + height, 1.0f, 1.0f } }, 2);
	list->small = small;
	for (uint32_t kind = DRAW_SMALL_RED; kind <= DRAW_SMALL_BLUE; kind++)
		list->commands[list->command_count++] = (DrawCommand){ .kind = (DrawKind)kind, .first = from, .count = 6, .argb = argb };
}

static void add_letters(DrawList *list, FontFace face, float x, float y, float scale, uint32_t argb, const char *utf8,
	const char *end)
{
	const uint32_t colour = argb_fade(argb, list->alpha);
	float pen = x + list->dx;
	const float base = y + list->dy;
	uint32_t before = 0;
	uint32_t point;
	while (utf8 < end && (point = font_next(&utf8)) != 0) {
		const FontGlyph *const glyph = font_glyph(face, point);
		pen += font_kern(face, before, point) * scale;
		before = point;
		if (glyph->x1 > glyph->x0 && point != ' ' && command_for(list, DRAW_LETTERS, colour, 6)) {
			const float x0 = pen + glyph->x0 * scale;
			const float y0 = base + glyph->y0 * scale;
			const float x1 = pen + glyph->x1 * scale;
			const float y1 = base + glyph->y1 * scale;
			DrawLetter *const letter = &list->letters[list->letter_count];
			letter[0] = (DrawLetter){ x0, y0, glyph->u0, glyph->v0 };
			letter[1] = (DrawLetter){ x1, y0, glyph->u1, glyph->v0 };
			letter[2] = (DrawLetter){ x0, y1, glyph->u0, glyph->v1 };
			letter[3] = letter[2];
			letter[4] = letter[1];
			letter[5] = (DrawLetter){ x1, y1, glyph->u1, glyph->v1 };
			list->letter_count += 6;
		}
		pen += glyph->advance * scale;
	}
}

float draw_text(DrawList *list, FontFace face, float x, float y, DrawAlign align, uint32_t argb, const char *utf8)
{
	const float width = font_width(face, utf8);
	const float left = align == DRAW_LEFT ? x : align == DRAW_CENTRE ? x - width / 2.0f : x - width;
	add_letters(list, face, roundf(left), roundf(y), 1.0f, argb, utf8, utf8 + strlen(utf8));
	return width;
}

void draw_text_scaled(DrawList *list, FontFace face, float x, float y, float scale, uint32_t argb, const char *utf8)
{
	const float middle = font_cap(face) / 2.0f;
	add_letters(list, face, x - font_width(face, utf8) * scale / 2.0f, y - middle + middle * scale, scale, argb, utf8,
		utf8 + strlen(utf8));
}

// One line of text no wider than `width`, broken between words: where it ends, and, returned, where the next begins.
static const char *break_line(FontFace face, const char *line, float width, const char **end)
{
	// The longest run of whole words that fits; a word wider than the box stands alone.
	const char *next = line;
	float used = 0.0f;
	uint32_t before = 0;
	const char *at = line;
	*end = line;
	while (*at && *at != '\n') {
		const char *word_end = at;
		const uint32_t point = font_next(&word_end);
		used += font_kern(face, before, point) + font_glyph(face, point)->advance;
		before = point;
		if (point == ' ') {
			*end = at;
			next = word_end;
		}
		if (used > width && *end > line && point != ' ')
			return next;
		at = word_end;
	}
	*end = at;
	return *at ? at + 1 : at;
}

uint32_t draw_text_lines(FontFace face, float width, const char *utf8)
{
	uint32_t lines = 0;
	for (const char *end; *utf8; lines++)
		utf8 = break_line(face, utf8, width, &end);
	return lines;
}

float draw_text_box(DrawList *list, FontFace face, float x, float y, float width, DrawAlign align, uint32_t argb,
	const char *utf8)
{
	while (*utf8) {
		const char *end;
		const char *const next = break_line(face, utf8, width, &end);
		float left = x;
		if (align != DRAW_LEFT) {
			float wide = 0.0f;
			uint32_t before = 0;
			for (const char *at = utf8; at < end;) {
				const uint32_t point = font_next(&at);
				wide += font_kern(face, before, point) + font_glyph(face, point)->advance;
				before = point;
			}
			left = align == DRAW_CENTRE ? x - wide / 2.0f : x - wide;
		}
		add_letters(list, face, roundf(left), roundf(y), 1.0f, argb, utf8, end);
		if (!*next)
			break;
		utf8 = next;
		y += font_line(face);
	}
	return y;
}
