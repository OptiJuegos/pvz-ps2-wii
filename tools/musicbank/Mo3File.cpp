// The format and its decompression routines follow OpenMPT's soundlib/Load_mo3.cpp,
// which bases them on UNMO3 by Laurent Clevy. OpenMPT is distributed under this
// license:
//
//   Copyright (c) 2004-2026, OpenMPT Project Developers and Contributors
//   Copyright (c) 1997-2003, Olivier Lapicque
//   All rights reserved.
//
//   Redistribution and use in source and binary forms, with or without
//   modification, are permitted provided that the following conditions are met:
//       * Redistributions of source code must retain the above copyright
//         notice, this list of conditions and the following disclaimer.
//       * Redistributions in binary form must reproduce the above copyright
//         notice, this list of conditions and the following disclaimer in the
//         documentation and/or other materials provided with the distribution.
//       * Neither the name of the OpenMPT project nor the
//         names of its contributors may be used to endorse or promote products
//         derived from this software without specific prior written permission.
//
//   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
//   AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
//   IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
//   DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
//   FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
//   DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
//   SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
//   CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
//   OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
//   OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "Mo3File.h"

#include <algorithm>
#include <stdexcept>
#include <stdlib.h>
#include <string.h>

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_MAX_CHANNELS 2
#include "../../SexyAppFramework/sound/SDL-Mixer-X/src/codecs/stb_vorbis/stb_vorbis.h"

namespace
{
	enum SampleFlags
	{
		SAMPLE_16BIT = 0x0001,
		SAMPLE_LOOP = 0x0010,
		SAMPLE_PINGPONG = 0x0020,
		SAMPLE_STEREO = 0x0400,
		SAMPLE_COMPRESSION = 0xF000,
		SAMPLE_DELTA = 0x2000,
		SAMPLE_VORBIS = 0x3000,
		SAMPLE_DELTA_PREDICTION = 0x4000,
	};

	struct Reader
	{
		const std::vector<uint8_t>& mData;
		size_t mPos;

		const uint8_t* Take(size_t theBytes)
		{
			if (theBytes > mData.size() - mPos)
				throw std::runtime_error("the file is cut short");
			const uint8_t* aData = mData.data() + mPos;
			mPos += theBytes;
			return aData;
		}
		int U8() { return *Take(1); }
		int U16() { const uint8_t* p = Take(2); return p[0] | p[1] << 8; }
		uint32_t U32() { const uint8_t* p = Take(4); return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
		void SkipString() { while (U8() != 0) {} }
	};

	// Bits come most significant first, from bytes interleaved with the rest of the data.
	struct BitReader
	{
		Reader& mReader;
		unsigned int mData = 0;

		int Bit()
		{
			mData <<= 1;
			int aBit = mData >> 8;
			mData &= 0xFF;
			if (mData == 0)
			{
				mData = mReader.U8() << 1 | 1;
				aBit = mData >> 8;
				mData &= 0xFF;
			}
			return aBit;
		}
		// A leading 1, then the first bit of each pair until the second one is 0.
		int Length(int theValue)
		{
			theValue++;
			do
				theValue = theValue << 1 | Bit();
			while (Bit());
			return theValue;
		}
	};

	std::vector<uint8_t> UnpackMusic(Reader& theReader, size_t theSize)
	{
		std::vector<uint8_t> aData;
		aData.reserve(theSize);
		aData.push_back((uint8_t)theReader.U8());
		BitReader aBits{ theReader };
		ptrdiff_t anOffset = 0;
		while (aData.size() < theSize)
		{
			if (!aBits.Bit())
			{
				aData.push_back((uint8_t)theReader.U8());
				continue;
			}
			int aLength = aBits.Length(0) - 3, anExtra = 0;
			if (aLength < 0)
				aLength++; // same offset as last time
			else
			{
				anOffset = ~(ptrdiff_t)(aLength << 8 | theReader.U8());
				aLength = 0;
				anExtra = 1 + (anOffset < -1280) + (anOffset < -32000);
			}
			aLength = aLength << 1 | aBits.Bit();
			aLength = aLength << 1 | aBits.Bit();
			if (aLength == 0)
				aLength = aBits.Length(0) + 2;
			aLength += anExtra;
			if (anOffset >= 0 || (size_t)-anOffset > aData.size() || aLength <= 0 || aData.size() + aLength > theSize)
				throw std::runtime_error("damaged music data");
			for (int i = 0; i < aLength; i++)
				aData.push_back(aData[aData.size() + anOffset]);
		}
		return aData;
	}

