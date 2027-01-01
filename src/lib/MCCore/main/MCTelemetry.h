#pragma once

#include "platform/MCIceLink.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <source_location>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

class MCUpdateDisk;

namespace MCInstalled
{
    struct MCRecord;
}

// Port-only (the personal build): reports of the player's computer, how smoothly the game runs on it (frame times, what
// fell back to keep up), its settings and its crashes, under the copy's random ID, sent to the project's own server (a Cloudflare Worker) for the performance targets; PLAN.md's "Telemetry"
// has the design. A backend the app sets before the game starts (the Mac app's, apps/MCRedux/MCTelemetryMac.mm;
// Windows', MCTelemetryWin.cpp; Linux's, MCTelemetryLinux.cpp) reads the machine and sends; this keeps the player's consent, measures the play, keeps
// the black box and makes the reports. Nothing is sent before the player has seen the notice or answered the question
// (the main menu shows it: logistics/MCReportsNotice.h), nor while REPORTS (HD OPTIONS) is off, what waited to go as it
// was turned off included; a build without a backend (upstream, the tests) sends nothing.
//
// Reports: a multiplayer match's at its end (port-only, Redux HD: with its network's part: the round trips to the host,
// or to each guest, a guest's way to the host and how long its move orders took; never who, where or which room); an
// internet game's link's as it ends (opened or not); a file the campaign's
// load refused, as it does (why, and what was read of it: never its name); a player kept out of this host's room as
// their game's data differ (the game's own files that do, by their game paths, and each game's release); single-player
// missions at the end of each qualifying play, with any pending tally under the build it came from (port-only, Redux HD:
// a match's or missions' report also has the menus' frame times since the last one); an open report
// once a run when the main menu or multiplayer room appears and reporting is enabled; a
// crash's at the next start, or a game's that ended on an error box of its own (its code and where in the game's code it
// came from, never its words, which name files), with the black box: the last moments' state and events (the match's
// phases, its messages by type and size, players lost, loads refused), kept in a file mapped into memory so a crash
// leaves it behind. Port-only (Redux HD): a frame log the player made with FRAME LOG's key, once the battle is over
// (main/MCFrameRecording), without the labels under the mouse, which can name a player. Play under two minutes counts for nothing. No name, path (but a
// game data file's in the game, "data\terrain\m0101.fit") or address is in any report; the copy's random ID (made while REPORTS is on, dropped when it goes off) lets one copy's reports be
// followed across updates. Everything runs on the main thread: the backend's replies wait for the next frame.

/// <summary>REPORTS (PREFS' "Reports", HD OPTIONS): 1 sends reports once the player has seen what they hold.</summary>
extern int GReports;

namespace MCTelemetry
{
    /// <summary>
    /// The reports' format, sent in each as <c>v</c>. A field added keeps it (the server keeps the fields it knows).
    /// The player sees the notice or question once, whatever the version: a later one never brings it back.
    /// </summary>
    inline constexpr int32_t ReportVersion = 1;

    /// <summary>The computer, as the backend reads it.</summary>
    struct MCMachine
    {
        /// <summary>"mac" or "windows".</summary>
        std::string Platform;
        /// <summary>The game's version, as shown ("0.2.1 (468)").</summary>
        std::string AppVersion;
        /// <summary>The computer's model: "MacBookAir10,1", "Dell Inc. Inspiron 5593".</summary>
        std::string Model;
        /// <summary>The processor's name: "Apple M1".</summary>
        std::string Cpu;
        /// <summary>Its performance and efficiency cores (no efficiency cores: all are performance cores).</summary>
        int32_t PerformanceCores = 0;
        int32_t EfficiencyCores = 0;
        /// <summary>The graphics chip's cores, where the system says (Apple's); 0 when not known.</summary>
        int32_t GpuCores = 0;
        /// <summary>Memory, in whole GB.</summary>
        int32_t MemoryGb = 0;
        /// <summary>The system's version: "26.5", "10.0.22631".</summary>
        std::string System;
    };

    /// <summary>How the computer is running now: its heat and its power.</summary>
    struct MCPower
    {
        /// <summary>The system's thermal state: 0 nominal, 1 fair, 2 serious, 3 critical (throttled).</summary>
        int32_t Thermal = 0;
        /// <summary>On battery.</summary>
        bool Battery = false;
        /// <summary>Low Power Mode or battery saver.</summary>
        bool LowPower = false;
    };

