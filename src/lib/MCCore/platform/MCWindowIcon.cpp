#include "stdafx.h"
#include "platform/MCWindowIcon.h"
#include "platform/MCFileSystem.h"
#include "platform/MCSdlHandle.h"

void MCTakeWindowIcon([[maybe_unused]] SDL_Window& window)
{
#ifdef __linux__
    /// <summary>The AppImage's icon, from the programs' folder.</summary>
    constexpr std::string_view IconFile = "../share/icons/hicolor/256x256/apps/MCRedux.png";
    const char* const programs = SDL_GetBasePath();

    if (programs == nullptr)
    {
        return;
    }

    const std::filesystem::path file = MCFileSystem::FromUtf8(programs) / IconFile;

    if (std::error_code error; !std::filesystem::exists(file, error))
    {
        return;
    }

    const MCSdlHandle<SDL_Surface> icon(SDL_LoadPNG(MCFileSystem::ToUtf8(file).c_str()));

    if (icon == nullptr || !SDL_SetWindowIcon(&window, icon.get()))
    {
        SDL_Log("The window can't take the game's icon: %s", SDL_GetError());
    }
#endif
}
