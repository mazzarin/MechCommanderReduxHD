#pragma once

// Standard headers and the signed files' only: the shared installer (apps/MCInstaller) is built with none of the
// content's code.
#include "lib/MCSha256.h"
#include "update/MCHttpTransfer.h"
#include "update/MCKeyList.h"
#include "update/MCReleaseHosts.h"
#include "update/MCSignedFile.h"

#include <chrono>

/// <summary>
/// Port-only: the shared installer's work (SPEC-install-and-updates.md's The shared installer), whichever shape it's
/// built in (apps/MCInstaller): finding the current release's Windows setup or Mac package, downloading it and checking
/// it. Nothing it hands on to be run is unchecked: only <see cref="Fetch"/> makes the <see cref="MCChecked"/> a place
/// runs.
///
/// Frozen, as an installer already shared never changes: the two addresses, the files' names, the payload types,
/// <c>windows.json</c>'s and <c>mac.json</c>'s fields and the key list's. A later one may add fields, never one an
/// installer must understand: that goes in the setup, which is always the newest.
/// </summary>
namespace MCCurrentSetup
{
    /// <summary>The files read at each address: the key list, and the one naming the current setup.</summary>
    constexpr std::string_view KeyListName = MCReleaseHosts::KeyListName;
    constexpr std::string_view SetupName = "windows.json";
    /// <summary>
    /// <c>windows.json</c>'s payload type, signed by a release key: its own, so nothing else signed passes for it.
    /// </summary>
    constexpr std::string_view SetupType = "application/vnd.mechcommander-redux.windows+json";
    /// <summary>The Mac's file naming the current package, under a payload type of its own as Windows' is.</summary>
    constexpr std::string_view MacSetupName = "mac.json";
    constexpr std::string_view MacSetupType = "application/vnd.mechcommander-redux.mac+json";
    /// <summary>The installer's folder on the downloads Worker (MCReleaseHosts::Downloads).</summary>
    constexpr std::string_view WorkerFolder = "installer/v1";
    /// <summary>The most addresses <c>windows.json</c> may give for the setup.</summary>
    constexpr size_t MaxUrls = 16;

    /// <summary>The system an installer is for: each reads a file of its own naming its setup.</summary>
    enum class MCSystem : uint8_t
    {
        Windows,
        Mac,
    };

    /// <summary>A system's file naming its setup, and the file's payload type.</summary>
    struct MCList
    {
        std::string_view Name;
        std::string_view Type;
    };

    constexpr MCList ListOf(MCSystem system)
    {
        return system == MCSystem::Mac ? MCList{.Name = MacSetupName, .Type = MacSetupType}
                                       : MCList{.Name = SetupName, .Type = SetupType};
    }

    /// <summary>
    /// <c>windows.json</c> or <c>mac.json</c>: the setup of the release every copy takes, never of one rolling out.
    /// </summary>
    struct MCSetup
    {
        uint64_t Format = 0;
        /// <summary>The release's number: none below the key list's lowest is taken.</summary>
        uint64_t Release = 0;
        /// <summary>Where the setup is, tried in turn.</summary>
        std::vector<std::string> Urls;
        uint64_t Size = 0;
        MCSha256::MCDigest Sha256{};

        bool operator==(const MCSetup&) const = default;
    };

    /// <summary><c>windows.json</c>'s payload, or <c>mac.json</c>'s (<paramref name="system"/>'s: its name for errors).</summary>
    std::expected<MCSetup, std::string> ReadSetup(std::string_view payload, MCSystem system = MCSystem::Windows);

    /// <summary>The payload as the release script writes it (the tests make files with it).</summary>
    std::string SetupPayload(const MCSetup& setup);

    /// <summary>
    /// The setup <paramref name="setup"/> (<paramref name="system"/>'s file) names, once the key list
    /// <paramref name="keyList"/> is signed by one of <paramref name="rootKeys"/> and of an issue no lower than
    /// <paramref name="lowestKeyListIssue"/>, the file by a release key the list names under its system's payload type,
    /// and its release is no lower than the list's lowest.
    /// </summary>
    /// <returns>The setup, or why it isn't taken.</returns>
    std::expected<MCSetup, std::string> Check(std::string_view keyList, std::string_view setup,
                                              std::span<const MCSignedFile::MCPublicKey> rootKeys,
                                              uint64_t lowestKeyListIssue, MCSystem system = MCSystem::Windows);

