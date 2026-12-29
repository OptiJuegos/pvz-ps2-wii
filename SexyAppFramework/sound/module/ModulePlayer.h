#pragma once

#include "ModuleBank.h"

// Plays a ModuleBank with the FastTracker 2 rules its music was written for.
// Channels belong to layers with their own volume, which is how the game brings
// drums and hi-hats in when a level gets busy: one sequencer, so the layers can
// never drift apart.
//
// Render runs on the audio thread. SetLayerVolume and Position may be called from
// another one; everything else only while nothing is rendering.
class ModulePlayer
{
public:
	static const int kLayers = 3;
	static const int kFullVolume = 256;

	// theLayerOfChannel has one entry per channel of the bank.
	void Start(const ModuleBank* theBank, int theSampleRate, int theOrder, const uint8_t* theLayerOfChannel);
	void Stop()									{ mBank = nullptr; }
	bool IsPlaying() const						{ return mBank != nullptr; }

	// Adds up to theFrames of interleaved 16-bit range stereo to theAccumulator and
	// returns how many. It is theFrames unless theStopAtOrder is set and a new order
	// is about to begin.
	int Render(int* theAccumulator, int theFrames, bool theStopAtOrder = false);
	// Goes to an order now, on the same beat as another player.
	void RestartWith(const ModulePlayer& theOther, int theOrder);

	void SetLayerVolume(int theLayer, int theVolume)	{ mLayerVolume[theLayer] = theVolume; }
	// The order being played, with its row in the high half.
	int Position() const						{ return mPosition; }

#ifdef MODULE_PLAYER_STATS
	// For tools/musicbank: how far and how slowly each sample is ever played.
	struct SampleStats { uint32_t mEnd; float mSlowestStep; };
	SampleStats mStats[256];
	bool mOrderSeen[256];
	int mLoops;
#endif

private:
	struct Channel
	{
		// Sound
		ModuleSample mSample;
		AdpcmState mDecoder;
		uint32_t mNextSample;
		uint32_t mFraction;		// 16 bits, between mPrevious and mCurrent
		uint32_t mStep;			// 16.16
		int mPrevious;
		int mCurrent;
		int mLeft, mRight;		// 4.12 gains, on their way to the target ones
		int mTargetLeft, mTargetRight;
		int mLastLeft, mLastRight; // last output, for Silence
		int mSampleIndex;
		bool mSounding;

		// Note
		ModuleInstrument mInstrument;
		int mInstrumentIndex;	// -1 until one is set
		int mPeriod;
		int mTargetPeriod;
		int mVolume;			// 0..64
		int mPanning;			// 0..255
		int mEnvelopeTick;
		int mFade;				// 32768 is full
		bool mReleased;

		// Effects of the current row, and what they remember
		uint8_t mArpeggio;
		int mSlidePerTick;
		int mTonePortaPerTick;
		int mVolumeSlidePerTick;
		uint8_t mLastPortaUp, mLastPortaDown, mLastTonePorta, mLastVolumeSlide;
		const uint8_t* mDelayedEvent;
		int mDelay;

		uint8_t mLayer;
	};

	void StartOrder(int theOrder, int theRow);
	bool OrderIsOver() const					{ return mTick == 0 && (mNextOrder >= 0 || mRow >= mRowsInPattern); }
	void ProcessTick();
	void ProcessRow();
	void ProcessEvent(Channel& theChannel, const uint8_t* theEvent, bool theDelayed);
	void StartNote(Channel& theChannel, int theNote, int theOffset);
	void ProcessEffects(Channel& theChannel);
	void UpdatePitch(Channel& theChannel);
	int EnvelopeVolume(Channel& theChannel);
	static bool HasFadedOut(const Channel& theChannel);
	void MixChannel(Channel& theChannel, int* theAccumulator, int theFrames);
	void Silence(Channel& theChannel);
	static int PeriodOf(const ModuleSample& theSample, int theNote);

	const ModuleBank* mBank = nullptr;
	Channel mChannels[ModuleBankLayout::kMaxChannels];
	volatile int mLayerVolume[kLayers];
	volatile int mPosition;

	int mSampleRate;
	int mStartOrder;
	int mOrder;
	int mRow;
	int mRowsInPattern;
	const uint8_t* mNextRow;
	int mNextOrder;				// set by jumps and breaks, -1 otherwise
	int mNextOrderRow;
	int mSpeed;
	int mTempo;
	int mTick;
	float mFramesLeft;			// until the next tick
	int mClickLeft, mClickRight; // see Silence
};
