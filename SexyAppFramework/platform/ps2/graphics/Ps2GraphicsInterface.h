#ifndef __PS2GRAPHICSINTERFACE_H__
#define __PS2GRAPHICSINTERFACE_H__

#include "Common.h"
#include "graphics/MemoryImage.h"
#include "misc/CritSect.h"
#include "graphics/NativeDisplay.h"
#include "misc/Rect.h"
#include "misc/Ratio.h"
#include "misc/SexyMatrix.h"

#include "graphics/Ps2GsTexture.h"

namespace Sexy
{

class SexyAppBase;
class GLImage;
class SexyMatrix3;
class TriVertex;

typedef std::set<GLImage*> Ps2ImageSet;

enum D3DImageFlags 
{
	D3DImageFlag_MinimizeNumSubdivisions	=			0x0001,		// subdivide image into fewest possible textures (may use more memory)
	D3DImageFlag_Use64By64Subdivisions		=			0x0002,		// good to use with image strips so the entire texture isn't pulled in when drawing just a piece
	D3DImageFlag_UseA4R4G4B4				=			0x0004,		// images with not too many color gradients work well in this format
	D3DImageFlag_FullResolution				=			0x0010,		// not stored at half size like the rest; for text
	D3DImageFlag_UseA8R8G8B8				=			0x0008		// non-alpha images will be stored as R5G6B5 by default so use this option if you want a 32-bit non-alpha image
};

///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////
struct TextureDataPiece
{
	Ps2GsTexture mTexture;
	int mWidth,mHeight;
	float mInvWidth,mInvHeight;
};

///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////
enum PixelFormat
{
	PixelFormat_Unknown				=			0x0000,
	PixelFormat_A8R8G8B8			=			0x0001,
	PixelFormat_A4R4G4B4			=			0x0002,
	PixelFormat_R5G6B5				=			0x0004,
	PixelFormat_Palette8			=			0x0008
};

///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////
struct Ps2Vertex
{
	float sx;
	float sy;
	float sz;
	uint32_t color;
	float tu;
	float tv;
};

///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////
struct VertexList
{
	enum { MAX_STACK_VERTS = 100 };
	Ps2Vertex mStackVerts[MAX_STACK_VERTS];
	Ps2Vertex* mVerts;
	int mSize;
	int mCapacity;

	typedef int size_type;

	VertexList() : mVerts(mStackVerts), mSize(0), mCapacity(MAX_STACK_VERTS) { }
	// mSize arranca en 0 a proposito: reserve() copia mSize verts del buffer
	// viejo, y aqui el buffer viejo es mStackVerts (vacio). Fijar mSize antes
	// de reserve() leia theList.mSize verts sin inicializar del stack.
	VertexList(const VertexList& theList) : mVerts(mStackVerts), mSize(0), mCapacity(MAX_STACK_VERTS)
	{
		reserve(theList.mSize);
		mSize = theList.mSize;
		memcpy(mVerts, theList.mVerts, mSize * sizeof(mVerts[0]));
	}

	~VertexList()
	{
		if (mVerts != mStackVerts)
			delete[] mVerts;
	}

	void reserve(int theCapacity)
	{
		if (mCapacity < theCapacity)
		{
			mCapacity = theCapacity;
			Ps2Vertex* aNewList = new Ps2Vertex[theCapacity];
			memcpy(aNewList, mVerts, mSize * sizeof(mVerts[0]));
			if (mVerts != mStackVerts)
				delete[] mVerts;

			mVerts = aNewList;
		}
	}

	void push_back(const Ps2Vertex& theVert)
	{
		if (mSize == mCapacity)
			reserve(mCapacity * 2);

		mVerts[mSize++] = theVert;
	}

	void operator=(const VertexList& theList)
	{
		reserve(theList.mSize);
		mSize = theList.mSize;
		memcpy(mVerts, theList.mVerts, mSize * sizeof(mVerts[0]));
	}


	Ps2Vertex& operator[](int thePos)
	{
		return mVerts[thePos];
	}

	int size() { return mSize; }
	void clear() { mSize = 0; }
};

///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////
struct TextureData
{
public:
	typedef std::vector<TextureDataPiece> TextureVector;

	TextureVector mTextures;
	//LPDIRECTDRAWPALETTE mPalette;
	
	int mWidth,mHeight;
	int mTexVecWidth, mTexVecHeight;
	int mTexPieceWidth, mTexPieceHeight;
	int mBitsChangedCount;
	int mTexMemSize;
	float mMaxTotalU, mMaxTotalV;
	PixelFormat mPixelFormat;
	int mImageFlags;
	// Draws of this image to skip before retrying a failed CreateTextures
	// (decode refused or a native texture allocation failed). Per-image, so one
	// stuck image can't starve another's retry and a burst of failures can't
	// re-decode every frame.
	int mCreateFailCooldown;

	TextureData();
	~TextureData();

