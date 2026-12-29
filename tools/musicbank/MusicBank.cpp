// Turns the game's mainmusic.mo3 into one ModuleBank per tune, for the consoles.
//
// The whole module takes 20 MB once decoded, but no tune plays more than a part of
// it. Each one is played through here first, with the console's own player, and the
// bank keeps only the samples that sounded, as far as they sounded and at the rate
// they need.

#include "Mo3File.h"
#include "../../SexyAppFramework/sound/module/ModulePlayer.h"

#include <algorithm>
#include <math.h>
#include <memory>
#include <stdexcept>
#include <stdio.h>
#include <string.h>

using namespace ModuleBankLayout;

typedef std::vector<uint8_t> Bytes;

struct Tune
{
	const char* mName;
	std::vector<int> mStarts; // every order the game starts or jumps to
};

// The orders come from Music::PlayMusic and Music::UpdateMusicBurst.
static const std::vector<Tune> kTunes = {
	{ "Grasswalk", { 0x00 } },
	{ "Moongrains", { 0x30, 0x4C, 0x4D, 0x5C } },
	{ "WateryGraves", { 0x5E } },
	{ "RigorMormist", { 0x7D } },
	{ "GrazeTheRoof", { 0xB8 } },
	{ "ChooseYourSeeds", { 0x7A } },
	{ "CrazyDave", { 0x98 } },
	{ "ZenGarden", { 0xDD } },
	{ "Cerebrawl", { 0xB1 } },
	{ "Loonboon", { 0xA6 } },
	{ "UltimateBattle", { 0xD4 } },
	{ "BrainiacManiac", { 0x9E } },
};

// What a bank keeps of each sample of the module.
struct SamplePlan
{
	bool mUsed = false;
	uint32_t mLength = 0;	// in original samples; ignored when it loops
	double mScale = 1.0;	// stored rate / original rate
};

static void Put16(Bytes& theOut, int theValue)
{
	theOut.push_back((uint8_t)theValue);
	theOut.push_back((uint8_t)(theValue >> 8));
}

static void Put32(Bytes& theOut, uint32_t theValue)
{
	Put16(theOut, theValue & 0xFFFF);
	Put16(theOut, theValue >> 16);
}

// Windowed sinc, low-passed for the new rate. Past the end the wave goes on as it
// will play: around the loop, or in silence.
static std::vector<int16_t> Resample(const std::vector<int16_t>& thePcm, size_t theLoopStart, size_t theCount, double theScale)
{
	const auto aSampleAt = [&](long thePos) -> double
	{
		if (thePos < 0)
			return 0.0;
		if ((size_t)thePos >= thePcm.size())
		{
			if (theLoopStart >= thePcm.size())
				return 0.0;
			thePos = (long)(theLoopStart + (thePos - theLoopStart) % (thePcm.size() - theLoopStart));
		}
		return thePcm[thePos];
	};
	if (theScale == 1.0)
		return thePcm;
	const int kLobes = 16;
	const double aCutoff = std::min(1.0, theScale) * 0.95;
	const int aReach = (int)ceil(kLobes / aCutoff);
	const double kPi = 3.14159265358979323846;

	std::vector<int16_t> anOut(theCount);
	for (size_t i = 0; i < theCount; i++)
	{
		const double aCenter = i / theScale;
		const long aFirst = (long)floor(aCenter) - aReach + 1;
		double aSum = 0.0, aWeights = 0.0;
		for (long n = aFirst; n < aFirst + aReach * 2; n++)
		{
			const double x = (n - aCenter) * aCutoff;
			if (fabs(x) >= kLobes)
				continue;
			const double aWeight = (x == 0.0 ? 1.0 : sin(kPi * x) / (kPi * x)) * (0.5 + 0.5 * cos(kPi * x / kLobes));
			aSum += aWeight * aSampleAt(n);
			aWeights += aWeight;
		}
		anOut[i] = (int16_t)std::min(32767.0, std::max(-32768.0, floor(aSum / aWeights + 0.5)));
	}
	return anOut;
}

