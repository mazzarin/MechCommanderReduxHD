#pragma once

// Port-only (Redux HD; platform/MCInput.h's SetSystemCtrl): the keys as the system has them, whatever window its key
// messages went to.

/// <summary>
/// Whether a key the game takes for Ctrl is held now: Ctrl, or on the Mac Command too (MCInput::CommandAsCtrl). False
/// where the system doesn't say (Linux: neither X11 nor Wayland tells a program).
/// </summary>
bool MCSystemHoldsCtrl();