    /// <summary>
    /// Port-only (Redux HD): the processor time used so far, from any start: only the difference of two readings says
    /// something (<see cref="Since"/>). Each none where the system isn't asked or doesn't say. Windows counts both by who
    /// runs as its clock ticks (15.6 ms on the HP, 23 Dec): true over a long frame to a tick or so, and no more exact.
    /// </summary>
    struct MCProcessorTimes
    {
        /// <summary>The whole computer's, all its processors together.</summary>
        struct MCComputer
        {
            /// <summary>Spent on any program's work, and in all.</summary>
            std::chrono::nanoseconds Busy{};
            std::chrono::nanoseconds Capacity{};
        };

        /// <summary>The calling thread's own.</summary>
        std::optional<std::chrono::nanoseconds> Thread;
        std::optional<MCComputer> Computer;

        /// <summary>What was used since <paramref name="start"/>: each that both readings have.</summary>
        MCProcessorTimes Since(const MCProcessorTimes& start) const;
    };

    /// <summary>A crash, as the system recorded it: what failed and the failing thread's frames, with no paths.</summary>
    struct MCCrash
    {
        /// <summary>The exception: "EXC_BAD_ACCESS SIGSEGV KERN_INVALID_ADDRESS at 0x0".</summary>
        std::string What;
        /// <summary>The failing thread's frames, innermost first: "MechCommander Redux +0x1a2b3c MCFoo::Bar + 52".</summary>
        std::vector<std::string> Frames;
        /// <summary>
        /// Port-only (Redux HD): the calls that led to an error box of the game's own (<see cref="MCBackend::Stack"/>), whose
        /// place alone is its frames; none for a crash, whose frames are its calls.
        /// </summary>
        std::vector<std::string> Calls;
    };

    /// <summary>Port-only (Redux HD): a run that ended with no crash recorded, as its black box has it.</summary>
    struct MCRunEnd
    {
        /// <summary>When it started, and when it was last known to run (seconds since 1970).</summary>
        int64_t Started = 0;
        int64_t Alive = 0;
        /// <summary>Its process (<see cref="MCBackend::Process"/>).</summary>
        uint32_t Process = 0;

        /// <summary>It ended as it started: the start after it waits a moment for the answer, and may end so too.</summary>
        bool Starting = false;

        /// <summary>
        /// How many more times its record is looked for, at <paramref name="now"/>: it may still be to come of a run that
        /// ended lately.
        /// </summary>
        int Looks(int64_t now) const;
    };

    /// <summary>
    /// Port-only (Redux HD): a run that ended no longer ago than <see cref="RecentEnd"/> may still get its record: the
    /// backends look for it again each <see cref="RecordLook"/>, <see cref="RecordLooks"/> times at most; for one that
    /// ended as it started <see cref="StartLooks"/>, within the wait of the start after it.
    /// </summary>
    inline constexpr std::chrono::seconds RecentEnd{60};
    inline constexpr std::chrono::seconds RecordLook{1};
    inline constexpr int RecordLooks = 10;
    inline constexpr int StartLooks = 1;

    /// <summary>Port-only (Redux HD): what the system knows of how such a run ended.</summary>
    struct MCEnding
    {
        /// <summary>Its own record of it, if it kept one.</summary>
        std::optional<MCCrash> Record;
        /// <summary>The computer was shut down, or the player signed out, with the game open: no fault of the game's.</summary>
        bool ComputerEnded = false;
    };

    /// <summary>What the app gives the reports: the machine, the clock, the sending and the black box's file.</summary>
    class MCBackend
    {
    public:
        virtual ~MCBackend() = default;

        /// <summary>The computer (read once a run).</summary>
        virtual MCMachine Machine() = 0;

        /// <summary>Its heat and power now (read every few seconds of play).</summary>
        virtual MCPower Power() = 0;

        /// <summary>The countries the system's settings name: its region's, its time zone's (two-letter codes).</summary>
        virtual std::vector<std::string> LocalCountries() = 0;

        /// <summary>Now, in seconds since 1970 (UTC).</summary>
        virtual int64_t Now() = 0;

        /// <summary>
        /// The time the computer has been awake, from any start: play's frames are timed by it, so a frame across the
        /// machine asleep counts only its waking part. The Mac's and Windows' backends read their systems' clocks that
        /// stop in sleep; this one doesn't there, but does on Linux, whose backend uses it.
        /// </summary>
        virtual std::chrono::nanoseconds Awake() { return std::chrono::steady_clock::now().time_since_epoch(); }