class BankBuilder
{
public:
	BankBuilder(const Mo3File& theModule, int theFirstOrder, int theLastOrder, const std::vector<SamplePlan>& thePlans, double theGain) :
		mModule(theModule), mFirstOrder(theFirstOrder), mLastOrder(theLastOrder), mPlans(thePlans), mGain(theGain) {}

	Bytes Build()
	{
		NumberSamples();
		BuildPatterns();
		BuildInstruments();
		for (size_t i = 0; i < mPlans.size(); i++)
		{
			if (mPlans[i].mUsed)
				BuildSample((int)i);
		}

		// Sections follow the header; offsets inside them are fixed up as they land.
		const uint32_t anOrders = kHeaderSize;
		const uint32_t aPatterns = anOrders + (uint32_t)((mOrders.size() + 3) & ~(size_t)3);
		const uint32_t anInstruments = aPatterns + (uint32_t)mPatternOffsets.size() * kPatternSize;
		const uint32_t aSamples = anInstruments + (uint32_t)mInstruments.size();
		const uint32_t aSeeks = aSamples + (uint32_t)mSamples.size();
		const uint32_t aRows = aSeeks + (uint32_t)mSeeks.size();
		const uint32_t aData = aRows + (uint32_t)mRows.size();

		Bytes anOut;
		Put32(anOut, kMagic);
		Put16(anOut, kVersion);
		Put16(anOut, mModule.mChannels);
		Put16(anOut, mFirstOrder);
		Put16(anOut, mLastOrder - mFirstOrder + 1);
		Put16(anOut, (int)mPatternOffsets.size());
		Put16(anOut, (int)(mInstruments.size() / kInstrumentSize));
		Put16(anOut, (int)(mSamples.size() / kSampleSize));
		Put16(anOut, (int)(mSeeks.size() / kSeekSize));
		anOut.push_back((uint8_t)mModule.mSpeed);
		anOut.push_back((uint8_t)mModule.mTempo);
		Put16(anOut, (int)(mGain * 256.0 + 0.5));
		for (uint32_t anOffset : { anOrders, aPatterns, anInstruments, aSamples, aSeeks })
			Put32(anOut, anOffset);
		Put32(anOut, aData + (uint32_t)mData.size());

		Append(anOut, mOrders);
		anOut.resize(aPatterns);
		for (const std::pair<uint32_t, int>& aPattern : mPatternOffsets)
		{
			Put32(anOut, aRows + aPattern.first);
			Put16(anOut, aPattern.second);
			Put16(anOut, 0);
		}
		Append(anOut, mInstruments);
		for (size_t i = 0; i < mSamples.size(); i += kSampleSize)
		{
			uint32_t anOffset;
			memcpy(&anOffset, &mSamples[i], 4);
			Put32(anOut, aData + anOffset);
			anOut.insert(anOut.end(), mSamples.begin() + i + 4, mSamples.begin() + i + kSampleSize);
		}
		Append(anOut, mSeeks);
		Append(anOut, mRows);
		Append(anOut, mData);
		return anOut;
	}

private:
	static void Append(Bytes& theOut, const Bytes& theBytes) { theOut.insert(theOut.end(), theBytes.begin(), theBytes.end()); }

	void NumberSamples()
	{
		mNewIndex.assign(mPlans.size(), 0xFF);
		int aCount = 0;
		for (size_t i = 0; i < mPlans.size(); i++)
		{
			if (mPlans[i].mUsed)
				mNewIndex[i] = (uint8_t)aCount++;
		}
		if (aCount > 254)
			throw std::runtime_error("too many samples for one bank");
	}

	void BuildPatterns()
	{
		std::vector<int> aNewPattern(mModule.mPatterns.size(), -1);
		for (int anOrder = mFirstOrder; anOrder <= mLastOrder; anOrder++)
		{
			const size_t aPattern = mModule.mOrders[anOrder];
			if (aPattern >= mModule.mPatterns.size())
			{
				Put16(mOrders, 0xFFFF);
				continue;
			}
			if (aNewPattern[aPattern] < 0)
			{
				aNewPattern[aPattern] = (int)mPatternOffsets.size();
				BuildPattern(mModule.mPatterns[aPattern]);
			}
			Put16(mOrders, aNewPattern[aPattern]);
		}
	}

