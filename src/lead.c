#include "lead.h"

LeadAct lead_next(Lead *lead, bool wanted, bool ready)
{
	if (wanted == lead->going || (wanted && !ready))
		return LEAD_NOTHING;
	lead->going = wanted;
	return wanted ? LEAD_START : LEAD_STOP;
}

CoachCamera lead_tell(Lead *lead, const LeadCamera *camera)
{
	// What was made of the very first picture is at hand only a moment after it has come.
	enum { MOMENT = 10 };
	// Also where the settings want it and it hasn't come to the start yet, but not where it was stopped over the link since.
	const bool wanted = camera->asked || (camera->wanted && !lead->going);
	// The clock has gone on since the console was turned on, and the wait begins with the app.
	if (!wanted || !camera->ready || camera->seen || lead->waits_from <= 0.0)
		lead->waits_from = camera->now;
	// One that is off need not answer, but one that is to be, or is told over the link to start and no more, must.
	if (!camera->answers && (wanted || camera->stops || camera->starts))
		return COACH_CAMERA_SILENT;
	if (!wanted)
		return camera->stops ? COACH_CAMERA_STOPPING : camera->sends ? COACH_CAMERA_IDLE
			: camera->starts ? COACH_CAMERA_STARTING : COACH_CAMERA_OFF;
	if (camera->now - lead->waits_from > LEAD_SILENT_SECONDS)
		return COACH_CAMERA_SILENT;
	// Until it is open again its pictures are those of the start before.
	const uint32_t first = camera->seen ? LEAD_FIRST_PICTURES : MOMENT;
	return !camera->open || camera->pictures < first ? COACH_CAMERA_STARTING : COACH_CAMERA_STOPPED;
}
