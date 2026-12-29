#ifndef __REANIMATION_H__
#define __REANIMATION_H__

#include "DataArray.h"
#include "FilterEffect.h"
#include "misc/SexyMatrix.h"
#include <vector>
//using namespace std;
using namespace Sexy;

class Reanimation;
class ReanimAtlas;
class AttacherInfo;
class AttachEffect;
class TodTriangleGroup;
class TodParticleSystem;
class ReanimatorTransform;
class ReanimatorDefinition;
namespace Sexy
{
    class _Font;
    class Image;
    class Graphics;
    class MemoryImage;
};

// ######################################################################################################################################################
// ############################################################### 以下为动画定义相关内容 ###############################################################
// ######################################################################################################################################################

constexpr const float DEFAULT_FIELD_PLACEHOLDER = -10000.0f;
constexpr const double SECONDS_PER_UPDATE = 0.01f;

enum ReanimFlags
{
    REANIM_NO_ATLAS,
    REANIM_FAST_DRAW_IN_SW_MODE
};

// Per-frame transforms of one track. On consoles mData is one packed block (see
// ReanimatorPackedTrack below) and frames are decoded on access. The .compiled
// files check sizeof(ReanimatorTrack), so no member can be added here.
#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)
struct ReanimatorRefs
{
    Image*                          mImage;
    _Font*                          mFont;
    const char*                     mText;
};
typedef ReanimatorTransform         ReanimatorFrame;    // decoded copy
#else
typedef ReanimatorTransform         ReanimatorRefs;
typedef ReanimatorTransform&        ReanimatorFrame;
#endif

struct ReanimatorTransformArray {
    void* mData;
    int count;

    inline ReanimatorFrame operator[](int theFrame) const;
    inline bool IsBlank(int theFrame) const;
    // Image/font/text of a frame. Shared between frames on consoles, so code that
    // rewrites all of them must walk Ref(0..RefCount()), which visits each once.
    inline ReanimatorRefs& RefsAt(int theFrame) const;
    inline int RefCount() const;
    inline ReanimatorRefs& Ref(int theIndex) const;
};

class ReanimatorTrack
{
public:
    const char*                     mName;                          //+0x0：轨道名称
    ReanimatorTransformArray        mTransforms;                    //+0x4：每一帧的动画变换的数组
    
public:
    ReanimatorTrack() : mName(""), mTransforms({NULL,0}) { }
};

struct ReanimatorTrackArray {
    ReanimatorTrack* tracks;
    int count;
};

// ====================================================================================================
// ★ 【动画器定义】
// ----------------------------------------------------------------------------------------------------
// 用于描述一种动画类型与该动画的数据文件的文件名及标志之间的对应关系。
// ====================================================================================================
class ReanimatorDefinition
{
public:
    ReanimatorTrackArray            mTracks;
    float                           mFPS;
    ReanimAtlas*                    mReanimAtlas;

public:
    ReanimatorDefinition() : mTracks({nullptr, 0}), mFPS(12.0f), mReanimAtlas(nullptr) { }
};
extern unsigned int gReanimatorDefCount;                     //[0x6A9EE4]
extern ReanimatorDefinition* gReanimatorDefArray;   //[0x6A9EE8]

// ====================================================================================================
// ★ 【动画参数】
// ----------------------------------------------------------------------------------------------------
// 用于描述一种动画类型与该动画的数据文件的文件名及标志之间的对应关系。
// ====================================================================================================
class ReanimationParams
{
public:
    ReanimationType                 mReanimationType;
    const char*                     mReanimFileName;
    int                             mReanimParamFlags;
};
extern unsigned int gReanimationParamArraySize;              //[0x6A9EEC]
extern ReanimationParams* gReanimationParamArray;   //[0x6A9EF0]

inline void                         ReanimationFillInMissingData(float& thePrev, float& theValue);
inline void                         ReanimationFillInMissingData(void*& thePrev, void*& theValue);
bool                                ReanimationLoadDefinition(const SexyString& theFileName, ReanimatorDefinition* theDefinition);
#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)
void                                ReanimatorFinishTrack(ReanimatorTrack* theTrack);
#endif
void                                ReanimationFreeDefinition(ReanimatorDefinition* theDefinition);
void _cdecl	                        ReanimatorEnsureDefinitionLoaded(ReanimationType theReanimType, bool theIsPreloading);
void                                ReanimatorLoadDefinitions(ReanimationParams* theReanimationParamArray, int theReanimationParamArraySize);
void                                ReanimatorFreeDefinitions();
void                                ReanimatorFreeUnusedDefinitions(const std::vector<bool>* theOnlyTypes = nullptr);
void                                ReanimatorFreeUnusedDefinition(ReanimationType theReanimType);

