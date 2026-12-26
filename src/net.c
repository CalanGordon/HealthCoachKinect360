#include "net.h"

#include <stdbool.h>
#include <string.h>

#include "clock.h"
#include "four.h"

// How the work is laid out for a processor that does one thing after the other, has 32 vector registers and waits a dozen clocks for a
// sum that the next one needs:
// - A picture's numbers lie [row][column][plane], and of what goes into a layer a list is made first of all numbers that aren't 0.
//   Every cell out goes through the parts of the list that it looks at, and what isn't in it costs nothing.
// - A number of the list is multiplied by the weights that it has for up to 64 planes out, one vector after the other. These sums stay
//   in registers, and none of them needs another.
// - The weights of a convolution are used again for every cell out, so they lie ready as floats, and only so many are worked with at a
//   time that they stay in the nearest memory. Those of a full layer are used once: from the memory far away four bytes come sooner
//   than four floats, by more than it takes to make floats of them.

enum {
	// The kinds of layers.
	ALL_PLANES = 1,
	EACH_PLANE = 2,
	FULL = 3,
	// So many numbers at most between two layers, with what fills up the planes to whole vectors.
	PICTURE = 65536,
	LISTED = PICTURE + 64,
	// Room for the weights.
	ROOM = 2560 * 1024,
	// Memory comes in pieces of so many bytes; 32 KB are nearest to the processor, and this much of them is for weights.
	LINE = 128,
	NEAREST = 25 * 1024,
};

// Less than anything that comes of a layer.
static const float LEAST = -1e30f;

typedef struct {
	uint32_t kind, size, step, after;
	// Planes, or numbers if it is full.
	uint32_t in, out;
	uint32_t wide_in, wide_out;
	// So many vectors of planes out are worked out together, and so many times that. A cell out takes up `pitch` floats; of a full layer
	// so many come out, with what fills them up.
	uint32_t band, bands;
	uint32_t pitch;
	// Of a convolution [part of the planes out][row][column][plane in][plane out of the part], what a step is worth being in them
	// already; of the second kind the same without the planes in.
	float *weights;
	// Of a full layer [in][out], and how many bytes one in is from the next.
	int8_t *small;
	uint32_t apart;
	float *scale, *added;
} Layer;

static Layer layers[NET_LAYERS];
static uint32_t layer_count;
// How long each took the last time.
static uint32_t layer_us[NET_LAYERS];
static _Alignas(LINE) uint8_t room[ROOM];
static uint32_t room_used;
// What is looked at only so that it is near.
static volatile uint32_t looked_at;

// What comes out of one layer and goes into the next. With some more, as a layer may look at fewer planes than it works on.
static _Alignas(LINE) float pictures[2][LISTED];

// A number that goes into a layer and isn't 0, and how many bytes on from the first number's weights its own are.
typedef struct {
	float value;
	uint32_t at;
} Entry;

// All of them, and where those of each row and column begin and the row ends.
static struct {
	_Alignas(LINE) Entry entry[LISTED];
	const Entry *begin[NET_WIDE][NET_WIDE + 1];
} list;

// The file -------------------------------------------------------------------------------------------------------------

typedef struct {
	const uint8_t *at, *end;
} Reader;

// 0 beyond the end: whoever reads on makes sure first that there is enough.
static uint32_t take(Reader *reader, uint32_t bytes)
{
	uint32_t value = 0;
	for (uint32_t i = 0; i < bytes; i++)
		value = value << 8 | (reader->at < reader->end ? *reader->at++ : 0);
	return value;
}

// False if one of them is no number, or without end.
static bool take_floats(Reader *reader, float *to, uint32_t count)
{
	bool good = true;
	for (uint32_t i = 0; i < count; i++) {
		const uint32_t bits = take(reader, 4);
		good = good && (bits >> 23 & 0xFF) != 0xFF;
		memcpy(&to[i], &bits, sizeof to[i]);
	}
	return good;
}

