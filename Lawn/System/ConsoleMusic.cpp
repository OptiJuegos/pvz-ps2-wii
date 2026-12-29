#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)

#include "ConsoleMusic.h"
#include "paklib/PakInterface.h"

#include <stdlib.h>
#include <string>

// Candidate file names (without "sounds/" or ".ogg") accepted for each tune. The
// first one is also the name of its bank.
static const char* const* TuneOggNames(MusicTune theTune)
{
	static const char* const kTitle[]    = { "CrazyDave", "Crazy Dave (Intro Theme)", "Crazy Dave", "crazydave", "MainTheme", "maintheme", 0 };
	static const char* const kDay[]      = { "Grasswalk", "GrassWalk", "grasswalk", 0 };
	static const char* const kNight[]    = { "Moongrains", "MoonGrains", "moongrains", 0 };
	static const char* const kPool[]     = { "WateryGraves", "Watery Graves", "waterygraves", 0 };
	static const char* const kFog[]      = { "RigorMormist", "Rigor Mormist", "rigormormist", 0 };
	static const char* const kRoof[]     = { "GrazeTheRoof", "Graze the Roof", "grazetheroof", 0 };
	static const char* const kChooser[]  = { "ChooseYourSeeds", "Choose Your Seeds", "chooseyourseeds", 0 };
	static const char* const kZen[]      = { "ZenGarden", "Zen Garden", "zengarden", 0 };
	static const char* const kPuzzle[]   = { "Cerebrawl", "cerebrawl", 0 };
	static const char* const kMinigame[] = { "Loonboon", "loonboon", 0 };
	static const char* const kConveyer[] = { "UltimateBattle", "Ultimate Battle", "ultimatebattle", 0 };
	static const char* const kBoss[]     = { "BrainiacManiac", "Brainiac Maniac", "brainiacmaniac", 0 };
	static const char* const kCredits[]  = { "ZombiesOnYourLawn", "Zombies On Your Lawn", "zombiesonyourlawn", 0 };

	switch (theTune)
	{
	case MusicTune::MUSIC_TUNE_TITLE_CRAZY_DAVE_MAIN_THEME:	return kTitle;
	case MusicTune::MUSIC_TUNE_DAY_GRASSWALK:				return kDay;
	case MusicTune::MUSIC_TUNE_NIGHT_MOONGRAINS:			return kNight;
	case MusicTune::MUSIC_TUNE_POOL_WATERYGRAVES:			return kPool;
	case MusicTune::MUSIC_TUNE_FOG_RIGORMORMIST:			return kFog;
	case MusicTune::MUSIC_TUNE_ROOF_GRAZETHEROOF:			return kRoof;
	case MusicTune::MUSIC_TUNE_CHOOSE_YOUR_SEEDS:			return kChooser;
	case MusicTune::MUSIC_TUNE_ZEN_GARDEN:					return kZen;
	case MusicTune::MUSIC_TUNE_PUZZLE_CEREBRAWL:			return kPuzzle;
	case MusicTune::MUSIC_TUNE_MINIGAME_LOONBOON:			return kMinigame;
	case MusicTune::MUSIC_TUNE_CONVEYER:					return kConveyer;
	case MusicTune::MUSIC_TUNE_FINAL_BOSS_BRAINIAC_MANIAC:	return kBoss;
	case MusicTune::MUSIC_TUNE_CREDITS_ZOMBIES_ON_YOUR_LAWN:return kCredits;
	default: return 0;
	}
}

static bool FindTuneOgg(MusicTune theTune, std::string& thePathOut)
{
	const char* const* aNames = TuneOggNames(theTune);
	if (aNames == 0)
		return false;

	for (int i = 0; aNames[i] != 0; i++)
	{
		thePathOut = std::string("sounds/") + aNames[i] + ".ogg";
		if (gPakInterface->FExists(thePathOut.c_str()))
			return true;
	}
	return false;
}