        /// <summary>
        /// Port-only (Redux HD): the processor time used so far, by the game's thread (which calls this) and by the whole
        /// computer: read at each frame's start, so it must cost next to nothing (0.0002 and 0.0013 ms on the HP).
        /// </summary>
        virtual MCProcessorTimes ProcessorTimes() { return {}; }

        /// <summary>
        /// Port-only (Redux HD): the name of the graphics adapter that drives the primary display, for a game the CPU
        /// draws, whose renderer names none; empty where the system isn't asked.
        /// </summary>
        virtual std::string Adapter() { return {}; }

        /// <summary>
        /// Sends <paramref name="body"/> to the server's <paramref name="path"/> (a GET when empty, else a POST of
        /// JSON), and calls <paramref name="done"/> with the HTTP status (0: no answer) and the reply, from any thread.
        /// Once <paramref name="withdrawn"/> (the player turned REPORTS off), no more of it leaves the computer, whether it
        /// waits its turn, is connecting or is on its way: it's answered with 0.
        /// </summary>
        virtual void Request(std::string path, std::string body, std::stop_token withdrawn,
                             std::function<void(int32_t status, std::string reply)> done) = 0;

        /// <summary>
        /// The black box's file, <paramref name="size"/> bytes mapped into memory with what the last run left in it,
        /// or empty when it can't be (the black box then lives in memory, and a crash takes it).
        /// </summary>
        virtual std::span<std::byte> MapBlackBox(size_t size) = 0;

        /// <summary>
        /// Port-only (Redux HD): has the black box written to the disk, off the game's thread: a computer that stops takes
        /// what the system hadn't written of it yet, minutes of it on Windows.
        /// </summary>
        virtual void KeepBlackBox() {}

        /// <summary>The crash the system recorded for the run that started at <paramref name="started"/>, if any.</summary>
        virtual std::optional<MCCrash> Crash(int64_t started) = 0;

        /// <summary>Port-only (Redux HD): this process's number, by which the system's records name it (0: not said).</summary>
        virtual uint32_t Process() { return 0; }

        /// <summary>
        /// Port-only (Redux HD): whether the system ends this process with the program that started it, as MechCommander
        /// Online's launcher has it.
        /// </summary>
        virtual bool EndsWithStarter() { return false; }

        /// <summary>
        /// Port-only (Redux HD): what the system knows of <paramref name="run"/>, which ended with no
        /// <see cref="Crash"/>, given to <paramref name="done"/> from any thread: the system's records are slow to read
        /// and may come some seconds after the end, so never waited for on the game's.
        /// </summary>
        virtual void LastEnding(const MCRunEnd& run, std::function<void(MCEnding)> done)
        {
            static_cast<void>(run);
            done({});
        }

        /// <summary>
        /// Port-only (Redux HD): the calling thread's stack as <see cref="Crash"/> gives a crash's frames (a module's name
        /// and offset, no paths), the innermost first, for an error box, which leaves the system nothing; empty where the
        /// system says none. Each is the call itself, as an error box's never returns.
        /// </summary>
        virtual std::vector<std::string> Stack() { return {}; }

        /// <summary>Port-only (Redux HD): the calling thread is the game's: <see cref="GameStack"/> looks at it.</summary>
        virtual void WatchGame() {}

        /// <summary>
        /// Port-only (Redux HD): the game's thread's stack, as <see cref="Stack"/> gives one, asked from another thread: what
        /// a frozen game is doing. It stops the game for the time a copy of its stack takes, and no longer; empty where the
        /// system doesn't say.
        /// </summary>
        virtual std::vector<std::string> GameStack() { return {}; }
    };

    /// <summary>What the main menu shows the player once: nothing, the notice, or the question.</summary>
    enum class MCPrompt : uint8_t
    {
        None,
        /// <summary>Reports are sent: the notice says what, as anonymous, and how to turn them off (OK).</summary>
        Notice,
        /// <summary>
        /// The notice, naming the reports' random ID rather than calling them anonymous: where the law counts a lasting
        /// ID as personal data but wants no consent first (the UK, Switzerland).
        /// </summary>
        NoticeWithId,
        /// <summary>Send reports? (OK or CANCEL: the law where the player is wants consent first.)</summary>
        Ask,
    };

