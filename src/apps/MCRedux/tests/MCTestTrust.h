#pragma once

#include "../MCCertificates.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "platform/MCUtf8Path.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

/// <summary>
/// Which authorities curl trusts in a test (CurlTests.cpp, WebSocketTests.cpp), told as a player tells it, by the
/// environment. Not for Windows, which has no curl.
/// </summary>
namespace MCTestTls
{
    /// <summary>A variable of the environment for as long as this lasts, then as it was.</summary>
    class MCVariable
    {
    public:
        MCVariable(const char* name, const std::string& value) : _Name(name)
        {
            if (const char* const before = std::getenv(name); before != nullptr)
            {
                _Before = before;
            }

            REQUIRE(setenv(name, value.c_str(), 1) == 0);
        }

        MCVariable(const MCVariable&) = delete;
        MCVariable& operator=(const MCVariable&) = delete;

        ~MCVariable() { CHECK((_Before ? setenv(_Name, _Before->c_str(), 1) : unsetenv(_Name)) == 0); }

    private:
        const char* _Name;
        std::optional<std::string> _Before;
    };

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
