#ifdef PS2_PLATFORM

#include "Ps2TextureConversion.h"

#include <algorithm>
#include <stdlib.h>
#include <string.h>

int Ps2ClutCsm1Pos(int i)
{
	return (i & ~0x18) | ((i & 0x08) << 1) | ((i & 0x10) >> 1);
}

int Ps2ClutCsm1PosT4(int i)
{
	// CSM1 addresses CLUT entries in 8x2 tiles. The T8 mapping above swaps the
	// index bit selecting x>=8 with the one selecting an odd y, which is what
	// tiles a linear 256-entry palette across the 16x16 CT32 CLUT region.
	// A T4 palette is uploaded as a single 8x2 CT32 region, so the tile and the
	// buffer coincide and the mapping degenerates to the identity. Reusing the
	// T8 mapping here would emit position 16 for index 8 and run off the end of
	// the 16-entry buffer.
	return i;
}

void Ps2PackT4Indices(const uint8_t* indices, unsigned int npx, uint8_t* packed)
{
	if (!indices || !packed)
		return;

	// PSMT4 stores two indices per byte with the even (left) pixel in the low
	// nibble. An odd final pixel leaves the high nibble as padding.
	const unsigned int pairs = npx >> 1;
	for (unsigned int p = 0; p < pairs; p++)
		packed[p] = (uint8_t)((indices[p * 2] & 0x0F) | ((indices[p * 2 + 1] & 0x0F) << 4));

	if (npx & 1u)
		packed[pairs] = (uint8_t)(indices[npx - 1] & 0x0F);
}

static uint16_t Ps2Key4444(const uint8_t* src)
{
	return (uint16_t)(((uint16_t)(src[3] >> 4) << 12) |
					 ((uint16_t)(src[0] >> 4) <<  8) |
					 ((uint16_t)(src[1] >> 4) <<  4) |
					  (uint16_t)(src[2] >> 4));
}

static int Ps2KeyDist(uint16_t a, uint16_t b)
{
	int dr = (int)(a & 15)        - (int)(b & 15);
	int dg = (int)((a >> 4) & 15) - (int)((b >> 4) & 15);
	int db = (int)((a >> 8) & 15) - (int)((b >> 8) & 15);
	int da = (int)(a >> 12)       - (int)(b >> 12);
	return dr*dr + dg*dg + db*db + da*da*4;
}

int Ps2PalettizeT8Source(const void* pixels, unsigned int npx, Ps2SourcePixelFormat format,
	uint8_t* idx, unsigned int* paletteCT32)
{
	if (!pixels || !idx || !paletteCT32)
		return 0;

	// Uses per color of 4 bits a channel, then replaced by its palette index (with
	// kMapped set). Static: allocating it failed when the heap neared its ceiling,
	// and uploads are serialized on the render thread.
	static uint32_t hist[65536];
	const uint32_t kMapped = 0x80000000u;
	// The colors that occur, in order, unless there are too many. Most textures are
	// small, and walking the whole table for each took longer than their pixels.
	static uint16_t used[4096];
	int nUsed = 0;

	const uint8_t* src = (const uint8_t*)pixels;
	const int bpp = Ps2SourcePixelBytes(format);
	uint8_t bgra[4];
	for (uint32_t p = 0; p < npx; p++)
	{
		Ps2DecodeSourcePixel(src + p * bpp, format, bgra);
		const uint16_t key = Ps2Key4444(bgra);
		if (hist[key]++ == 0 && nUsed <= 4096)
		{
			if (nUsed < 4096)
				used[nUsed] = key;
			nUsed++;
		}
	}
	const bool sparse = nUsed <= 4096;
	if (sparse)
		std::sort(used, used + nUsed);
	const int nKeys = sparse ? nUsed : 65536;

	uint16_t palKey[256];
	int nPal = 0;
	for (int i = 0; i < nKeys; i++)
	{
		const int v = sparse ? used[i] : i;
		if (!hist[v])
			continue;
		if (nPal < 256)
		{
			palKey[nPal++] = (uint16_t)v;
		}
		else
		{
			nPal = 257;
			break;
		}
	}

	if (nPal > 256)
	{
		// Keep the 256 most used values, in one pass over the histogram. Scanning
		// it once per palette entry took 0.2 s for every atlas.
		nPal = 0;
		auto moreUsed = [](uint16_t a, uint16_t b)
		{
			return hist[a] != hist[b] ? hist[a] > hist[b] : a < b;
		};
		for (int i = 0; i < nKeys; i++)
		{
			const int v = sparse ? used[i] : i;
			if (!hist[v])
				continue;
			if (nPal == 256)
			{
				if (!moreUsed((uint16_t)v, palKey[0]))
					continue;
				std::pop_heap(palKey, palKey + nPal--, moreUsed);
			}
			palKey[nPal++] = (uint16_t)v;
			std::push_heap(palKey, palKey + nPal, moreUsed);
		}
		std::sort_heap(palKey, palKey + nPal, moreUsed);
	}

	for (int k = 0; k < nPal; k++)
		hist[palKey[k]] = kMapped | k;
	for (int i = 0; i < nKeys; i++)
	{
		const int v = sparse ? used[i] : i;
		if (!hist[v] || (hist[v] & kMapped))
			continue;
		int best = 0;
		int bestD = 0x7FFFFFFF;
		for (int k = 0; k < nPal; k++)
		{
			int d = Ps2KeyDist((uint16_t)v, palKey[k]);
			if (d < bestD)
			{
				bestD = d;
				best = k;
			}
		}
		hist[v] = kMapped | best;
	}

	// The palette takes the full color of the first pixel of each of its entries.
	bool hasColor[256] = {};
	for (uint32_t p = 0; p < npx; p++)
	{
		Ps2DecodeSourcePixel(src + p * bpp, format, bgra);
		const uint16_t key = Ps2Key4444(bgra);
		const uint8_t k = (uint8_t)hist[key];
		idx[p] = k;
		if (!hasColor[k] && palKey[k] == key)
		{
			hasColor[k] = true;
			paletteCT32[k] = Ps2RgbaToPsmct32(bgra);
		}
	}

	// Leave the table clean for the next one.
	if (sparse)
	{
		for (int i = 0; i < nUsed; i++)
			hist[used[i]] = 0;
	}
	else
		memset(hist, 0, sizeof(hist));
	return nPal;
}

#endif
