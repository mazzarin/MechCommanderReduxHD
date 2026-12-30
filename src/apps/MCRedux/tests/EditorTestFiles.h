#pragma once

// Port-only (Redux HD): the files the tests of the map editor's core read, write and compare.

#include "MCTest.h"

#include <sys/resource.h>

#include <algorithm>
#include <array>
#include <bit>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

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

    /// <summary>A saved game, or a room file, of <paramref name="packets"/>, each stored as it is.</summary>
    inline std::string SaveOf(const std::vector<std::string>& packets)
    {
        // A number that stands for its checksum, and the first packet's place, then each packet's.
        constexpr uint32_t Unchecked = 0xfeedface;
        std::string save;
        std::string data;
        const auto put = [&save](uint32_t number)
        {
            const auto bytes = std::bit_cast<std::array<char, sizeof(uint32_t)>>(number);
            save.append(bytes.data(), bytes.size());
        };

        const size_t start = (2 + packets.size()) * sizeof(uint32_t);
        put(Unchecked);
        put(static_cast<uint32_t>(start));

        for (const std::string& packet : packets)
        {
            put(static_cast<uint32_t>(start + data.size()));
            data += packet;
        }

        return save + data;
    }

    /// <summary>
    /// A unit's script of the map maker's own, which does nothing: <paramref name="head"/> after its first line, as the
    /// files it includes. A save reads it as the game does, so it's a whole one.
    /// </summary>
    inline std::string UnitScript(std::string_view head = {})
    {
        return std::string("module Lookout : integer;\n").append(head).append("code\n    return(0);\nendmodule.\n");
    }

    /// <summary>A file or folder without some of its owner's rights, for as long as this is there.</summary>
    class WithoutRights
    {
    public:
        WithoutRights(std::filesystem::path path, std::filesystem::perms rights)
            : _path(std::move(path)), _rights(rights)
        {
            std::filesystem::permissions(_path, _rights, std::filesystem::perm_options::remove);
        }

        ~WithoutRights()
        {
            std::error_code error;
            std::filesystem::permissions(_path, _rights, std::filesystem::perm_options::add, error);
        }

        WithoutRights(const WithoutRights&) = delete;
        WithoutRights& operator=(const WithoutRights&) = delete;

    private:
        std::filesystem::path _path;
        std::filesystem::perms _rights;
    };

    /// <summary>
    /// While this is there no file can be written past <paramref name="size"/> bytes: the rest of it isn't, as on a full
    /// disk.
    /// </summary>
    class FullDisk
    {
    public:
        explicit FullDisk(rlim_t size) : _handler(std::signal(SIGXFSZ, SIG_IGN))
        {
            getrlimit(RLIMIT_FSIZE, &_before);
            const rlimit now = {.rlim_cur = size, .rlim_max = _before.rlim_max};
            REQUIRE_EQ(setrlimit(RLIMIT_FSIZE, &now), 0);
        }

        ~FullDisk()
        {
            setrlimit(RLIMIT_FSIZE, &_before);
            static_cast<void>(std::signal(SIGXFSZ, _handler));
        }

        FullDisk(const FullDisk&) = delete;
        FullDisk& operator=(const FullDisk&) = delete;

    private:
        void (*_handler)(int);
        rlimit _before = {};
    };

    /// <summary>What <see cref="ObjectPlaces"/>'s lines of an objective's flag start with: its number in the game.</summary>
    inline constexpr std::string_view ObjectiveFlag = "654:";

    /// <summary>An object file's (.obj) records: where the first one's place in the file is, and a record's size.</summary>
    inline constexpr size_t ObjectsStartAt = 4;
    inline constexpr size_t ObjectSize = 11;
    /// <summary>Which of a record's numbers its vertex and its block are.</summary>
    inline constexpr size_t ObjectVertex = 3;
    inline constexpr size_t ObjectBlock = 4;

    /// <summary>
    /// Writes <paramref name="value"/> for one of the numbers of the <paramref name="object"/>th record of the object file
    /// <paramref name="bytes"/>.
    /// </summary>
    inline void PutInObject(std::string& bytes, size_t object, size_t number, int16_t value)
    {
        uint32_t first = 0;
        std::memcpy(&first, bytes.data() + ObjectsStartAt, sizeof(first));
        std::memcpy(bytes.data() + first + object * ObjectSize + number * sizeof(value), &value, sizeof(value));
    }

    /// <summary>
    /// The buildings and trees of the object file (.obj) <paramref name="bytes"/> in order: each one's number in the game, its
    /// block, its vertex there and how far it is from that in the view.
    /// </summary>
    inline std::vector<std::string> ObjectPlaces(const std::string& bytes)
    {
        std::vector<std::string> places;
        uint32_t first = 0;

        if (bytes.size() < ObjectsStartAt + sizeof(first))
        {
            return places;
        }

        std::memcpy(&first, bytes.data() + ObjectsStartAt, sizeof(first));

        for (size_t at = first; at + ObjectSize <= bytes.size(); at += ObjectSize)
        {
            // Its number, the two offsets, the vertex and the block; the last byte is its look.
            std::array<int16_t, 5> record{};
            std::memcpy(record.data(), bytes.data() + at, sizeof(record));
            places.push_back(std::format("{}: block {}, vertex {}, {}, {}", record[0], record[ObjectBlock],
                                         record[ObjectVertex], record[1], record[2]));
        }

        std::ranges::sort(places);
        return places;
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
