#include "ModulePlayer.h"

#include <math.h>

using namespace ModuleBankLayout;

// Gains are smoothed over this many frames, so volume changes do not click.
static const int kRampFrames = 64;
static const int kFullFade = 32768;

void ModulePlayer::Start(const ModuleBank* theBank, int theSampleRate, int theOrder, const uint8_t* theLayerOfChannel)
{
	for (int i = 0; i < kMaxChannels; i++)
	{
		mChannels[i] = Channel();
		mChannels[i].mInstrumentIndex = -1;
		mChannels[i].mPanning = 128;
		mChannels[i].mLayer = i < theBank->ChannelCount() ? theLayerOfChannel[i] : 0;
	}
	for (int i = 0; i < kLayers; i++)
		mLayerVolume[i] = kFullVolume;
	mSampleRate = theSampleRate;
	mStartOrder = theOrder;
	mSpeed = theBank->DefaultSpeed();
	mTempo = theBank->DefaultTempo();
	mTick = 0;
	mFramesLeft = 0.0f;
	mClickLeft = mClickRight = 0;
#ifdef MODULE_PLAYER_STATS
	mLoops = 0;
#endif
	mBank = theBank;
	StartOrder(theOrder, 0);
}

// Moves to an order; one the tune does not have means it starts over.
void ModulePlayer::StartOrder(int theOrder, int theRow)
{
#ifdef MODULE_PLAYER_STATS
	if (theOrder <= mOrder)
		mLoops++;
	if (theOrder < 256)
		mOrderSeen[theOrder] = true;
#endif
	mNextOrder = -1;
	mNextRow = mBank->FindPattern(theOrder, mRowsInPattern);
	if (mNextRow == nullptr)
	{
		theOrder = mStartOrder;
		theRow = 0;
		mNextRow = mBank->FindPattern(theOrder, mRowsInPattern);
	}
	mOrder = theOrder;
	mRow = 0;
	if (theRow >= mRowsInPattern)
		theRow = 0;
	for (; mRow < theRow; mRow++)
	{
		for (int anEvent = *mNextRow++; anEvent > 0; anEvent--)
			mNextRow += 1 + (*mNextRow >> 5) * 2;
	}
}

void ModulePlayer::ProcessTick()
{
	if (mTick == 0)
	{
		if (mNextOrder >= 0)
			StartOrder(mNextOrder, mNextOrderRow);
		else if (mRow >= mRowsInPattern)
			StartOrder(mOrder + 1, 0);
		if (mNextRow == nullptr) // not even the first order exists
		{
			mBank = nullptr;
			return;
		}
		mPosition = mOrder | mRow << 16;
		ProcessRow();
		mRow++;
	}

	for (int i = 0; i < mBank->ChannelCount(); i++)
		ProcessEffects(mChannels[i]);

	if (++mTick >= mSpeed)
		mTick = 0;
}

void ModulePlayer::ProcessRow()
{
	for (int i = 0; i < mBank->ChannelCount(); i++)
	{
		Channel& aChannel = mChannels[i];
		aChannel.mArpeggio = 0;
		aChannel.mSlidePerTick = 0;
		aChannel.mTonePortaPerTick = 0;
		aChannel.mVolumeSlidePerTick = 0;
		aChannel.mDelayedEvent = nullptr;
	}
	for (int anEvent = *mNextRow++; anEvent > 0; anEvent--)
	{
		ProcessEvent(mChannels[*mNextRow & 31], mNextRow, false);
		mNextRow += 1 + (*mNextRow >> 5) * 2;
	}
}