    /// <summary>
    /// The slowest a file may come: at least <c>Bytes</c> in each <c>Within</c>. A host slower than this is passed over
    /// for the next address, as one that stops sending is: a trickle would otherwise hold the installer for days.
    /// </summary>
    struct MCPace
    {
        uint64_t Bytes = 64 << 10;
        std::chrono::milliseconds Within = std::chrono::minutes(1);
    };

    /// <summary>Where an installer looks, and whose key list it takes.</summary>
    struct MCFrom
    {
        /// <summary>Whose file it reads, and whose setup it fetches.</summary>
        MCSystem System = MCSystem::Windows;
        /// <summary>The folders holding the two files, tried in turn.</summary>
        std::vector<std::string> Addresses;
        std::vector<MCSignedFile::MCPublicKey> RootKeys;
        /// <summary>The lowest key list issue taken (MCReleaseHosts::LowestKeyListIssue).</summary>
        uint64_t LowestKeyListIssue = 0;
        MCPace Slowest;
        /// <summary>
        /// The waits before each time it goes round the addresses again, when none could be reached or had the file: a
        /// connection lost for a moment is back by then, and the player never hears of it.
        /// </summary>
        std::vector<std::chrono::milliseconds> Waits;
        /// <summary>
        /// No round starts once it has been this long since something first failed: a network that swallows what's sent
        /// takes half a minute to fail at each address, and a player kept waiting through four rounds of that would
        /// think it hung.
        /// </summary>
        std::chrono::milliseconds MostWaiting = std::chrono::seconds(20);
    };

    /// <summary>
    /// What every installer for <paramref name="system"/> is built with: MCReleaseHosts' Worker, then GitHub's latest
    /// release, its root keys and its lowest key list issue.
    /// </summary>
    MCFrom BuiltIn(MCSystem system);

    /// <summary>What went wrong, the later ones telling the player more: of several failures the furthest is shown.</summary>
    enum class MCProblem : uint8_t
    {
        /// <summary>The host couldn't be reached, or the connection to it was lost.</summary>
        Unreachable,
        /// <summary>
        /// No secure connection to the host could be made: the PC's date is wrong, or something between reads what's sent.
        /// </summary>
        Insecure,
        /// <summary>The host answered, but not with the file (404, 500).</summary>
        Refused,
        /// <summary>What came isn't ours: its signature, release, size or hash is wrong. It was never run.</summary>
        NotOurs,
        /// <summary>The disk is full.</summary>
        NoRoom,
        /// <summary>The download can't be written or held (the reason says why).</summary>
        NotSaved,
        /// <summary>
        /// The system won't run the setup (the reason says what of it: on Windows Smart App Control, its antivirus, a
        /// policy).
        /// </summary>
        Blocked,
        /// <summary>The setup didn't start for another reason.</summary>
        NotStarted,
        /// <summary>The player stopped it.</summary>
        Stopped,
    };

    struct MCFailure
    {
        MCProblem Problem = MCProblem::Unreachable;
        /// <summary>The cause, for <see cref="Line"/> where the player can use it, else for the tests alone.</summary>
        std::string Reason;
    };

    /// <summary>
    /// The line <paramref name="system"/>'s window says of <paramref name="failure"/> (empty for one the player stopped).
    /// </summary>
    std::string Line(const MCFailure& failure, MCSystem system);

    /// <summary>What a place holds once nothing can change it.</summary>
    struct MCHeld
    {
        uint64_t Size = 0;
        MCSha256::MCDigest Sha256{};
    };

    /// <summary>Where the setup is downloaded (apps/MCInstaller/MCSetupPlace.h; the tests' own).</summary>
    class MCPlace
    {
    public:
        virtual ~MCPlace() = default;

        /// <summary>A new, empty download; one before it, which failed, goes.</summary>
        virtual std::expected<void, MCFailure> Start() = 0;

