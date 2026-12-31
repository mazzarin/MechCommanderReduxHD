#pragma once

// Port-only (Redux HD): the files of a stranger's zip, of 1998's archives (.fst, and the .dpk its map editor wrote, which
// is one) and of a packet file (.pkk), in memory: what a map's package (logistics/MCMapPackage.h) and a mod
// (logistics/MCModPackage.h) are read by. Every size and place in them is checked before it's used. Only the standard
// library and other files as plain: the map editor builds it (MCEditor.vcxproj).

#include "lib/MCOptionalRef.h"

#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace MCPackedFiles
{
    struct MCPackedFile
    {
        std::string Path;
        std::vector<uint8_t> Bytes;
    };

    /// <summary>What a reader says of a file that isn't one of its kind, or holds too much: sentences.</summary>
    struct MCWords
    {
        std::string_view NotOne;
        std::string_view TooLarge;
    };

    inline constexpr std::string_view Damaged = "It's damaged.";
    /// <summary>Why <see cref="ZipOf"/> made none.</summary>
    inline constexpr std::string_view NoMemory = "There isn't enough memory to pack it.";

    /// <summary>What a package may still hold, unpacked.</summary>
    struct MCRoom
    {
        size_t Files = 0;
        uint64_t Bytes = 0;
    };

    /// <summary>A stranger's path as a message shows it: nothing in it but printable ASCII, and not too much.</summary>
    std::string Shown(std::string_view path);

    /// <summary>A zip in memory, being read.</summary>
    class MCZipIn
    {
    public:
        MCZipIn(std::span<const uint8_t> bytes, uint32_t mostEntries, MCWords words);
        ~MCZipIn();

        MCZipIn(const MCZipIn&) = delete;
        MCZipIn& operator=(const MCZipIn&) = delete;

        /// <summary>
        /// Finds its files, by their names; or what's wrong with one of them. With <paramref name="leftOut"/>, a file whose
        /// name can't be used is left out and told there, as <see cref="Shown"/> has it.
        /// </summary>
        std::optional<std::string> Look(MCOptionalRef<std::vector<std::string>> leftOut = std::nullopt);

        bool Has(std::string_view name) const { return _Files.contains(name); }
        std::vector<std::string> Names() const;
        /// <summary>The bytes file <paramref name="name"/> says it unpacks to; 0 without it.</summary>
        uint64_t SizeOf(std::string_view name) const;

        /// <summary>File <paramref name="name"/>, unpacked; none when it's over <paramref name="most"/> or damaged.</summary>
        std::optional<std::vector<uint8_t>> Unpack(std::string_view name, uint64_t most);

    private:
        struct MCPlace
        {
            uint32_t Index = 0;
            uint64_t Bytes = 0;
        };

        /// <summary>miniz's own, which its header alone knows.</summary>
        struct MCOpen;

        std::unique_ptr<MCOpen> _Open;
        uint32_t _MostEntries;
        MCWords _Words;
        std::map<std::string, MCPlace, std::less<>> _Files;
    };

    /// <summary>A zip of <paramref name="files"/>, in their order; none when there isn't the memory for it.</summary>
    std::optional<std::vector<uint8_t>> ZipOf(std::span<const MCPackedFile> files);

#pragma pack(push, 1)
    /// <summary>An entry of the directory an archive starts with, after the number of them.</summary>
    struct MCEntry
    {
        int32_t Offset;
        /// <summary>The bytes stored, and unpacked: the same when they aren't packed.</summary>
        int32_t Stored;
        int32_t Unpacked;
        std::array<char, 250> Name;
    };
#pragma pack(pop)

    static_assert(sizeof(MCEntry) == 0x106);

    /// <summary>
    /// The directory <paramref name="start"/> starts with, in an archive of <paramref name="whole"/> bytes; none when it
    /// isn't one.
    /// </summary>
    std::optional<std::vector<MCEntry>> DirectoryIn(std::span<const uint8_t> start, uint64_t whole);
    /// <summary>An archived file's path in small letters, with / between its folders.</summary>
    std::string PathOf(const MCEntry& entry);
    /// <summary>The files of an archive, unpacked, and taken from <paramref name="room"/>.</summary>
    std::expected<std::vector<MCPackedFile>, std::string> FilesIn(std::span<const uint8_t> archive, MCRoom& room,
                                                                  MCWords words);

    /// <summary>An archive on the disk, whose files are read as they're asked for.</summary>
    class MCArchive
    {
    public:
        /// <summary>The archive at <paramref name="path"/>; none when it can't be read.</summary>
        static std::optional<MCArchive> Open(const std::filesystem::path& path);

        /// <summary>The file at <paramref name="path"/>, as <see cref="PathOf"/> has it; none when it isn't there or is damaged.</summary>
        std::optional<std::vector<uint8_t>> Read(std::string_view path) const;
        /// <summary>Its files, by their paths: of two at one path the first, as the game finds it.</summary>
        const std::map<std::string, MCEntry, std::less<>>& Files() const { return _Files; }

    private:
        std::filesystem::path _Path;
        std::map<std::string, MCEntry, std::less<>> _Files;
    };

    /// <summary>
    /// The packets of packet file <paramref name="file"/>, unpacked, as the game reads them (lib/MCPacketFile.h); none when
    /// it isn't one, is damaged, or unpacks to more than <paramref name="most"/> bytes.
    /// </summary>
    std::optional<std::vector<std::vector<uint8_t>>> PacketsIn(std::span<const uint8_t> file, uint64_t most);
    /// <summary>A packet file of <paramref name="packets"/>, none of them packed.</summary>
    std::vector<uint8_t> PacketFileOf(std::span<const std::vector<uint8_t>> packets);
}
