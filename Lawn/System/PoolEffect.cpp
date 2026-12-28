#include "PoolEffect.h"
#include "../../LawnApp.h"
#include "../../Resources.h"
#include "../../GameConstants.h"
#include "../../Sexy.TodLib/TodDebug.h"
#include "graphics/GLImage.h"
#include "graphics/Graphics.h"
#include "graphics/GLInterface.h"
//#include "graphics/D3DInterface.h"

//effect documentation by @windowslover1234

//0x469A60
void PoolEffect::PoolEffectInitialize()
{
	//load pool caustics into memory
    TodHesitationBracket aHesitation("PoolEffectInitialize");

    mApp = gLawnApp;

    mCausticImage = new MemoryImage(gSexyAppBase);
    mCausticImage->mWidth = CAUSTIC_IMAGE_WIDTH;
    mCausticImage->mHeight = CAUSTIC_IMAGE_HEIGHT;
#ifdef PS2_PLATFORM
    // The texture changes every frame, so hand it over already palettized: index
    // is alpha, colour is always white. Converting it from 32 bits took 7 ms.
    mCausticImage->mColorIndices = new unsigned char[CAUSTIC_IMAGE_WIDTH * CAUSTIC_IMAGE_HEIGHT];
    memset(mCausticImage->mColorIndices, 0, CAUSTIC_IMAGE_WIDTH * CAUSTIC_IMAGE_HEIGHT);
    mCausticImage->mColorTable = new uint32_t[256];
    for (int i = 0; i < 256; i++)
        mCausticImage->mColorTable[i] = ((uint32_t)i << 24) | 0x00FFFFFF;
#else
    mCausticImage->mBits = new uint32_t[CAUSTIC_IMAGE_WIDTH * CAUSTIC_IMAGE_HEIGHT + 1];
    memset(mCausticImage->mBits, 0xFF, CAUSTIC_IMAGE_WIDTH * CAUSTIC_IMAGE_HEIGHT * 4); //4
    mCausticImage->mBits[CAUSTIC_IMAGE_WIDTH * CAUSTIC_IMAGE_HEIGHT] = MEMORYCHECK_ID;
#endif
    mCausticImage->mHasTrans = true;
    mCausticImage->mHasAlpha = true;

    mCausticGrayscaleImage = new unsigned char[256 * 256];
    MemoryImage* aCausticGrayscaleImage = (MemoryImage*)IMAGE_POOL_CAUSTIC_EFFECT;
    // Lazy resource image: mBits stays NULL until GetBits() decodes it, and
    // reading through the raw pointer is a fetch from address 0 — garbage on
    // emulators, a TLB exception and silent freeze on real PS2 hardware.
    uint32_t* aCausticBits = aCausticGrayscaleImage->GetBits();
    if (aCausticBits == NULL)
    {
        memset(mCausticGrayscaleImage, 0, 256 * 256); // flat water, no caustics
        return;
    }
    int index = 0;
    for (int x = 0; x < 256; x++)
    {
        for (int y = 0; y < 256; y++)
        {
            mCausticGrayscaleImage[index] = (unsigned char)aCausticBits[index];
            index++;
        }
    }
}

void PoolEffect::PoolEffectDispose()
{
	//unload pool caustics from memory
    delete mCausticImage;
    delete[] mCausticGrayscaleImage;
}

// Scrolled bilinear lookup into the 256x256 caustic map. The map advances a whole
// number of texels per pixel, so the blend weights are the same for every pixel
// of a frame and only the four texels change.
struct CausticLayer
{
    const unsigned char* mMap;
    unsigned int mU, mV;
    unsigned int mWeight00, mWeight10, mWeight01, mWeight11;

    CausticLayer(const unsigned char* theMap, unsigned int theU, unsigned int theV) : mMap(theMap), mU(theU >> 16), mV(theV >> 16)
    {
        unsigned int aFactorU1 = (theU & 0xFFFE) + 1;
        unsigned int aFactorV1 = (theV & 0xFFFE) + 1;
        unsigned int aFactorU0 = 65536 - aFactorU1;
        unsigned int aFactorV0 = 65536 - aFactorV1;
        mWeight00 = (aFactorU0 * aFactorV0) >> 16;
        mWeight10 = (aFactorU1 * aFactorV0) >> 16;
        mWeight01 = (aFactorU0 * aFactorV1) >> 16;
        mWeight11 = (aFactorU1 * aFactorV1) >> 16;
    }

    inline unsigned int Sample(int x, int y) const
    {
        unsigned int aCol0 = (mU + x) & 255, aCol1 = (mU + x + 1) & 255;
        const unsigned char* aRow0 = &mMap[((mV + y) & 255) << 8];
        const unsigned char* aRow1 = &mMap[((mV + y + 1) & 255) << 8];
        return ((mWeight01 * aRow1[aCol0]) >> 16) + ((mWeight11 * aRow1[aCol1]) >> 16) +
            ((mWeight00 * aRow0[aCol0]) >> 16) + ((mWeight10 * aRow0[aCol1]) >> 16);
    }
};

