#pragma once

#include <stddef.h>
#include <stdint.h>

// One tune of the game's tracker music, cut down for consoles: only the patterns,
// instruments and sample parts that tune really plays, with 4-bit samples.
// tools/musicbank writes these from mainmusic.mo3; ModulePlayer plays them.
//
// The file is little-endian and used in place. Everything is read through the
// accessors below, so the same file works on the Wii.
//
//   header        ModuleBankLayout::kHeaderSize bytes
//   orders        u16 pattern index, or 0xFFFF
//   patterns      u32 offset of the first row, u16 rows, u16 unused
//   rows          u8 event count, then per event: u8 channel | commands << 5,
//                 followed by that many (command, parameter) byte pairs
//   instruments   kInstrumentSize bytes each
//   samples       kSampleSize bytes each
//   seeks         kSeekSize bytes each: decoder state at a sample offset
//   sample data   IMA ADPCM, low nibble first

namespace ModuleBankLayout
{
	const uint32_t kMagic = 0x425A5650; // "PVZB"
	const int kVersion = 1;
	const int kHeaderSize = 48;
	const int kPatternSize = 8;
	const int kInstrumentSize = 156;
	const int kSampleSize = 28;
	const int kSeekSize = 8;
	const int kMaxChannels = 32;
	const int kMaxNotes = 96;
	const int kMaxEnvelopePoints = 12;
}

// The commands of the MO3 format that the game's music uses.
enum ModuleCommand
{
	MODULE_NOTE = 0x01,			// 0..95, 0xFF releases the note
	MODULE_INSTRUMENT = 0x02,
	MODULE_ARPEGGIO = 0x03,
	MODULE_PORTA_UP = 0x04,
	MODULE_PORTA_DOWN = 0x05,
	MODULE_TONE_PORTA = 0x06,
	MODULE_PANNING = 0x0B,
	MODULE_OFFSET = 0x0C,
	MODULE_VOLUME_SLIDE = 0x0D,
	MODULE_POSITION_JUMP = 0x0E,
	MODULE_VOLUME = 0x0F,
	MODULE_PATTERN_BREAK = 0x10,
	MODULE_EXTENDED = 0x11,		// only 0xDx, note delay
	MODULE_TEMPO = 0x12,		// below 0x20 it sets the speed
};

struct ModuleInstrument
{
	const uint8_t* mSampleOfNote;	// 0xFF for none
	uint8_t mEnvelopeFlags;			// see below
	uint8_t mPointCount;
	uint8_t mSustainPoint;
	uint8_t mLoopStartPoint;
	uint8_t mLoopEndPoint;
	uint16_t mFadeOut;				// per tick, out of 32768
	uint16_t mPointTick[ModuleBankLayout::kMaxEnvelopePoints];
	uint16_t mPointValue[ModuleBankLayout::kMaxEnvelopePoints]; // 0..64
};

enum ModuleEnvelopeFlag
{
	MODULE_ENVELOPE_ON = 1,
	MODULE_ENVELOPE_SUSTAIN = 2,
	MODULE_ENVELOPE_LOOP = 4,
};

struct ModuleSample
{
	const uint8_t* mData;
	uint32_t mLength;
	uint32_t mLoopStart;			// mLength when it does not loop
	float mRateScale;				// stored rate / original rate
	int16_t mLoopPredictor;			// decoder state on reaching mLoopStart
	uint8_t mLoopIndex;
	int8_t mRelativeNote;
	int8_t mFineTune;
	uint8_t mVolume;				// 0..64
	uint8_t mPanning;
	uint8_t mSeekCount;
	uint16_t mFirstSeek;
};

struct ModuleSeek
{
	uint8_t mParameter;				// of MODULE_OFFSET
	uint8_t mIndex;
	int16_t mPredictor;
	uint32_t mPosition;
};

class ModuleBank
{
public:
	// Keeps a pointer to theData, which must outlive the bank. Returns false, and
	// leaves the bank empty, when the file is not a bank or is damaged.
	bool Open(const uint8_t* theData, size_t theSize);

	int ChannelCount() const	{ return mChannels; }
	int FirstOrder() const		{ return mFirstOrder; }
	int OrderCount() const		{ return mOrderCount; }
	int InstrumentCount() const	{ return mInstrumentCount; }
	int DefaultSpeed() const	{ return mSpeed; }
	int DefaultTempo() const	{ return mTempo; }
	float Gain() const			{ return mGain; }

	// The rows of an order, or null when the tune does not have it.
	const uint8_t* FindPattern(int theOrder, int& theRows) const;
	void GetInstrument(int theIndex, ModuleInstrument& theInstrument) const;
	bool GetSample(int theIndex, ModuleSample& theSample) const;
	bool FindSeek(const ModuleSample& theSample, int theParameter, ModuleSeek& theSeek) const;

private:
	const uint8_t* mData = nullptr;
	int mChannels = 0;
	int mFirstOrder = 0;
	int mOrderCount = 0;
	int mPatternCount = 0;
	int mInstrumentCount = 0;
	int mSampleCount = 0;
	int mSeekCount = 0;
	int mSpeed = 0;
	int mTempo = 0;
	float mGain = 0.0f;
	uint32_t mOrders = 0;
	uint32_t mPatterns = 0;
	uint32_t mInstruments = 0;
	uint32_t mSamples = 0;
	uint32_t mSeeks = 0;
};

// IMA ADPCM, shared by the player and the tool so that both agree on every state.
struct AdpcmState
{
	int mPredictor = 0;
	int mIndex = 0;

	inline int Decode(int theNibble);
};

// For each step index and the low 3 bits of a nibble: how far the value moves, and
// the next index.
struct AdpcmTables
{
	uint16_t mDelta[89 * 8];
	uint8_t mNextIndex[89 * 8];
	AdpcmTables();
};
extern const AdpcmTables gAdpcmTables;

inline int AdpcmState::Decode(int theNibble)
{
	const int anEntry = mIndex * 8 + (theNibble & 7);
	const int aDelta = gAdpcmTables.mDelta[anEntry];
	mIndex = gAdpcmTables.mNextIndex[anEntry];
	mPredictor += (theNibble & 8) ? -aDelta : aDelta;
	if ((unsigned int)(mPredictor + 32768) > 65535)
		mPredictor = mPredictor < 0 ? -32768 : 32767;
	return mPredictor;
}
