#include "colour.h"

void colour_row(const uint8_t *picture, uint32_t row, uint8_t red[COLOUR_COLUMNS], uint8_t green[COLOUR_COLUMNS],
	uint8_t blue[COLOUR_COLUMNS])
{
	const uint8_t *const above = picture + (uint32_t)(2 * row * COLOUR_WIDTH);
	const uint8_t *const below = above + COLOUR_WIDTH;
	for (uint32_t x = 0; x < COLOUR_COLUMNS; x++) {
		red[x] = above[2 * x + 1];
		green[x] = (uint8_t)((above[2 * x] + below[2 * x + 1] + 1) / 2);
		blue[x] = below[2 * x];
	}
}

// The middle of what two published calibrations of other people's sensors and one reading off pictures say (the LIRIS data
// set's, Nicolas Burrus's as libfreenect's glpclview has it, and macXenos's); 526 places of focal length by the 25 mm that
// the lenses stand apart.
void colour_lens_usual(ColourLens *lens)
{
	*lens = (ColourLens){ .size = 0.91f, .aside = -7.0f, .down = 23.0f, .near = 13.1f };
}

void colour_seen(const ColourLens *lens, float column, float row, float metres, float *x, float *y)
{
	// Four places of the depth camera's picture to one of the small one's, both counted from the picture's middle.
	const float across = (COLOUR_WIDTH - 1) / 2.0f + lens->size * (4.0f * column - 318.0f) + lens->aside - lens->near / metres;
	*x = lens->mirrored ? (COLOUR_WIDTH - 1) - across : across;
	*y = (COLOUR_HEIGHT - 1) / 2.0f + lens->size * (4.0f * row - 238.0f) + lens->down;
}
