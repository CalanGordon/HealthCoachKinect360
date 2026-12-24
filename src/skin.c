#include "skin.h"

#include <math.h>
#include <string.h>

enum {
	// Of the 25 places about one, and of the nine, so many are the player's where the colours are surely theirs.
	DEEP_LEAST = 23,
	INNER_LEAST = 8,
	// So far a place looks for one that is.
	REACH = 2,
	FINE = 16,
	// Half the way from one dot of a place to the next, sixteenths of the colour picture's places.
	DOT = 15,
};

// What a place is: not the player's; theirs, at the edge; with eight of nine theirs; and deep among theirs.
typedef enum { NOT, EDGE, INNER, DEEP } Kind;

static const float FADE_SECONDS = 0.5f;
// A look at the lens that is due may wait so long, seconds, while the tracking is late.
static const float WAITS_MOST = 1.0f;
// The brightness that the player is brought to, how far their own may be from it, and how fast, a picture.
static const float MEAN = 105.0f;
static const float GAIN_LEAST = 0.85f;
static const float GAIN_MOST = 1.6f;
static const float GAIN_STEP = 0.03f;
// Too dark for colours, and light enough again: the mean of the room or of the player, whichever is lighter. In black clothes
// the one is dark in broad daylight, and before a lit window the other in none.
static const float DARK = 24.0f;
static const float LIGHT = 34.0f;
// A lens that is found again so near to the one in use is glided to, places of the colour picture a picture.
static const float NEAR = 4.0f;
static const float GLIDE = 0.1f;

void skin_start(Skin *skin)
{
	memset(skin, 0, sizeof *skin);
	align_start(&skin->align);
	colour_lens_usual(&skin->lens);
	skin->gain = 1.0f;
	skin->mean = MEAN;
}

// The lens ------------------------------------------------------------------------------------------------------------

static float towards(float from, float to, float most)
{
	return from + fminf(fmaxf(to - from, -most), most);
}

// Goes over to the lens that was found last; false while the colours have to be gone for that.
static bool follow_lens(Skin *skin)
{
	const ColourLens *const next = &skin->next;
	if (!skin->found)
		return false;
	const bool near = skin->lens.mirrored == next->mirrored && fabsf(skin->lens.aside - next->aside) <= NEAR &&
		fabsf(skin->lens.down - next->down) <= NEAR;
	if (near && skin->own > 0.0f) {
		skin->lens.aside = towards(skin->lens.aside, next->aside, GLIDE);
		skin->lens.down = towards(skin->lens.down, next->down, GLIDE);
	} else if (skin->own <= 0.0f) {
		skin->lens = *next;
	}
	return near || skin->own <= 0.0f;
}

static void make_tables(Skin *skin)
{
	const ColourLens *const lens = &skin->lens;
	const ColourLens *const had = &skin->tables_of;
	if (skin->tables && had->aside == lens->aside && had->down == lens->down && had->mirrored == lens->mirrored)
		return;
	ColourLens flat = *lens;
	flat.near = 0.0f;
	flat.mirrored = false;
	float x;
	float y;
	for (uint32_t i = 0; i < DEPTH_COLUMNS; i++) {
		colour_seen(&flat, (float)i, 0.0f, 1.0f, &x, &y);
		skin->across[i] = (int32_t)lroundf(x * FINE);
	}
	for (uint32_t i = 0; i < DEPTH_ROWS; i++) {
		colour_seen(&flat, 0.0f, (float)i, 1.0f, &x, &y);
		skin->down[i] = (int32_t)lroundf(y * FINE);
	}
	for (uint32_t i = 0; i < sizeof skin->nearer / sizeof skin->nearer[0]; i++)
		skin->nearer[i] = (int32_t)lroundf(lens->near * FINE / (0.016f * ((float)i + 0.5f)));
	skin->tables_of = *lens;
	skin->tables = true;
}

// The colours ---------------------------------------------------------------------------------------------------------

