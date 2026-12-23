// The Kinect's colour pictures as its sensor sees them: 640 by 480 places of a byte each, every one behind a green, red
// or blue glass, in squares of four: green and red above, blue and green below. No xsdk call in it.

#ifndef APP_COLOUR_H
#define APP_COLOUR_H

#include <stdint.h>

enum {
	COLOUR_WIDTH = 640,
	COLOUR_HEIGHT = 480,
	COLOUR_BYTES = COLOUR_WIDTH * COLOUR_HEIGHT,
	// A square of four gives one pixel.
	COLOUR_COLUMNS = COLOUR_WIDTH / 2,
	COLOUR_ROWS = COLOUR_HEIGHT / 2,
};

// One row of the picture at half its width and height: red, green and blue for each pixel, 0 to 255.
void colour_row(const uint8_t *picture, uint32_t row, uint8_t red[COLOUR_COLUMNS], uint8_t green[COLOUR_COLUMNS],
	uint8_t blue[COLOUR_COLUMNS]);

#endif