	void ReleaseTextures();

	void CreateTextureDimensions(MemoryImage *theImage);
	void CreateTextures(MemoryImage *theImage);
	void CheckCreateTextures(MemoryImage *theImage);
	Ps2GsTexture* GetTexture(int x, int y, int &width, int &height, float &u1, float &v1, float &u2, float &v2);
	Ps2GsTexture* GetTextureF(float x, float y, float &width, float &height, float &u1, float &v1, float &u2, float &v2);

	void Blt(float theX, float theY, const Rect& theSrcRect, const Color& theColor);
	void BltTransformed(const SexyMatrix3 &theTrans, const Rect& theSrcRect, const Color& theColor, const Rect *theClipRect = NULL, float theX = 0, float theY = 0, bool center = false);	
	void BltTriangles(const TriVertex theVertices[][3], int theNumTriangles, unsigned int theColor, float tx = 0, float ty = 0);
};

class GLInterface : public NativeDisplay
{
public:
	SexyAppBase*			mApp;

	CritSect				mCritSect;
	int						mWidth;
	int						mHeight;
	int						mDisplayWidth;
	int						mDisplayHeight;

	Rect					mPresentationRect;
	int						mRefreshRate;
	int						mMillisecondsPerFrame;

	GLImage*				mScreenImage;

	int						mNextCursorX;
	int						mNextCursorY;
	int						mCursorX;
	int						mCursorY;

	typedef std::set<MemoryImage*> ImageSet;
	ImageSet mImageSet;
	Ps2ImageSet				mPs2ImageSet;

	typedef std::list<SexyMatrix3> TransformStack;
	TransformStack mTransformStack;

	void					SetDrawMode(int theDrawMode);

public:
	void					AddGLImage(GLImage* theDDImage);
	void					RemoveGLImage(GLImage* theDDImage);
	void					Remove3DData(MemoryImage* theImage); // for 3d texture cleanup

public:
	GLInterface(SexyAppBase* theApp);
	virtual ~GLInterface();

	GLImage*				GetScreenImage();
	void					UpdateViewport();
	int						Init(bool IsWindowed);
	bool					Redraw(Rect* theClipRect = NULL);
	void					SetVideoOnlyDraw(bool videoOnly);

	void					SetCursorPos(int theCursorX, int theCursorY);

public:
	void					PushTransform(const SexyMatrix3 &theTransform, bool concatenate = true);
	void					PopTransform();

	bool					PreDraw();
	void					Flush();

	bool					CreateImageTexture(MemoryImage* theImage);
	bool					RecoverBits(MemoryImage* theImage);
	void					Blt(Image* theImage, float theX, float theY, const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter = false);
	void					BltClipF(Image* theImage, float theX, float theY, const Rect& theSrcRect, const Rect *theClipRect, const Color& theColor, int theDrawMode);
	void					BltMirror(Image* theImage, float theX, float theY, const Rect& theSrcRect, const Color& theColor, int theDrawMode, bool linearFilter = false);
	void					StretchBlt(Image* theImage,  const Rect& theDestRect, const Rect& theSrcRect, const Rect* theClipRect, const Color &theColor, int theDrawMode, bool fastStretch, bool mirror = false);
	void					BltRotated(Image* theImage, float theX, float theY, const Rect* theClipRect, const Color& theColor, int theDrawMode, double theRot, float theRotCenterX, float theRotCenterY, const Rect& theSrcRect);
	void					BltTransformed(Image* theImage, const Rect* theClipRect, const Color& theColor, int theDrawMode, const Rect &theSrcRect, const SexyMatrix3 &theTransform, bool linearFilter, float theX = 0, float theY = 0, bool center = false);
	void					DrawLine(double theStartX, double theStartY, double theEndX, double theEndY, const Color& theColor, int theDrawMode);
	void					FillRect(const Rect& theRect, const Color& theColor, int theDrawMode);
	void					DrawTriangle(const TriVertex &p1, const TriVertex &p2, const TriVertex &p3, const Color &theColor, int theDrawMode);
	void					DrawTriangleTex(const TriVertex &p1, const TriVertex &p2, const TriVertex &p3, const Color &theColor, int theDrawMode, Image *theTexture, bool blend = true);
	void					DrawTrianglesTex(const TriVertex theVertices[][3], int theNumTriangles, const Color &theColor, int theDrawMode, Image *theTexture, float tx = 0, float ty = 0, bool blend = true);
	void					DrawTrianglesTexStrip(const TriVertex theVertices[], int theNumTriangles, const Color &theColor, int theDrawMode, Image *theTexture, float tx = 0, float ty = 0, bool blend = true);
	void					FillPoly(const Point theVertices[], int theNumVertices, const Rect *theClipRect, const Color &theColor, int theDrawMode, int tx, int ty);
};

}

#endif // __PS2GRAPHICSINTERFACE_H__
