#pragma once

// Port-only (Redux HD; the workspace's SPEC-mods.md, "Single player"): the mods in the Mods folder as the game has them:
// the player's list of them, what they make of the game's files, and the set each campaign plays with.

#include "logistics/MCModsFolder.h"
#include "logistics/MCModsSave.h"
#include "logistics/MCModsWords.h"

#include "gui/MCScreenChange.h"
#include "main/MCFanCampaign.h"
#include "platform/MCServices.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

class MCFitIniFile;

/// <summary>A set of mods together, ready to be played: a campaign keeps the one it was started or loaded with.</summary>
struct MCModSet
{
    /// <summary>Their names and versions, the top of the list first.</summary>
    std::vector<std::string> Names;
    std::vector<std::string> Versions;
    /// <summary>What each changes, in a report's words (MCModChanges::Fingerprint), in the same order.</summary>
    std::vector<std::string> Fingerprints;
    /// <summary>What tells it from another set (MCModsSave::PrintOf).</summary>
    std::string Print;
    /// <summary>A save's own, some of whose files are gone with the mod: Print is what it was saved with.</summary>
    bool Lacks = false;
    /// <summary>The set as a save keeps it (MCModsSave::Packed).</summary>
    std::vector<uint8_t> Packed;
    /// <summary>The game's files as it has them, by their paths, on the disk.</summary>
    MCAddedFiles Files;
};

/// <summary>What a save says of its mods in its campaign file (<see cref="MCMods::WriteSaveRecord"/>).</summary>
struct MCModsRecord
{
    std::string Print;
    std::vector<std::string> Names;
    std::vector<std::string> Versions;
    /// <summary>Its packet with the set's changes.</summary>
    int32_t Packet = 0;

    bool operator==(const MCModsRecord&) const = default;
};

/// <summary>
/// A campaign's start or load with mods, made ready off the game's thread: its set, and its save fitted to it where it was
/// played with another. Made by <see cref="MCMods::Open"/>.
/// </summary>
class MCModsOpening : public std::enable_shared_from_this<MCModsOpening>
{
public:
    /// <summary>Whether it's done. The game's thread's, asked each frame: it starts once the mods are read.</summary>
    bool Done();
    /// <summary>Waited for.</summary>
    void Finish();

    // Once done:
    /// <summary>The set to play with; none for no mods.</summary>
    std::shared_ptr<const MCModSet> Set;
    /// <summary>The save to load in place of the file's; none where that loads as it is.</summary>
    std::shared_ptr<const std::vector<uint8_t>> Image;
    std::vector<std::string> TakenOut;
    int64_t PaidBack = 0;
    /// <summary>Why it can't be, a sentence for the player; empty when it can.</summary>
    std::string Refused;

private:
    friend class MCMods;

    void Start();

    std::vector<uint8_t> _Save;
    bool _Listed = false;
    bool _Started = false;
    std::atomic<bool> _Done = false;
    std::jthread _Thread;
};

class MCMods
{
public:
    static MCMods& Game();

    /// <summary>The folder with Mods in it, in the game's folder's place (tests: that one is never written to).</summary>
    static void SetRootForTests(std::filesystem::path root);
    /// <summary>The folder with Mods in it.</summary>
    static std::filesystem::path Root();

    /// <summary>What else of the list's a mod disagrees with.</summary>
    struct MCClashNote
    {
        std::string Key;
        std::string Name;
        /// <summary>What both change: "the Machine Gun and C Machine Gun".</summary>
        std::string Things;
        /// <summary>Whether the other's are used, which is higher in the list.</summary>
        bool OthersUsed = false;

        bool operator==(const MCClashNote&) const = default;
    };

    enum class MCState
    {
        Reading,
        Read,
        /// <summary>It can't be read: <see cref="MCRow::Fault"/>.</summary>
        Damaged
    };

    /// <summary>A mod in the list.</summary>
    struct MCRow
    {
        /// <summary>Its folder's or zip's name, and whether it's a zip.</summary>
        std::string Key;
        bool IsZip = false;
        bool On = false;
        MCState State = MCState::Reading;
        std::string Fault;
        MCModPackage::MCFacts Facts;
        std::string Line;
        std::vector<MCModsRow> Page;
        std::vector<MCModPackage::MCLeftOut> LeftOut;
        std::vector<MCClashNote> Clashes;
        /// <summary>Another copy of it in the list plays in its place, a later version: that one's version.</summary>
        std::string LaterCopy;

        std::string Name() const { return Facts.Name.empty() ? Key : Facts.Name; }
        bool operator==(const MCRow&) const = default;
    };

    MCMods();
    ~MCMods();
    MCMods(const MCMods&) = delete;
    MCMods& operator=(const MCMods&) = delete;

    /// <summary>
    /// The list read as the game starts, its mods looked at when any is on; and whether the game closed the last time while
    /// it loaded with mods on.
    /// </summary>
    void Start();