void ModulePlayer::ProcessEvent(Channel& theChannel, const uint8_t* theEvent, bool theDelayed)
{
	int aNote = -1, anInstrument = -1, aVolume = -1, aPanning = -1, anOffset = -1;
	bool aTonePorta = false;

	const int aCount = *theEvent >> 5;
	for (int i = 0; i < aCount; i++)
	{
		const int aParameter = theEvent[2 + i * 2];
		switch (theEvent[1 + i * 2])
		{
		case MODULE_NOTE:			aNote = aParameter;			break;
		case MODULE_INSTRUMENT:		anInstrument = aParameter;	break;
		case MODULE_VOLUME:			aVolume = aParameter;		break;
		case MODULE_PANNING:		aPanning = aParameter;		break;
		case MODULE_OFFSET:			anOffset = aParameter;		break;
		case MODULE_ARPEGGIO:		theChannel.mArpeggio = aParameter; break;

		case MODULE_PORTA_UP:
			if (aParameter != 0)
				theChannel.mLastPortaUp = aParameter;
			theChannel.mSlidePerTick = -4 * theChannel.mLastPortaUp;
			break;
		case MODULE_PORTA_DOWN:
			if (aParameter != 0)
				theChannel.mLastPortaDown = aParameter;
			theChannel.mSlidePerTick = 4 * theChannel.mLastPortaDown;
			break;
		case MODULE_TONE_PORTA:
			if (aParameter != 0)
				theChannel.mLastTonePorta = aParameter;
			theChannel.mTonePortaPerTick = 4 * theChannel.mLastTonePorta;
			aTonePorta = true;
			break;
		case MODULE_VOLUME_SLIDE:
			if (aParameter != 0)
				theChannel.mLastVolumeSlide = aParameter;
			theChannel.mVolumeSlidePerTick = (theChannel.mLastVolumeSlide >> 4) != 0 ?
				theChannel.mLastVolumeSlide >> 4 : -(theChannel.mLastVolumeSlide & 15);
			break;

		case MODULE_POSITION_JUMP:
			mNextOrder = aParameter;
			mNextOrderRow = 0;
			break;
		case MODULE_PATTERN_BREAK:
			if (mNextOrder < 0)
				mNextOrder = mOrder + 1;
			mNextOrderRow = (aParameter >> 4) * 10 + (aParameter & 15);
			break;
		case MODULE_TEMPO:
			if (aParameter >= 0x20)
				mTempo = aParameter;
			else if (aParameter > 0)
				mSpeed = aParameter;
			break;
		case MODULE_EXTENDED:
			if (!theDelayed && (aParameter >> 4) == 0xD && (aParameter & 15) != 0)
			{
				theChannel.mDelayedEvent = theEvent;
				theChannel.mDelay = aParameter & 15;
				return;
			}
			break;
		}
	}

	if (anInstrument >= 0 && anInstrument < mBank->InstrumentCount() && anInstrument != theChannel.mInstrumentIndex)
	{
		theChannel.mInstrumentIndex = anInstrument;
		mBank->GetInstrument(anInstrument, theChannel.mInstrument);
	}

	if (aNote == 0xFF)
	{
		theChannel.mReleased = true;
		if (!(theChannel.mInstrument.mEnvelopeFlags & MODULE_ENVELOPE_ON))
			theChannel.mVolume = 0;
	}
	else if (aNote >= 0 && aNote < kMaxNotes && theChannel.mInstrumentIndex >= 0)
	{
		if (aTonePorta && theChannel.mSounding)
			theChannel.mTargetPeriod = PeriodOf(theChannel.mSample, aNote);
		else
			StartNote(theChannel, aNote, anOffset);
	}

	if (anInstrument >= 0 && aNote != 0xFF)
	{
		theChannel.mVolume = theChannel.mSample.mVolume;
		theChannel.mPanning = theChannel.mSample.mPanning;
		theChannel.mEnvelopeTick = 0;
		theChannel.mFade = kFullFade;
		theChannel.mReleased = false;
	}
	if (aVolume >= 0)
		theChannel.mVolume = aVolume > 64 ? 64 : aVolume;
	if (aPanning >= 0)
		theChannel.mPanning = aPanning;
}

int ModulePlayer::PeriodOf(const ModuleSample& theSample, int theNote)
{
	return 7680 - (theNote + theSample.mRelativeNote) * 64 - theSample.mFineTune / 2;
}

