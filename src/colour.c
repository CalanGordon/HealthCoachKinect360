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