        virtual std::expected<void, MCFailure> Write(std::span<const char> bytes) = 0;

        /// <summary>
        /// Ends the writing, and holds the download so nothing can change, move or delete it for as long as the place
        /// lives (or until it starts another).
        /// </summary>
        /// <returns>What is held, read back through the hold.</returns>
        virtual std::expected<MCHeld, MCFailure> Hold() = 0;
    };

    /// <summary>How far along it is: nothing to download known yet (0 of 0), then the setup's bytes.</summary>
    struct MCProgress
    {
        uint64_t Done = 0;
        uint64_t Total = 0;
    };

    /// <summary>Told as it goes, on the thread fetching; false stops it.</summary>
    using MCTold = std::function<bool(const MCProgress&)>;

    /// <summary>A setup held in <see cref="Place"/> that's the one <c>windows.json</c> names: only <see cref="Fetch"/> makes one.</summary>
    class MCChecked
    {
    public:
        const MCSetup& Setup() const { return _Setup; }

        /// <summary>Whether it's the download <paramref name="place"/> holds.</summary>
        bool In(const MCPlace& place) const { return &_Place.get() == &place; }

    private:
        friend std::expected<MCChecked, MCFailure> Fetch(MCHttpSource::MCGet& get, MCPlace& place, const MCFrom& from,
                                                         const MCTold& told);

        MCChecked(const MCPlace& place, MCSetup setup) : _Place(place), _Setup(std::move(setup)) {}

        std::reference_wrapper<const MCPlace> _Place;
        MCSetup _Setup;
    };

    /// <summary>
    /// Downloads the current setup into <paramref name="place"/> through <paramref name="get"/>: at each of
    /// <paramref name="from"/>'s addresses in turn, the key list and its system's file, checked (<see cref="Check"/>),
    /// then the setup from each address it gives, held and checked against its size and hash. An address that doesn't
    /// answer, or answers with something that fails its check, passes to the next; so does one whose setup none of its
    /// addresses gave. With none left it goes round again after each of <paramref name="from"/>'s waits,
    /// unless what went wrong is what came, the player's stop or this computer's.
    /// </summary>
    /// <returns>The setup checked, or what went wrong (of several, the furthest along: <see cref="MCProblem"/>).</returns>
    std::expected<MCChecked, MCFailure> Fetch(MCHttpSource::MCGet& get, MCPlace& place, const MCFrom& from,
                                              const MCTold& told);

    /// <summary>
    /// The arguments of the command line <paramref name="commandLine"/>, all after the program's name as Windows reads it
    /// (quoted or not), untouched, their leading space included: they're the setup's, so an option this installer doesn't
    /// know reaches the setup that does.
    /// </summary>
    std::wstring_view Arguments(std::wstring_view commandLine);

    /// <summary>
    /// Whether <paramref name="arguments"/> (<see cref="Arguments"/>) ask for a silent install, <c>/SILENT</c> or
    /// <c>/VERYSILENT</c> in any case, as Inno's setups read them: nobody may be there to answer a failure, so the
    /// installer ends rather than wait. All it ever reads of them.
    /// </summary>
    bool Silent(std::wstring_view arguments);

    /// <summary>
    /// The least time an installer's window is up before it hands over to the setup or Installer: however fast the
    /// download, the player sees it (you, 18 Dec: "on screen for a few seconds, 3-5sec").
    /// </summary>
    constexpr std::chrono::seconds ShownAtLeast{4};

    /// <summary>
    /// What the window's bar shows of <paramref name="done"/> of <paramref name="total"/>, <paramref name="shown"/> after
    /// the window came up: never ahead of <see cref="ShownAtLeast"/>'s pace, so it fills steadily however fast the
    /// download, and is full when the handover comes.
    /// </summary>
    uint64_t Paced(uint64_t done, uint64_t total, std::chrono::steady_clock::duration shown);

    /// <summary>Waits until <paramref name="until"/>, or until <paramref name="going"/> says to stop (a cancel).</summary>
    void HoldUntil(std::chrono::steady_clock::time_point until, const std::function<bool()>& going);
}