    /// <summary>Looks at the Mods folder again, off the game's thread.</summary>
    void Look();
    /// <summary>What the look found taken in, once it's done. Each frame of MODS.</summary>
    void Update();
    /// <summary>Counted up as the rows change.</summary>
    uint32_t Revision() const { return _Revision; }
    /// <summary>Whether a look is under way.</summary>
    bool Looking() const { return _Job != nullptr; }

    const std::vector<MCRow>& Rows() const { return _Rows; }
    /// <summary>Files loose in Mods, and a mod's put in the game's own folder.</summary>
    const std::vector<std::string>& Loose() const { return _Loose; }
    const std::vector<std::string>& LooseInGame() const { return _LooseInGame; }
    /// <summary>Why the mods on can't be played; empty when they can.</summary>
    const std::string& Fault() const { return _Fault; }

    void SetOn(std::string_view key, bool on);
    /// <summary>Those of <paramref name="names"/> off.</summary>
    void TurnOff(std::span<const std::string> names);
    /// <summary>The mod at <paramref name="key"/> to place <paramref name="to"/> of the list.</summary>
    void Move(std::string_view key, size_t to);
    /// <summary>It just above <paramref name="other"/>, so that its changes are used where they differ.</summary>
    void MoveAbove(std::string_view key, std::string_view other);
    /// <summary>It into the system's Trash; false when it can't be.</summary>
    bool Remove(std::string_view named);

    /// <summary>Whether any is on in the list.</summary>
    bool AnyOn() const;
    /// <summary>The set of the list's mods on, once they're read (waited for); none without any.</summary>
    std::shared_ptr<const MCModSet> Wanted();
    /// <summary>When the player last changed the list; 0 for never.</summary>
    SDL_Time Changed() const;

    /// <summary>A new campaign's or a single mission's start, with the list's mods.</summary>
    static std::shared_ptr<MCModsOpening> Open();
    /// <summary>
    /// The load of <paramref name="save"/>, a save's file: with the mods it was played with, or (<paramref name="listed"/>)
    /// the list's.
    /// </summary>
    static std::shared_ptr<MCModsOpening> Open(std::vector<uint8_t> save, bool listed);

    /// <summary>
    /// A change of screen's piece: once <paramref name="opening"/> is done, the game's data changed to package
    /// <paramref name="package"/>'s, or to the game's own with its mods (MCFanCampaign::ChangePiece). A fan campaign plays
    /// without mods.
    /// </summary>
    static MCScreenChange::MCPiece ChangePiece(std::optional<std::string> package,
                                               const std::shared_ptr<MCModsOpening>& opening,
                                               std::vector<MCScreenChange::MCPiece> then,
                                               std::function<void(const std::string&)> refused);

    /// <summary>
    /// The record of <paramref name="set"/> in a save's campaign file, whose set is packet <paramref name="packet"/> of it
    /// (0 in a battle's own settings, whose campaign has it). Nothing without mods: such a save is as it was.
    /// </summary>
    static void WriteSaveRecord(MCFitIniFile& file, const std::shared_ptr<const MCModSet>& set, int32_t packet);
    static std::optional<MCModsRecord> ReadSaveRecord(MCFitIniFile& file);
    /// <summary>The same of a save's file; none when it can't be read.</summary>
    static std::optional<MCModsRecord> RecordIn(std::span<const uint8_t> save);
    /// <summary>The set's packet of a save made now; none without mods.</summary>
    static const std::vector<uint8_t>* PacketToSave();

    /// <summary>
    /// A start or load with mods begun, or over: the game closing in between is told at its next start. Nothing without mods.
    /// </summary>
    static void LoadBegins(const MCModSet& set);
    static void LoadEnds();
    /// <summary>The mods that were on as the game closed while it loaded; told once.</summary>
    std::vector<std::string> TakeClosedWith() { return std::exchange(_ClosedWith, {}); }

    /// <summary>A sentence naming a set's mods: "Machine Guns and Aerospace Mod".</summary>
    static std::string NamesText(std::span<const std::string> names);

private:
    friend class MCModsOpening;

    struct MCKept;
    struct MCJob;

    void Begin();
    void TakeIn();
    void Settle();
    void Save();
    MCRow* Find(std::string_view key);
    void ListChanged();

    std::vector<MCRow> _Rows;
    std::vector<std::string> _Loose;
    std::vector<std::string> _LooseInGame;
    std::string _Fault;
    std::shared_ptr<const MCModSet> _Set;
    /// <summary>The game without mods, opened at the first look.</summary>
    std::shared_ptr<const MCModBase> _Base;
    /// <summary>What was read of each mod, for as long as it stays as it was.</summary>
    std::map<std::string, std::shared_ptr<const MCKept>, std::less<>> _Kept;
    std::unique_ptr<MCJob> _Job;
    /// <summary>The list changed since the look under way began.</summary>
    bool _Again = false;
    uint32_t _Revision = 0;
    std::vector<std::string> _ClosedWith;
    std::weak_ptr<MCModsOpening> _Opening;
};
