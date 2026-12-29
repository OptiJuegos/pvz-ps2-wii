#pragma once

// Consoles: "Loading..." at the top right of the picture on the TV while a load keeps
// the main thread from drawing for more than a second. The next frame takes it away.
#if defined(PS2_PLATFORM) || defined(WII_PLATFORM)

enum { LOADING_LABEL_WIDTH = 116, LOADING_LABEL_HEIGHT = 30 };

// After each frame shown, from the main thread.
void LoadingLabelFrameShown();
// From anything a load does often. Ignored on other threads.
void LoadingLabelTick();
// The pixel of the label at x, y: a grey level and how much it covers, both 0-255.
void LoadingLabelPixel(int x, int y, int& theGrey, int& theAlpha);

// By the platform's renderer: draws the label on the picture being shown, without
// touching the frame being built.
void PlatformDrawLoadingLabel();

#endif