// Room that is all 0, or NULL if there isn't so much.
static void *make_room(uint32_t bytes)
{
	const uint32_t whole = (bytes + LINE - 1) / LINE * LINE;
	if (bytes > ROOM || whole > ROOM - room_used)
		return NULL;
	void *const made = &room[room_used];
	room_used += whole;
	memset(made, 0, whole);
	return made;
}

// How many vectors of planes out go together. Some twelve clocks go by for every number of the list besides those for its sums; and
// where each plane is by itself, two numbers are loaded for every sum, which is more than there are registers for from twelve on.
static void choose_band(Layer *layer)
{
	const uint32_t vectors = (layer->out + 3) / 4;
	uint32_t least = UINT32_MAX;
	for (uint32_t band = 4; band <= (layer->kind == ALL_PLANES ? 16 : 8); band += 4) {
		const uint32_t bands = (vectors + band - 1) / band;
		const uint32_t clocks = bands * (band + 12);
		if (clocks < least) {
			least = clocks;
			layer->band = band;
			layer->bands = bands;
		}
	}
	layer->pitch = 4 * layer->band * layer->bands;
}

// How many bytes one number's weights of a full layer are from the next one's, so that none lie in more lines than they must.
static uint32_t apart_for(uint32_t bytes)
{
	uint32_t apart = 32;
	while (apart < bytes && apart < LINE)
		apart *= 2;
	return apart < bytes ? (bytes + LINE - 1) / LINE * LINE : apart;
}

// Whether a layer is one that can be done, and gets what comes out of the one before.
static const char *check_layer(const Layer *layer, const Layer *before, const NetShape *shape)
{
	if (layer->kind < ALL_PLANES || layer->kind > FULL)
		return "a layer of a kind that isn't known";
	const bool full = layer->kind == FULL;
	const bool sized = full ? layer->size == 1 : layer->size == 1 || layer->size == 3 || layer->size == 5;
	if (!sized || layer->step < 1 || layer->step > (full ? 1 : 2))
		return "a kernel or a step that isn't known";
	if (layer->after > 1)
		return "something after a layer that isn't known";
	if (layer->in == 0 || layer->out == 0 || (full ? layer->in > PICTURE || layer->out > PICTURE - LINE
		: layer->in > NET_PLANES || layer->out > NET_PLANES))
		return "a layer with too much going in or coming out, or nothing";
	if (!before && full)
		return "no convolution to begin with";
	const uint32_t planes = before ? before->out : shape->planes;
	const uint32_t wide = before ? before->wide_out : shape->wide;
	bool fits;
	if (full)
		fits = layer->wide_in == 1 && layer->wide_out == 1 &&
			layer->in == (before->kind == FULL ? planes : wide * wide * planes + shape->extras);
	else
		fits = !(before && before->kind == FULL) && layer->in == planes && layer->wide_in == wide &&
			layer->wide_out == (wide + layer->step - 1) / layer->step && (layer->kind == ALL_PLANES || layer->out == planes);
	return fits ? NULL : "a layer that doesn't fit the one before it";
}

// The weights of a convolution, in the order in which they are used.
static void take_weights(Reader *reader, Layer *layer)
{
	const uint32_t each = layer->kind == ALL_PLANES ? layer->in : 1;
	const uint32_t places = layer->size * layer->size * each;
	const uint32_t planes = 4 * layer->band;
	for (uint32_t out = 0; out < layer->out; out++) {
		float *const to = &layer->weights[out / planes * places * planes + out % planes];
		for (uint32_t i = 0; i < places; i++)
			to[i * planes] = (float)(int8_t)take(reader, 1) * layer->scale[out];
	}
}

