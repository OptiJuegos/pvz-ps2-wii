#include "ModuleMusic.h"

#include <stdlib.h>
#include <new>

ModuleMusic* ModuleMusic::Create(unsigned char* theData, size_t theSize, const ModuleMusicSetup& theSetup)
{
	ModuleMusic* aMusic = new (std::nothrow) ModuleMusic();
	if (aMusic == nullptr || !aMusic->mBank.Open(theData, theSize))
	{
		delete aMusic;
		free(theData);
		return nullptr;
	}
	aMusic->mData = theData;
	aMusic->mSetup = theSetup;
	return aMusic;
}

ModuleMusic::~ModuleMusic()
{
	free(mData);
}

void ModuleMusic::Start(int theSampleRate)
{
	uint8_t aLayers[ModuleBankLayout::kMaxChannels];
	for (int i = 0; i < ModuleBankLayout::kMaxChannels; i++)
	{
		const auto aHas = [i](const ModuleMusicSetup::Channels& theChannels) { return i >= theChannels.mFirst && i <= theChannels.mLast; };
		aLayers[i] = aHas(mSetup.mDrums) ? LAYER_DRUMS : aHas(mSetup.mHihats) ? LAYER_HIHATS : LAYER_MAIN;
	}
	mMain.Start(&mBank, theSampleRate, mSetup.mOrder, aLayers);
	if (HasDrumsSection())
		mDrums.Start(&mBank, theSampleRate, mSetup.mDrumsOrder, aLayers);
	mQueuedDrumsOrder = -1;
	SetLayerVolume(LAYER_DRUMS, 0.0f);
	SetLayerVolume(LAYER_HIHATS, 0.0f);
}

void ModuleMusic::SetLayerVolume(Layer theLayer, float theVolume)
{
	const int aVolume = (int)(theVolume * ModulePlayer::kFullVolume + 0.5f);
	if (theLayer == LAYER_DRUMS && HasDrumsSection())
		mDrums.SetLayerVolume(LAYER_MAIN, aVolume);
	else
		mMain.SetLayerVolume(theLayer, aVolume);
}

void ModuleMusic::Render(int* theAccumulator, int theFrames)
{
	if (HasDrumsSection())
	{
		const int anOrder = mQueuedDrumsOrder;
		const int aFrames = mMain.Render(theAccumulator, theFrames, anOrder >= 0);
		mDrums.Render(theAccumulator, aFrames);
		if (aFrames == theFrames)
			return;
		// The main section is about to begin an order.
		mQueuedDrumsOrder = -1;
		mDrums.RestartWith(mMain, anOrder);
		theAccumulator += aFrames * 2;
		theFrames -= aFrames;
		mDrums.Render(theAccumulator, theFrames);
	}
	mMain.Render(theAccumulator, theFrames);
}
