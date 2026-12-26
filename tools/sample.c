#include "sample.h"

#include <math.h>
#include <string.h>

void sample_look(const GlanceView *view, Sample *sample)
{
	for (uint32_t cell = 0; cell < GLANCE_CELLS; cell++) {
		sample->seen[cell] = (uint8_t)(view->plane[0][cell] * 255.0f + 0.5f);
		sample->nearer[cell] = (int8_t)lrintf(view->plane[1][cell] * 127.0f);
		sample->unsaid[cell] = (uint8_t)(view->plane[2][cell] * 255.0f + 0.5f);
	}
	memcpy(sample->extra, view->extra, sizeof sample->extra);
}

void sample_tell(const GlanceView *view, const Vec joint[JOINTS], const bool *known, Sample *sample)
{
	for (uint32_t i = 0; i < JOINTS; i++) {
		const Vec from = vec_sub(joint[i], view->middle);
		const bool told = !known || known[i];
		sample->joint[i][0] = told ? from.x : 0.0f;
		sample->joint[i][1] = told ? from.y : 0.0f;
		sample->joint[i][2] = told ? from.z : 0.0f;
		sample->known[i] = told ? 1.0f : 0.0f;
	}
	static const uint32_t needed[] = { JOINT_HIPS, JOINT_CHEST, JOINT_HIP, JOINT_HIP + 1, JOINT_SHOULDER, JOINT_SHOULDER + 1 };
	bool faces = true;
	for (uint32_t i = 0; i < sizeof needed / sizeof *needed; i++)
		faces = faces && (!known || known[needed[i]]);
	sample->turned = 0.0f;
	faces = faces && glance_facing(joint, &sample->turned);
	sample->turned_known = faces ? 1.0f : 0.0f;
}