static bool FindTuneBank(MusicTune theTune, std::string& thePathOut)
{
	const char* const* aNames = TuneOggNames(theTune);
	if (aNames == 0)
		return false;
	thePathOut = std::string("sounds/") + aNames[0] + ".pvzb";
	return gPakInterface->FExists(thePathOut.c_str());
}

static PFILE* OpenTuneOgg(MusicTune theTune, std::string& thePathOut)
{
	return FindTuneOgg(theTune, thePathOut) ? p_fopen(thePathOut.c_str(), "rb") : 0;
}

static PFILE* OpenTuneBank(MusicTune theTune, std::string& thePathOut)
{
	return FindTuneBank(theTune, thePathOut) ? p_fopen(thePathOut.c_str(), "rb") : 0;
}

// The file in a malloc'd buffer, or null. Closes it either way.
static unsigned char* ReadWholeFile(PFILE* theFile, const std::string& thePath, int& theSize)
{
	p_fseek(theFile, 0, SEEK_END);
	theSize = p_ftell(theFile);
	p_fseek(theFile, 0, SEEK_SET);
	unsigned char* aData = theSize > 0 ? (unsigned char*)malloc(theSize) : 0;
	const int aRead = aData != 0 ? (int)p_fread(aData, 1, theSize, theFile) : 0;
	p_fclose(theFile);
	if (aData == 0 || aRead != theSize)
	{
		StreamMusicLog("[" STREAM_MUSIC_TAG "][MUS] cannot load '%s': size=%d read=%d%s\n",
			thePath.c_str(), theSize, aRead, aData == 0 ? ", no memory" : "");
		free(aData);
		return 0;
	}
	return aData;
}

// The orders and channels are those of Music::PlayMusic and SetupMusicFileForTune.
static ModuleMusicSetup TuneSetup(MusicTune theTune)
{
	const ModuleMusicSetup::Channels kNone = { 1, 0 };
	switch (theTune)
	{
	case MusicTune::MUSIC_TUNE_DAY_GRASSWALK:				return { 0x00, { 24, 26 }, { 27, 27 }, -1 };
	case MusicTune::MUSIC_TUNE_NIGHT_MOONGRAINS:			return { 0x30, kNone, kNone, 0x5C };
	case MusicTune::MUSIC_TUNE_POOL_WATERYGRAVES:			return { 0x5E, { 25, 28 }, { 18, 24 }, -1 };
	case MusicTune::MUSIC_TUNE_FOG_RIGORMORMIST:			return { 0x7D, { 16, 22 }, { 23, 23 }, -1 };
	case MusicTune::MUSIC_TUNE_ROOF_GRAZETHEROOF:			return { 0xB8, { 18, 20 }, { 21, 21 }, -1 };
	case MusicTune::MUSIC_TUNE_CHOOSE_YOUR_SEEDS:			return { 0x7A, kNone, kNone, -1 };
	case MusicTune::MUSIC_TUNE_TITLE_CRAZY_DAVE_MAIN_THEME:	return { 0x98, kNone, kNone, -1 };
	case MusicTune::MUSIC_TUNE_ZEN_GARDEN:					return { 0xDD, kNone, kNone, -1 };
	case MusicTune::MUSIC_TUNE_PUZZLE_CEREBRAWL:			return { 0xB1, kNone, kNone, -1 };
	case MusicTune::MUSIC_TUNE_MINIGAME_LOONBOON:			return { 0xA6, kNone, kNone, -1 };
	case MusicTune::MUSIC_TUNE_CONVEYER:					return { 0xD4, kNone, kNone, -1 };
	case MusicTune::MUSIC_TUNE_FINAL_BOSS_BRAINIAC_MANIAC:	return { 0x9E, kNone, kNone, -1 };
	default:												return { 0, kNone, kNone, -1 };
	}
}