void ModulePlayer::StartNote(Channel& theChannel, int theNote, int theOffset)
{
	Silence(theChannel);
	const int aSampleIndex = theChannel.mInstrument.mSampleOfNote[theNote];
	if (!mBank->GetSample(aSampleIndex, theChannel.mSample))
		return;
	theChannel.mSampleIndex = aSampleIndex;
	theChannel.mPeriod = theChannel.mTargetPeriod = PeriodOf(theChannel.mSample, theNote);

	theChannel.mDecoder = AdpcmState();
	theChannel.mNextSample = 0;
	ModuleSeek aSeek;
	if (theOffset > 0 && mBank->FindSeek(theChannel.mSample, theOffset, aSeek))
	{
		theChannel.mDecoder.mPredictor = aSeek.mPredictor;
		theChannel.mDecoder.mIndex = aSeek.mIndex;
		theChannel.mNextSample = aSeek.mPosition;
	}
	theChannel.mPrevious = 0;
	theChannel.mCurrent = 0;
	theChannel.mFraction = 0x10000; // decodes the first sample right away
	theChannel.mLeft = theChannel.mRight = 0;
	theChannel.mSounding = true;
}

// Cutting a sound at a random point of its wave clicks. Its last level is handed to
// a residue that fades out in a few milliseconds.
void ModulePlayer::Silence(Channel& theChannel)
{
	if (theChannel.mSounding)
	{
		mClickLeft += theChannel.mLastLeft;
		mClickRight += theChannel.mLastRight;
	}
	theChannel.mLastLeft = theChannel.mLastRight = 0;
	theChannel.mSounding = false;
}

void ModulePlayer::ProcessEffects(Channel& theChannel)
{
	if (theChannel.mDelayedEvent != nullptr && theChannel.mDelay == mTick)
	{
		const uint8_t* anEvent = theChannel.mDelayedEvent;
		theChannel.mDelayedEvent = nullptr;
		ProcessEvent(theChannel, anEvent, true);
	}
	if (mTick > 0)
	{
		theChannel.mPeriod += theChannel.mSlidePerTick;
		if (theChannel.mTonePortaPerTick != 0)
		{
			const int aDistance = theChannel.mTargetPeriod - theChannel.mPeriod;
			const int aStep = theChannel.mTonePortaPerTick;
			theChannel.mPeriod += aDistance > aStep ? aStep : aDistance < -aStep ? -aStep : aDistance;
		}
		int aVolume = theChannel.mVolume + theChannel.mVolumeSlidePerTick;
		theChannel.mVolume = aVolume < 0 ? 0 : aVolume > 64 ? 64 : aVolume;
	}
	if (theChannel.mSounding)
		UpdatePitch(theChannel);
}

void ModulePlayer::UpdatePitch(Channel& theChannel)
{
	int aPeriod = theChannel.mPeriod;
	if (theChannel.mArpeggio != 0 && mTick % 3 != 0)
		aPeriod -= 64 * (mTick % 3 == 1 ? theChannel.mArpeggio >> 4 : theChannel.mArpeggio & 15);
	const float aFrequency = 8363.0f * powf(2.0f, (4608 - aPeriod) * (1.0f / 768.0f));
	const float aStep = aFrequency * theChannel.mSample.mRateScale / mSampleRate;
	theChannel.mStep = (uint32_t)(aStep * 65536.0f);
#ifdef MODULE_PLAYER_STATS
	SampleStats& aStats = mStats[theChannel.mSampleIndex];
	if (aStats.mSlowestStep == 0.0f || aStep < aStats.mSlowestStep)
		aStats.mSlowestStep = aStep;
#endif
}