static const char *read_layer(Reader *reader, Layer *layer, const Layer *before, const NetShape *shape, uint32_t *weights)
{
	*layer = (Layer){ .kind = take(reader, 1) };
	layer->size = take(reader, 1);
	layer->step = take(reader, 1);
	layer->after = take(reader, 1);
	layer->in = take(reader, 2);
	layer->out = take(reader, 2);
	layer->wide_in = take(reader, 2);
	layer->wide_out = take(reader, 2);
	const char *const wrong = check_layer(layer, before, shape);
	if (wrong)
		return wrong;
	const bool full = layer->kind == FULL;
	const uint32_t places = layer->size * layer->size * (layer->kind == EACH_PLANE ? 1 : layer->in);
	const uint32_t count = places * layer->out;
	if (count > NET_WEIGHTS - *weights)
		return "too many weights";
	*weights += count;
	const uint32_t filled = (count + 3) / 4 * 4;
	if ((size_t)(reader->end - reader->at) < 8 * (size_t)layer->out + filled)
		return "a file that is cut short";
	if (full) {
		layer->pitch = (layer->out + 31) / 32 * 32;
		layer->apart = apart_for(layer->pitch);
		layer->small = make_room(layer->in * layer->apart);
	} else {
		choose_band(layer);
		if (layer->wide_in * layer->wide_in * (layer->kind == EACH_PLANE ? layer->pitch : layer->in) > PICTURE ||
			layer->wide_out * layer->wide_out * layer->pitch > PICTURE)
			return "too large a picture between two layers";
		layer->weights = make_room(places * layer->pitch * (uint32_t)sizeof(float));
	}
	layer->scale = make_room(layer->pitch * (uint32_t)sizeof(float));
	layer->added = make_room(layer->pitch * (uint32_t)sizeof(float));
	if (!(full ? layer->small != NULL : layer->weights != NULL) || !layer->scale || !layer->added)
		return "more weights than there is room for";
	const bool scaled = take_floats(reader, layer->scale, layer->out);
	if (!take_floats(reader, layer->added, layer->out) || !scaled)
		return "something in place of a number";
	if (full) {
		for (uint32_t out = 0; out < layer->out; out++) {
			for (uint32_t in = 0; in < layer->in; in++)
				layer->small[in * layer->apart + out] = (int8_t)take(reader, 1);
		}
	} else {
		take_weights(reader, layer);
	}
	(void)take(reader, filled - count);
	return NULL;
}

static const char *read_all(const uint8_t *file, size_t bytes, const NetShape *shape)
{
	Reader reader = { file, file + bytes };
	if (bytes < 12 || take(&reader, 4) != 0x474C4E31)
		return "no net's file";
	if (take(&reader, 4) != bytes)
		return "a file of another length than it says";
	const uint32_t count = take(&reader, 4);
	if (count == 0 || count > NET_LAYERS)
		return "too many layers, or none";
	if (shape->wide > NET_WIDE || shape->wide % 4 != 0 || shape->extras % 4 != 0 || shape->extras > LISTED - PICTURE - 4)
		return "nothing that a net can be made for";
	uint32_t weights = 0;
	for (uint32_t i = 0; i < count; i++) {
		const char *const wrong = read_layer(&reader, &layers[i], i ? &layers[i - 1] : NULL, shape, &weights);
		if (wrong)
			return wrong;
	}
	if (reader.at != reader.end)
		return "something behind the last layer";
	if (layers[count - 1].kind != FULL || layers[count - 1].out != shape->says)
		return "a last layer that says something else";
	layer_count = count;
	return NULL;
}

const char *net_open(const uint8_t *file, size_t bytes, const NetShape *shape)
{
	layer_count = 0;
	room_used = 0;
	return read_all(file, bytes, shape);
}

uint32_t net_sums(void)
{
	uint32_t sums = 0;
	for (uint32_t i = 0; i < layer_count; i++) {
		const Layer *const layer = &layers[i];
		sums += layer->wide_out * layer->wide_out * layer->size * layer->size * (layer->kind == EACH_PLANE ? 1 : layer->in) * layer->out;
	}
	return sums;
}

// What goes in ---------------------------------------------------------------------------------------------------------