	void BuildPattern(const Mo3File::Pattern& thePattern)
	{
		mPatternOffsets.push_back({ (uint32_t)mRows.size(), thePattern.mRows });
		std::vector<Bytes> aRows(thePattern.mRows, Bytes(1, 0));
		for (size_t aChannel = 0; aChannel < thePattern.mChannels.size(); aChannel++)
		{
			for (const Mo3File::Event& anEvent : thePattern.mChannels[aChannel])
			{
				Bytes& aRow = aRows[anEvent.mRow];
				const size_t aCount = anEvent.mCommands.size() / 2;
				if (aCount > 7)
					throw std::runtime_error("too many commands in one cell");
				for (size_t i = 0; i < aCount; i++)
					CheckCommand(anEvent.mCommands[i * 2], anEvent.mCommands[i * 2 + 1]);
				aRow[0]++;
				aRow.push_back((uint8_t)(aChannel | aCount << 5));
				Append(aRow, anEvent.mCommands);
			}
		}
		for (const Bytes& aRow : aRows)
			Append(mRows, aRow);
	}

	// A command the player ignores would go unnoticed otherwise.
	static void CheckCommand(int theCommand, int theParameter)
	{
		const bool aKnown = (theCommand >= MODULE_NOTE && theCommand <= MODULE_TONE_PORTA) ||
			(theCommand >= MODULE_PANNING && theCommand <= MODULE_PATTERN_BREAK) || theCommand == MODULE_TEMPO ||
			(theCommand == MODULE_EXTENDED && theParameter >> 4 == 0xD);
		if (!aKnown)
			throw std::runtime_error("the music uses command " + std::to_string(theCommand) + ", which the player does not have");
	}

	void BuildInstruments()
	{
		for (const Mo3File::Instrument& anInstrument : mModule.mInstruments)
		{
			for (int aSample : anInstrument.mSampleOfNote)
				mInstruments.push_back(aSample < 0 ? 0xFF : mNewIndex[aSample]);
			const size_t aCount = anInstrument.mEnvelope.size();
			if (aCount > (size_t)kMaxEnvelopePoints)
				throw std::runtime_error("an envelope has too many points");
			mInstruments.push_back((uint8_t)(aCount > 0 ? anInstrument.mEnvelopeFlags & 7 : 0));
			mInstruments.push_back((uint8_t)aCount);
			mInstruments.push_back((uint8_t)anInstrument.mSustainPoint);
			mInstruments.push_back((uint8_t)anInstrument.mLoopStartPoint);
			mInstruments.push_back((uint8_t)anInstrument.mLoopEndPoint);
			mInstruments.resize(mInstruments.size() + 3);
			Put16(mInstruments, anInstrument.mFadeOut);
			Put16(mInstruments, 0);
			for (int i = 0; i < kMaxEnvelopePoints; i++)
			{
				Put16(mInstruments, i < (int)aCount ? anInstrument.mEnvelope[i].first : 0);
				Put16(mInstruments, i < (int)aCount ? anInstrument.mEnvelope[i].second : 0);
			}
		}
	}

	std::vector<int> OffsetsUsed(int theSample) const
	{
		std::vector<int> anOffsets;
		for (const Mo3File::Pattern& aPattern : mModule.mPatterns)
			for (const std::vector<Mo3File::Event>& aChannel : aPattern.mChannels)
			{
				int anInstrument = -1;
				for (const Mo3File::Event& anEvent : aChannel)
				{
					int aNote = -1, anOffset = 0;
					for (size_t i = 0; i < anEvent.mCommands.size(); i += 2)
					{
						const int aParameter = anEvent.mCommands[i + 1];
						switch (anEvent.mCommands[i])
						{
						case MODULE_NOTE: aNote = aParameter; break;
						case MODULE_INSTRUMENT: anInstrument = aParameter; break;
						case MODULE_OFFSET: anOffset = aParameter; break;
						}
					}
					if (anOffset > 0 && aNote >= 0 && aNote < kMaxNotes && anInstrument >= 0 &&
						mModule.mInstruments.at(anInstrument).mSampleOfNote[aNote] == theSample)
						anOffsets.push_back(anOffset);
				}
			}
		std::sort(anOffsets.begin(), anOffsets.end());
		anOffsets.erase(std::unique(anOffsets.begin(), anOffsets.end()), anOffsets.end());
		return anOffsets;
	}