//0x469CA0
void PoolEffect::UpdateWaterEffect()
{
    int timePool0 = mPoolCounter << 16;
    int timePool1 = ((mPoolCounter & 65535) + 1) << 16;
    CausticLayer aLayer1(mCausticGrayscaleImage, 0U - timePool1 / 6, (256U << 17) + timePool0 / 8); //scroll speed
    CausticLayer aLayer0(mCausticGrayscaleImage, timePool0 / 10, 0U); //scroll speed

    for (int y = 0; y < CAUSTIC_IMAGE_HEIGHT; y += CAUSTIC_STEP)
    {
        for (int x = 0; x < CAUSTIC_IMAGE_WIDTH; x += CAUSTIC_STEP)
        {
            unsigned char a = (unsigned char)(((unsigned char)aLayer0.Sample(x * 2, y * 2) + (unsigned char)aLayer1.Sample(x * 2, y * -2)) / 2);

            unsigned char alpha;
            if (a >= 160U)
            {
                alpha = 255 - 2 * (a - 160U);
            }
            else if (a >= 128U)
            {
                alpha = 5 * (a - 128U);
            }
            else
            {
                alpha = 0;
            }

            //alpha of caustic effect
#ifdef PS2_PLATFORM
            mCausticImage->mColorIndices[y * CAUSTIC_IMAGE_WIDTH + x] = alpha / 3;
#else
            mCausticImage->mBits[y * CAUSTIC_IMAGE_WIDTH + x] = 0x00FFFFFF + (((int)alpha / 3) << 24);
#endif
        }
    }

    ++mCausticImage->mBitsChangedCount;
}