    /// <summary>How an internet game's link ended (platform/MCIceTransport.h), for its report.</summary>
    enum class MCLinkEnd : uint8_t
    {
        /// <summary>Unopened: the service has no such game (a guest's link).</summary>
        NoGame,
        /// <summary>Unopened: the host never answered (full, not hosting, or gone; a guest's link).</summary>
        Unanswered,
        /// <summary>Unopened: the guest left the service (a host's link).</summary>
        GuestLeft,
        /// <summary>Unopened: both ends answered, and ICE found no path in time.</summary>
        NoPath,
        /// <summary>Unopened: ICE found a path, and the encrypted channel never opened over it.</summary>
        NoChannel,
        /// <summary>The other end closed it.</summary>
        Closed,
        /// <summary>It broke open: the other end stopped answering (its game or its network gone).</summary>
        Lost,
        /// <summary>This end closed it: nothing used it any more.</summary>
        Unused,
        /// <summary>This end cut it: the other end sent what this game can't take (a flood, or not its frames).</summary>
        CutOff,
        /// <summary>This end's transport went: the game left the internet game, or quit.</summary>
        Left,
    };

    /// <summary>An internet game's link as it ended: never an address, a code or a name.</summary>
    struct MCLink
    {
        /// <summary>This game opened it, joining (a guest), or answered it (the host).</summary>
        bool Guest = false;
        bool Opened = false;
        /// <summary>The path it opened on.</summary>
        MCIceLink::Path Path = MCIceLink::Path::None;
        /// <summary>Until it opened (opened), or until it ended (not).</summary>
        std::chrono::milliseconds Setup{0};
        /// <summary>How long it was open.</summary>
        std::chrono::milliseconds Open{0};
        MCIceLink::Traffic Carried;
        /// <summary>The kinds of address this end offered, and the other end.</summary>
        MCIceLink::Offered Here;
        MCIceLink::Offered There;
        MCLinkEnd End = MCLinkEnd::Left;
    };

    /// <summary>
    /// Port-only (Redux HD): how a guest's game reaches its match's host (MCSessionManager::RouteToHost), for the match's
    /// report: the kind alone, never an address.
    /// </summary>
    enum class MCMatchRoute : uint8_t
    {
        /// <summary>Not known, or a host's own: the report says nothing of it.</summary>
        Unknown,
        /// <summary>A launcher's relay (MechCommander Online's), joined at this computer's own address.</summary>
        Launcher,
        /// <summary>An internet game's link of ours, straight between the two computers.</summary>
        Direct,
        /// <summary>An internet game's link of ours through a relay, or through our service (its WebSocket).</summary>
        Relay,
        /// <summary>This network, or an address the player gave.</summary>
        Network,
    };

    /// <summary>Why the campaign's load refused a file (main/MCLogistics.h's LoadCampaign), for its report.</summary>
    enum class MCLoadRefusal : uint8_t
    {
        /// <summary>A refusal the load names no reason for.</summary>
        Other,
        /// <summary>The file couldn't be opened: not there, or the system refused it.</summary>
        Unopened,
        /// <summary>It isn't a packet file, or its first packet (the save's settings) isn't in it.</summary>
        NotPacked,
        /// <summary>Its first packet doesn't open as the save's settings.</summary>
        Unreadable,
        /// <summary>Its mission number is past the campaign's end, or below 0.</summary>
        MissionPast,
        /// <summary>It names no mission, and none was set: no scenario to open.</summary>
        NoMission,
        /// <summary>Its mission number is the campaign's end itself, which picks no scenario.</summary>
        CampaignEnd,
        /// <summary>A component entry (its block, its id or its count) didn't read: the record's At says which.</summary>
        Components,
        /// <summary>The mission's results (its .pkk), which a load after a mission applies, couldn't be opened.</summary>
        NoResults,
        /// <summary>A mission save (save/MCMissionSave.h): its fan campaign isn't installed.</summary>
        NeedsPackage,
        /// <summary>Its campaign, as it was at the launch, wouldn't load.</summary>
        Campaign,
        /// <summary>Its battle isn't one to go on with: a later build's, damaged, its map changed, or it didn't go back.</summary>
        BattleLater,
        BattleDamaged,
        BattleMap,
        BattleUnread,
        /// <summary>Port-only (Redux HD): the GPU's driver refused the mission's ground: the record's Driver says why.</summary>
        Ground,
        // (A new one goes last: a crash record keeps them by number.)
    };