// Puts a number into the list, or whatever comes next in its place if it is 0: that takes less than to guess which it will be. Its
// weights are `at` bytes on. Returns where the next one goes.
static inline Entry *list_one(uint32_t bits, uint32_t at, Entry *to)
{
	memcpy(&to->value, &bits, sizeof bits);
	to->at = at;
	return to + (bits != 0);
}

// So many numbers, the weights of each `apart` bytes behind those of the one before. They are taken by fours: what fills up the last
// four is 0.
static inline Entry *list_numbers(const float *from, uint32_t numbers, uint32_t at, uint32_t apart, Entry *to)
{
	for (uint32_t i = 0; i < numbers; i += 4) {
		uint32_t bits[4];
		memcpy(bits, &from[i], sizeof bits);
		to = list_one(bits[0], at, to);
		to = list_one(bits[1], at + apart, to);
		to = list_one(bits[2], at + 2 * apart, to);
		to = list_one(bits[3], at + 3 * apart, to);
		at += 4 * apart;
	}
	return to;
}

// What the net is shown goes into its first layer, one plane after the other. Most of it is empty.
static void list_planes(const Layer *layer, const float *planes)
{
	const uint32_t wide = layer->wide_in;
	const uint32_t apart = 4 * layer->band * (uint32_t)sizeof(float);
	Entry *to = list.entry;
	for (uint32_t row = 0; row < wide; row++) {
		for (uint32_t column = 0; column < wide; column += 4) {
			FourBits any = four_whether(false);
			for (uint32_t plane = 0; plane < layer->in; plane++)
				any |= (FourBits)four_load(&planes[(plane * wide + row) * wide + column]);
			const bool empty = !four_any(any);
			for (uint32_t x = column; x < column + 4; x++) {
				list.begin[row][x] = to;
				for (uint32_t plane = 0; plane < layer->in && !empty; plane++) {
					uint32_t bits;
					memcpy(&bits, &planes[(plane * wide + row) * wide + x], sizeof bits);
					to = list_one(bits, (x * layer->in + plane) * apart, to);
				}
			}
		}
		list.begin[row][wide] = to;
	}
}

// What came out of the layer before goes into the next one.
static void list_picture(const Layer *layer, const Layer *before, const float *from)
{
	const uint32_t apart = 4 * layer->band * (uint32_t)sizeof(float);
	Entry *to = list.entry;
	for (uint32_t row = 0; row < layer->wide_in; row++) {
		for (uint32_t column = 0; column < layer->wide_in; column++) {
			list.begin[row][column] = to;
			to = list_numbers(from, layer->in, column * layer->in * apart, apart, to);
			from += before->pitch;
		}
		list.begin[row][layer->wide_in] = to;
	}
}

// All of it goes into a full layer, and to the first of those the numbers that are shown besides. Returns where the list ends, filled
// up to whole fours.
static const Entry *list_all(const Layer *layer, const Layer *before, const float *from, const float *extras)
{
	Entry *to = list.entry;
	if (before->kind == FULL) {
		to = list_numbers(from, before->out, 0, layer->apart, to);
	} else {
		const uint32_t cells = before->wide_out * before->wide_out;
		for (uint32_t cell = 0; cell < cells; cell++)
			to = list_numbers(&from[cell * before->pitch], before->out, cell * before->out * layer->apart, layer->apart, to);
		to = list_numbers(extras, layer->in - cells * before->out, cells * before->out * layer->apart, layer->apart, to);
	}
	for (; (to - list.entry) % 4 != 0; to++)
		*to = (Entry){ 0.0f, 0 };
	return to;
}

// The sums -------------------------------------------------------------------------------------------------------------

// Asks for what is in so many bytes of memory, so that it comes while something else is done. The processor doesn't wait for more than
// eight pieces at a time.
static inline void ask_for(const void *from, uint32_t bytes)
{
	for (uint32_t i = 0; i < bytes; i += LINE)
		four_fetch((const uint8_t *)from + i);
}