// Counts for each place how many of the 25 about it are the player's.
static void count_theirs(Skin *skin, const Outline *outline, const Mirror *mirror)
{
	static uint8_t rows[OUTLINE_PLACES];
	const uint32_t first = mirror->first_column;
	const uint32_t last = first + mirror->columns - 1;
	const uint32_t top = mirror->first_row;
	const uint32_t bottom = top + mirror->rows - 1;
	for (uint32_t row = top; row <= bottom; row++) {
		const uint8_t *const player = &outline->player[row * DEPTH_COLUMNS];
		for (uint32_t column = first; column <= last; column++) {
			uint32_t sum = player[column];
			for (uint32_t off = 1; off <= REACH; off++)
				sum += (column >= first + off ? player[column - off] : 0) + (column + off <= last ? player[column + off] : 0);
			rows[row * DEPTH_COLUMNS + column] = (uint8_t)sum;
		}
	}
	for (uint32_t row = top; row <= bottom; row++) {
		for (uint32_t column = first; column <= last; column++) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			uint32_t sum = rows[place];
			for (uint32_t off = 1; off <= REACH; off++)
				sum += (row >= top + off ? rows[place - off * DEPTH_COLUMNS] : 0) +
					(row + off <= bottom ? rows[place + off * DEPTH_COLUMNS] : 0);
			skin->theirs[place] = (uint8_t)sum;
		}
	}
}

static Kind kind_of(const Skin *skin, const Outline *outline, uint32_t place)
{
	if (!outline->player[place] || !outline->mm[place])
		return NOT;
	if (skin->theirs[place] >= DEEP_LEAST)
		return DEEP;
	const uint32_t row = place / DEPTH_COLUMNS;
	const uint32_t column = place % DEPTH_COLUMNS;
	if (row == 0 || column == 0 || row + 1 == DEPTH_ROWS || column + 1 == DEPTH_COLUMNS)
		return EDGE;
	uint32_t nine = 0;
	for (uint32_t i = row - 1; i <= row + 1; i++) {
		const uint8_t *const line = &outline->player[i * DEPTH_COLUMNS + column];
		nine += (uint32_t)(line[-1] + line[0] + line[1]);
	}
	return nine >= INNER_LEAST ? INNER : EDGE;
}

// The colour of the square of four that has a place of the colour picture in it, sixteenths; 0 if the picture hasn't it.
static uint32_t square_at(const uint8_t *picture, bool swapped, int32_t x, int32_t y)
{
	if (x < 0 || y < 0 || x >= COLOUR_WIDTH * FINE || y >= COLOUR_HEIGHT * FINE)
		return 0;
	const uint8_t *const above = picture + (uint32_t)(y / (2 * FINE) * 2) * COLOUR_WIDTH + (uint32_t)(x / (2 * FINE) * 2);
	const uint8_t *const below = above + COLOUR_WIDTH;
	const uint32_t red = swapped ? above[0] : above[1];
	const uint32_t green = swapped ? (uint32_t)(above[1] + below[0]) / 2 : (uint32_t)(above[0] + below[1]) / 2;
	const uint32_t blue = swapped ? below[1] : below[0];
	return red << 16 | green << 8 | blue;
}

// Looks up the four dots of a place: left and right above, left and right below.
static void see_dots(Skin *skin, const Outline *outline, const uint8_t *picture, bool swapped, uint32_t place)
{
	const int32_t far = outline->mm[place] / 16;
	const int32_t limit = (int32_t)(sizeof skin->nearer / sizeof skin->nearer[0]) - 1;
	const int32_t x = skin->across[place % DEPTH_COLUMNS] - skin->nearer[far < limit ? far : limit] + FINE / 2;
	const int32_t y = skin->down[place / DEPTH_COLUMNS] + FINE / 2;
	for (uint32_t i = 0; i < 4; i++) {
		const int32_t across = x + (i % 2 ? DOT : -DOT);
		skin->dots[place][i] = square_at(picture, swapped, skin->lens.mirrored ? COLOUR_WIDTH * FINE - 1 - across : across,
			y + (i / 2 ? DOT : -DOT));
	}
}

