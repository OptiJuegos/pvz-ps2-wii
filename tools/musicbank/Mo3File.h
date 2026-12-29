#pragma once

#include <stdint.h>
#include <string>
#include <vector>

// Reader for the kind of MO3 file the game ships: version 1 to 4, FastTracker 2
// music, Ogg Vorbis, delta or uncompressed mono samples. Anything else is refused.
struct Mo3File
{
	struct Event
	{
		int mRow;
		std::vector<uint8_t> mCommands; // (command, parameter) pairs
	};
	struct Pattern
	{
		int mRows;
		std::vector<std::vector<Event>> mChannels;
	};
	struct Instrument
	{
		int mSampleOfNote[96];
		int mEnvelopeFlags, mSustainPoint, mLoopStartPoint, mLoopEndPoint, mFadeOut;
		std::vector<std::pair<int, int>> mEnvelope;
	};
	struct Sample
	{
		int mFineTune, mRelativeNote, mVolume, mPanning;
		uint32_t mLoopStart, mLoopEnd;
		bool mLoop, mPingPong;
		std::vector<int16_t> mPcm;
	};

	int mChannels, mSpeed, mTempo;
	std::vector<uint8_t> mOrders;
	std::vector<Pattern> mPatterns;
	std::vector<Instrument> mInstruments;
	std::vector<Sample> mSamples;

	// Throws std::runtime_error with the reason when the file cannot be read.
	void Load(const std::vector<uint8_t>& theFile);
};