extern ReanimationParams gLawnReanimationArray[(int)ReanimationType::NUM_REANIMS];  //0x6A1340

// ######################################################################################################################################################
// ############################################################## 以下正式开始动画相关声明 ##############################################################
// ######################################################################################################################################################

enum
{
    RENDER_GROUP_HIDDEN = -1,
    RENDER_GROUP_NORMAL = 0
};

constexpr const int NO_BASE_POSE = -2;

class ReanimationHolder
{
public:
    DataArray<Reanimation>          mReanimations;

public:
    ReanimationHolder() { ; }
    ~ReanimationHolder();

    void                            InitializeHolder();
    void                            DisposeHolder();
    Reanimation*                    AllocReanimation(float theX, float theY, int theRenderOrder, ReanimationType theReanimationType);
};

// ====================================================================================================
// ★ 【动画器时间】
// ----------------------------------------------------------------------------------------------------
// 用于描述动画当前正在播放的时间位置。
// ====================================================================================================
class ReanimatorFrameTime
{
public:
    float                           mFraction;                      //+0x0：两帧之间已经过的比例
    int                             mAnimFrameBeforeInt;            //+0x4：前一个整数帧
    int                             mAnimFrameAfterInt;             //+0x8：后一个整数帧
};

class ReanimatorTransform
{
public:
    float                           mTransX;
    float                           mTransY;
    float                           mSkewX;
    float                           mSkewY;
    float                           mScaleX;
    float                           mScaleY;
    float                           mFrame;
    float                           mAlpha;
    Image*                          mImage;
    _Font*                           mFont;
    const char*                     mText;

public:
    ReanimatorTransform();
};

#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)
struct ReanimatorPackedTransform
{
    short                           mTransX, mTransY;       // in mTransUnit
    short                           mSkewX, mSkewY;         // in mSkewUnit
    short                           mScaleX, mScaleY;       // in mScaleUnit
    signed char                     mFrame;                 // 0 or -1 (blank)
    unsigned char                   mAlpha;                 // in 1/100
    unsigned short                  mRef;
};

// Followed in the same block by the refs, one packed transform per run of
// identical consecutive frames, and a uint16 run index per frame.
struct ReanimatorPackedTrack
{
    float                           mTransUnit;
    float                           mSkewUnit;
    float                           mScaleUnit;
    int                             mRefCount;
    int                             mRunCount;

    ReanimatorRefs*                 Refs() { return (ReanimatorRefs*)(this + 1); }
    ReanimatorPackedTransform*      Runs() { return (ReanimatorPackedTransform*)(Refs() + mRefCount); }
    unsigned short*                 RunIndex() { return (unsigned short*)(Runs() + mRunCount); }
    ReanimatorPackedTransform&      At(int theFrame) { return Runs()[RunIndex()[theFrame]]; }
};

