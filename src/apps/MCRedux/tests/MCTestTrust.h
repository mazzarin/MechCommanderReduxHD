#pragma once

#ifndef _WIN32

#include "../MCCertificates.h"
#include "MCScratchFolder.h"
#include "MCTestVariable.h"
#include "platform/MCUtf8Path.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

/// <summary>
/// Which authorities a test's program trusts, told as a player tells it, by the environment (MCCertificates.h). Not for
/// Windows, whose system has its own.
/// </summary>
namespace MCTestTls
{
    /// <summary>Trusts the authorities of <paramref name="pem"/> alone, for as long as this lasts.</summary>
    class MCTrusting
    {
    public:
        MCTrusting(const MCScratchFolder& folder, std::string_view pem)
            : _Variable(MCCertificates::FileVariable, Written(folder.Path() / "trusted.pem", pem))
        {
        }

    private:
        static std::string Written(const std::filesystem::path& path, std::string_view pem)
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file << pem;
            file.close();
            REQUIRE(file.good());
            return MCFileSystem::ToUtf8(path);
        }

        MCVariable _Variable;
    };
}

#endif
