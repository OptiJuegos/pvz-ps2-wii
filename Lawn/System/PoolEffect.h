#ifndef __POOLEFFECT_H__
#define __POOLEFFECT_H__

#include "../../ConstEnums.h"

constexpr const int CAUSTIC_IMAGE_WIDTH = 128;
constexpr const int CAUSTIC_IMAGE_HEIGHT = 64;
#ifdef PS2_PLATFORM
constexpr const int CAUSTIC_STEP = 2; // textures are stored at half size, taking every other texel
#else
constexpr const int CAUSTIC_STEP = 1;
#endif

namespace Sexy
{
	class MemoryImage;
	class Graphics;
};

class LawnApp;
class PoolEffect
{
public:
	unsigned char*		mCausticGrayscaleImage;
	Sexy::MemoryImage*	mCausticImage;
	LawnApp*			mApp;
	int					mPoolCounter;

public:
	void				PoolEffectInitialize();
	void				PoolEffectDispose();
	void				PoolEffectDraw(Sexy::Graphics* g, bool theIsNight);
	void				UpdateWaterEffect();
	//unsigned int		BilinearLookup(float u, float v);
	void				PoolEffectUpdate();
};

#endif