// Has so many bytes come near, however many, one piece after the other: a tenth of the time that it takes to come upon them one by one.
static void fetch(const void *from, uint32_t bytes)
{
	enum { AHEAD = 6 * LINE };
	const uint8_t *const at = from;
	uint32_t all = 0;
	ask_for(at, bytes < AHEAD ? bytes : AHEAD);
	for (uint32_t i = 0; i < bytes; i += LINE) {
		if (i + AHEAD < bytes)
			four_fetch(&at[i + AHEAD]);
		all += at[i];
	}
	looked_at = all;
}

// The sums of a part of the planes out, `band` vectors of them. The compiler keeps them in registers, as it always knows how many there
// are.
typedef struct {
	Four four[16];
} Sums;

// Does something for each of 16 vectors, or for as many as there are. Which one it is must be a plain number.
#define EACH_OF_16(does) does(0) does(1) does(2) does(3) does(4) does(5) does(6) does(7) \
	does(8) does(9) does(10) does(11) does(12) does(13) does(14) does(15)

static inline __attribute__((always_inline)) void sums_load(Sums *sums, uint32_t band, const float *from)
{
#define load(i) if (i < band) sums->four[i] = four_load(from + 4 * i);
	EACH_OF_16(load)
#undef load
}

// Stores them, but what is less than `least` becomes that.
static inline __attribute__((always_inline)) void sums_settle(const Sums *sums, uint32_t band, Four least, float *to)
{
#define settle(i) if (i < band) four_store(four_most(sums->four[i], least), to + 4 * i);
	EACH_OF_16(settle)
#undef settle
}

static inline __attribute__((always_inline)) void sums_more_each(Sums *sums, uint32_t band, const float *by, const float *weights)
{
#define more(i) if (i < band) sums->four[i] += four_load(by + 4 * i) * four_load(weights + 4 * i);
	EACH_OF_16(more)
#undef more
}

// How far the other fours of sixteen numbers are from the first, in bytes, for the processor to add while it loads them.
typedef struct {
	uint32_t second, third, fourth;
} Steps;

// Adds what the list has from `entry` to before `last`, by its weights: `at` bytes from `weights` on. This is where nearly all the time
// goes. The processor begins a load and a sum a clock, and a load takes some seven to come, so eight are always on their way: the sums
// go on with those that were asked for eight before. The next number is asked for while the last sums are made: there is one behind the
// last, too, if only what was left there.
static inline __attribute__((always_inline)) void sums_more_listed(Sums *sums, uint32_t band, const Entry *entry, const Entry *last,
	const uint8_t *weights, const Steps *steps)
{
	Four next = four_load_one(&entry->value);
	const uint8_t *from = weights + entry->at;
	for (; entry < last; entry++) {
		const float *const first = (const float *)(const void *)from;
		const float *const second = first + 16;
		const float *const third = first + 32;
		const float *const fourth = first + 48;
		Four weight[8];
		Four by = next;
		uint32_t at;
#define load(i) if (i < band) { \
	const float *const sixteen = i < 4 ? first : i < 8 ? second : i < 12 ? third : fourth; \
	weight[i % 8] = i % 4 == 0 ? four_load(sixteen) \
		: four_load_on(sixteen, i % 4 == 1 ? steps->second : i % 4 == 2 ? steps->third : steps->fourth); \
	four_here(weight[i % 8]); \
} \
if (i == band - 1) { \
	at = entry[1].at; \
	next = four_load_one(&entry[1].value); \
	four_here(next); \
}
#define more(i) if (i < band) \
	sums->four[i] += by * weight[i % 8]; \
if (i == band - 3) { \
	four_here_too(at); \
	from = weights + at; \
}
		load(0) load(1) load(2)
		by = four_each(by, 0);
		load(3) load(4) load(5) load(6) load(7)
		more(0) load(8) more(1) load(9) more(2) load(10) more(3) load(11)
		more(4) load(12) more(5) load(13) more(6) load(14) more(7) load(15)
		more(8) more(9) more(10) more(11) more(12) more(13) more(14) more(15)
#undef load
#undef more
	}
}

