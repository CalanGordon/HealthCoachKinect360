// The Kinect's colour pictures as its sensor sees them: 640 by 480 places of a byte each, every one behind a green, red
// or blue glass, in squares of four: green and red above, blue and green below. And where in them the places of a depth
// picture lie, which another lens beside this one sees. No xsdk call in it.

#ifndef APP_COLOUR_H
#define APP_COLOUR_H

#include <stdbool.h>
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

// How the colour lens lies to the depth camera's, by what it makes of the depth picture's places: how large it shows them; by
// how many of its own places everything lies farther right and down; by how many something 1 m off lies farther left, since
// the colour lens stands to the sensor's right; and whether its picture comes as a looking-glass would show it.
typedef struct {
	float size, aside, down, near;
	bool mirrored;
} ColourLens;

// What is known of a sensor that nobody has measured. Another one may be off by 13 places sideways and 7 up or down, 7 cm on
// somebody 2.6 m away: src/align.h finds out.
void colour_lens_usual(ColourLens *lens);
// Where in the colour picture a place of the small depth picture lies (src/depth.h) that shows something so far off.
void colour_seen(const ColourLens *lens, float column, float row, float metres, float *x, float *y);

#endif
