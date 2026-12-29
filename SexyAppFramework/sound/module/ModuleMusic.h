#pragma once

#include "ModulePlayer.h"

// How a tune of the game is laid out in its bank.
struct ModuleMusicSetup
{
	struct Channels { int mFirst, mLast; };	// both included; mFirst > mLast for none

	int mOrder;				// where it starts
	Channels mDrums;		// the rest of the channels are the main layer
	Channels mHihats;
	int mDrumsOrder;		// for the tune whose drums are a section of their own, or -1
};

// A tune with its layers: the main one, plus the drums and hi-hats the game brings in
// when a level gets busy. Most tunes have them in channels of their own, playing
// silently until needed. Moongrains has them in another section, which a second
// player runs in step with the first.
//
// Render belongs to the audio thread; SetLayerVolume, QueueDrums and Position can be
// called from the game's.
class ModuleMusic
{
public:
	enum Layer { LAYER_MAIN, LAYER_DRUMS, LAYER_HIHATS };

	// Takes theData, which must come from malloc. Null when it is not a usable bank.
	static ModuleMusic* Create(unsigned char* theData, size_t theSize, const ModuleMusicSetup& theSetup);
	~ModuleMusic();

	void Start(int theSampleRate);
	void Render(int* theAccumulator, int theFrames);

	void SetLayerVolume(Layer theLayer, float theVolume); // 0..1
	// Restarts the drums section from an order exactly when the main one next
	// changes order.
	void QueueDrums(int theOrder)	{ mQueuedDrumsOrder = theOrder; }
	int Position() const			{ return mMain.Position(); }

private:
	ModuleMusic() {}
	ModuleMusic(const ModuleMusic&) = delete;
	ModuleMusic& operator=(const ModuleMusic&) = delete;
	bool HasDrumsSection() const	{ return mSetup.mDrumsOrder >= 0; }

	unsigned char* mData = nullptr;
	ModuleBank mBank;
	ModuleMusicSetup mSetup;
	ModulePlayer mMain;
	ModulePlayer mDrums; // only with HasDrumsSection
	volatile int mQueuedDrumsOrder = -1;
};
