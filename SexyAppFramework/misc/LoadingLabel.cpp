#include "misc/LoadingLabel.h"

#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)

#include <algorithm>
#include <math.h>
#include <pthread.h>
#include <SDL.h>

static bool sArmed = false;
static pthread_t sMainThread;
static Uint32 sLastFrame = 0;

void LoadingLabelFrameShown()
{
	sMainThread = pthread_self();
	sLastFrame = SDL_GetTicks();
	sArmed = true;
}

void LoadingLabelTick()
{
	if (!sArmed || SDL_GetTicks() - sLastFrame < 1000 || !pthread_equal(pthread_self(), sMainThread))
		return;
	sArmed = false;
	PlatformDrawLoadingLabel();
}

// The letters as pen strokes: straight lines, circles and half circles.
enum StrokeType { LINE, RING, TOP_HALF, BOTTOM_HALF };
struct Stroke
{
	StrokeType mType;
	float mX, mY;
	float mX2, mY2;	// the end of a line; the radius of a circle in mX2
};
static const Stroke kStrokes[] = {
	{ LINE, 4, 4, 4, 20 }, { LINE, 4, 20, 13, 20 },						// L
	{ RING, 22, 15, 5, 0 },												// o
	{ RING, 37, 15, 5, 0 }, { LINE, 42, 10, 42, 20 },					// a
	{ RING, 52, 15, 5, 0 }, { LINE, 57, 4, 57, 20 },					// d
	{ LINE, 63, 10, 63, 20 }, { LINE, 63, 5, 63, 5 },					// i
	{ LINE, 69, 10, 69, 20 }, { TOP_HALF, 73.5f, 14.5f, 4.5f, 0 }, { LINE, 78, 14.5f, 78, 20 },	// n
	{ RING, 88, 15, 5, 0 }, { LINE, 93, 10, 93, 21 }, { BOTTOM_HALF, 88, 21, 5, 0 },			// g
	{ LINE, 99, 20, 99, 20 }, { LINE, 105, 20, 105, 20 }, { LINE, 111, 20, 111, 20 }
};

static float DistanceToStroke(const Stroke& theStroke, float x, float y)
{
	float dx = x - theStroke.mX, dy = y - theStroke.mY;
	if (theStroke.mType == LINE)
	{
		const float aDirX = theStroke.mX2 - theStroke.mX, aDirY = theStroke.mY2 - theStroke.mY;
		const float aLength2 = aDirX * aDirX + aDirY * aDirY;
		const float t = aLength2 > 0.0f ? std::max(0.0f, std::min(1.0f, (dx * aDirX + dy * aDirY) / aLength2)) : 0.0f;
		dx -= t * aDirX;
		dy -= t * aDirY;
		return sqrtf(dx * dx + dy * dy);
	}

	const float aRadius = theStroke.mX2;
	if ((theStroke.mType == TOP_HALF && dy > 0.0f) || (theStroke.mType == BOTTOM_HALF && dy < 0.0f))
	{
		// Past the ends of the arc.
		dx = fabsf(dx) - aRadius;
		return sqrtf(dx * dx + dy * dy);
	}
	return fabsf(sqrtf(dx * dx + dy * dy) - aRadius);
}

void LoadingLabelPixel(int x, int y, int& theGrey, int& theAlpha)
{
	float aDistance = 1000.0f;
	for (const Stroke& aStroke : kStrokes)
		aDistance = std::min(aDistance, DistanceToStroke(aStroke, x + 0.5f, y + 0.5f));

	// White up to 1.2 pixels from the stroke and a black outline up to 3, both with a
	// soft edge.
	theGrey = (int)(255.0f * std::max(0.0f, std::min(1.0f, 1.7f - aDistance)));
	theAlpha = (int)(255.0f * std::max(0.0f, std::min(1.0f, 3.5f - aDistance)));
}

#endif
