#ifdef PS2_PLATFORM

#include "Ps2BoardControls.h"

#include "../LawnApp.h"
#include "Board.h"
#include "Coin.h"
#include "Cutscene.h"
#include "CursorObject.h"
#include "SeedPacket.h"
#include "Widget/GameButton.h"
#include "widget/WidgetManager.h"
#include "Ps2PadState.h"

using namespace Sexy;

// Where inside a cell the snapped cursor lands, from the cell's top-left.
// Any point inside the cell maps back to the same cell, so dead-center
// precision is unnecessary; these offsets stay inside every cell variant
// (100px lawn rows, 85px roof rows) without crossing into a neighbour.
static const int kCellOffsetX = 40;
static const int kCellOffsetY = 45;

// Holding the D-Pad keeps stepping: updates before the first repeat, then
// between repeats (100 updates per second).
static const int kRepeatDelay = 30;
static const int kRepeatInterval = 10;

// How much of the way to the cell's centre the cursor drifts per update once
// the stick is let go: a light pull rather than a jump.
static const int kSnapDivisor = 5;
// Shorter moves may round to the same screen position (224 lines for 600) and
// never arrive.
static const int kSnapMinStep = 3;

static int SnapStep(int theDistance)
{
	if (abs(theDistance) < kSnapMinStep)
		return 0;
	int aStep = theDistance / kSnapDivisor;
	if (abs(aStep) < kSnapMinStep)
		aStep = theDistance < 0 ? -kSnapMinStep : kSnapMinStep;
	return aStep;
}

static bool BoardControlsActive(LawnApp* theApp)
{
	Board* aBoard = theApp->mBoard;
	return aBoard != NULL
		&& (theApp->mGameScene == GameScenes::SCENE_PLAYING || aBoard->mCutScene->IsInShovelTutorial())
		&& !aBoard->mPaused
		&& theApp->GetDialogCount() == 0;
}

// A full click through the WidgetManager, so the Board sees exactly what a PC
// mouse click produces (hit tests, sounds, advice text). Only the game's idea
// of the mouse position visits the target — the on-screen cursor stays put —
// and the caller restores it right after with a MouseMove.
static void SynthesizeClick(LawnApp* theApp, int theX, int theY)
{
	theApp->mWidgetManager->MouseDown(theX, theY, 1);
	theApp->mWidgetManager->MouseUp(theX, theY, 1);
}

static Point CellCenter(Board* theBoard, int theGridX, int theGridY)
{
	return Point(theBoard->GridToPixelX(theGridX, theGridY) + kCellOffsetX,
		theBoard->GridToPixelY(theGridX, theGridY) + kCellOffsetY);
}

static void StepCursorCell(LawnApp* theApp, Board* theBoard, int theDX, int theDY)
{
	int aMouseX = theApp->mWidgetManager->mLastMouseX;
	int aMouseY = theApp->mWidgetManager->mLastMouseY;

	// KeepOnBoard only clamps the low side, so clamp the high side here too.
	int aOrigY = theBoard->PixelToGridYKeepOnBoard(aMouseX, aMouseY);
	if (aOrigY > MAX_GRID_SIZE_Y - 1) aOrigY = MAX_GRID_SIZE_Y - 1;

	int aGridX = theBoard->PixelToGridXKeepOnBoard(aMouseX, aMouseY) + theDX;
	if (aGridX < 0) aGridX = 0;
	if (aGridX > MAX_GRID_SIZE_X - 1) aGridX = MAX_GRID_SIZE_X - 1;

	int aGridY = aOrigY + theDY;
	if (aGridY < 0) aGridY = 0;
	if (aGridY > MAX_GRID_SIZE_Y - 1) aGridY = MAX_GRID_SIZE_Y - 1;

	// Dirt rows (unsodded early-adventure rows, the missing 6th row on 5-row
	// lawns) are part of the grid but not playable: a vertical step keeps
	// going in its direction until it finds a sodded row, and stays put when
	// there is none that way.
	if (theDY != 0)
	{
		while (aGridY >= 0 && aGridY <= MAX_GRID_SIZE_Y - 1
			&& theBoard->mPlantRow[aGridY] == PlantRowType::PLANTROW_DIRT)
			aGridY += theDY;
		if (aGridY < 0 || aGridY > MAX_GRID_SIZE_Y - 1)
			aGridY = aOrigY;
	}

	Point aCenter = CellCenter(theBoard, aGridX, aGridY);
	Ps2WarpCursorToGamePos(aCenter.mX, aCenter.mY);
}