	void BuildSample(int theIndex)
	{
		const Mo3File::Sample& aSource = mModule.mSamples[theIndex];
		const SamplePlan& aPlan = mPlans[theIndex];

		// One forward loop reaching the end is all the player knows.
		std::vector<int16_t> aPcm = aSource.mPcm;
		size_t aLoopStart = aPcm.size();
		if (aSource.mLoop)
		{
			aLoopStart = aSource.mLoopStart;
			aPcm.resize(aSource.mLoopEnd);
			if (aSource.mPingPong)
			{
				for (size_t i = aSource.mLoopEnd; i > aLoopStart; i--)
					aPcm.push_back(aSource.mPcm[i - 1]);
			}
		}
		else
			aPcm.resize(std::min(aPcm.size(), (size_t)aPlan.mLength));

		// A loop must be a whole number of stored samples or it goes out of tune, so
		// the scale adapts to it.
		double aScale = aPlan.mScale;
		size_t aNewLoopStart = 0, aNewLength;
		if (aSource.mLoop)
		{
			const size_t aLoopLength = aPcm.size() - aLoopStart;
			const size_t aNewLoopLength = std::max((size_t)1, (size_t)ceil(aLoopLength * aScale));
			aScale = (double)aNewLoopLength / aLoopLength;
			aNewLoopStart = (size_t)ceil(aLoopStart * aScale);
			aNewLength = aNewLoopStart + aNewLoopLength;
		}
		else
			aNewLoopStart = aNewLength = (size_t)ceil(aPcm.size() * aScale);
		const std::vector<int16_t> aNew = Resample(aPcm, aLoopStart, aNewLength, aScale);

		std::vector<std::pair<size_t, int>> aSeeks;
		for (int anOffset : OffsetsUsed(theIndex))
			aSeeks.push_back({ (size_t)(anOffset * 256 * aScale), anOffset });

		const uint32_t aDataOffset = (uint32_t)mData.size();
		const int aFirstSeek = (int)(mSeeks.size() / kSeekSize);
		int aSeekCount = 0;
		AdpcmState aState, aLoopState;
		int aPending = 0;
		for (size_t i = 0; i < aNew.size(); i++)
		{
			if (i == aNewLoopStart)
				aLoopState = aState;
			for (const std::pair<size_t, int>& aSeek : aSeeks)
			{
				if (aSeek.first != i)
					continue;
				mSeeks.push_back((uint8_t)aSeek.second);
				mSeeks.push_back((uint8_t)aState.mIndex);
				Put16(mSeeks, aState.mPredictor);
				Put32(mSeeks, (uint32_t)i);
				aSeekCount++;
			}
			const int aNibble = Encode(aState, aNew[i]);
			if (i & 1)
				mData.push_back((uint8_t)(aPending | aNibble << 4));
			else
				aPending = aNibble;
		}
		if (aNew.size() & 1)
			mData.push_back((uint8_t)aPending);

		uint8_t anOffsetBytes[4];
		memcpy(anOffsetBytes, &aDataOffset, 4); // made absolute in Build
		mSamples.insert(mSamples.end(), anOffsetBytes, anOffsetBytes + 4);
		Put32(mSamples, (uint32_t)aNew.size());
		Put32(mSamples, (uint32_t)aNewLoopStart);
		Put32(mSamples, (uint32_t)(aScale * 65536.0 + 0.5));
		Put16(mSamples, aLoopState.mPredictor);
		mSamples.push_back((uint8_t)aLoopState.mIndex);
		mSamples.push_back((uint8_t)aSource.mRelativeNote);
		mSamples.push_back((uint8_t)aSource.mFineTune);
		mSamples.push_back((uint8_t)aSource.mVolume);
		mSamples.push_back((uint8_t)aSource.mPanning);
		mSamples.push_back((uint8_t)aSeekCount);
		Put16(mSamples, aFirstSeek);
		Put16(mSamples, 0);
	}

