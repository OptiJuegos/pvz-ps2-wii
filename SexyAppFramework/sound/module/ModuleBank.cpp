#include "ModuleBank.h"

using namespace ModuleBankLayout;

static const int16_t kAdpcmSteps[89] = {
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
	50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
	337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
	2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
	15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};
static const int8_t kAdpcmIndexSteps[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

const AdpcmTables gAdpcmTables;

AdpcmTables::AdpcmTables()
{
	for (int anIndex = 0; anIndex < 89; anIndex++)
	{
		for (int i = 0; i < 8; i++)
		{
			const int aNext = anIndex + kAdpcmIndexSteps[i];
			mDelta[anIndex * 8 + i] = (uint16_t)((kAdpcmSteps[anIndex] * (i * 2 + 1)) >> 3);
			mNextIndex[anIndex * 8 + i] = (uint8_t)(aNext < 0 ? 0 : aNext > 88 ? 88 : aNext);
		}
	}
}

static inline uint16_t Read16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline uint32_t Read32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

bool ModuleBank::Open(const uint8_t* theData, size_t theSize)
{
	*this = ModuleBank();
	if (theData == nullptr || theSize < (size_t)kHeaderSize || Read32(theData) != kMagic ||
		Read16(theData + 4) != kVersion || Read32(theData + 44) != theSize)
		return false;

	ModuleBank aBank;
	aBank.mData = theData;
	aBank.mChannels = Read16(theData + 6);
	aBank.mFirstOrder = Read16(theData + 8);
	aBank.mOrderCount = Read16(theData + 10);
	aBank.mPatternCount = Read16(theData + 12);
	aBank.mInstrumentCount = Read16(theData + 14);
	aBank.mSampleCount = Read16(theData + 16);
	aBank.mSeekCount = Read16(theData + 18);
	aBank.mSpeed = theData[20];
	aBank.mTempo = theData[21];
	aBank.mGain = Read16(theData + 22) / 256.0f;
	aBank.mOrders = Read32(theData + 24);
	aBank.mPatterns = Read32(theData + 28);
	aBank.mInstruments = Read32(theData + 32);
	aBank.mSamples = Read32(theData + 36);
	aBank.mSeeks = Read32(theData + 40);

	auto aFits = [theSize](uint32_t theOffset, size_t theBytes)
	{
		return theOffset <= theSize && theBytes <= theSize - theOffset;
	};
	if (aBank.mChannels < 1 || aBank.mChannels > kMaxChannels || aBank.mOrderCount < 1 ||
		aBank.mSpeed < 1 || aBank.mTempo < 32 ||
		!aFits(aBank.mOrders, (size_t)aBank.mOrderCount * 2) ||
		!aFits(aBank.mPatterns, (size_t)aBank.mPatternCount * kPatternSize) ||
		!aFits(aBank.mInstruments, (size_t)aBank.mInstrumentCount * kInstrumentSize) ||
		!aFits(aBank.mSamples, (size_t)aBank.mSampleCount * kSampleSize) ||
		!aFits(aBank.mSeeks, (size_t)aBank.mSeekCount * kSeekSize))
		return false;

	// Walk what the player follows without checking, so a file cut short by a bad
	// copy is refused here rather than read out of bounds from the mixer thread.
	for (int i = 0; i < aBank.mPatternCount; i++)
	{
		const uint8_t* aPattern = theData + aBank.mPatterns + i * kPatternSize;
		size_t aPos = Read32(aPattern);
		for (int aRow = Read16(aPattern + 4); aRow > 0; aRow--)
		{
			if (aPos >= theSize)
				return false;
			for (int anEvent = theData[aPos++]; anEvent > 0; anEvent--)
			{
				if (aPos >= theSize || (theData[aPos] & 31) >= aBank.mChannels)
					return false;
				aPos += 1 + (theData[aPos] >> 5) * 2;
			}
		}
		if (aPos > theSize)
			return false;
	}
	for (int i = 0; i < aBank.mInstrumentCount; i++)
	{
		const uint8_t* anInstrument = theData + aBank.mInstruments + i * kInstrumentSize + kMaxNotes;
		const int aCount = anInstrument[1];
		if (aCount > kMaxEnvelopePoints || ((anInstrument[0] & MODULE_ENVELOPE_ON) &&
			(aCount < 1 || anInstrument[2] >= aCount || anInstrument[3] >= aCount || anInstrument[4] >= aCount)))
			return false;
	}
	for (int i = 0; i < aBank.mSampleCount; i++)
	{
		const uint8_t* aSample = theData + aBank.mSamples + i * kSampleSize;
		const uint32_t aLength = Read32(aSample + 4);
		if (aLength > 0x7FFFFFFF || Read32(aSample + 8) > aLength || !aFits(Read32(aSample), (aLength + 1) / 2) ||
			aSample[18] > 88 || Read16(aSample + 24) + aSample[23] > aBank.mSeekCount)
			return false;
	}
	for (int i = 0; i < aBank.mSeekCount; i++)
	{
		if (theData[aBank.mSeeks + i * kSeekSize + 1] > 88)
			return false;
	}

	*this = aBank;
	return true;
}

const uint8_t* ModuleBank::FindPattern(int theOrder, int& theRows) const
{
	theRows = 0;
	const int anIndex = theOrder - mFirstOrder;
	if (anIndex < 0 || anIndex >= mOrderCount)
		return nullptr;
	const int aPattern = Read16(mData + mOrders + anIndex * 2);
	if (aPattern >= mPatternCount)
		return nullptr;
	const uint8_t* aRecord = mData + mPatterns + aPattern * kPatternSize;
	theRows = Read16(aRecord + 4);
	return theRows > 0 ? mData + Read32(aRecord) : nullptr;
}

void ModuleBank::GetInstrument(int theIndex, ModuleInstrument& theInstrument) const
{
	const uint8_t* aRecord = mData + mInstruments + theIndex * kInstrumentSize;
	theInstrument.mSampleOfNote = aRecord;
	aRecord += kMaxNotes;
	theInstrument.mEnvelopeFlags = aRecord[0];
	theInstrument.mPointCount = aRecord[1];
	theInstrument.mSustainPoint = aRecord[2];
	theInstrument.mLoopStartPoint = aRecord[3];
	theInstrument.mLoopEndPoint = aRecord[4];
	theInstrument.mFadeOut = Read16(aRecord + 8);
	for (int i = 0; i < kMaxEnvelopePoints; i++)
	{
		theInstrument.mPointTick[i] = Read16(aRecord + 12 + i * 4);
		theInstrument.mPointValue[i] = Read16(aRecord + 14 + i * 4);
	}
}

bool ModuleBank::GetSample(int theIndex, ModuleSample& theSample) const
{
	if (theIndex < 0 || theIndex >= mSampleCount)
		return false;
	const uint8_t* aRecord = mData + mSamples + theIndex * kSampleSize;
	theSample.mData = mData + Read32(aRecord);
	theSample.mLength = Read32(aRecord + 4);
	theSample.mLoopStart = Read32(aRecord + 8);
	theSample.mRateScale = Read32(aRecord + 12) / 65536.0f;
	theSample.mLoopPredictor = (int16_t)Read16(aRecord + 16);
	theSample.mLoopIndex = aRecord[18];
	theSample.mRelativeNote = (int8_t)aRecord[19];
	theSample.mFineTune = (int8_t)aRecord[20];
	theSample.mVolume = aRecord[21];
	theSample.mPanning = aRecord[22];
	theSample.mSeekCount = aRecord[23];
	theSample.mFirstSeek = Read16(aRecord + 24);
	return theSample.mLength > 0;
}

bool ModuleBank::FindSeek(const ModuleSample& theSample, int theParameter, ModuleSeek& theSeek) const
{
	const uint8_t* aRecord = mData + mSeeks + theSample.mFirstSeek * kSeekSize;
	for (int i = 0; i < theSample.mSeekCount; i++, aRecord += kSeekSize)
	{
		if (aRecord[0] != theParameter)
			continue;
		theSeek.mParameter = aRecord[0];
		theSeek.mIndex = aRecord[1];
		theSeek.mPredictor = (int16_t)Read16(aRecord + 2);
		theSeek.mPosition = Read32(aRecord + 4);
		return true;
	}
	return false;
}