    /// <summary>
    /// Port-only (Redux HD): a battle's save (save/MCMissionSave.h) the reports say more of: the build that made it, and
    /// what part of its battle didn't read. Never a value from it, nor a name a player gave.
    /// </summary>
    struct MCSaveDetail
    {
        /// <summary>Its format (MCMissionSave::FormatVersion's then), once its header read.</summary>
        std::optional<int32_t> Format;
        /// <summary>
        /// The build that made it, its version and commit as its header says them: held to a version's and a commit's
        /// characters, "other" for anything else; empty when unread.
        /// </summary>
        std::string MadeVersion;
        std::string MadeCommit;
        /// <summary>Whether QUICK SAVE made it.</summary>
        std::optional<bool> Quick;
        /// <summary>
        /// What part of its battle didn't read (BattleUnread): the kind (save/MCSaveText.h's MCSaveFaultName), and the
        /// section and field in the save format's own names, held to the form the reports take (MCSaveReportSection,
        /// MCSaveReportField); or how its map differs (BattleMap: MCMissionSave::MapChangeOf) and, as the field, which
        /// kinds of the map's files. All empty for another refusal.
        /// </summary>
        std::string Fault;
        std::string Section;
        std::string Field;
    };

    /// <summary>A file the campaign's load refused: never its name, nor what it holds.</summary>
    struct MCRefusedLoad
    {
        MCLoadRefusal Reason = MCLoadRefusal::Other;
        /// <summary>
        /// The file's kind, its extension: "sav" a campaign save, "sol" a single mission, "pkk" the game's own start
        /// and results files, "mpk" a match's mission; "battle" a mission save's, a .sav too.
        /// </summary>
        std::string Kind;
        /// <summary>The player picked it on the load screen (else the game opened its own).</summary>
        bool Player = false;
        /// <summary>The file's bytes and packets, once it opened.</summary>
        std::optional<int64_t> Bytes;
        std::optional<int32_t> Packets;
        /// <summary>Its planet (0 the original campaign, 1 Desperate Measures), once read.</summary>
        std::optional<int32_t> Planet;
        /// <summary>The mission number it names, and the campaign's scenarios then, once read.</summary>
        std::optional<int32_t> Mission;
        std::optional<int32_t> Scenarios;
        /// <summary>The component entry that didn't read, of the entries the file says it has (Components).</summary>
        std::optional<int32_t> At;
        std::optional<int32_t> Entries;
        /// <summary>A battle's save's maker, and what part of its battle didn't read.</summary>
        MCSaveDetail Save = {};
        /// <summary>The driver's own error (<see cref="DriverError"/>'s form), where it refused the load (Ground).</summary>
        std::string Driver = {};
        /// <summary>The tries its ground got, and whether the last put it up, so the mission plays (Ground).</summary>
        std::optional<int32_t> Tries;
        std::optional<bool> Up;
    };

    /// <summary>
    /// Port-only (Redux HD): the copy's content, as each report says it ("content"): the content release installed,
    /// and the release due when one is (update/MCInstalled.h's DueFor), whose art downloads by itself while the game
    /// plays the art the copy has (a program installed alone, as 0.6.8 installs 0.7.0).
    /// </summary>
    struct MCContent
    {
        uint64_t Release = 0;
        std::optional<uint64_t> Due;
        /// <summary>
        /// The world's HD art installed, by its pixels to one of the original's side: 3 (FULL) or 2 (2X), as HD OPTIONS'
        /// HD ART SIZE has it (MCContentList::Hd2xSet); none without HD art.
        /// </summary>
        std::optional<int32_t> ArtScale;
        /// <summary>
        /// The fan campaigns the release lists, by id, got or not: a crash in one says which (not sent by itself).
        /// </summary>
        std::vector<std::string> Campaigns;
    };

    /// <summary>
    /// The app's backend (before the game starts); none takes it away. The black box is this run's from here, so a crash
    /// before the main menu is known as its own; what the last run left waits for <see cref="SendLastRun"/>.
    /// </summary>
    void SetBackend(std::unique_ptr<MCBackend> backend);

    /// <summary>
    /// The copy's content (<see cref="MCContent"/>) for a program of build <paramref name="runningBuild"/>, the copy in
    /// <paramref name="gameFolder"/> having <paramref name="record"/>; none when nothing is installed (no record: a first
    /// start's, or a build that updates no content).
    /// </summary>
    std::optional<MCContent> ContentOf(MCUpdateDisk& disk, const std::filesystem::path& gameFolder,
                                       const MCInstalled::MCRecord& record, uint64_t runningBuild);

    /// <summary>
    /// The copy's content (<see cref="ContentOf"/>), which each report then says; none, nothing of it. Set as the game
    /// starts, once a run: a release due goes in only at a start.
    /// </summary>
    void SetContent(std::optional<MCContent> content);

