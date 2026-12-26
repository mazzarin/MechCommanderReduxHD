#pragma once

// Port-only (Redux HD; logistics/MCDriverNotice.h): Windows' alone (MCDisplayDriverWin.cpp).

/// <summary>
/// Whether Windows has no driver for the graphics card that drives the main screen, and draws with its own basic one:
/// DXGI then calls that adapter Microsoft's Basic Render Driver, by the same two numbers in every language. Never over
/// Remote Desktop, which can show the same adapter on a computer that has its driver.
/// </summary>
bool MCDisplayDriverMissing();