// With a plant or the shovel in hand, a cursor left between two cells drifts to
// the middle of the one it is over. Empty-handed it stays put, so aiming at a
// coin is not disturbed.
static void SnapToCell(LawnApp* theApp, Board* theBoard, const Ps2PadSnapshot& thePad)
{
	static bool sSnapPending = false;
	if (thePad.leftX != 0.0f || thePad.leftY != 0.0f)
	{
		sSnapPending = true;
		return;
	}
	if (!sSnapPending)
		return;

	CursorType aCursor = theBoard->mCursorObject->mCursorType;
	int aMouseX = theApp->mWidgetManager->mLastMouseX;
	int aMouseY = theApp->mWidgetManager->mLastMouseY;
	int aGridX = theBoard->PixelToGridX(aMouseX, aMouseY);
	int aGridY = theBoard->PixelToGridY(aMouseX, aMouseY);
	bool aHoldsCellTool = aCursor == CursorType::CURSOR_TYPE_PLANT_FROM_BANK ||
		aCursor == CursorType::CURSOR_TYPE_PLANT_FROM_USABLE_COIN || aCursor == CursorType::CURSOR_TYPE_SHOVEL;
	if (!aHoldsCellTool || aGridX < 0 || aGridY < 0 || aGridY >= MAX_GRID_SIZE_Y)
	{
		sSnapPending = false;
		return;
	}

	Point aCenter = CellCenter(theBoard, aGridX, aGridY);
	int aStepX = SnapStep(aCenter.mX - aMouseX);
	int aStepY = SnapStep(aCenter.mY - aMouseY);
	if (aStepX == 0 && aStepY == 0)
		sSnapPending = false;
	else
		Ps2WarpCursorToGamePos(aMouseX + aStepX, aMouseY + aStepY);
}

static void CycleSeed(LawnApp* theApp, Board* theBoard, int theDir)
{
	SeedBank* aBank = theBoard->mSeedBank;
	if (aBank == NULL || aBank->mNumPackets <= 0)
		return;

	int aCurrent = -1;
	if (theBoard->mCursorObject->mCursorType == CursorType::CURSOR_TYPE_PLANT_FROM_BANK)
		aCurrent = theBoard->mCursorObject->mSeedBankIndex;

	// Walk the bank in theDir from the held packet (or from the matching end
	// when nothing is held), skipping packets that are recharging or
	// unaffordable, until we either find one or come back around.
	int aIndex = (aCurrent >= 0) ? aCurrent : ((theDir > 0) ? -1 : aBank->mNumPackets);
	for (int i = 0; i < aBank->mNumPackets; i++)
	{
		aIndex = (aIndex + theDir + aBank->mNumPackets) % aBank->mNumPackets;
		if (aIndex == aCurrent)
			return;

		SeedPacket* aPacket = &aBank->mSeedPackets[aIndex];
		if (!aPacket->CanPickUp())
			continue;

		int aMouseX = theApp->mWidgetManager->mLastMouseX;
		int aMouseY = theApp->mWidgetManager->mLastMouseY;

		// Return the held packet the same way the right-click cancel path
		// does, then pick the new one up with a real click on it.
		if (aCurrent >= 0)
			theBoard->RefreshSeedPacketFromCursor();
		SynthesizeClick(theApp,
			aBank->mX + aPacket->mX + aPacket->mOffsetX + aPacket->mWidth / 2,
			aBank->mY + aPacket->mY + aPacket->mHeight / 2);
		theApp->mWidgetManager->MouseMove(aMouseX, aMouseY);
		return;
	}
}

static void ToggleShovel(LawnApp* theApp, Board* theBoard)
{
	if (!theBoard->mShowShovel)
		return;

	// Swap a held seed for the shovel in one press; leave any other tool
	// (watering can, cob cannon target, ...) alone.
	CursorType aCursor = theBoard->mCursorObject->mCursorType;
	if (aCursor == CursorType::CURSOR_TYPE_PLANT_FROM_BANK)
		theBoard->RefreshSeedPacketFromCursor();
	else if (aCursor != CursorType::CURSOR_TYPE_NORMAL && aCursor != CursorType::CURSOR_TYPE_SHOVEL)
		return;

	int aMouseX = theApp->mWidgetManager->mLastMouseX;
	int aMouseY = theApp->mWidgetManager->mLastMouseY;

	// Clicking the shovel button picks the shovel up, and clicking it again
	// with the shovel in hand puts it back, so one button toggles.
	Rect aRect = theBoard->GetShovelButtonRect();
	SynthesizeClick(theApp, aRect.mX + aRect.mWidth / 2, aRect.mY + aRect.mHeight / 2);
	theApp->mWidgetManager->MouseMove(aMouseX, aMouseY);
}

// One press digs up the plant under the cursor. With something in hand it puts
// that back instead, and with no plant there the shovel stays in hand.
static void DigOrPutBack(LawnApp* theApp, Board* theBoard)
{
	if (theBoard->mCursorObject->mCursorType == CursorType::CURSOR_TYPE_HAMMER)
		return;
	if (theBoard->mCursorObject->mCursorType != CursorType::CURSOR_TYPE_NORMAL)
	{
		theBoard->RefreshSeedPacketFromCursor();
		return;
	}

	ToggleShovel(theApp, theBoard);
	int aMouseX = theApp->mWidgetManager->mLastMouseX;
	int aMouseY = theApp->mWidgetManager->mLastMouseY;
	if (theBoard->mCursorObject->mCursorType == CursorType::CURSOR_TYPE_SHOVEL &&
		theBoard->ToolHitTest(aMouseX, aMouseY) != nullptr)
		SynthesizeClick(theApp, aMouseX, aMouseY);
}