static inline int32_t least_of(int32_t a, int32_t b)
{
	return a < b ? a : b;
}

static inline int32_t most_of(int32_t a, int32_t b)
{
	return a > b ? a : b;
}

// A row of cells out, and what they look at by a part of the kernel.
typedef struct {
	// Where the numbers of each column begin in the list, in the first of so many rows; and each cell looks at so many columns, the first
	// at those from `left` on, each other one `step` farther.
	const Entry *const *begin;
	int32_t rows, left, across, step, wide_in;
	// The weights of the first of them; how far those of the next column and of the row below are, in bytes.
	const uint8_t *weights;
	int32_t cell, below;
	// So many cells out, `pitch` floats each. Their sums go on from those at `from`, or all from the same if `apart` is 0. What comes out
	// less than `least` becomes that.
	int32_t cells;
	float *to;
	const float *from;
	uint32_t pitch, apart;
	float least;
} Row;

static inline __attribute__((always_inline)) void sum_row(const Row *row, uint32_t band)
{
	const Steps steps = { four_unknown(16), four_unknown(32), four_unknown(48) };
	const Four least = four_all(row->least);
	const float *from = row->from;
	float *to = row->to;
	int32_t left = row->left;
	for (int32_t cells = row->cells; cells > 0; cells--) {
		const int32_t first = most_of(left, 0);
		const int32_t end = least_of(left + row->across, row->wide_in);
		const Entry *const *begin = row->begin;
		const uint8_t *weights = row->weights - left * row->cell;
		Sums sums;
		sums_load(&sums, band, from);
		for (int32_t rows = first < end ? row->rows : 0; rows > 0; rows--) {
			sums_more_listed(&sums, band, begin[first], begin[end], weights, &steps);
			begin += NET_WIDE + 1;
			weights += row->below;
		}
		sums_settle(&sums, band, least, to);
		from += row->apart;
		to += row->pitch;
		left += row->step;
	}
}

// How many vectors go together must be a plain number, so that the compiler knows how many registers it takes. Each is a function of its
// own, as it needs all of the others for itself, too.
static __attribute__((noinline)) void sum_row_of_4(const Row *row)
{
	sum_row(row, 4);
}

static __attribute__((noinline)) void sum_row_of_8(const Row *row)
{
	sum_row(row, 8);
}

static __attribute__((noinline)) void sum_row_of_12(const Row *row)
{
	sum_row(row, 12);
}

static __attribute__((noinline)) void sum_row_of_16(const Row *row)
{
	sum_row(row, 16);
}

// A part of the planes that come out of a convolution, by all of the kernel from one place on that is `high` and `across`, at most.
static void sum_part(const Layer *layer, uint32_t part, int32_t place, int32_t high, int32_t across, float *to)
{
	static void (*const sum[])(const Row *) = { sum_row_of_4, sum_row_of_8, sum_row_of_12, sum_row_of_16 };
	const int32_t size = (int32_t)layer->size;
	const int32_t step = (int32_t)layer->step;
	const int32_t wide_in = (int32_t)layer->wide_in;
	const uint32_t planes = 4 * layer->band;
	const int32_t cell = (int32_t)(layer->in * planes * sizeof(float));
	const uint8_t *const weights = (const uint8_t *)layer->weights + ((int32_t)part * size * size + place) * cell;
	const bool last = place + (high - 1) * size + across == size * size;
	fetch(weights, (uint32_t)(((high - 1) * size + across) * cell));
	Row row = {
		.left = place % size - size / 2,
		.across = across,
		.step = step,
		.wide_in = wide_in,
		.cell = cell,
		.below = size * cell,
		.cells = (int32_t)layer->wide_out,
		.pitch = layer->pitch,
		.apart = place ? layer->pitch : 0,
		.least = last && layer->after ? 0.0f : LEAST,
	};
	for (int32_t y = 0; y < (int32_t)layer->wide_out; y++) {
		const int32_t top = y * step - size / 2 + place / size;
		const int32_t above = least_of(most_of(-top, 0), high);
		row.rows = most_of(least_of(high, wide_in - top) - above, 0);
		row.begin = list.begin[most_of(least_of(top + above, wide_in - 1), 0)];
		row.weights = weights + above * size * cell;
		row.to = to + (uint32_t)y * layer->wide_out * layer->pitch + part * planes;
		row.from = place ? row.to : layer->added + part * planes;
		sum[layer->band / 4 - 1](&row);
	}
}

