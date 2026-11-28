#pragma once

class QWindow;

// Gives the custom-chrome (frameless) Windows editor window the native frame
// styles Windows needs for Snap: Win+Arrow keys, edge/corner drag snapping and
// Win+Up/Down maximize/minimize. The native frame itself stays invisible.
// No-op on other platforms.
void enableNativeSnap(QWindow *window);