// The envelope and fade-out for this tick, out of 64 * 32768, moving both on.
int ModulePlayer::EnvelopeVolume(Channel& theChannel)
{
	const ModuleInstrument& anInstrument = theChannel.mInstrument;
	int aValue = 64;
	if (anInstrument.mEnvelopeFlags & MODULE_ENVELOPE_ON)
	{
		const int aTick = theChannel.mEnvelopeTick;
		int aPoint = 0;
		while (aPoint < anInstrument.mPointCount - 1 && aTick >= anInstrument.mPointTick[aPoint + 1])
			aPoint++;
		aValue = anInstrument.mPointValue[aPoint];
		if (aPoint < anInstrument.mPointCount - 1)
		{
			const int aLength = anInstrument.mPointTick[aPoint + 1] - anInstrument.mPointTick[aPoint];
			aValue += (anInstrument.mPointValue[aPoint + 1] - aValue) * (aTick - anInstrument.mPointTick[aPoint]) / aLength;
		}

		const bool aHeld = !theChannel.mReleased && (anInstrument.mEnvelopeFlags & MODULE_ENVELOPE_SUSTAIN) &&
			aTick == anInstrument.mPointTick[anInstrument.mSustainPoint];
		if (!aHeld)
		{
			theChannel.mEnvelopeTick++;
			if ((anInstrument.mEnvelopeFlags & MODULE_ENVELOPE_LOOP) &&
				theChannel.mEnvelopeTick >= anInstrument.mPointTick[anInstrument.mLoopEndPoint] &&
				aTick < anInstrument.mPointTick[anInstrument.mLoopEndPoint] + 1)
				theChannel.mEnvelopeTick = anInstrument.mPointTick[anInstrument.mLoopStartPoint];
		}
	}

	const int aVolume = aValue * theChannel.mFade;
	if (theChannel.mReleased)
	{
		theChannel.mFade -= anInstrument.mFadeOut;
		if (theChannel.mFade < 0)
			theChannel.mFade = 0;
	}
	return aVolume;
}

void ModulePlayer::RestartWith(const ModulePlayer& theOther, int theOrder)
{
	if (mBank == nullptr)
		return;
	mNextOrder = theOrder;
	mNextOrderRow = 0;
	mTick = 0;
	mFramesLeft = theOther.mFramesLeft;
}

// Whether the envelope or the fade-out has left the note silent for good.
bool ModulePlayer::HasFadedOut(const Channel& theChannel)
{
	if (theChannel.mFade == 0)
		return true;
	const ModuleInstrument& anInstrument = theChannel.mInstrument;
	if (!(anInstrument.mEnvelopeFlags & MODULE_ENVELOPE_ON))
		return false;
	for (int i = anInstrument.mPointCount - 1; i >= 0; i--)
	{
		if (anInstrument.mPointValue[i] != 0)
			return false;
		if (anInstrument.mPointTick[i] <= theChannel.mEnvelopeTick)
			return true;
	}
	return true;
}

int ModulePlayer::Render(int* theAccumulator, int theFrames, bool theStopAtOrder)
{
	const int aTotal = theFrames;
	while (theFrames > 0 && mBank != nullptr)
	{
		if (mFramesLeft < 1.0f)
		{
			if (theStopAtOrder && OrderIsOver())
				return aTotal - theFrames;
			ProcessTick();
			if (mBank == nullptr)
				break;
			mFramesLeft += mSampleRate * 2.5f / mTempo;

			const float aScale = mBank->Gain() * 4096.0f / (64.0f * 64.0f * kFullFade * kFullVolume);
			for (int i = 0; i < mBank->ChannelCount(); i++)
			{
				Channel& aChannel = mChannels[i];
				if (!aChannel.mSounding)
					continue;
				const float aVolume = aScale * EnvelopeVolume(aChannel) * aChannel.mVolume * mLayerVolume[aChannel.mLayer];
				// Decoding is most of the work, so stop as soon as nothing will be heard.
				// A layer that is off joins in again with its next notes.
				if (aChannel.mLeft + aChannel.mRight == 0 && aVolume == 0.0f &&
					(mLayerVolume[aChannel.mLayer] == 0 || HasFadedOut(aChannel)))
				{
					Silence(aChannel);
					continue;
				}
				aChannel.mTargetLeft = (int)(aVolume * sqrtf((255 - aChannel.mPanning) * (1.0f / 255.0f)));
				aChannel.mTargetRight = (int)(aVolume * sqrtf(aChannel.mPanning * (1.0f / 255.0f)));
			}
		}

		int aFrames = (int)mFramesLeft;
		if (aFrames > theFrames)
			aFrames = theFrames;
		for (int i = 0; i < mBank->ChannelCount(); i++)
		{
			if (mChannels[i].mSounding)
				MixChannel(mChannels[i], theAccumulator, aFrames);
		}
		if (mClickLeft != 0 || mClickRight != 0)
		{
			for (int i = 0; i < aFrames; i++)
			{
				theAccumulator[i * 2] += mClickLeft;
				theAccumulator[i * 2 + 1] += mClickRight;
				mClickLeft -= mClickLeft / 32;
				mClickRight -= mClickRight / 32;
			}
			// The division stops short of zero.
			if (mClickLeft > -32 && mClickLeft < 32) mClickLeft = 0;
			if (mClickRight > -32 && mClickRight < 32) mClickRight = 0;
		}

		theAccumulator += aFrames * 2;
		theFrames -= aFrames;
		mFramesLeft -= aFrames;
	}
	return aTotal;
}