// A convolution: so much of its kernel at a time that its weights fit into the nearest memory, all of it if they do.
static void sum_all(const Layer *layer, float *to)
{
	const int32_t size = (int32_t)layer->size;
	const int32_t cell = (int32_t)(layer->in * layer->band * sizeof(Four));
	const int32_t high = least_of(most_of(NEAREST / (size * cell), 1), size);
	const int32_t across = least_of(most_of(NEAREST / cell, 1), size);
	for (uint32_t part = 0; part < layer->bands; part++) {
		for (int32_t row = 0; row < size; row += high) {
			for (int32_t column = 0; column < size; column += across)
				sum_part(layer, part, row * size + column, least_of(high, size - row), least_of(across, size - column), to);
		}
	}
}

// A convolution of each plane by itself.
static inline __attribute__((always_inline)) void sum_each(const Layer *layer, uint32_t band, const float *from, uint32_t pitch,
	float *to)
{
	const int32_t size = (int32_t)layer->size;
	const int32_t step = (int32_t)layer->step;
	const int32_t wide_in = (int32_t)layer->wide_in;
	const int32_t wide_out = (int32_t)layer->wide_out;
	const Four least = four_all(layer->after ? 0.0f : LEAST);
	for (uint32_t part = 0; part < layer->bands; part++) {
		const float *const weights = layer->weights + part * (uint32_t)(size * size) * 4 * band;
		const float *const in = from + part * 4 * band;
		float *out = to + part * 4 * band;
		fetch(weights, (uint32_t)(size * size) * 4 * band * (uint32_t)sizeof(float));
		for (int32_t y = 0; y < wide_out; y++) {
			const int32_t top = y * step - size / 2;
			for (int32_t x = 0; x < wide_out; x++, out += layer->pitch) {
				const int32_t left = x * step - size / 2;
				const int32_t first = most_of(-left, 0);
				const int32_t end = least_of(size, wide_in - left);
				Sums sums;
				sums_load(&sums, band, layer->added + part * 4 * band);
				for (int32_t row = most_of(-top, 0); row < least_of(size, wide_in - top); row++) {
					const float *by = in + ((top + row) * wide_in + left + first) * (int32_t)pitch;
					const float *weight = weights + (uint32_t)(row * size + first) * 4 * band;
					for (int32_t column = first; column < end; column++) {
						sums_more_each(&sums, band, by, weight);
						by += pitch;
						weight += 4 * band;
					}
				}
				sums_settle(&sums, band, least, out);
			}
		}
	}
}

static __attribute__((noinline)) void sum_each_of_4(const Layer *layer, const float *from, uint32_t pitch, float *to)
{
	sum_each(layer, 4, from, pitch, to);
}

static __attribute__((noinline)) void sum_each_of_8(const Layer *layer, const float *from, uint32_t pitch, float *to)
{
	sum_each(layer, 8, from, pitch, to);
}

// Adds to 16 sums what a number is worth by its weights.
static inline void small_more(Four sum[4], Four by, const int8_t *weights)
{
	Four four[4];
	four_from_small(weights, four);
	sum[0] += by * four[0];
	sum[1] += by * four[1];
	sum[2] += by * four[2];
	sum[3] += by * four[3];
}

