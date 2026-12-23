#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-save.md, "The file"): a mission save's file: the campaign saves'
// container (MCPacketFile), a FIT header first, then its parts, each with a checksum of its own: a damaged one is left
// out and the rest still read, so a damaged battle never hides the campaign it was launched from.

class MCUpdateDisk;

struct MCMissionSaveFile
{
    /// <summary>The longest save file the game reads (OB-201): one that came out longer isn't written.</summary>
    static constexpr uint32_t MostBytes = 16 << 20;

    /// <summary>The header, a FIT's text: what LOAD GAME lists the save by.</summary>
    std::string Header;
    /// <summary>The parts by name, in the file's order.</summary>
    std::vector<std::pair<std::string, std::vector<uint8_t>>> Parts;
    /// <summary>The parts that were there and can't be read (Read's).</summary>
    std::vector<std::string> Damaged;
    /// <summary>
    /// What in the battle a load of it would refuse, as it was taken (MCMissionSave::Take): the saves' list never puts such
    /// a one over a good save.
    /// </summary>
    std::vector<std::string> Misfits;

    /// <summary>A part's bytes; none for one the file doesn't have, or has damaged.</summary>
    std::optional<std::span<const uint8_t>> Part(std::string_view name) const;
    /// <summary>A part's bytes as text.</summary>
    std::optional<std::string_view> Text(std::string_view name) const;
    void Add(std::string_view name, std::span<const uint8_t> bytes);
    void Add(std::string_view name, std::string_view text);

    /// <summary>Whether the header read is the one written (it has a checksum too).</summary>
    bool HeaderWhole() const;

    /// <summary>The whole file's bytes, to write; or what kept it from being made.</summary>
    std::expected<std::vector<uint8_t>, std::string> Pack() const;

    /// <summary>
    /// The file packed and put at <paramref name="path"/> whole: whatever stops it, the one there before is kept
    /// (PutBytesDurably). From any thread. False, the log told, when it isn't written.
    /// </summary>
    bool Write(const std::filesystem::path& path) const;
    /// <summary>The same on <paramref name="disk"/> (the tests').</summary>
    bool Write(MCUpdateDisk& disk, const std::filesystem::path& path) const;

    /// <summary>
    /// A file read back, its damaged parts named; an error for one that isn't a save at all. <paramref name="name"/> is
    /// the file's, for the log.
    /// </summary>
    static std::expected<MCMissionSaveFile, std::string> Read(std::string_view name, std::vector<uint8_t> bytes);
};