typedef struct {
	uint32_t red, green, blue, count;
} Sum;

static void add(Sum *sum, uint32_t rgb)
{
	sum->red += rgb >> 16 & 0xFF;
	sum->green += rgb >> 8 & 0xFF;
	sum->blue += rgb & 0xFF;
	sum->count++;
}

static uint32_t mean_of(const Sum *sum)
{
	return sum->count ? sum->red / sum->count << 16 | sum->green / sum->count << 8 | sum->blue / sum->count : 0;
}

static void add_dots(Sum *sum, const uint32_t dots[4])
{
	for (uint32_t i = 0; i < 4; i++)
		add(sum, dots[i]);
}

// What a place at the edge is given: the mean of the surest places near it, or, with none near, what the player has on average.
static uint32_t borrowed(const Skin *skin, const Mirror *mirror, uint32_t row, uint32_t column, uint32_t otherwise)
{
	Sum sums[DEEP + 1] = { { 0, 0, 0, 0 } };
	const uint32_t last_row = mirror->first_row + mirror->rows - 1;
	const uint32_t last_column = mirror->first_column + mirror->columns - 1;
	const uint32_t from_row = row >= mirror->first_row + REACH ? row - REACH : mirror->first_row;
	const uint32_t from_column = column >= mirror->first_column + REACH ? column - REACH : mirror->first_column;
	for (uint32_t i = from_row; i <= row + REACH && i <= last_row; i++) {
		for (uint32_t k = from_column; k <= column + REACH && k <= last_column; k++) {
			const uint32_t place = i * DEPTH_COLUMNS + k;
			if (skin->kind[place] != NOT)
				add_dots(&sums[skin->kind[place]], skin->dots[place]);
		}
	}
	for (uint32_t kind = DEEP; kind > NOT; kind--) {
		if (sums[kind].count)
			return mean_of(&sums[kind]);
	}
	return otherwise;
}

// How light a picture is, by some of its squares.
static float light_of(const uint8_t *picture)
{
	enum { ROWS_APART = 16, COLUMNS_APART = 16 };
	uint32_t sum = 0;
	uint32_t count = 0;
	for (uint32_t row = ROWS_APART / 2; row < COLOUR_HEIGHT; row += ROWS_APART) {
		const uint8_t *const above = picture + row * COLOUR_WIDTH;
		const uint8_t *const below = above + COLOUR_WIDTH;
		for (uint32_t at = COLUMNS_APART / 2; at < COLOUR_WIDTH; at += COLUMNS_APART) {
			sum += (uint32_t)(above[at] + above[at + 1] + below[at] + below[at + 1]);
			count += 4;
		}
	}
	return (float)sum / (float)count;
}

// Brings the brightness to where it is good to look at, slowly, and says whether there is light enough.
static void set_light(Skin *skin, const uint8_t *picture, const Sum *deep)
{
	if (deep->count == 0)
		return;
	skin->mean = (float)(deep->red + 2 * deep->green + deep->blue) / (4.0f * (float)deep->count);
	skin->dark = fmaxf(skin->mean, light_of(picture)) < (skin->dark ? LIGHT : DARK);
	const float wanted = fminf(fmaxf(MEAN / fmaxf(skin->mean, 1.0f), GAIN_LEAST), GAIN_MOST);
	skin->gain = skin->own > 0.0f ? towards(skin->gain, wanted, GAIN_STEP * skin->gain) : wanted;
}

static uint32_t brighter(const uint8_t brightness[256], uint32_t rgb)
{
	return (uint32_t)brightness[rgb >> 16 & 0xFF] << 16 | (uint32_t)brightness[rgb >> 8 & 0xFF] << 8 | brightness[rgb & 0xFF];
}