// A full layer: the numbers of the list up to `end`, four at a time, while the weights of the next four are on their way from far off.
// As a sum waits for the one before it, 32 go on side by side.
static void sum_full(const Layer *layer, const Entry *end, float *to)
{
	const uint32_t numbers = layer->pitch;
	for (uint32_t i = 0; i < numbers; i += 4)
		four_store(four_all(0.0f), &to[i]);
	for (uint32_t i = 0; i < 4 && &list.entry[i] < end; i++)
		ask_for(layer->small + list.entry[i].at, numbers);
	for (const Entry *entry = list.entry; entry < end; entry += 4) {
		for (uint32_t i = 4; i < 8 && &entry[4] < end; i++)
			ask_for(layer->small + entry[i].at, numbers);
		const Four by_a = four_each(four_load_one(&entry[0].value), 0);
		const Four by_b = four_each(four_load_one(&entry[1].value), 0);
		const Four by_c = four_each(four_load_one(&entry[2].value), 0);
		const Four by_d = four_each(four_load_one(&entry[3].value), 0);
		const int8_t *const a = layer->small + entry[0].at;
		const int8_t *const b = layer->small + entry[1].at;
		const int8_t *const c = layer->small + entry[2].at;
		const int8_t *const d = layer->small + entry[3].at;
		for (uint32_t out = 0; out < numbers; out += 32) {
			float *const at = &to[out];
			Four sum[4] = { four_load(at), four_load(at + 4), four_load(at + 8), four_load(at + 12) };
			Four next[4] = { four_load(at + 16), four_load(at + 20), four_load(at + 24), four_load(at + 28) };
			small_more(sum, by_a, a + out);
			small_more(next, by_a, a + out + 16);
			small_more(sum, by_b, b + out);
			small_more(next, by_b, b + out + 16);
			small_more(sum, by_c, c + out);
			small_more(next, by_c, c + out + 16);
			small_more(sum, by_d, d + out);
			small_more(next, by_d, d + out + 16);
			for (uint32_t i = 0; i < 4; i++) {
				four_store(sum[i], at + 4 * i);
				four_store(next[i], at + 16 + 4 * i);
			}
		}
	}
	const Four least = four_all(layer->after ? 0.0f : LEAST);
	for (uint32_t i = 0; i < numbers; i += 4)
		four_store(four_most(four_load(&to[i]) * four_load(&layer->scale[i]) + four_load(&layer->added[i]), least), &to[i]);
}

// One plane after the other becomes [row][column][plane], as the second kind of layer takes it.
static void weave(const Layer *layer, const float *planes, float *to)
{
	const uint32_t cells = layer->wide_in * layer->wide_in;
	memset(to, 0, cells * layer->pitch * sizeof *to);
	for (uint32_t cell = 0; cell < cells; cell++) {
		for (uint32_t plane = 0; plane < layer->in; plane++)
			to[cell * layer->pitch + plane] = planes[plane * cells + cell];
	}
}

uint32_t net_times(uint32_t us[NET_LAYERS])
{
	memcpy(us, layer_us, sizeof layer_us);
	return layer_count;
}

void net_run(const float *planes, const float *extras, float *says)
{
	const float *from = pictures[1];
	uint32_t began = clock_us();
	for (uint32_t i = 0; i < layer_count; i++) {
		const Layer *const layer = &layers[i];
		const Layer *const before = i ? &layers[i - 1] : NULL;
		float *const to = pictures[i % 2];
		if (layer->kind == FULL) {
			sum_full(layer, list_all(layer, before, from, extras), to);
		} else if (layer->kind == ALL_PLANES) {
			if (before)
				list_picture(layer, before, from);
			else
				list_planes(layer, planes);
			sum_all(layer, to);
		} else {
			if (!before)
				weave(layer, planes, pictures[1]);
			const uint32_t pitch = before ? before->pitch : layer->pitch;
			if (layer->band == 4)
				sum_each_of_4(layer, from, pitch, to);
			else
				sum_each_of_8(layer, from, pitch, to);
		}
		from = to;
		const uint32_t ended = clock_us();
		layer_us[i] = ended - began;
		began = ended;
	}
	if (layer_count)
		memcpy(says, from, layers[layer_count - 1].out * sizeof *says);
}
