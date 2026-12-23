#include "picture.h"

#include <math.h>

#include "../src/font.h"

enum { FINE = 256 };

void picture_clear(Picture *picture, uint32_t argb)
{
	for (int y = 0; y < DRAW_HEIGHT; y++) {
		for (int x = 0; x < DRAW_WIDTH; x++) {
			picture->pixels[y][x][0] = (uint8_t)(argb >> 16);
			picture->pixels[y][x][1] = (uint8_t)(argb >> 8);
			picture->pixels[y][x][2] = (uint8_t)argb;
		}
	}
}

static void blend(uint8_t *pixel, float r, float g, float b, float a)
{
	const float colour[3] = { r, g, b };
	for (int i = 0; i < 3; i++) {
		const float mixed = colour[i] * a + (float)pixel[i] * (1.0f - a);
		pixel[i] = (uint8_t)(mixed < 0.0f ? 0.0f : mixed > 255.0f ? 255.0f : mixed + 0.5f);
	}
}

static float texel(const FontAtlas *atlas, int x, int y)
{
	x = x < 0 ? 0 : x >= (int)atlas->width ? (int)atlas->width - 1 : x;
	y = y < 0 ? 0 : y >= (int)atlas->height ? (int)atlas->height - 1 : y;
	return atlas->texels[y * (int)atlas->width + x] / 255.0f;
}

static float sample(const FontAtlas *atlas, float u, float v)
{
	const float x = u * (float)atlas->width - 0.5f;
	const float y = v * (float)atlas->height - 0.5f;
	const int left = (int)floorf(x);
	const int top = (int)floorf(y);
	const float across = x - (float)left;
	const float down = y - (float)top;
	const float upper = texel(atlas, left, top) * (1.0f - across) + texel(atlas, left + 1, top) * across;
	const float lower = texel(atlas, left, top + 1) * (1.0f - across) + texel(atlas, left + 1, top + 1) * across;
	return upper * (1.0f - down) + lower * down;
}

typedef struct {
	int64_t x[3], y[3];
	int64_t area;
	// The order its corners were taken in, for clockwise ones.
	int from[3];
} Edges;

// False for one with no inside.
static bool set_up(const float x[3], const float y[3], Edges *edges)
{
	for (int i = 0; i < 3; i++) {
		edges->from[i] = i;
		edges->x[i] = llroundf(x[i] * FINE);
		edges->y[i] = llroundf(y[i] * FINE);
	}
	edges->area = (edges->x[1] - edges->x[0]) * (edges->y[2] - edges->y[0]) -
		(edges->x[2] - edges->x[0]) * (edges->y[1] - edges->y[0]);
	if (edges->area < 0) {
		const int64_t x1 = edges->x[1];
		const int64_t y1 = edges->y[1];
		edges->x[1] = edges->x[2];
		edges->y[1] = edges->y[2];
		edges->x[2] = x1;
		edges->y[2] = y1;
		edges->from[1] = 2;
		edges->from[2] = 1;
		edges->area = -edges->area;
	}
	return edges->area != 0;
}

// Each corner's share at the pixel's middle, or false if the triangle hasn't it.
static bool covers(const Edges *edges, int px, int py, float share[3])
{
	const int64_t at_x = px * FINE + FINE / 2;
	const int64_t at_y = py * FINE + FINE / 2;
	for (int i = 0; i < 3; i++) {
		const int a = (i + 1) % 3;
		const int b = (i + 2) % 3;
		const int64_t dx = edges->x[b] - edges->x[a];
		const int64_t dy = edges->y[b] - edges->y[a];
		const int64_t side = dx * (at_y - edges->y[a]) - dy * (at_x - edges->x[a]);
		const bool owns = dy < 0 || (dy == 0 && dx > 0);
		if (side < 0 || (side == 0 && !owns))
			return false;
		share[edges->from[i]] = (float)side / (float)edges->area;
	}
	return true;
}

static int clamp_int(float value, int most)
{
	return value < 0.0f ? 0 : value > (float)most ? most : (int)value;
}

static void draw_triangle(Picture *picture, const DrawCorner *corner, const DrawLetter *letter, uint32_t argb)
{
	float x[3];
	float y[3];
	for (int i = 0; i < 3; i++) {
		x[i] = corner ? corner[i].x : letter[i].x;
		y[i] = corner ? corner[i].y : letter[i].y;
		if (!isfinite(x[i]) || !isfinite(y[i]) || fabsf(x[i]) > 100000.0f || fabsf(y[i]) > 100000.0f)
			return;
	}
	Edges edges;
	if (!set_up(x, y, &edges))
		return;
	const FontAtlas atlas = font_atlas();
	const int left = clamp_int(floorf(fminf(x[0], fminf(x[1], x[2]))), DRAW_WIDTH);
	const int right = clamp_int(ceilf(fmaxf(x[0], fmaxf(x[1], x[2]))) + 1.0f, DRAW_WIDTH);
	const int top = clamp_int(floorf(fminf(y[0], fminf(y[1], y[2]))), DRAW_HEIGHT);
	const int bottom = clamp_int(ceilf(fmaxf(y[0], fmaxf(y[1], y[2]))) + 1.0f, DRAW_HEIGHT);
	for (int py = top; py < bottom; py++) {
		for (int px = left; px < right; px++) {
			float share[3];
			if (!covers(&edges, px, py, share))
				continue;
			float channel[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
			if (corner) {
				for (int i = 0; i < 3; i++) {
					channel[0] += share[i] * (float)(corner[i].argb >> 16 & 0xFF);
					channel[1] += share[i] * (float)(corner[i].argb >> 8 & 0xFF);
					channel[2] += share[i] * (float)(corner[i].argb & 0xFF);
					channel[3] += share[i] * (float)(corner[i].argb >> 24) / 255.0f;
				}
			} else {
				float u = 0.0f;
				float v = 0.0f;
				for (int i = 0; i < 3; i++) {
					u += share[i] * letter[i].u;
					v += share[i] * letter[i].v;
				}
				channel[0] = (float)(argb >> 16 & 0xFF);
				channel[1] = (float)(argb >> 8 & 0xFF);
				channel[2] = (float)(argb & 0xFF);
				channel[3] = (float)(argb >> 24) / 255.0f * sample(&atlas, u, v);
			}
			blend(picture->pixels[py][px], channel[0], channel[1], channel[2], channel[3]);
		}
	}
}

void picture_draw(Picture *picture, const DrawList *list)
{
	for (uint32_t i = 0; i < list->command_count; i++) {
		const DrawCommand *const command = &list->commands[i];
		for (uint32_t at = command->first; at + 2 < command->first + command->count; at += 3)
			draw_triangle(picture, command->letters ? NULL : &list->corners[at],
				command->letters ? &list->letters[at] : NULL, command->argb);
	}
}
