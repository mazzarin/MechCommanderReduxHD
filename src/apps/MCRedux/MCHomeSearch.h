#pragma once

#include "MCGameFolder.h"

#include <filesystem>
#include <vector>

/// <summary>
/// Port-only (Linux): the home folder's places a copy of MechCommander Gold is kept in, for the start's search
/// (MCGameFolder::FindInUsualPlaces). It only reads folders and Lutris's small files. Plain C++, so the Mac's tests have it
/// too; only a Linux build puts it in the programs. Built without the precompiled header.
///
/// From Lukas-tek-no-logic's Linux build, pull request 7.
/// </summary>
namespace MCHomeSearch
{
    /// <summary>
    /// The installs in the usual places of the home folder <paramref name="home"/>, each once: ~/Games, then the
    /// Windows drives of Wine's own prefix (~/.wine) and of those Lutris, Heroic, Bottles, CrossOver, winetricks,
    /// PlayOnLinux and Steam (Proton) make, then the program's folder and the prefix of each game set up in Lutris,
    /// wherever they are; as many as <paramref name="allowance"/> lets it read. A program named through one of Wine's
    /// drive links (z: is the whole disk) isn't followed.
    /// </summary>
    std::vector<std::filesystem::path> Find(const std::filesystem::path& home,
                                            MCGameFolder::MCSearchAllowance& allowance);

    /// <summary>
    /// The installs on the C: drive of the Wine or Proton prefix <paramref name="prefix"/>, within <paramref
    /// name="allowance"/>.
    /// </summary>
    std::vector<std::filesystem::path> FindInPrefix(const std::filesystem::path& prefix,
                                                    MCGameFolder::MCSearchAllowance& allowance);
}
