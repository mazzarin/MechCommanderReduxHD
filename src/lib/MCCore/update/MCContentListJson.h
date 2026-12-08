#pragma once

#include "update/MCContentList.h"
#include "update/MCUpdateJson.h"

/// <summary>
/// Port-only (Redux HD): the fan campaigns' packages (update/MCContentList.h's MCPackage) as JSON, as the content list
/// and the installed record (update/MCInstalled.h) both hold them: kept apart so MCContentList.h needs no JSON library.
/// </summary>
namespace MCContentList
{
    /// <summary>
    /// Writes <paramref name="packages"/> into <paramref name="object"/>'s <c>packages</c>: when there are any, or with
    /// <paramref name="evenNone"/> an empty one (a record that knows its release lists none, MCInstalled's PackagesKnown).
    /// </summary>
    void WritePackages(MCUpdateJson::MCJson& object, const std::vector<MCPackage>& packages, bool evenNone = false);

    /// <summary>
    /// Whether <paramref name="object"/> has a <c>packages</c>, empty or not: a record a version before the packages
    /// wrote has none (MCInstalled's PackagesKnown).
    /// </summary>
    bool HasPackages(const MCUpdateJson::MCJson& object);

    /// <summary>
    /// The packages <paramref name="object"/>'s <c>packages</c> holds (none without it), each id one a package can
    /// have, and once. Inside an MCUpdateJson::Read: a rule broken throws.
    /// </summary>
    std::vector<MCPackage> ReadPackages(const MCUpdateJson::MCJson& object);
}