	template <typename T, typename U, int kShift, int kStartBits>
	std::vector<int16_t> UnpackDelta(Reader& theReader, uint32_t theLength, bool thePrediction)
	{
		std::vector<int16_t> aPcm(theLength);
		BitReader aBits{ theReader };
		int aBitCount = kStartBits;
		T aPrevious = 0;
		int aNext = 0;
		for (int16_t& anOut : aPcm)
		{
			U aValue = 0;
			do
			{
				aValue = (U)(aValue << 1 | aBits.Bit());
				if (sizeof(T) == 2 && aBitCount < 5)
					aValue = (U)(aValue << 1 | aBits.Bit());
			} while (aBits.Bit());
			for (int i = 0; i < aBitCount; i++)
				aValue = (U)(aValue << 1 | aBits.Bit());

			int aBitsUsed = 1;
			if (aValue >= 4)
			{
				aBitsUsed = kShift;
				while (!((1 << aBitsUsed) & aValue) && aBitsUsed > 1)
					aBitsUsed--;
			}
			aBitCount = (aBitCount + aBitsUsed) >> 1;
			const bool aPositive = aValue & 1;
			aValue >>= 1;
			if (!aPositive)
				aValue = (U)~aValue;

			T aSample;
			if (thePrediction)
			{
				const T aDelta = (T)aValue;
				aSample = (T)(U)(aValue + (U)aNext);
				aNext = aSample * 2 + (aDelta >> 1) - aPrevious;
				const int aLimit = 1 << kShift;
				aNext = std::min(std::max(aNext, -aLimit), aLimit - 1);
			}
			else
				aSample = (T)(U)(aValue + (U)aPrevious);
			aPrevious = aSample;
			anOut = (int16_t)(sizeof(T) == 1 ? aSample * 256 : aSample);
		}
		return aPcm;
	}