inline ReanimatorFrame ReanimatorTransformArray::operator[](int theFrame) const
{
    ReanimatorPackedTrack* aTrack = (ReanimatorPackedTrack*)mData;
    const ReanimatorPackedTransform& aPacked = aTrack->At(theFrame);
    const ReanimatorRefs& aRefs = aTrack->Refs()[aPacked.mRef];
    ReanimatorTransform aResult;
    aResult.mTransX = aPacked.mTransX * aTrack->mTransUnit;
    aResult.mTransY = aPacked.mTransY * aTrack->mTransUnit;
    aResult.mSkewX = aPacked.mSkewX * aTrack->mSkewUnit;
    aResult.mSkewY = aPacked.mSkewY * aTrack->mSkewUnit;
    aResult.mScaleX = aPacked.mScaleX * aTrack->mScaleUnit;
    aResult.mScaleY = aPacked.mScaleY * aTrack->mScaleUnit;
    aResult.mFrame = aPacked.mFrame;
    aResult.mAlpha = aPacked.mAlpha * 0.01f;
    aResult.mImage = aRefs.mImage;
    aResult.mFont = aRefs.mFont;
    aResult.mText = aRefs.mText;
    return aResult;
}
inline bool ReanimatorTransformArray::IsBlank(int theFrame) const { return ((ReanimatorPackedTrack*)mData)->At(theFrame).mFrame < 0; }
inline ReanimatorRefs& ReanimatorTransformArray::RefsAt(int theFrame) const { return Ref(((ReanimatorPackedTrack*)mData)->At(theFrame).mRef); }
inline int ReanimatorTransformArray::RefCount() const { return count > 0 ? ((ReanimatorPackedTrack*)mData)->mRefCount : 0; }
inline ReanimatorRefs& ReanimatorTransformArray::Ref(int theIndex) const { return ((ReanimatorPackedTrack*)mData)->Refs()[theIndex]; }
#else
inline ReanimatorFrame ReanimatorTransformArray::operator[](int theFrame) const { return ((ReanimatorTransform*)mData)[theFrame]; }
inline bool ReanimatorTransformArray::IsBlank(int theFrame) const { return (*this)[theFrame].mFrame < 0.0f; }
inline ReanimatorRefs& ReanimatorTransformArray::RefsAt(int theFrame) const { return (*this)[theFrame]; }
inline int ReanimatorTransformArray::RefCount() const { return count; }
inline ReanimatorRefs& ReanimatorTransformArray::Ref(int theIndex) const { return (*this)[theIndex]; }
#endif

class ReanimatorTrackInstance
{
public:
    int                             mBlendCounter;                  //+0x0
    int                             mBlendTime;                     //+0x4
    ReanimatorTransform             mBlendTransform;                //+0x8
    float                           mShakeOverride;                 //+0x34
    float                           mShakeX;                        //+0x38
    float                           mShakeY;                        //+0x3C
    AttachmentID                    mAttachmentID;                  //+0x40
    Image*                          mImageOverride;                 //+0x44
    int                             mRenderGroup;                   //+0x48
    Color                           mTrackColor;                    //+0x4C
    bool                            mIgnoreClipRect;                //+0x5C
    bool                            mTruncateDisappearingFrames;    //+0x5D
    bool                            mIgnoreColorOverride;           //+0x5E
    bool                            mIgnoreExtraAdditiveColor;      //+0x5F

public:
    ReanimatorTrackInstance();
};

class Reanimation
{
public:
    ReanimationType                 mReanimationType;
    float                           mAnimTime;
    float                           mAnimRate;
    ReanimatorDefinition*           mDefinition;
    ReanimLoopType                  mLoopType;
    bool                            mDead;
    int                             mFrameStart;
    int                             mFrameCount;
    int                             mFrameBasePose;
    SexyTransform2D                 mOverlayMatrix;
    Color                           mColorOverride;
    ReanimatorTrackInstance*        mTrackInstances;
    int                             mLoopCount;
    ReanimationHolder*              mReanimationHolder;
    bool                            mIsAttachment;
    int                             mRenderOrder;
    Color                           mExtraAdditiveColor;
    bool                            mEnableExtraAdditiveDraw;
    Color                           mExtraOverlayColor;
    bool                            mEnableExtraOverlayDraw;
    float                           mLastFrameTime;
    FilterEffect                    mFilterEffect;

public:
    Reanimation();
    ~Reanimation();