static void CollectAllSun(LawnApp*, Board* theBoard)
{
	Coin* aCoin = nullptr;
	while (theBoard->IterateCoins(aCoin))
	{
		if (aCoin->IsSun() && !aCoin->mIsBeingCollected)
			aCoin->MouseDown(0, 0, 1);
	}
}

// Starts the onslaught in Last Stand; everywhere else, the shovel.
static void SpecialAction(LawnApp* theApp, Board* theBoard)
{
	GameButton* aButton = theBoard->mStoreButton;
	if (theApp->mGameMode != GameMode::GAMEMODE_CHALLENGE_LAST_STAND ||
		aButton == nullptr || aButton->mBtnNoDraw || aButton->mDisabled)
	{
		ToggleShovel(theApp, theBoard);
		return;
	}

	int aMouseX = theApp->mWidgetManager->mLastMouseX;
	int aMouseY = theApp->mWidgetManager->mLastMouseY;
	aButton->mIsOver = true; // normally refreshed only on the board's next update
	SynthesizeClick(theApp, aButton->mX + aButton->mWidth / 2, aButton->mY + aButton->mHeight / 2);
	theApp->mWidgetManager->MouseMove(aMouseX, aMouseY);
}

static void OpenPauseMenu(LawnApp* theApp, Board* theBoard)
{
	// The board's buttons do not respond while something is in hand.
	if (!theBoard->CanInteractWithBoardButtons())
		theBoard->RefreshSeedPacketFromCursor();
	if (!theBoard->CanInteractWithBoardButtons())
		return;
	theApp->PlaySample(SOUND_PAUSE);
	theApp->DoNewOptions(false);
}

static void PreviousSeed(LawnApp* theApp, Board* theBoard) { CycleSeed(theApp, theBoard, -1); }
static void NextSeed(LawnApp* theApp, Board* theBoard) { CycleSeed(theApp, theBoard, 1); }

// The whole button layout. Cross and Square click at the cursor and belong to
// Input.cpp, like the mouse buttons.
static const struct
{
	unsigned short mButtons;
	void (*mAction)(LawnApp*, Board*);
} kBindings[] = {
	{ PS2_PAD_L1, PreviousSeed },
	{ PS2_PAD_R1, NextSeed },
	{ PS2_PAD_L2 | PS2_PAD_R2, CollectAllSun },
	{ PS2_PAD_CIRCLE, DigOrPutBack },
	{ PS2_PAD_TRIANGLE, SpecialAction },
	{ PS2_PAD_START, OpenPauseMenu }, // last: it leaves board mode
};

// The directions pressed this update, repeating while they are held.
static unsigned short DirectionSteps(unsigned short theHeld, unsigned short thePressed)
{
	const unsigned short kDirections = PS2_PAD_UP | PS2_PAD_DOWN | PS2_PAD_LEFT | PS2_PAD_RIGHT;
	static int sHeldUpdates = 0;

	theHeld &= kDirections;
	thePressed &= kDirections;
	if (theHeld == 0 || thePressed != 0)
	{
		sHeldUpdates = 0;
		return thePressed;
	}
	if (++sHeldUpdates < kRepeatDelay)
		return 0;
	sHeldUpdates = kRepeatDelay - kRepeatInterval;
	return theHeld;
}

void Ps2UpdateBoardControls(LawnApp* theApp)
{
	bool aActive = BoardControlsActive(theApp);
	ps2SetPadBoardMode(aActive);

	// Copy the snapshot, then always drain its edges: those accumulated while a
	// menu or dialog was up must not fire as actions when the board comes back.
	const Ps2PadSnapshot aPad = ps2PadGetSnapshot(0);
	ps2PadConsumeEdges(0);

	// The press that closes a menu also lands here, on the update the board comes
	// back; it already did its job.
	static bool sWasActive = false;
	bool aJustActivated = aActive && !sWasActive;
	sWasActive = aActive;
	if (!aActive || aJustActivated || !aPad.connected)
		return;

	Board* aBoard = theApp->mBoard;

	unsigned short aSteps = DirectionSteps(aPad.held, aPad.pressed);
	int aDX = ((aSteps & PS2_PAD_RIGHT) != 0) - ((aSteps & PS2_PAD_LEFT) != 0);
	int aDY = ((aSteps & PS2_PAD_DOWN) != 0) - ((aSteps & PS2_PAD_UP) != 0);
	if (aDX != 0 || aDY != 0)
		StepCursorCell(theApp, aBoard, aDX, aDY);
	SnapToCell(theApp, aBoard, aPad);

	for (const auto& aBinding : kBindings)
	{
		if (aPad.pressed & aBinding.mButtons)
			aBinding.mAction(theApp, aBoard);
	}
}

#endif // PS2_PLATFORM