static bool PlayTuneBank(MusicTune theTune)
{
	std::string aPath;
	PFILE* aFile = OpenTuneBank(theTune, aPath);
	if (aFile == 0)
		return false;

	// Free the current tune before loading the next: both together may not fit.
	StreamMusicStop();
	int aSize = 0;
	unsigned char* aData = ReadWholeFile(aFile, aPath, aSize);
	if (aData == 0)
		return false;
	ModuleMusic* aModule = ModuleMusic::Create(aData, aSize, TuneSetup(theTune)); // takes ownership of aData
	StreamMusicSetVolume(1.0);
	const bool aStarted = aModule != 0 && StreamMusicPlayModule(aModule); // and this of aModule
	StreamMusicLog("[" STREAM_MUSIC_TAG "][MUS] start '%s' (%d bytes): %s\n",
		aPath.c_str(), aSize, aModule == 0 ? "not a valid bank" : aStarted ? "ok" : "FAILED");
	return aStarted;
}

// Reads the whole compressed OGG into RAM and hands it to the streamer.
static bool PlayTuneOgg(MusicTune theTune)
{
	std::string aPath;
	PFILE* aFile = OpenTuneOgg(theTune, aPath);
	if (aFile == 0 && theTune != MusicTune::MUSIC_TUNE_DAY_GRASSWALK)
	{
		// Missing track: fall back to the day theme rather than going silent.
		StreamMusicLog("[" STREAM_MUSIC_TAG "] music: no OGG for tune %d, trying Grasswalk\n", (int)theTune);
		aFile = OpenTuneOgg(MusicTune::MUSIC_TUNE_DAY_GRASSWALK, aPath);
	}
	if (aFile == 0)
	{
		StreamMusicLog("[" STREAM_MUSIC_TAG "] music: no OGG for tune %d\n", (int)theTune);
		StreamMusicStop();
		return false;
	}

	int aSize = 0;
	unsigned char* aData = ReadWholeFile(aFile, aPath, aSize);
	if (aData == 0)
		return false;

	bool aNoLoop = theTune == MusicTune::MUSIC_TUNE_CREDITS_ZOMBIES_ON_YOUR_LAWN;
	// A previous tune may have left the per-song stream volume near zero after
	// fading out.  New tunes must start at full song volume; the options slider
	// is applied independently as the stream's master volume.
	StreamMusicSetVolume(1.0);
	bool aStarted = StreamMusicPlay(aData, aSize, !aNoLoop);  // takes ownership of aData
	StreamMusicLog("[" STREAM_MUSIC_TAG "][MUS] start '%s': %s\n",
		aPath.c_str(), aStarted ? "ok" : "FAILED");
	return aStarted;
}

bool StreamMusicPlayTune(MusicTune theTune)
{
	// These reads run at the title, at the menu, and on every in-game tune change.
	// On PS2 that is with the mixer live and over USB 1.1, so the whole load is
	// parked: unserialized audsrv RPCs colliding with that long stretch of fio RPCs
	// wedges the IOP. No-op on Wii.
	// (Also keeps StreamMusicStop safe: parked mixer => direct teardown.)
	StreamMusicIoPauseScope aMixerPause;
	return PlayTuneBank(theTune) || PlayTuneOgg(theTune);
}

// Any of the title theme or Grasswalk means there is a soundtrack.
bool StreamMusicAvailable()
{
	static bool sProbed = false;
	static bool sAvailable = false;
	if (sProbed)
		return sAvailable;
	sProbed = true;

	// The probe fopens run on the main thread at title time. On PS2 the
	// mixer is live and its audsrv RPCs must not collide with this fio;
	// the scope is a no-op on Wii (see StreamMusicIoPauseScope).
	StreamMusicIoPauseScope aMixerPause;
	std::string aPath;
	for (MusicTune aTune : { MusicTune::MUSIC_TUNE_TITLE_CRAZY_DAVE_MAIN_THEME, MusicTune::MUSIC_TUNE_DAY_GRASSWALK })
	{
		if (!FindTuneBank(aTune, aPath) && !FindTuneOgg(aTune, aPath))
			continue;
		sAvailable = true;
		StreamMusicLog("[" STREAM_MUSIC_TAG "] music: soundtrack detected ('%s')\n", aPath.c_str());
		return true;
	}
	StreamMusicLog("[" STREAM_MUSIC_TAG "] music: no soundtrack found\n");
	return false;
}

#endif