void ModulePlayer::MixChannel(Channel& theChannel, int* theAccumulator, int theFrames)
{
	const ModuleSample& aSample = theChannel.mSample;
	const uint8_t* const aData = aSample.mData;
	const uint32_t aLength = aSample.mLength;
	const uint32_t aStep = theChannel.mStep;
	AdpcmState aDecoder = theChannel.mDecoder;
	uint32_t aNext = theChannel.mNextSample;
	uint32_t aFraction = theChannel.mFraction;
	int aPrevious = theChannel.mPrevious;
	int aCurrent = theChannel.mCurrent;
	int aLeft = theChannel.mLeft;
	int aRight = theChannel.mRight;
	int aLastLeft = 0, aLastRight = 0;
	bool anEnded = false;

	while (theFrames > 0 && !anEnded)
	{
		// Gains move in short runs: constant inside each, so the inner loop is plain.
		int aRun = 8;
		if (aLeft == theChannel.mTargetLeft && aRight == theChannel.mTargetRight)
			aRun = theFrames;
		else
		{
			const int aSteps = kRampFrames / 8;
			const int aLeftStep = (theChannel.mTargetLeft - aLeft) / aSteps;
			const int aRightStep = (theChannel.mTargetRight - aRight) / aSteps;
			aLeft = aLeftStep != 0 ? aLeft + aLeftStep : theChannel.mTargetLeft;
			aRight = aRightStep != 0 ? aRight + aRightStep : theChannel.mTargetRight;
			if (aRun > theFrames)
				aRun = theFrames;
		}
		theFrames -= aRun;

		for (; aRun > 0; aRun--)
		{
			while (aFraction >= 0x10000)
			{
				aFraction -= 0x10000;
				aPrevious = aCurrent;
				if (aNext >= aLength)
				{
					if (aSample.mLoopStart >= aLength)
					{
						// Let the last sample fade to zero through the interpolation.
						anEnded = aNext > aLength;
						aNext = aLength + 1;
						aCurrent = 0;
						continue;
					}
					aNext = aSample.mLoopStart;
					aDecoder.mPredictor = aSample.mLoopPredictor;
					aDecoder.mIndex = aSample.mLoopIndex;
				}
				aCurrent = aDecoder.Decode(aData[aNext >> 1] >> ((aNext & 1) * 4) & 15);
				aNext++;
			}
			const int aValue = aPrevious + (((aCurrent - aPrevious) * (int)(aFraction >> 4)) >> 12);
			aFraction += aStep;
			aLastLeft = (aValue * aLeft) >> 12;
			aLastRight = (aValue * aRight) >> 12;
			*theAccumulator++ += aLastLeft;
			*theAccumulator++ += aLastRight;
		}
	}

#ifdef MODULE_PLAYER_STATS
	if (aLeft + aRight > 0 && mStats[theChannel.mSampleIndex].mEnd < aNext)
		mStats[theChannel.mSampleIndex].mEnd = aNext;
#endif
	theChannel.mDecoder = aDecoder;
	theChannel.mNextSample = aNext;
	theChannel.mFraction = aFraction;
	theChannel.mPrevious = aPrevious;
	theChannel.mCurrent = aCurrent;
	theChannel.mLeft = aLeft;
	theChannel.mRight = aRight;
	theChannel.mLastLeft = aLastLeft;
	theChannel.mLastRight = aLastRight;
	if (anEnded)
		theChannel.mSounding = false;
}