    /// <summary>Whether this build reports (it has a backend).</summary>
    bool Available();

    /// <summary>
    /// Port-only (Redux HD): from here until the backend goes a thread of its own looks once a second whether the game
    /// still goes round (<see cref="Beat"/>), so a run that ends with no crash recorded is still reported at the next
    /// start: as frozen, or as ended at once. The app starts it after <see cref="SetBackend"/>; without it such a run goes
    /// unreported. The game's own thread does nothing for it but count its frames, as before.
    /// </summary>
    void StartHeartbeat();

    /// <summary>One look of the heartbeat's: the tests' way to it, without the thread.</summary>
    void Beat();

    /// <summary>
    /// Port-only (Redux HD): while one lives the game waits for the player (another window is in front) and stands still
    /// for that alone: the heartbeat doesn't take it for frozen. On the game's thread, one at a time.
    /// </summary>
    class MCRest
    {
    public:
        MCRest();
        ~MCRest();
        MCRest(const MCRest&) = delete;
        MCRest& operator=(const MCRest&) = delete;
    };

    /// <summary>
    /// Port-only (Redux HD): sends the crash the last run ended in, once, if reports go: as soon as the settings are read,
    /// before the archives and the display open, as a copy that crashes there never reaches <see cref="Start"/>. After a
    /// crash that came before the main menu, waits a moment for the report to be in, as this start may end the same way.
    /// </summary>
    void SendLastRun();

    /// <summary>
    /// The game started (the main menu): reads what was sent, sends the last run's crash if it's still to go, and finds
    /// out whether the notice or the question is due (once a run).
    /// </summary>
    void Start();

    /// <summary>The main menu or multiplayer room opened. Reports this once a run when reporting is enabled.</summary>
    void OpeningScreenShown();

    /// <summary>The game is quitting as it should: the black box marks the run as ended.</summary>
    void Quit();

    /// <summary>
    /// Port-only (Redux HD): the game ends on an error box of its own (lib/MCFatal.h), which leaves the system no crash to
    /// record: the black box keeps the error's <paramref name="code"/> (0: none), <paramref name="where"/> (its source
    /// file's name and line) and the calls that led there, and the next start reports it as a crash, even after a
    /// <see cref="Quit"/>. Of its words, <paramref name="report"/>, which can name the player's files, only a graphics
    /// driver's own error is kept (<see cref="DriverError"/>). The first of a run is kept, as the cause.
    /// </summary>
    void GameStopped(uint32_t code, const std::source_location& where, std::string_view report);

    /// <summary>
    /// Port-only (Redux HD): the game crashed, and <paramref name="words"/> are the crashed thread's SDL_GetError: the
    /// graphics driver's error in them (<see cref="DriverError"/>), if any, goes with the crash's report, unless an error
    /// box came first. SDL keeps an error until the next, so it's the last the thread met, maybe long before: not proof
    /// of what crashed it. For a crash's handler, on the crashed thread: it touches no heap and takes no lock.
    /// </summary>
    void GameCrashed(std::string_view words);

    /// <summary>
    /// Port-only (Redux HD): the Vulkan error in <paramref name="words"/> as SDL says it, the call that failed and its
    /// result ("vkQueueSubmit VK_ERROR_DEVICE_LOST") or its own sentence for no memory left ("Unable to bind memory for
    /// texture!"), and nothing else of them, cut to the black box's room for it; empty with none.
    /// </summary>
    std::string DriverError(std::string_view words);

    /// <summary>
    /// Port-only (Redux HD): the computer, as the backend reads it (for the benchmark's summary, main/MCBenchmark.h,
    /// which may run before the reports start); none without a backend.
    /// </summary>
    std::optional<MCMachine> KnownMachine();

    /// <summary>What the main menu should show the player now.</summary>
    MCPrompt Prompt();

    /// <summary>The player's answer: OK to the notice or the question (send), or CANCEL to the question.</summary>
    void Answered(bool send);

    /// <summary>REPORTS was changed in HD OPTIONS: the player has chosen, so no notice or question comes.</summary>
    void Chosen();

    /// <summary>
    /// Whether reports are being sent: a backend, REPORTS on, and the player has seen what they hold and accepted (the
    /// copy has its ID).
    /// </summary>
    bool Reporting();

    /// <summary>One frame of the game's loop: its time, measured since the last, and the replies come in.</summary>
    void Frame();