//0x469DE0
void PoolEffect::PoolEffectDraw(Sexy::Graphics* g, bool theIsNight)
{
    if (!mApp->Is3DAccelerated())
    {
		//skip if using software rendering, never true in this port
        if (theIsNight)
        {
            g->DrawImage(IMAGE_POOL_NIGHT, 34, 278);
        }
        else
        {
            g->DrawImage(IMAGE_POOL, 34, 278);
        }
        return;
    }
    //pool background
    float aGridSquareX = IMAGE_POOL->GetWidth() / 15.0f;
    float aGridSquareY = IMAGE_POOL->GetHeight() / 5.0f;
    float aOffsetArray[3][16][6][2] = {{{{ 0 }}}};

    //every wave below repeats after 4*PI; large arguments make sinf several times slower
    float aPoolPhase = mPoolCounter * PI; //speed, * 2 is default
    float aWaveTime1 = fmodf(aPoolPhase / 800.0f, 4.0f * (float)PI);
    float aWaveTime2 = fmodf(aPoolPhase / 150.0f, 4.0f * (float)PI);
    float aWaveTime3 = fmodf(aPoolPhase / 900.0f, 4.0f * (float)PI);
    float aWaveTime4 = aWaveTime1;
    float aWaveTime5 = fmodf(aPoolPhase / 110.0f, 4.0f * (float)PI);

    //horizontal offsets only depend on the row and vertical ones only on the column
    float aRowWave[3][6], aColumnWave[3][16];
    for (int y = 1; y < 5; y++)
    {
        float yPhase = y * (6.0f * (float)PI / 5.0f); //more speed options, 5.0f
        aRowWave[0][y] = sinf(yPhase + aWaveTime2) * 0.002f + sinf(yPhase + aWaveTime1) * 0.005f;
        aRowWave[1][y] = sinf(yPhase * 0.2f + aWaveTime2) * 0.015f + sinf(yPhase * 0.2f + aWaveTime1) * 0.012f;
        aRowWave[2][y] = sinf(yPhase + aWaveTime1 * 1.5f) * 0.004f + sinf(yPhase + aWaveTime2 * 1.5f) * 0.005f;
    }
    for (int x = 1; x < 15; x++)
    {
        float xPhase = x * (6.0f * (float)PI / 15.0f); //15.0f
        aColumnWave[0][x] = sinf(xPhase + aWaveTime5) * 0.01f + sinf(xPhase + aWaveTime3) * 0.015f + sinf(xPhase + aWaveTime4) * 0.005f;
        aColumnWave[1][x] = sinf(xPhase * 0.2f + aWaveTime5) * 0.005f + sinf(xPhase * 0.2f + aWaveTime3) * 0.015f + sinf(xPhase * 0.2f + aWaveTime4) * 0.02f;
        aColumnWave[2][x] = sinf(xPhase * 4.0f + aWaveTime5 * 2.5f) * 0.005f + sinf(xPhase * 2.0f + aWaveTime3 * 2.5f) * 0.04f + sinf(xPhase * 3.0f + aWaveTime4 * 2.5f) * 0.02f;
    }

    for (int x = 0; x <= 15; x++)
    {
        for (int y = 0; y <= 5; y++) //handles the caustic effect
        {
			//scales the effect, multiplying by 10 seems to mostly fix it, original at right
            aOffsetArray[2][x][y][0] = x / 150.0f; //15
            aOffsetArray[2][x][y][1] = y / 50.0f; //5
            if (x != 0 && x != 15 && y != 0 && y != 5) //the border does not move
            {
                for (int aLayer = 0; aLayer < 3; aLayer++)
                {
                    aOffsetArray[aLayer][x][y][0] += aRowWave[aLayer][y];
                    aOffsetArray[aLayer][x][y][1] += aColumnWave[aLayer][x];
                }
            }
        }
    }

    int aIndexOffsetX[6] = { 0, 0, 1, 0, 1, 1 };
    int aIndexOffsetY[6] = { 0, 1, 1, 0, 1, 0 };
    TriVertex aVertArray[3][150][3];

    for (int x = 0; x < 15; x++)
    {
        for (int y = 0; y < 5; y++)
        {
            for (int aLayer = 0; aLayer < 3; aLayer++)
            {
                TriVertex* pVert = &aVertArray[aLayer][x * 10 + y * 2][0];
                for (int aVertIndex = 0; aVertIndex < 6; aVertIndex++, pVert++)
                {
                    int aIndexX = x + aIndexOffsetX[aVertIndex];
                    int aIndexY = y + aIndexOffsetY[aVertIndex];
                    if (aLayer == 2) //caustic effect
                    {
                        pVert->x = (704.0f / 15.0f) * aIndexX + 45.0f; //x-offset
                        pVert->y = 30.0f * aIndexY + 288.0f; //y-offset
                        pVert->u = aOffsetArray[2][aIndexX][aIndexY][0] + aIndexX / 15.0f;
                        pVert->v = aOffsetArray[2][aIndexX][aIndexY][1] + aIndexY / 5.0f;
                        //use correct colors depending on the scene
                        if (!g->mClipRect.Contains(pVert->x, pVert->y))
                        {
                            pVert->color = 0x00FFFFFFUL;
                        }
                        else if (aIndexX == 0 || aIndexX == 15 || aIndexY == 0)
                        {
                            pVert->color = 0x20FFFFFFUL;
                        }
                        else if (theIsNight)
                        {
                            pVert->color = 0x30FFFFFFUL;
                        }
                        else
                        {
                            pVert->color = aIndexX <= 7 ? 0xC0FFFFFFUL : 0x80FFFFFFUL;
                        }
                    }
                    else
                    {
						//update water outlines
                        pVert->color = 0xFFFFFFFFUL;
                        pVert->x = aIndexX * aGridSquareX + 35.0f;
                        pVert->y = aIndexY * aGridSquareY + 279.0f;
                        pVert->u = aOffsetArray[aLayer][aIndexX][aIndexY][0] + aIndexX / 15.0f;
                        pVert->v = aOffsetArray[aLayer][aIndexX][aIndexY][1] + aIndexY / 5.0f;
                        if (!g->mClipRect.Contains(pVert->x, pVert->y))
                        {
                            pVert->color = 0x00FFFFFFUL;
                        }
                    }
                }
            }
        }
    }
    //draw correct shading type depending on area.
    if (theIsNight)
    {
        g->DrawTrianglesTex(IMAGE_POOL_BASE_NIGHT, aVertArray[0], 150);
        g->DrawTrianglesTex(IMAGE_POOL_SHADING_NIGHT, aVertArray[1], 150);
    }
    else
    {
        g->DrawTrianglesTex(IMAGE_POOL_BASE, aVertArray[0], 150);
        g->DrawTrianglesTex(IMAGE_POOL_SHADING, aVertArray[1], 150);
    }
    //update positions
    UpdateWaterEffect();
    //send something to OpenGL
    GLInterface* anInterface = ((GLImage*)g->mDestImage)->mGLInterface;
    //anInterface->CheckDXError(anInterface->mD3DDevice->SetTextureStageState(0, D3DTEXTURESTAGESTATETYPE::D3DTSS_ADDRESSU, D3DTEXTUREADDRESS::D3DTADDRESS_WRAP), "DrawPool");
    //anInterface->CheckDXError(anInterface->mD3DDevice->SetTextureStageState(0, D3DTEXTURESTAGESTATETYPE::D3DTSS_ADDRESSV, D3DTEXTUREADDRESS::D3DTADDRESS_WRAP), "DrawPool");
    
    //Send caustic effect tris to OpenGL (tex, verts, tris)
    g->DrawTrianglesTex(mCausticImage, aVertArray[2], 150);
    //anInterface->CheckDXError(anInterface->mD3DDevice->SetTextureStageState(0, D3DTEXTURESTAGESTATETYPE::D3DTSS_ADDRESSU, D3DTEXTUREADDRESS::D3DTADDRESS_CLAMP), "DrawPool");
    //anInterface->CheckDXError(anInterface->mD3DDevice->SetTextureStageState(0, D3DTEXTURESTAGESTATETYPE::D3DTSS_ADDRESSV, D3DTEXTUREADDRESS::D3DTADDRESS_CLAMP), "DrawPool");
}

void PoolEffect::PoolEffectUpdate()
{
    ++mPoolCounter; //wonder if this stops after 4.5 years.
}