	// The nibble whose decoded value lands closest.
	static int Encode(AdpcmState& theState, int theTarget)
	{
		int aBest = 0, aBestError = 0x7FFFFFFF;
		AdpcmState aBestState;
		for (int aNibble = 0; aNibble < 16; aNibble++)
		{
			AdpcmState aState = theState;
			const int anError = abs(aState.Decode(aNibble) - theTarget);
			if (anError < aBestError)
			{
				aBest = aNibble;
				aBestError = anError;
				aBestState = aState;
			}
		}
		theState = aBestState;
		return aBest;
	}

	const Mo3File& mModule;
	const int mFirstOrder, mLastOrder;
	const std::vector<SamplePlan>& mPlans;
	const double mGain;
	std::vector<uint8_t> mNewIndex;
	Bytes mOrders, mRows, mInstruments, mSamples, mSeeks, mData;
	std::vector<std::pair<uint32_t, int>> mPatternOffsets;
};

// Plays from each start until the tune has gone around twice, so notes that carry
// over from the end into the loop count too. Returns the loudest value heard.
static int PlayThrough(const Bytes& theFile, const std::vector<int>& theStarts, int theRate, ModulePlayer& thePlayer)
{
	ModuleBank aBank;
	if (!aBank.Open(theFile.data(), theFile.size()))
		throw std::logic_error("built a bank that does not open");
	const uint8_t aLayers[kMaxChannels] = {};
	int aPeak = 0;
	for (int aStart : theStarts)
	{
		thePlayer.Start(&aBank, theRate, aStart, aLayers);
		while (thePlayer.mLoops < 2)
		{
			int aBuffer[1024 * 2] = {};
			thePlayer.Render(aBuffer, 1024);
			for (int aValue : aBuffer)
				aPeak = std::max(aPeak, abs(aValue));
		}
	}
	return aPeak;
}

static Bytes BuildTune(const Mo3File& theModule, const Tune& theTune, int theRate, double theGain, int& thePeak)
{
	// First pass: everything, as it is. That bank is the same for every tune.
	std::vector<SamplePlan> aPlans(theModule.mSamples.size());
	for (size_t i = 0; i < aPlans.size(); i++)
		aPlans[i].mLength = (uint32_t)theModule.mSamples[i].mPcm.size();
	static Bytes sWholeBank;
	std::unique_ptr<ModulePlayer> aPlayer(new ModulePlayer());
	memset(aPlayer->mStats, 0, sizeof(aPlayer->mStats));
	memset(aPlayer->mOrderSeen, 0, sizeof(aPlayer->mOrderSeen));
	if (sWholeBank.empty())
	{
		std::vector<SamplePlan> anAll = aPlans;
		for (SamplePlan& aPlan : anAll)
			aPlan.mUsed = true;
		sWholeBank = BankBuilder(theModule, 0, (int)theModule.mOrders.size() - 1, anAll, theGain).Build();
	}
	PlayThrough(sWholeBank, theTune.mStarts, theRate, *aPlayer);

	int aFirst = 255, aLast = 0;
	for (int i = 0; i < (int)theModule.mOrders.size(); i++)
	{
		if (aPlayer->mOrderSeen[i])
		{
			aFirst = std::min(aFirst, i);
			aLast = std::max(aLast, i);
		}
	}
	for (size_t i = 0; i < aPlans.size(); i++)
	{
		const ModulePlayer::SampleStats& aStats = aPlayer->mStats[i];
		aPlans[i].mUsed = aStats.mEnd > 0;
		aPlans[i].mLength = aStats.mEnd;
		// Played no slower than this, anything finer is lost at the output rate.
		if (aStats.mSlowestStep > 1.0f)
			aPlans[i].mScale = 1.0 / aStats.mSlowestStep;
	}
	const Bytes aFile = BankBuilder(theModule, aFirst, aLast, aPlans, theGain).Build();
	thePeak = PlayThrough(aFile, theTune.mStarts, theRate, *aPlayer);
	return aFile;
}

