#pragma once

// Port-only (Redux HD): the files the tests of the map editor's core read, write and compare.

#include "MCTest.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>

namespace MCEditorTestFiles
{
    /// <summary>A file's bytes, empty when it isn't there.</summary>
    inline std::string Bytes(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

    /// <summary>Writes a file, in a folder made for it where there is none.</summary>
    inline void WriteBytes(const std::filesystem::path& path, std::string_view bytes)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path, std::ios::binary);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }

    /// <summary>The files of <paramref name="folder"/> and the folders in it, by their paths there.</summary>
    inline std::map<std::string, std::string> FilesIn(const std::filesystem::path& folder)
    {
        std::map<std::string, std::string> files;

        for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
        {
            if (entry.is_regular_file())
            {
                files.emplace(entry.path().lexically_relative(folder).string(), Bytes(entry.path()));
            }
        }

        return files;
    }
}
