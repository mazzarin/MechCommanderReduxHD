#pragma once

/// <summary>
/// Port-only (Linux): the game's icon on <paramref name="window"/>, from the AppImage's own folders
/// (src/linux/appimage.sh), as no desktop knows an AppImage's. A build's folder has none. Windows and the Mac take a
/// window's icon from the program itself: nothing there.
/// </summary>
void MCTakeWindowIcon(SDL_Window& window);
