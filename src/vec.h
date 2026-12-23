// Three numbers at once, for the figure.

#ifndef APP_VEC_H
#define APP_VEC_H

#include <math.h>

typedef struct {
	float x, y, z;
} Vec;

static inline Vec vec(float x, float y, float z)
{
	return (Vec){ x, y, z };
}

static inline Vec vec_add(Vec a, Vec b)
{
	return (Vec){ a.x + b.x, a.y + b.y, a.z + b.z };
}

static inline Vec vec_sub(Vec a, Vec b)
{
	return (Vec){ a.x - b.x, a.y - b.y, a.z - b.z };
}

static inline Vec vec_scale(Vec a, float by)
{
	return (Vec){ a.x * by, a.y * by, a.z * by };
}

// a and `by` times b.
static inline Vec vec_along(Vec a, Vec b, float by)
{
	return (Vec){ a.x + b.x * by, a.y + b.y * by, a.z + b.z * by };
}

static inline Vec vec_mix(Vec a, Vec b, float share)
{
	return vec_along(a, vec_sub(b, a), share);
}

static inline float vec_dot(Vec a, Vec b)
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline float vec_length(Vec a)
{
	return sqrtf(vec_dot(a, a));
}

static inline Vec vec_cross(Vec a, Vec b)
{
	return (Vec){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

// a at length 1, or `otherwise` where a has none.
static inline Vec vec_unit(Vec a, Vec otherwise)
{
	const float length = vec_length(a);
	return length > 1e-5f ? vec_scale(a, 1.0f / length) : otherwise;
}

// What of a stands square to the unit vector b, at length 1.
static inline Vec vec_square(Vec a, Vec b, Vec otherwise)
{
	return vec_unit(vec_along(a, b, -vec_dot(a, b)), otherwise);
}

#endif