	std::vector<int16_t> UnpackVorbis(const uint8_t* theData, int theSize, uint32_t theLength)
	{
		int aChannels = 0, aRate = 0;
		short* aDecoded = nullptr;
		const int aCount = stb_vorbis_decode_memory(theData, theSize, &aChannels, &aRate, &aDecoded);
		if (aCount < 0 || aChannels != 1)
			throw std::runtime_error("a sample is not mono Ogg Vorbis");
		std::vector<int16_t> aPcm(aDecoded, aDecoded + aCount);
		free(aDecoded);
		aPcm.resize(theLength);
		return aPcm;
	}
}

void Mo3File::Load(const std::vector<uint8_t>& theFile)
{
	Reader aFile{ theFile, 0 };
	const uint8_t* aMagic = aFile.Take(4);
	if (memcmp(aMagic, "MO3", 3) != 0 || aMagic[3] > 4)
		throw std::runtime_error("not an MO3 file of version 4 or less");
	const std::vector<uint8_t> aMusicData = UnpackMusic(aFile, aFile.U32());
	Reader aMusic{ aMusicData, 0 };

	aMusic.SkipString(); // title
	aMusic.SkipString(); // message
	mChannels = aMusic.U8();
	const int anOrderCount = aMusic.U16();
	aMusic.U16(); // restart position
	const int aPatternCount = aMusic.U16();
	const int aTrackCount = aMusic.U16();
	const int anInstrumentCount = aMusic.U16();
	const int aSampleCount = aMusic.U16();
	mSpeed = aMusic.U8();
	mTempo = aMusic.U8();
	const uint32_t aFlags = aMusic.U32();
	// linear slides, and none of the flags of the formats that are not XM
	if (!(aFlags & 0x0001) || (aFlags & (0x0002 | 0x0008 | 0x0080 | 0x0100)))
		throw std::runtime_error("only FastTracker 2 music with linear slides is supported");
	aMusic.Take(422 - 19);
	const uint8_t* anOrders = aMusic.Take(anOrderCount);
	mOrders.assign(anOrders, anOrders + anOrderCount);

	std::vector<int> aTracks(aPatternCount * mChannels), aRows(aPatternCount);
	for (int& aTrack : aTracks)
		aTrack = aMusic.U16();
	for (int& aRow : aRows)
		aRow = aMusic.U16();
	std::vector<Reader> aTrackData;
	for (int i = 0; i < aTrackCount; i++)
	{
		const uint32_t aSize = aMusic.U32();
		aTrackData.push_back(aMusic);
		aMusic.Take(aSize);
	}

	for (int i = 0; i < aPatternCount; i++)
	{
		Pattern aPattern;
		aPattern.mRows = aRows[i];
		for (int aChannel = 0; aChannel < mChannels; aChannel++)
		{
			std::vector<Event> anEvents;
			Reader aTrack = aTrackData.at(aTracks[i * mChannels + aChannel]);
			for (int aRow = 0; aRow < aPattern.mRows;)
			{
				const int aHead = aTrack.U8();
				if (aHead == 0)
					break;
				const uint8_t* aCommands = aTrack.Take((aHead & 15) * 2);
				for (int aRepeat = aHead >> 4; aRepeat > 0 && aRow < aPattern.mRows; aRepeat--, aRow++)
				{
					if ((aHead & 15) != 0)
						anEvents.push_back({ aRow, std::vector<uint8_t>(aCommands, aCommands + (aHead & 15) * 2) });
				}
			}
			aPattern.mChannels.push_back(anEvents);
		}
		mPatterns.push_back(aPattern);
	}

	for (int i = 0; i < anInstrumentCount; i++)
	{
		Instrument anInstrument;
		aMusic.SkipString();
		const size_t aStart = aMusic.mPos;
		aMusic.Take(4);
		for (int aNote = 0; aNote < 120; aNote++)
		{
			aMusic.U16();
			const int aSample = aMusic.U16();
			if (aNote < 96)
				anInstrument.mSampleOfNote[aNote] = aSample < aSampleCount ? aSample : -1;
		}
		anInstrument.mEnvelopeFlags = aMusic.U8();
		const int aNodes = std::min(aMusic.U8(), 25);
		anInstrument.mSustainPoint = aMusic.U8();
		aMusic.U8(); // the sustain is a single point in this format
		anInstrument.mLoopStartPoint = aMusic.U8();
		anInstrument.mLoopEndPoint = aMusic.U8();
		for (int aNode = 0; aNode < aNodes; aNode++)
		{
			const int aTick = aMusic.U16();
			anInstrument.mEnvelope.push_back({ aTick, std::min(aMusic.U16(), 64) });
		}
		aMusic.mPos = aStart + 806;
		anInstrument.mFadeOut = aMusic.U16();
		aMusic.mPos = aStart + 826;
		mInstruments.push_back(anInstrument);
	}

	struct Header { uint32_t mLength; int mFlags; int32_t mSize; };
	std::vector<Header> aHeaders;
	for (int i = 0; i < aSampleCount; i++)
	{
		Sample aSample;
		Header aHeader;
		aMusic.SkipString();
		aSample.mFineTune = (int8_t)(aMusic.U32() - 128);
		aSample.mRelativeNote = (int8_t)aMusic.U8();
		aSample.mVolume = std::min(aMusic.U8(), 64);
		const int aPanning = aMusic.U16();
		aSample.mPanning = aPanning <= 256 ? std::min(aPanning, 255) : 128;
		aHeader.mLength = aMusic.U32();
		aSample.mLoopStart = aMusic.U32();
		aSample.mLoopEnd = aMusic.U32();
		aHeader.mFlags = aMusic.U16();
		aMusic.Take(13); // vibrato, global volume and sustain loop, unused in XM
		aHeader.mSize = (int32_t)aMusic.U32();
		aMusic.U16();
		aSample.mLoop = (aHeader.mFlags & SAMPLE_LOOP) && aSample.mLoopEnd > aSample.mLoopStart;
		aSample.mPingPong = aHeader.mFlags & SAMPLE_PINGPONG;
		if (aHeader.mFlags & SAMPLE_STEREO)
			throw std::runtime_error("stereo samples are not supported");
		mSamples.push_back(aSample);
		aHeaders.push_back(aHeader);
	}

	for (int i = 0; i < aSampleCount; i++)
	{
		const Header& aHeader = aHeaders[i];
		Sample& aSample = mSamples[i];
		const int aCompression = aHeader.mFlags & SAMPLE_COMPRESSION;
		const bool a16Bit = aHeader.mFlags & SAMPLE_16BIT;
		if (aHeader.mSize < 0) // the same as an earlier one
			aSample.mPcm = mSamples.at(i + aHeader.mSize).mPcm;
		else if (aCompression == 0 && aHeader.mSize == 0)
		{
			for (uint32_t n = 0; n < aHeader.mLength; n++)
				aSample.mPcm.push_back((int16_t)(a16Bit ? aFile.U16() : aFile.U8() << 8));
		}
		else
		{
			Reader aData = aFile;
			const uint8_t* aBytes = aFile.Take(aHeader.mSize);
			if (aHeader.mLength == 0)
				continue;
			if (aCompression == SAMPLE_VORBIS)
				aSample.mPcm = UnpackVorbis(aBytes, aHeader.mSize, aHeader.mLength);
			else if (aCompression == SAMPLE_DELTA || aCompression == SAMPLE_DELTA_PREDICTION)
			{
				const bool aPrediction = aCompression == SAMPLE_DELTA_PREDICTION;
				aSample.mPcm = a16Bit ? UnpackDelta<int16_t, uint16_t, 15, 8>(aData, aHeader.mLength, aPrediction) :
					UnpackDelta<int8_t, uint8_t, 7, 4>(aData, aHeader.mLength, aPrediction);
			}
			else
				throw std::runtime_error("a sample uses a compression that is not supported");
		}
		aSample.mLoopEnd = std::min(aSample.mLoopEnd, (uint32_t)aSample.mPcm.size());
		aSample.mLoop = aSample.mLoop && aSample.mLoopStart < aSample.mLoopEnd;
	}
}