    /// <summary>Port-only (Redux HD): what is known of a frame beside its time, for the reports' freezes and the menus' work.</summary>
    struct MCFrameParts
    {
        /// <summary>The wait to show it (MCFrameLog::TakeWaits), and the waits for the screen that timed out in it.</summary>
        double ShowMilliseconds = 0.0;
        std::optional<uint32_t> WaitTimeouts;
        /// <summary>The game's own hold of it to its pace (MCFrameLog::HoldScope).</summary>
        double HeldMilliseconds = 0.0;
        /// <summary>
        /// The wait on the graphics chip's driver (MCFrameLog::GraphicsScope), and on files (MCFirstUses::TakeFileWait):
        /// none where they aren't timed, as with the presenter that has no GPU and outside play.
        /// </summary>
        std::optional<double> GraphicsMilliseconds;
        std::optional<double> FilesMilliseconds;
        /// <summary>Whether a frame log was being written, the player's or <c>-framelog</c>'s, which takes some of its time.</summary>
        bool Logged = false;
        /// <summary>The processor time used in it.</summary>
        MCProcessorTimes Used;
    };

    /// <summary>One frame of <paramref name="milliseconds"/> (the tests' clock), as <paramref name="parts"/> say it went.</summary>
    void Frame(double milliseconds, const MCFrameParts& parts = {});

    /// <summary>
    /// One frame of the game's loop that the player didn't see (the window minimized or covered), or the wait while
    /// the game wasn't the active window: in place of <see cref="Frame()"/>. It isn't play, nor is the time until the
    /// next frame seen; the replies still come in. Port-only (Redux HD): as is a battle's frame while it stands still
    /// (MCGuiSystem::ReportFrame), and one the system held the window in (MCGuiSystem::PumpMessages).
    /// </summary>
    void Unseen();

    /// <summary>A scenario starts loading: <paramref name="mission"/>, as a match when <paramref name="match"/>.</summary>
    void PlayLoading(std::string_view mission, bool match);

