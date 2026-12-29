#ifndef __CONSOLEMUSIC_H__
#define __CONSOLEMUSIC_H__

#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)

// Music for the consoles, which have neither BASS nor SDL_mixer: one tune at a time,
// held in RAM and streamed by the platform's own mixer. For each tune it looks in
// sounds/ for, in this order:
//
//   Grasswalk.pvzb   a tracker bank made by tools/musicbank from mainmusic.mo3.
//                    Small, and with the drum and hi-hat layers of the original.
//   Grasswalk.ogg    a recording, without layers.
//
// The streaming entry points and the mixer park are the only parts that differ, and
// each platform supplies them under the shared names bound here.

#include "Music.h"
#include "sound/module/ModuleMusic.h"
#ifdef PS2_PLATFORM
#include "platform/ps2/sound/Ps2SoundManager.h"
#else
#include "platform/wii/sound/WiiSoundManager.h"
#include "platform/wii/WiiEarlyInit.h"	// wiiLog; see StreamMusicLog below
#endif
#include <stdio.h>

#ifdef PS2_PLATFORM
	#define StreamMusicPlay			Sexy::Ps2MusicPlay
	#define StreamMusicPlayModule	Sexy::Ps2MusicPlayModule
	#define StreamMusicGetModule	Sexy::Ps2MusicGetModule
	#define StreamMusicStop			Sexy::Ps2MusicStop
	#define StreamMusicSetPaused	Sexy::Ps2MusicSetPaused
	#define StreamMusicIsPlaying	Sexy::Ps2MusicIsPlaying
	#define StreamMusicSetVolume	Sexy::Ps2MusicSetVolume
	// On PS2 the software mixer shares the SIF link with file IO, so every read
	// below has to park it or the IOP wedges on real hardware.
	typedef Sexy::Ps2MixerIoPauseScope StreamMusicIoPauseScope;
	#define STREAM_MUSIC_TAG "PS2"
#else
	#define StreamMusicPlay			Sexy::WiiMusicPlay
	#define StreamMusicPlayModule	Sexy::WiiMusicPlayModule
	#define StreamMusicGetModule	Sexy::WiiMusicGetModule
	#define StreamMusicStop			Sexy::WiiMusicStop
	#define StreamMusicSetPaused	Sexy::WiiMusicSetPaused
	#define StreamMusicIsPlaying	Sexy::WiiMusicIsPlaying
	#define StreamMusicSetVolume	Sexy::WiiMusicSetVolume
	// Nothing to park on Wii: ASND is driven by the DSP over its own DMA and
	// shares no bus with libfat, so file reads and playback do not collide.
	struct StreamMusicIoPauseScope {};
	#define STREAM_MUSIC_TAG "WII"
	// printf only reaches stdout, which nothing reads once GX owns the
	// framebuffer -- so on Wii every diagnostic below was being written into a
	// void. wiiLog also reaches SYS_Report and the engine's userdata/log.txt.
	// PS2 keeps printf:
	// its logging goes elsewhere and its mixer/fio interaction is delicate
	// enough that this is not the change to bundle it with.
	#define StreamMusicLog			wiiLog
#endif

#ifndef StreamMusicLog
#define StreamMusicLog			printf
#endif

// Whether any soundtrack was found. Looks for it the first time.
bool StreamMusicAvailable();
// Loads a tune and starts it, replacing the current one.
bool StreamMusicPlayTune(MusicTune theTune);

#endif
#endif
