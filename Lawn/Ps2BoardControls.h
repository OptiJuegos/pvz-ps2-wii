#pragma once
#ifdef PS2_PLATFORM

class LawnApp;

// Console-style board controls (the X360/PS3 layout), fed by the pad snapshot
// that platform/ps2/Input.cpp publishes each tick:
//   Stick     free cursor, drifting to the cell centre when let go
//   D-Pad     cursor snaps cell to cell, repeating while held
//   Cross     plant / click (Input.cpp)
//   Square    action: whack zombies, break vases (Input.cpp, same as Cross)
//   L1/R1     cycle through the usable seed packets
//   L2/R2     collect all the sun on screen
//   Circle    dig up the plant under the cursor / put back what is in hand
//   Triangle  start the onslaught (Last Stand) / shovel pick-up and put-back
//   Start     pause menu
// Every action lands in the game as ordinary widget mouse events, so the
// Board's PC-proven click handling stays the single authority over what a
// press actually does.
//
// Call once per game update. It also decides whether board mode is active and
// publishes that via ps2SetPadBoardMode, which switches how Input.cpp maps
// the overlapping buttons.
void Ps2UpdateBoardControls(LawnApp* theApp);

#endif // PS2_PLATFORM