    /// <summary>
    /// Port-only (Redux HD): a launcher started the game, and may close it: a run that was well when it ended, with no
    /// record of a crash, isn't reported as one.
    /// </summary>
    void LauncherStarted();

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-mods.md, "Reports"): the game's data are now played with the mods of
    /// <paramref name="fingerprints"/> (MCModChanges::Fingerprint), none for its own alone: the reports from here on, and a
    /// crash's, say how many and which, never a name.
    /// </summary>
    void ModsPlayed(std::span<const std::string> fingerprints);

    /// <summary>
    /// Port-only: the scenario's load is done, its play not started yet (a fade into the battle comes between them,
    /// SPEC-menus.md's stage 1): the load's time ends here. Without it, at <see cref="PlayStarted"/>.
    /// </summary>
    void PlayLoaded();

    /// <summary>The scenario is loaded and runs: <paramref name="players"/> in it, this one the server or not.</summary>
    void PlayStarted(int32_t players, bool server);

    /// <summary>The scenario ended (its results are up, or it was left): the report, when one is due.</summary>
    void PlayEnded();

    /// <summary>A player left the match, or was lost.</summary>
    void PlayerLost();

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Drift"): a co-op guest's game found its units or objectives
    /// differing from the host's, once a mission: the match report counts it.
    /// </summary>
    void CoopDrift();

    /// <summary>
    /// Port-only (Redux HD): the match's battle began, every player's game loaded: its report's network part starts here,
    /// for the match's server or for a guest whose way to it is <paramref name="route"/>.
    /// </summary>
    void MatchBegan(bool server, MCMatchRoute route);

    /// <summary>
    /// Port-only (Redux HD): a guaranteed message to session player <paramref name="player"/> was acknowledged,
    /// <paramref name="took"/> after it was first sent: from this game as the match's server (to a guest,
    /// <paramref name="toGuest"/>) or as a guest (to its server). One sent before the match began isn't counted (a game
    /// loading answers nothing), nor one from after this game took the match over. The report never says the player.
    /// </summary>
    void RoundTrip(uint32_t player, std::chrono::milliseconds took, bool toGuest);

    /// <summary>
    /// Port-only (Redux HD): the host's first update answering a move order of this guest's came <paramref name="took"/>
    /// after the click (network/MCOrderTimes.h).
    /// </summary>
    void OrderAnswered(std::chrono::milliseconds took);

    /// <summary>
    /// Port-only (Redux HD): the first of a move order's units, standing at the click, moved here <paramref name="took"/>
    /// after it (network/MCOrderTimes.h).
    /// </summary>
    void OrderMoved(std::chrono::milliseconds took);

    /// <summary>An HD movie fell behind (or failed) and played on as the original.</summary>
    void MovieFellBehind();

    /// <summary>
    /// The frame about to be measured threw the HD weather's falling pieces, <paramref name="share"/> of them (1 all;
    /// fewer on a machine that can't keep up, sprite/MCWeatherPace.h).
    /// </summary>
    void WeatherDrawn(float share);

    /// <summary>
    /// An internet game's link ended: its report goes at once, as a player who can't join may quit next. At most a few
    /// dozen a run, whatever a stranger with the game's code does.
    /// </summary>
    void LinkEnded(const MCLink& link);

    /// <summary>A link's part of its report (LinkEnded's "link"), as JSON: the internet games' trial prints it too.</summary>
    std::string LinkJson(const MCLink& link);

    /// <summary>
    /// Port-only (Redux HD): the copy's ID while reports are sent (<see cref="Reporting"/>); empty while they aren't.
    /// </summary>
    std::string ReportingId();

    /// <summary>What the server did with a frame log.</summary>
    enum class MCTaken : uint8_t
    {
        Taken,
        /// <summary>Not now (no answer, or the server was busy): worth another try later.</summary>
        NotNow,
        /// <summary>Never: too large, or not one it reads.</summary>
        Refused,
    };

    /// <summary>
    /// Port-only (Redux HD): sends the frame log the player made (main/MCFrameRecording), packed as base64
    /// (<paramref name="log"/>), with the computer, the display and the settings; <paramref name="done"/> learns, on the
    /// game's thread, what the server did with it. Only while <see cref="Reporting"/>.
    /// </summary>
    void SendFrameLog(std::string_view log, std::function<void(MCTaken)> done);

    /// <summary>
    /// The campaign's load refused a file: the black box notes it, and its report goes at once (at most 10 a run), as
    /// no other report says what a load did.
    /// </summary>
    void LoadRefused(const MCRefusedLoad& load);

    /// <summary>One game's data, as a refusal over them says it (<see cref="MCDataRefusal"/>).</summary>
    struct MCDataSide
    {
        /// <summary>The content release installed (0: none it can say).</summary>
        uint32_t Release = 0;
        /// <summary>Whether its match reads the release's own copy (lib/MCReleaseData.h).</summary>
        bool Copy = false;
        /// <summary>How many of its files aren't the release's own.</summary>
        uint32_t Others = 0;
    };

    /// <summary>
    /// A file two games' data differ in: its game path, and what each game's is ("loose 22 1a2b3c4d": where it was read
    /// from, its length, its hash; "missing"; "none": not among its files that aren't the release's; "unsaid").
    /// </summary>
    struct MCDataRefusedFile
    {
        std::string Path;
        std::string Ours;
        std::string Theirs;
    };

    /// <summary>
    /// Port-only (Redux HD): a player kept out of this host's room, their game's data differing (MCMultiPlayer's
    /// NoteDataDiffers): never who; the player's side only when they send reports too.
    /// </summary>
    struct MCDataRefusal
    {
        /// <summary>The mission asked about: its file's name, as a match's report says it.</summary>
        std::string Mission;
        MCDataSide Ours;
        std::optional<MCDataSide> Theirs;
        /// <summary>Which part differs, when the player's side is known: every match's files, or the mission's own.</summary>
        bool SharedDiffers = false;
        bool MissionDiffers = false;
        std::vector<MCDataRefusedFile> Files;
    };

    /// <summary>
    /// A player was kept out of this host's room, their game's data differing: its report goes at once, each refusal once
    /// a run (a host tries the same map again), at most 10.
    /// </summary>
    void DataRefused(const MCDataRefusal& refusal);

    /// <summary>A multiplayer message came in (<paramref name="type"/>, <paramref name="bytes"/>), for the black box.</summary>
    void MessageIn(uint16_t type, size_t bytes);

    /// <summary>A multiplayer message went out, for the black box.</summary>
    void MessageOut(uint16_t type, size_t bytes);

    /// <summary>The frame times' percentile <paramref name="share"/> (0.5, 0.95...) of a histogram, in milliseconds.</summary>
    double Percentile(std::span<const uint32_t> histogram, double share);

    /// <summary>Whether the law where <paramref name="country"/> is wants consent first, on day <paramref name="day"/>.</summary>
    bool AskFirst(std::string_view country, int64_t day);
}