    void                            ReanimationInitialize(float theX, float theY, ReanimatorDefinition* theDefinition);
    /*inline*/ void                 ReanimationInitializeType(float theX, float theY, ReanimationType theReanimType);
    void                            ReanimationDie();
    void                            Update();
    /*inline*/ void                 Draw(Graphics* g);
    void                            DrawRenderGroup(Graphics* g, int theRenderGroup);
    bool                            DrawTrack(Graphics* g, int theTrackIndex, int theRenderGroup, TodTriangleGroup* theTriangleGroup);
    void                            GetCurrentTransform(int theTrackIndex, ReanimatorTransform* theTransformCurrent);
#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)
    bool                            DrawTrackAtTime(Graphics* g, int theTrackIndex, int theRenderGroup, TodTriangleGroup* theTriangleGroup, ReanimatorFrameTime* theFrameTime);
    void                            GetCurrentTransformAtTime(int theTrackIndex, ReanimatorTransform* theTransformCurrent, ReanimatorFrameTime* theFrameTime);
#endif
    void                            GetTransformAtTime(int theTrackIndex, ReanimatorTransform* theTransform, ReanimatorFrameTime* theFrameTime);
    void                            GetFrameTime(ReanimatorFrameTime* theFrameTime);
    int                             FindTrackIndex(const char* theTrackName);
    void                            AttachToAnotherReanimation(Reanimation* theAttachReanim, const char* theTrackName);
#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)
    void                            GetAttachmentOverlayMatrix(int theTrackIndex, SexyTransform2D& theOverlayMatrix, const ReanimatorTransform* theTransformOverride = nullptr);
#else
    void                            GetAttachmentOverlayMatrix(int theTrackIndex, SexyTransform2D& theOverlayMatrix);
#endif
    /*inline*/ void                 SetFramesForLayer(const char* theTrackName);
    static void                     MatrixFromTransform(const ReanimatorTransform& theTransform, SexyMatrix3& theMatrix);
    bool                            TrackExists(const char* theTrackName);
    void                            StartBlend(int theBlendTime);
    /*inline*/ void                 SetShakeOverride(const char* theTrackName, float theShakeAmount);
    /*inline*/ void                 SetPosition(float theX, float theY);
    /*inline*/ void                 OverrideScale(float theScaleX, float theScaleY);
    float                           GetTrackVelocity(const char* theTrackName);
    /*inline*/ void                 SetImageOverride(const char* theTrackName, Image* theImage);
    /*inline*/ Image*               GetImageOverride(const char* theTrackName);
    void                            ShowOnlyTrack(const char* theTrackName);
    void                            GetTrackMatrix(int theTrackIndex, SexyTransform2D& theMatrix);
    void                            AssignRenderGroupToTrack(const char* theTrackName, int theRenderGroup);
    void                            AssignRenderGroupToPrefix(const char* theTrackName, int theRenderGroup);
    void                            PropogateColorToAttachments();
    bool                            ShouldTriggerTimedEvent(float theEventTime);
//  void                            TodTriangleGroupDraw(Graphics* g, TodTriangleGroup* theTriangleGroup) { ; }
    Image*                          GetCurrentTrackImage(const char* theTrackName);
    AttachEffect*                   AttachParticleToTrack(const char* theTrackName, TodParticleSystem* theParticleSystem, float thePosX, float thePosY);
    void                            GetTrackBasePoseMatrix(int theTrackIndex, SexyTransform2D& theBasePosMatrix);
    bool                            IsTrackShowing(const char* theTrackName);
    /*inline*/ void                 SetTruncateDisappearingFrames(const char* theTrackName = nullptr, bool theTruncateDisappearingFrames = false);
    /*inline*/ void                 PlayReanim(const char* theTrackName, ReanimLoopType theLoopType, int theBlendTime, float theAnimRate);
    void                            ReanimationDelete();
    ReanimatorTrackInstance*        GetTrackInstanceByName(const char* theTrackName);
    void                            GetFramesForLayer(const char* theTrackName, int& theFrameStart, int& theFrameCount);
#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)
    void                            UpdateAttacherTrack(int theTrackIndex, const ReanimatorTransform* theTransformOverride = nullptr);
#else
    void                            UpdateAttacherTrack(int theTrackIndex);
#endif
    static void                     ParseAttacherTrack(const ReanimatorTransform& theTransform, AttacherInfo& theAttacherInfo);
#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)
    void                            AttacherSynchWalkSpeed(int theTrackIndex, Reanimation* theAttachReanim);
#else
    void                            AttacherSynchWalkSpeed(int theTrackIndex, Reanimation* theAttachReanim, AttacherInfo& theAttacherInfo);
#endif
    /*inline*/ bool                 IsAnimPlaying(const char* theTrackName);
    void                            SetBasePoseFromAnim(const char* theTrackName);
    void                            ReanimBltMatrix(Graphics* g, Image* theImage, SexyMatrix3& theTransform, const Rect& theClipRect, const Color& theColor, int theDrawMode, const Rect& theSrcRect);
    Reanimation*                    FindSubReanim(ReanimationType theReanimType);
};

void                                ReanimationCreateAtlas(ReanimatorDefinition* theDefinition, ReanimationType theReanimationType);
void                                ReanimationPreload(ReanimationType theReanimationType);
#ifdef LOW_MEMORY
void                                ReanimationPreloadLooseImages(ReanimationType theReanimationType);
#endif
void                                BlendTransform(ReanimatorTransform* theResult, const ReanimatorTransform& theTransform1, const ReanimatorTransform& theTransform2, float theBlendFactor);

#endif