static bool ReadFile(const std::string& thePath, Bytes& theData)
{
	FILE* aFile = fopen(thePath.c_str(), "rb");
	if (aFile == nullptr)
		return false;
	fseek(aFile, 0, SEEK_END);
	theData.resize(ftell(aFile));
	fseek(aFile, 0, SEEK_SET);
	const bool aRead = fread(theData.data(), 1, theData.size(), aFile) == theData.size();
	fclose(aFile);
	return aRead;
}

// Finds sounds/mainmusic.mo3 inside a main.pak. See tools/build_pak.py for the format.
static Bytes ExtractFromPak(Bytes thePak)
{
	for (uint8_t& aByte : thePak)
		aByte ^= 0xF7;
	size_t aPos = 8, anOffset = 0, aSize = 0;
	bool aFound = false;
	for (; aPos < thePak.size() && !(thePak[aPos] & 0x80);)
	{
		const size_t aNameLength = thePak.at(aPos + 1);
		std::string aName(thePak.begin() + aPos + 2, thePak.begin() + std::min(thePak.size(), aPos + 2 + aNameLength));
		aPos += 2 + aNameLength;
		uint32_t aFileSize = 0;
		for (int i = 0; i < 4; i++)
			aFileSize |= (uint32_t)thePak.at(aPos + i) << (i * 8);
		aPos += 12;
		for (char& aChar : aName)
			aChar = aChar == '\\' ? '/' : (char)tolower((unsigned char)aChar);
		if (aName == "sounds/mainmusic.mo3")
		{
			aFound = true;
			aSize = aFileSize;
		}
		else if (!aFound)
			anOffset += aFileSize;
	}
	aPos += 1 + anOffset;
	if (!aFound || aPos > thePak.size() || aSize > thePak.size() - aPos)
		throw std::runtime_error("no sounds/mainmusic.mo3 in this main.pak");
	return Bytes(thePak.begin() + aPos, thePak.begin() + aPos + aSize);
}

int main(int argc, char** argv)
{
	int aRate = 22050;
	double aGain = 0.35;
	std::vector<std::string> aPaths;
	for (int i = 1; i < argc; i++)
	{
		if (strcmp(argv[i], "--rate") == 0 && i + 1 < argc)
			aRate = atoi(argv[++i]);
		else if (strcmp(argv[i], "--gain") == 0 && i + 1 < argc)
			aGain = atof(argv[++i]);
		else
			aPaths.push_back(argv[i]);
	}
	if (aPaths.size() != 2 || aRate < 8000 || aRate > 48000 || aGain <= 0.0 || aGain > 4.0)
	{
		fprintf(stderr, "Usage: musicbank <main.pak or mainmusic.mo3> <output folder> [--rate HZ] [--gain G]\n"
			"  --rate  output rate of the console's mixer (22050); higher needs more memory\n"
			"  --gain  loudness (0.35)\n");
		return 2;
	}

	try
	{
		Bytes anInput;
		if (!ReadFile(aPaths[0], anInput))
			throw std::runtime_error("cannot read " + aPaths[0]);
		if (anInput.size() < 8)
			throw std::runtime_error("the input is empty");
		if (memcmp(anInput.data(), "MO3", 3) != 0)
			anInput = ExtractFromPak(anInput);
		Mo3File aModule;
		aModule.Load(anInput);

		for (const Tune& aTune : kTunes)
		{
			int aPeak = 0;
			const Bytes aBank = BuildTune(aModule, aTune, aRate, aGain, aPeak);
			const std::string aPath = aPaths[1] + "/" + aTune.mName + ".pvzb";
			FILE* aFile = fopen(aPath.c_str(), "wb");
			const bool aWritten = aFile != nullptr && fwrite(aBank.data(), 1, aBank.size(), aFile) == aBank.size();
			if (aFile == nullptr || fclose(aFile) != 0 || !aWritten)
				throw std::runtime_error("cannot write " + aPath);
			printf("%-16s %5u KB, peak %3d%%\n", aTune.mName, (unsigned)(aBank.size() / 1024), aPeak * 100 / 32767);
		}
	}
	catch (const std::exception& anError)
	{
		fprintf(stderr, "musicbank: %s\n", anError.what());
		return 1;
	}
	return 0;
}