// Finds the player's colours in the picture and hands them to the mirror.
static void colour_mirror(Skin *skin, const Outline *outline, const uint8_t *picture, Mirror *mirror)
{
	const bool swapped = align_swapped(&skin->align);
	make_tables(skin);
	count_theirs(skin, outline, mirror);
	Sum deep = { 0, 0, 0, 0 };
	for (uint32_t row = 0; row < mirror->rows; row++) {
		for (uint32_t column = 0; column < mirror->columns; column++) {
			const uint32_t place = (row + mirror->first_row) * DEPTH_COLUMNS + column + mirror->first_column;
			skin->kind[place] = (uint8_t)kind_of(skin, outline, place);
			if (skin->kind[place] == NOT)
				continue;
			see_dots(skin, outline, picture, swapped, place);
			if (skin->kind[place] == DEEP)
				add_dots(&deep, skin->dots[place]);
		}
	}
	set_light(skin, picture, &deep);
	uint8_t brightness[256];
	const uint32_t gain = (uint32_t)(skin->gain * 256.0f);
	for (uint32_t i = 0; i < 256; i++)
		brightness[i] = (uint8_t)(i * gain / 256 < 255 ? i * gain / 256 : 255);
	const uint32_t otherwise = mean_of(&deep);
	for (uint32_t row = 0; row < mirror->rows; row++) {
		for (uint32_t column = 0; column < mirror->columns; column++) {
			const uint32_t point = row * mirror->columns + column;
			const uint32_t place_row = row + mirror->first_row;
			const uint32_t place_column = column + mirror->first_column;
			const uint32_t place = place_row * DEPTH_COLUMNS + place_column;
			uint32_t *const dots = &mirror->dots[2 * place_row * MIRROR_DOTS_ACROSS + 2 * place_column];
			if (skin->kind[place] == DEEP) {
				Sum sum = { 0, 0, 0, 0 };
				add_dots(&sum, skin->dots[place]);
				mirror->rgb[point] = brighter(brightness, mean_of(&sum));
				dots[0] = brighter(brightness, skin->dots[place][0]);
				dots[1] = brighter(brightness, skin->dots[place][1]);
				dots[MIRROR_DOTS_ACROSS] = brighter(brightness, skin->dots[place][2]);
				dots[MIRROR_DOTS_ACROSS + 1] = brighter(brightness, skin->dots[place][3]);
				continue;
			}
			// Whatever isn't the skin's at all may still lie in a square whose corners are.
			const uint32_t rgb = brighter(brightness,
				mirror->points[point].solid ? borrowed(skin, mirror, place_row, place_column, otherwise) : otherwise);
			mirror->rgb[point] = rgb;
			dots[0] = rgb;
			dots[1] = rgb;
			dots[MIRROR_DOTS_ACROSS] = rgb;
			dots[MIRROR_DOTS_ACROSS + 1] = rgb;
		}
	}
}

void skin_take(Skin *skin, const Outline *outline, const uint8_t *picture, float passed, bool late, Mirror *mirror)
{
	if (picture) {
		// Every picture counts towards the next look, late or not.
		const bool waits = late && align_wants(&skin->align);
		skin->waited = waits ? skin->waited + passed : 0.0f;
		const bool enough = skin->waited > WAITS_MOST;
		if ((!waits || enough) && align_look(&skin->align, outline, picture, &skin->next))
			skin->found = true;
		if (enough)
			skin->waited = 0.0f;
	}
	const bool lens = follow_lens(skin);
	const bool there = picture && skin->found && mirror->columns > 0 && mirror->rows > 0 && mirror->shown > 0.0f;
	if (there)
		colour_mirror(skin, outline, picture, mirror);
	skin->own = towards(skin->own, there && lens && !skin->dark ? 1.0f : 0.0f, passed / FADE_SECONDS);
	mirror->own = skin->own;
	mirror->coloured = there;
}
