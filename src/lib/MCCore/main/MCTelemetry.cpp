#include "stdafx.h"
#include "main/MCTelemetry.h"
#include "ai/MCMoveGeometry.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCScreenChange.h"
#include "lib/MCFirstUse.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCRandomId.h"
#include "logistics/MCMenuScreens.h"
#include "main/MCFanCampaign.h"
#include "main/MCHdSettings.h"
#include "main/MCLogistics.h"
#include "platform/MCDisplay.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCMemoryRoom.h"
#include "platform/MCNeverDestroyed.h"
#include "sprite/MCHdArt.h"
#include "update/MCInstalled.h"

#include <condition_variable>

int GReports = 0;

namespace
{
    using MCTelemetry::MCBackend;
    using MCTelemetry::MCCrash;
    using MCTelemetry::MCFrameParts;
    using MCTelemetry::MCLinkEnd;
    using MCTelemetry::MCLoadRefusal;
    using MCTelemetry::MCMachine;
    using MCTelemetry::MCProcessorTimes;
    using MCTelemetry::MCPrompt;
    using Clock = std::chrono::steady_clock;

    /// <summary>What was sent, and the missions not yet reported: a FIT file in the user folder.</summary>
    constexpr std::string_view StateFile = "reports.cfg";
    constexpr std::string_view StateBlock = "Reports";

    /// <summary>The server's paths: the region's question, and the reports.</summary>
    constexpr std::string_view RegionPath = "region";
    constexpr std::string_view ReportPath = "report";
    constexpr int32_t HttpOk = 200;
    constexpr int32_t HttpBadRequest = 400;
    constexpr int32_t HttpTooLarge = 413;

    /// <summary>The frame times' histogram: half-millisecond buckets to 250 ms, the last holding the longer frames.</summary>
    constexpr double BucketMilliseconds = 0.5;
    constexpr size_t Buckets = 501;
    /// <summary>Frames this long are hitches, and stalls.</summary>
    constexpr double HitchMilliseconds = 33.0;
    constexpr double StallMilliseconds = 100.0;
    /// <summary>
    /// Port-only (Redux HD): the clock's minute in slices of 5 s, for when in it the freezes and the late frames come
    /// (MCFreezes, MCLate).
    /// </summary>
    constexpr std::chrono::seconds MinuteSlice{5};
    constexpr size_t MinuteSlices = std::chrono::minutes(1) / MinuteSlice;
    /// <summary>Port-only (Redux HD): a freeze that starts this soon after the last one's end is the same one going on.</summary>
    constexpr double BurstGapMilliseconds = 250.0;
    /// <summary>
    /// Port-only (Redux HD): a frame at least this long, and this many times its stretch's median, is late (MCLate); the
    /// median is worked out once in so many seconds of the stretch.
    /// </summary>
    constexpr double LateMilliseconds = 20.0;
    constexpr double LateShare = 1.5;
    constexpr double LateMedianSeconds = 1.0;
    /// <summary>Play shorter than this counts for nothing (a match left in its first minutes, a mission restarted).</summary>
    constexpr double MinimumPlaySeconds = 120.0;
    /// <summary>The machine's heat, power and free memory are read this often in play.</summary>
    constexpr double PowerSeconds = 5.0;
    constexpr int64_t SecondsPerDay = 86400;
    constexpr double MillisecondsPerSecond = 1000.0;
    constexpr double SecondsPerMinute = 60.0;
    /// <summary>A GB as the reports count it, as the backends count the machine's memory (a GiB).</summary>
    constexpr double BytesPerGb = 1024.0 * 1024.0 * 1024.0;
    constexpr double BytesPerMb = 1024.0 * 1024.0;
    /// <summary>The world's HD art's pixels to one of the original's side: the full set's, and the 2x set's.</summary>
    constexpr int32_t FullArtScale = 3;
    constexpr int32_t TwoXArtScale = 2;
    /// <summary>A crash report's frames, at most.</summary>
    constexpr size_t MaxCrashFrames = 40;
    /// <summary>
    /// The links' reports a run sends at most: a match has 6 players, so a few links; a stranger with the game's code
    /// can open link after link, and the reports stop.
    /// </summary>
    constexpr int32_t MaxLinkReports = 32;
    /// <summary>The refused loads' reports a run sends at most: a player tries a save or two; a loop of them stops.</summary>
    constexpr int32_t MaxLoadReports = 10;
    /// <summary>The refusals over the game's data (DataRefused) a run reports at most: each once, of a few maps.</summary>
    constexpr size_t MaxDataReports = 10;
    /// <summary>
    /// Port-only (Redux HD): the network's delays' histogram: a bucket a millisecond to five seconds, the last holding
    /// the longer ones.
    /// </summary>
    constexpr size_t DelayBuckets = 5001;
    /// <summary>
    /// Port-only (Redux HD): the players a match's report has round trips to at most: five others, and those who come
    /// back into it as new players.
    /// </summary>
    constexpr size_t MaxRoundTripPlayers = 16;
    /// <summary>The middle and the slow end, as the reports' percentiles take them.</summary>
    constexpr double MedianShare = 0.5;
    constexpr double SlowShare = 0.95;
    /// <summary>What the server is given of a string from the system (a model's name, a frame), at most.</summary>
    constexpr size_t MaxTextLength = 200;

    /// <summary>
    /// The countries whose law wants consent before the reports (PLAN.md's "Telemetry"): the EEA, whose ePrivacy rule
    /// has no exception for usage statistics yet; South Korea, China and Vietnam, whose laws put consent first; Russia,
    /// Turkey and the Gulf, not checked yet; and no country known (Cloudflare's XX, Tor's T1). The server's list can
    /// be newer: either asking is enough.
    /// </summary>
    constexpr auto AskCountries = std::to_array<std::string_view>({
        "AT", "BE", "BG", "HR", "CY", "CZ", "DK", "EE", "FI", "FR", "DE", "GR", "HU", "IE", "IT",
        "LV", "LT", "LU", "MT", "NL", "PL", "PT", "RO", "SK", "SI", "ES", "SE", "IS", "LI", "NO",
        "KR", "CN", "VN", "RU", "TR", "SA", "AE", "QA", "KW", "BH", "OM", "XX", "T1",
    });
    /// <summary>
    /// The countries told by notice whose law counts the reports' lasting ID as personal data, as the EEA's does: their
    /// notice names the ID rather than calling the reports anonymous (the UK, Switzerland).
    /// </summary>
    constexpr auto IdNoticeCountries = std::to_array<std::string_view>({"GB", "CH"});
    /// <summary>India's DPDP Act wants consent from the day its duties start.</summary>
    constexpr std::string_view India = "IN";
    constexpr int64_t IndiaConsentDay =
        std::chrono::sys_days{std::chrono::year{2027} / 5 / 13}.time_since_epoch().count();

    /// <summary>
    /// The black box: the last moments of the run, in a file mapped into memory, so a crash leaves it behind (the
    /// next start sends it with the crash). Plain data in a fixed layout.
    /// </summary>
    constexpr uint32_t BlackBoxMagic = 0x4242434d;
    constexpr uint32_t BlackBoxLayout = 6;
    /// <summary>The layout before a frozen game's calls and whose launch it was: still read, without them.</summary>
    constexpr uint32_t BlackBoxNoStillLayout = 5;
    /// <summary>The layout before the heartbeat, which ends with the mods: still read, without it.</summary>
    constexpr uint32_t BlackBoxNoHeartbeatLayout = 4;
    /// <summary>The layout before the mods were noted, which ends with the error box's calls: still read, without them.</summary>
    constexpr uint32_t BlackBoxNoModsLayout = 3;
    /// <summary>The layout of 0.9.4 and 0.9.5, which ends with the error box's place: still read, as far as it goes.</summary>
    constexpr uint32_t BlackBoxNoPlaceLayout = 2;
    /// <summary>The layout up to 0.9.3, the same but for the error box's fields: still read, without them.</summary>
    constexpr uint32_t BlackBoxNoStopLayout = 1;
    constexpr size_t BlackBoxEvents = 128;
    /// <summary>A repeat of one of the last events this many back adds to it instead of taking a slot.</summary>
    constexpr uint32_t CoalesceEvents = 4;

    /// <summary>The most mods a report tells by their fingerprints, the top of the player's list first.</summary>
    constexpr size_t MostModPrints = 16;

    /// <summary>
    /// Where the run is: menus, a scenario loading, a mission or a match running, its results, or starting (before the
    /// main menu). The black box keeps their numbers: a new one goes last.
    /// </summary>
    enum class MCPhase : uint8_t
    {
        Menus,
        Loading,
        Mission,
        Match,
        Results,
        Starting,
    };

    /// <summary>
    /// Port-only (Redux HD): whether a frame in <paramref name="phase"/> is the menus' (a report's "menus"): the main
    /// menu, campaigns, logistics, the rooms, preferences and a mission's results, until a scenario loads; never a
    /// scenario loading or played.
    /// </summary>
    constexpr bool InMenus(MCPhase phase)
    {
        return phase == MCPhase::Menus || phase == MCPhase::Results;
    }

    enum class MCEventKind : uint16_t
    {
        /// <summary>A slot not written yet (a black box starts zeroed).</summary>
        None = 0,
        Phase,
        MessageIn,
        MessageOut,
        PlayerLost,
        /// <summary>The campaign's load refused a file (the value its MCLoadRefusal).</summary>
        LoadRefused,
    };

    struct MCBlackBoxEvent
    {
        /// <summary>When it last happened, since the run started.</summary>
        uint32_t Milliseconds;
        MCEventKind Kind;
        /// <summary>The phase, or the message's type.</summary>
        uint16_t Value;
        /// <summary>How many times in a row, and their bytes.</summary>
        uint32_t Count;
        uint32_t Bytes;
    };

    struct MCBlackBox
    {
        uint32_t Magic;
        uint32_t Layout;
        /// <summary>1 while the game runs; a clean quit sets 0, so 1 at the next start is a run that ended badly.</summary>
        uint32_t Running;
        uint32_t Frames;
        /// <summary>When the run started (seconds since 1970): the system's crash report for it is newer.</summary>
        int64_t Started;
        std::array<char, 32> App;
        std::array<char, 32> Mission;
        MCPhase Phase;
        uint8_t Server;
        uint8_t Players;
        uint8_t PlayersLost;
        float PlaySeconds;
        /// <summary>The events written in all: the next goes in slot <c>Written % BlackBoxEvents</c>.</summary>
        uint32_t Written;
        /// <summary>The error box the run ended on (GameStopped): its code, 0 for none.</summary>
        uint32_t StopCode;
        std::array<MCBlackBoxEvent, BlackBoxEvents> Events;
        /// <summary>Where in the game's code it came from, "MCMission:1358"; empty for a run that met none.</summary>
        std::array<char, 48> StopSite;
        // Layout 3's, below.
        /// <summary>
        /// The campaign whose data plays: the game's own two (OriginalCampaign, ExpansionCampaign), or a package's id.
        /// </summary>
        std::array<char, 40> Campaign;
        /// <summary>The menus' screen shown (MCMenuScreens::ShownName); none in a mission.</summary>
        std::array<char, 24> Screen;
        /// <summary>
        /// The graphics driver's error the error box had, or the last that a crashed thread met (GameCrashed), as
        /// MCTelemetry::DriverError has it; empty with none.
        /// </summary>
        std::array<char, 80> StopDriver;
        /// <summary>The calls that led to the error box (MCBackend::Stack), the innermost first, a line each.</summary>
        std::array<char, 4096> StopStack;
        // Layout 4's, below.
        /// <summary>How many mods the game's data are played with (ModsPlayed).</summary>
        uint32_t Mods;
        /// <summary>The fingerprints of the first <see cref="MostModPrints"/>, a line each.</summary>
        std::array<char, 280> ModPrints;
        // Layout 5's, below.
        /// <summary>
        /// When the heartbeat last looked (Beat; seconds since 1970): the game still ran then. 0 for a run without one.
        /// </summary>
        int64_t Alive;
        /// <summary>How long the game had not gone round by then, in seconds: long, it was frozen.</summary>
        uint32_t StillSeconds;
        /// <summary>The run's process (MCBackend::Process).</summary>
        uint32_t Process;
        /// <summary>1 for a run that another program started and may close (a launcher's).</summary>
        uint32_t Launched;
        /// <summary>
        /// 1 while the heartbeat looks at a frozen game's calls: still 1 at the run's end, the game held what the look waited
        /// for, and the heartbeat with it. It was frozen, however little of it was counted.
        /// </summary>
        uint32_t StillLooking;
        /// <summary>The calls a frozen game was in (MCBackend::GameStack), the innermost first, a line each.</summary>
        std::array<char, 4096> StillStack;
    };

    static_assert(std::is_trivially_copyable_v<MCBlackBox>);

    /// <summary>Port-only (Redux HD): how many ended in each slice of the clock's minute (the first its :00 to :05).</summary>
    using MCMinuteCounts = std::array<uint32_t, MinuteSlices>;

    /// <summary>One more in <paramref name="counts"/>, ended at <paramref name="now"/> (seconds since 1970).</summary>
    void CountAt(MCMinuteCounts& counts, int64_t now)
    {
        const std::chrono::seconds time(now);
        counts[static_cast<size_t>((time - std::chrono::floor<std::chrono::minutes>(time)) / MinuteSlice)]++;
    }

    void AddCounts(MCMinuteCounts& counts, const MCMinuteCounts& others)
    {
        std::ranges::transform(counts, others, counts.begin(), std::plus<>());
    }

    uint64_t Total(std::span<const uint32_t> counts)
    {
        return std::accumulate(counts.begin(), counts.end(), uint64_t{0});
    }

    /// <summary>
    /// Port-only (Redux HD): a time summed over the freezes that not every system says: known once a frame said it (so
    /// none measured is told from can't say), and no more once a freeze didn't, as the sum would be short of it.
    /// </summary>
    struct MCFreezeSum
    {
        double Milliseconds = 0.0;
        bool Said = false;
        bool Missed = false;

        /// <summary>A frame's, <paramref name="freeze"/> or not: only a freeze's is summed.</summary>
        void Count(const std::optional<std::chrono::duration<double, std::milli>>& time, bool freeze)
        {
            Said = Said || time.has_value();

            if (freeze)
            {
                Missed = Missed || !time.has_value();
                Milliseconds += time.value_or(std::chrono::nanoseconds{}).count();
            }
        }

        void Add(const MCFreezeSum& other)
        {
            Milliseconds += other.Milliseconds;
            Said = Said || other.Said;
            Missed = Missed || other.Missed;
        }

        std::optional<double> Known() const { return Said && !Missed ? std::optional(Milliseconds) : std::nullopt; }
    };

    /// <summary>
    /// Port-only (Redux HD): the frames of StallMilliseconds or more of a stretch of play: their time in all, how much of
    /// it was the wait to show them (MCFrameLog::ShowScope), and how many ended in each slice of the clock's minute: by
    /// their end, as a freeze that something sets off as the minute turns begins in the frame already running, a little
    /// before. What isn't the wait isn't all the game's work, nor is the wait all the screen's: a thread the system gives
    /// no processor stands still in either, and SDL draws what it was given inside its call to show the frame. The thread's
    /// own processor time, and how busy the whole computer was, say more of that.
    /// </summary>
    struct MCFreezes
    {
        /// <summary>No freeze before (<see cref="SinceLast"/>).</summary>
        static constexpr double Never = std::numeric_limits<double>::infinity();

        double Milliseconds = 0.0;
        double ShowMilliseconds = 0.0;
        MCMinuteCounts Slices{};
        /// <summary>The freezes as the player meets them: one that goes on over a few frames (BurstGapMilliseconds) is one.</summary>
        uint32_t Bursts = 0;
        /// <summary>The stretch's waits for the screen that timed out (MCScreenWaits); none while none was made.</summary>
        std::optional<uint32_t> WaitTimeouts;
        /// <summary>The game's thread's own processor time in these frames.</summary>
        MCFreezeSum Thread;
        /// <summary>The whole computer's processor time over these frames: at work on any program, and in all.</summary>
        MCFreezeSum Busy;
        MCFreezeSum Capacity;
        /// <summary>
        /// The game's thread's waits in these frames, apart from the wait to show them: on the graphics chip's driver, and
        /// on files. What they, the wait to show and the thread's processor time leave is a wait not timed (a sound's
        /// decoder) or the system's (memory read back from the disk, no processor given).
        /// </summary>
        MCFreezeSum Graphics;
        MCFreezeSum Files;
        /// <summary>The time since the last freeze ended (ms); Never too after time that wasn't measured. Not kept.</summary>
        double SinceLast = Never;

        /// <summary>A frame of the stretch, a freeze or not, that ended at <paramref name="now"/> (seconds since 1970).</summary>
        void Count(double milliseconds, const MCFrameParts& parts, int64_t now)
        {
            const bool freeze = milliseconds >= StallMilliseconds;
            const std::optional<MCProcessorTimes::MCComputer>& computer = parts.Used.Computer;
            Thread.Count(parts.Used.Thread, freeze);
            Busy.Count(computer.has_value() ? std::optional(computer->Busy) : std::nullopt, freeze);
            Capacity.Count(computer.has_value() ? std::optional(computer->Capacity) : std::nullopt, freeze);
            // Never more than the frame, whose clock is another.
            const auto within = [milliseconds](double wait)
            { return std::chrono::duration<double, std::milli>(std::min(wait, milliseconds)); };
            Graphics.Count(parts.GraphicsMilliseconds.transform(within), freeze);
            Files.Count(parts.FilesMilliseconds.transform(within), freeze);
            AddTimeouts(parts.WaitTimeouts);

            if (!freeze)
            {
                SinceLast += milliseconds;
                return;
            }

            Milliseconds += milliseconds;
            ShowMilliseconds += std::clamp(parts.ShowMilliseconds, 0.0, milliseconds);
            CountAt(Slices, now);
            Bursts += SinceLast > BurstGapMilliseconds ? 1 : 0;
            SinceLast = 0.0;
        }

        void Add(const MCFreezes& other)
        {
            Milliseconds += other.Milliseconds;
            ShowMilliseconds += other.ShowMilliseconds;
            AddCounts(Slices, other.Slices);
            Bursts += other.Bursts;
            AddTimeouts(other.WaitTimeouts);
            Thread.Add(other.Thread);
            Busy.Add(other.Busy);
            Capacity.Add(other.Capacity);
            Graphics.Add(other.Graphics);
            Files.Add(other.Files);
        }

    private:
        void AddTimeouts(std::optional<uint32_t> timeouts)
        {
            if (timeouts.has_value())
            {
                WaitTimeouts = WaitTimeouts.value_or(0) + *timeouts;
            }
        }
    };

    /// <summary>
    /// Port-only (Redux HD): the late frames of a stretch of play: LateMilliseconds or more, and LateShare times its
    /// median: how many ended in each slice of the clock's minute, for a hitch too short to be a freeze that comes at the
    /// same time each minute.
    /// </summary>
    struct MCLate
    {
        MCMinuteCounts Slices{};
        /// <summary>
        /// The stretch's median (ms), as last worked out, and the stretch's seconds at which it next is: none in its first
        /// second, whose frames are measured against nothing and never late. Not kept.
        /// </summary>
        std::optional<double> Median;
        double MedianDue = LateMedianSeconds;

        bool Is(double milliseconds) const
        {
            return Median.has_value() && milliseconds >= std::max(LateMilliseconds, LateShare * *Median);
        }

        void Add(const MCLate& other) { AddCounts(Slices, other.Slices); }
    };

    /// <summary>
    /// Port-only (Redux HD): the machine's memory available over a stretch of battle, as the system says it every
    /// PowerSeconds (MCMemoryRoom::AvailableBytes), so a stretch short of memory throughout differs from one short for a
    /// moment: MB, added together, how many readings, and the least of them.
    /// </summary>
    struct MCFreeMemory
    {
        double Megabytes = 0.0;
        uint32_t Readings = 0;
        double Least = 0.0;

        void Add(const MCFreeMemory& other)
        {
            if (other.Readings == 0)
            {
                return;
            }

            Least = Readings > 0 ? std::min(Least, other.Least) : other.Least;
            Megabytes += other.Megabytes;
            Readings += other.Readings;
        }
    };

    /// <summary>A stretch of play measured: missions or a match.</summary>
    struct MCTally
    {
        int32_t Count = 0;
        double Seconds = 0.0;
        /// <summary>The loads' seconds, all together.</summary>
        double LoadSeconds = 0.0;
        double WorstMilliseconds = 0.0;
        MCFreezes Freezes;
        MCLate Late;
        /// <summary>
        /// Port-only (Redux HD): whether the histogram, the freezes and the late frames are of all of it: not with play a
        /// build before the freezes kept in reports.cfg. Its histogram, on one line, never reads back right (OB-135): it
        /// fails, or is taken with some of its counts wrong. Its minutes and its worst frame are still right.
        /// </summary>
        bool FramesKnown = true;
        int32_t MoviesBehind = 0;
        /// <summary>The seconds the HD weather threw fewer of its pieces to keep up.</summary>
        double WeatherThinnedSeconds = 0.0;
        /// <summary>Port-only (Redux HD): the seconds a frame log was being written (MCFrameParts::Logged).</summary>
        double LoggedSeconds = 0.0;
        MCFreeMemory FreeMemory;
        /// <summary>The least share of the HD weather's pieces thrown: 1 never thinned.</summary>
        float WeatherLeast = 1.0f;
        int32_t Thermal = 0;
        bool Battery = false;
        bool LowPower = false;
        std::vector<uint32_t> Histogram = std::vector<uint32_t>(Buckets);
        /// <summary>
        /// Port-only (Redux HD): the frames by their work alone (CountWork), in the histogram's buckets; fewer than the
        /// histogram's when some are of a build that didn't count a battle's.
        /// </summary>
        std::vector<uint32_t> Work;

        void Add(const MCTally& other)
        {
            Count += other.Count;
            Seconds += other.Seconds;
            LoadSeconds += other.LoadSeconds;
            WorstMilliseconds = std::max(WorstMilliseconds, other.WorstMilliseconds);
            Freezes.Add(other.Freezes);
            Late.Add(other.Late);
            FramesKnown = FramesKnown && other.FramesKnown;
            MoviesBehind += other.MoviesBehind;
            WeatherThinnedSeconds += other.WeatherThinnedSeconds;
            LoggedSeconds += other.LoggedSeconds;
            FreeMemory.Add(other.FreeMemory);
            WeatherLeast = std::min(WeatherLeast, other.WeatherLeast);
            Thermal = std::max(Thermal, other.Thermal);
            Battery = Battery || other.Battery;
            LowPower = LowPower || other.LowPower;

            for (size_t i = 0; i < Buckets; i++)
            {
                Histogram[i] += other.Histogram[i];
            }

            Work.resize(std::max(Work.size(), other.Work.size()));
            std::ranges::transform(other.Work, Work, Work.begin(), std::plus<>());
        }
    };

    /// <summary>Port-only (Redux HD): delays over a match, in milliseconds.</summary>
    struct MCDelays
    {
        std::vector<uint32_t> Histogram = std::vector<uint32_t>(DelayBuckets);
        int64_t Count = 0;
        int64_t Worst = 0;

        void Add(std::chrono::milliseconds took)
        {
            const int64_t milliseconds = std::max<int64_t>(took.count(), 0);
            Histogram[std::min(static_cast<size_t>(milliseconds), DelayBuckets - 1)]++;
            Count++;
            Worst = std::max(Worst, milliseconds);
        }
    };

    /// <summary>Port-only (Redux HD): a match's network, for its report (MCTelemetry::MatchBegan).</summary>
    struct MCMatchNetwork
    {
        bool Server = false;
        MCTelemetry::MCMatchRoute Route = MCTelemetry::MCMatchRoute::Unknown;
        /// <summary>When the battle began (MCPort::Milliseconds, the clock the messages are timed by).</summary>
        uint32_t Began = 0;
        /// <summary>The round trips to each player: by its session ID, which stays here.</summary>
        std::map<uint32_t, MCDelays> RoundTrips;
        MCDelays OrderAnswers;
        MCDelays OrderMoves;
    };

    /// <summary>The scenario being played.</summary>
    struct MCPlay
    {
        bool Loading = false;
        bool Running = false;
        bool Match = false;
        /// <summary>Port-only (Redux HD): the ID reports went under as it loaded; empty when they didn't (BattleCounts).</summary>
        std::string Id;
        std::string Mission;
        int32_t Players = 0;
        bool Server = false;
        int32_t PlayersLost = 0;
        /// <summary>Port-only (Redux HD): the co-op missions that drifted (CoopDrift).</summary>
        int32_t CoopDrifts = 0;
        /// <summary>Port-only (Redux HD): a match's network, from its battle's start.</summary>
        std::optional<MCMatchNetwork> Network;
        Clock::time_point LoadStart;
        /// <summary>Port-only: the load's end, when it came before the play's start (PlayLoaded).</summary>
        std::optional<Clock::time_point> LoadEnd;
        double SincePower = 0.0;
        /// <summary>
        /// The mods it began with (MCBlackBox's Mods and ModPrints): the next one's data, its own mods with them, come before
        /// this one's end when a save is loaded over it.
        /// </summary>
        uint32_t Mods = 0;
        std::string ModPrints;
        MCTally Tally;
    };

    /// <summary>What reports.cfg keeps.</summary>
    struct MCState
    {
        /// <summary>
        /// The report version when the player saw the notice or question (or chose REPORTS); 0 never. Once is enough.
        /// </summary>
        int32_t Seen = 0;
        /// <summary>A report was sent once: the next ones aren't a new player's first.</summary>
        bool FirstSent = false;
        /// <summary>
        /// This copy's random ID, in each report so one copy's can be told apart over time: made while REPORTS is on,
        /// dropped when it goes off (on again, another is made). Empty none.
        /// </summary>
        std::string Id;
        /// <summary>The missions (and HD movies) since.</summary>
        MCTally Missions;
        /// <summary>
        /// The version they were played on: a mission on another (the game updated) sends them under it first, then its
        /// own at once. Empty when unknown (kept by a build before this one).
        /// </summary>
        std::string MissionsApp;
    };

    /// <summary>A reply from the backend, from any thread, waiting for the next frame.</summary>
    struct MCReply
    {
        uint32_t Generation;
        uint32_t Id;
        int32_t Status;
        std::string Body;
    };

    /// <summary>How the last run ended, as the system says it, for the backend of <see cref="Generation"/>.</summary>
    struct MCEndingReply
    {
        uint32_t Generation;
        MCTelemetry::MCEnding Ending;
    };

    /// <summary>The replies come in on the backend's threads, and wait here for the main thread.</summary>
    struct MCInbox
    {
        std::mutex Lock;
        std::vector<MCReply> Replies;
        std::optional<MCEndingReply> Ending;
    };

    /// <summary>
    /// Made once and never freed: a reply can come in on the backend's thread while the game quits, after the statics
    /// are gone.
    /// </summary>
    MCInbox& Inbox()
    {
        static MCNeverDestroyed<MCInbox> inbox;
        return *inbox;
    }

    std::unique_ptr<MCBackend> Backend;
    /// <summary>The backend's number: a reply to an earlier one is dropped.</summary>
    uint32_t Generation = 0;
    uint32_t NextRequest = 0;
    std::map<uint32_t, std::function<void(int32_t, const std::string&)>> Handlers;
    /// <summary>What each request goes under: withdrawn as the player turns REPORTS off (<see cref="Withdraw"/>).</summary>
    std::stop_source Leave;
    bool Started = false;
    enum class MCOpening
    {
        WaitingForScreen,
        ScreenShown,
        ReportSent
    };

    MCOpening Opening = MCOpening::WaitingForScreen;
    MCMachine Machine;
    /// <summary>The copy's content, as each report says it (MCTelemetry::SetContent); none says nothing of it.</summary>
    std::optional<MCTelemetry::MCContent> Content;
    MCState State;
    // Current-version play waiting for its HTTP reply. The on-disk tally includes it until acknowledged.
    std::vector<std::shared_ptr<const MCTally>> SendingMissions;
    MCPlay Play;
    /// <summary>
    /// Port-only (Redux HD): the frames in the menus (<see cref="InMenus"/>) while reports go, since a report last
    /// carried them: the next of this version's missions or match reports takes them (TakeMenus).
    /// </summary>
    MCTally Menus;
    MCPrompt Pending = MCPrompt::None;
    Clock::time_point RunStart = Clock::now();
    /// <summary>
    /// When a frame began, by the backend's clock of the time awake, and (Redux HD) the processor time used until then.
    /// </summary>
    struct MCFrameStart
    {
        std::chrono::nanoseconds Awake;
        MCProcessorTimes Used;
    };

    /// <summary>The last frame's start; none for a frame not measured (DropFrame).</summary>
    std::optional<MCFrameStart> LastFrame;
    /// <summary>The share of the HD weather's pieces the frame being measured threw (1: all, or it threw none).</summary>
    float FrameWeather = 1.0f;
    /// <summary>The links reported this run.</summary>
    int32_t LinkReports = 0;
    /// <summary>The refused loads reported this run.</summary>
    int32_t LoadReports = 0;
    /// <summary>The refusals over the game's data reported this run, as sent.</summary>
    std::set<std::string> DataReports;
    /// <summary>The black box: in the backend's mapped file, or here without one.</summary>
    MCBlackBox MemoryBox{};
    std::reference_wrapper<MCBlackBox> Box = MemoryBox;
    /// <summary>What the last run left in the black box, when it ended badly, until its report goes.</summary>
    std::optional<MCBlackBox> LastRun;
    /// <summary>The longest a start waits for the report of a crash in the last one to be in, and between its looks.</summary>
    constexpr std::chrono::milliseconds LastRunWait{2000};
    constexpr std::chrono::milliseconds LastRunLook{10};
    /// <summary>The last run, while the system is asked how it ended (AskEnding): no crash of it was recorded.</summary>
    std::optional<MCBlackBox> Unrecorded;

    /// <summary>How often the heartbeat looks.</summary>
    constexpr std::chrono::seconds HeartbeatPeriod{1};
    /// <summary>The beats between two writes of the black box to the disk.</summary>
    constexpr uint32_t KeepBeats = 10;
    /// <summary>
    /// A run that had not gone round for this long at its end was frozen: starting or loading, which go round only once
    /// done, longer than the slowest takes.
    /// </summary>
    constexpr uint32_t FrozenSeconds = 5;
    constexpr uint32_t FrozenLoadSeconds = 60;
    /// <summary>
    /// The same for a launcher's game: MechCommander Online's gives a start 45 s in all, and then closes it.
    /// </summary>
    constexpr uint32_t FrozenLaunchedLoadSeconds = 30;
    /// <summary>The times the game went round (Tick), counted on its thread and looked at on the heartbeat's.</summary>
    std::atomic<uint32_t> Rounds = 0;
    /// <summary>Whether it waits for the player (MCTelemetry::MCRest).</summary>
    std::atomic<bool> Resting = false;

    /// <summary>What the heartbeat last saw: the rounds, and when they last changed (by the time awake).</summary>
    struct MCHeartbeatSeen
    {
        uint32_t Rounds;
        std::chrono::nanoseconds Changed;
        /// <summary>When a frozen game's calls are looked at next: at once, then each <see cref="StillStackPeriod"/>.</summary>
        std::chrono::nanoseconds NextStack{};
    };

    std::optional<MCHeartbeatSeen> HeartbeatSeen;
    /// <summary>How long after one look at a frozen game's calls the next is: the last says where it was at its end.</summary>
    constexpr std::chrono::seconds StillStackPeriod{10};
    /// <summary>The heartbeat's thread: after the box and the backend it uses, so it ends before they go.</summary>
    std::jthread Heartbeat;

    /// <summary>
    /// <paramref name="text"/> as a JSON string of ASCII, cut at <see cref="MaxTextLength"/> (other bytes are '?', so a
    /// cut never splits a character).
    /// </summary>
    std::string Quote(std::string_view text)
    {
        constexpr unsigned char firstPrintable = 0x20;
        constexpr unsigned char lastAscii = 0x7f;
        std::string quoted = "\"";

        for (const char c : text.substr(0, MaxTextLength))
        {
            const auto byte = static_cast<unsigned char>(c);

            if (c == '"' || c == '\\')
            {
                quoted += '\\';
                quoted += c;
            }
            else if (byte < firstPrintable)
            {
                quoted += std::format("\\u{:04x}", byte);
            }
            else
            {
                quoted += byte < lastAscii ? c : '?';
            }
        }

        return quoted + '"';
    }

    /// <summary>A JSON object, built key by key.</summary>
    class MCJsonObject
    {
    public:
        MCJsonObject& Text(std::string_view key, std::string_view value) { return Raw(key, Quote(value)); }
        MCJsonObject& Integer(std::string_view key, int64_t value) { return Raw(key, std::to_string(value)); }
        /// <summary>A number to two decimals, or null when it isn't finite (JSON has no NaN).</summary>
        MCJsonObject& Number(std::string_view key, double value)
        {
            return Raw(key, std::isfinite(value) ? std::format("{:.2f}", value) : std::string("null"));
        }

        MCJsonObject& Flag(std::string_view key, bool value) { return Raw(key, value ? "true" : "false"); }

        /// <summary>Adds <paramref name="json"/> as it is (an object or an array).</summary>
        MCJsonObject& Raw(std::string_view key, std::string_view json)
        {
            if (_Text.size() > 1)
            {
                _Text += ',';
            }

            _Text += Quote(key);
            _Text += ':';
            _Text += json;
            return *this;
        }

        std::string Close() const { return _Text + '}'; }

    private:
        std::string _Text = "{";
    };

    /// <summary>
    /// The bucket of <paramref name="histogram"/> that holds the sample at <paramref name="share"/> of them all; none of an
    /// empty one.
    /// </summary>
    std::optional<size_t> BucketAt(std::span<const uint32_t> histogram, double share)
    {
        const uint64_t total = std::accumulate(histogram.begin(), histogram.end(), uint64_t{0});

        if (total == 0)
        {
            return std::nullopt;
        }

        const auto wanted = std::max<uint64_t>(static_cast<uint64_t>(std::ceil(share * static_cast<double>(total))), 1);
        uint64_t seen = 0;

        for (size_t i = 0; i < histogram.size(); i++)
        {
            seen += histogram[i];

            if (seen >= wanted)
            {
                return i;
            }
        }

        return histogram.size() - 1;
    }

    /// <summary>The strings as a JSON array.</summary>
    std::string JsonArray(std::span<const std::string> items)
    {
        std::string array = "[";

        for (const std::string& item : items)
        {
            if (array.size() > 1)
            {
                array += ',';
            }

            array += Quote(item);
        }

        return array + ']';
    }

    /// <summary>The value of <paramref name="key"/> in a flat JSON object (a string's without its quotes).</summary>
    std::optional<std::string_view> JsonValue(std::string_view json, std::string_view key)
    {
        constexpr std::string_view space = " \t\r\n";
        const std::string name = Quote(key);
        size_t at = json.find(name);

        if (at == std::string_view::npos)
        {
            return std::nullopt;
        }

        at = json.find_first_not_of(space, at + name.size());

        if (at == std::string_view::npos || json[at] != ':')
        {
            return std::nullopt;
        }

        at = json.find_first_not_of(space, at + 1);

        if (at == std::string_view::npos)
        {
            return std::nullopt;
        }

        if (json[at] == '"')
        {
            const size_t end = json.find('"', at + 1);
            return end == std::string_view::npos ? std::nullopt : std::optional(json.substr(at + 1, end - at - 1));
        }

        const size_t end = json.find_first_of(",}" + std::string(space), at);
        return json.substr(at, end == std::string_view::npos ? std::string_view::npos : end - at);
    }

    /// <summary>The bucket a frame of <paramref name="milliseconds"/> goes in.</summary>
    size_t Bucket(double milliseconds)
    {
        return std::min(static_cast<size_t>(std::max(milliseconds, 0.0) / BucketMilliseconds), Buckets - 1);
    }

    /// <summary>
    /// A frame of <paramref name="milliseconds"/>, as <paramref name="parts"/> say it went, in <paramref name="tally"/>:
    /// its bucket, its time, the worst, and the freezes and the late frames.
    /// </summary>
    void CountFrame(MCTally& tally, double milliseconds, const MCFrameParts& parts)
    {
        const int64_t now = Backend->Now();
        tally.Histogram[Bucket(milliseconds)]++;
        tally.Seconds += milliseconds / MillisecondsPerSecond;
        tally.WorstMilliseconds = std::max(tally.WorstMilliseconds, milliseconds);
        tally.LoggedSeconds += parts.Logged ? milliseconds / MillisecondsPerSecond : 0.0;
        tally.Freezes.Count(milliseconds, parts, now);

        if (tally.Late.Is(milliseconds))
        {
            CountAt(tally.Late.Slices, now);
        }

        if (tally.Seconds >= tally.Late.MedianDue)
        {
            tally.Late.Median = MCTelemetry::Percentile(tally.Histogram, MedianShare);
            tally.Late.MedianDue = tally.Seconds + LateMedianSeconds;
        }
    }

    /// <summary>
    /// Port-only (Redux HD): a frame of <paramref name="milliseconds"/> in <paramref name="tally"/> by its work: the frame
    /// without its wait to be shown and the game's own hold of it. The wait for the presenter's drawing thread is in it,
    /// as that thread's work is the frame's; what SDL draws inside its call to show the frame isn't.
    /// </summary>
    void CountWork(MCTally& tally, double milliseconds, const MCFrameParts& parts)
    {
        tally.Work.resize(Buckets);
        tally.Work[Bucket(milliseconds - parts.ShowMilliseconds - parts.HeldMilliseconds)]++;
    }

    /// <summary>
    /// A frame of the battle's, the HD weather's share of its pieces thrown in it <paramref name="weather"/>; and every
    /// few seconds of them, the computer's heat, power and free memory.
    /// </summary>
    void CountBattleFrame(double milliseconds, const MCFrameParts& parts, float weather)
    {
        MCTally& tally = Play.Tally;
        CountFrame(tally, milliseconds, parts);
        CountWork(tally, milliseconds, parts);

        if (weather < 1.0f)
        {
            tally.WeatherThinnedSeconds += milliseconds / MillisecondsPerSecond;
            tally.WeatherLeast = std::min(tally.WeatherLeast, weather);
        }

        Box.get().PlaySeconds = static_cast<float>(tally.Seconds);
        Play.SincePower += milliseconds / MillisecondsPerSecond;

        if (Play.SincePower >= PowerSeconds)
        {
            Play.SincePower = 0.0;
            const MCTelemetry::MCPower power = Backend->Power();
            tally.Thermal = std::max(tally.Thermal, power.Thermal);
            tally.Battery = tally.Battery || power.Battery;
            tally.LowPower = tally.LowPower || power.LowPower;

            if (const std::optional<uint64_t> available = MCMemoryRoom::AvailableBytes(); available.has_value())
            {
                const double megabytes = static_cast<double>(*available) / BytesPerMb;
                tally.FreeMemory.Add({.Megabytes = megabytes, .Readings = 1, .Least = megabytes});
            }
        }
    }

    /// <summary>
    /// The next frame is measured from its own start, as the time before it wasn't play (or was another stretch's): a
    /// freeze in it doesn't go on from the last one either.
    /// </summary>
    void DropFrame()
    {
        LastFrame.reset();
        Menus.Freezes.SinceLast = MCFreezes::Never;
        Play.Tally.Freezes.SinceLast = MCFreezes::Never;
    }

    /// <summary>The frames of <paramref name="milliseconds"/> or longer (to the bucket).</summary>
    uint64_t FramesOver(std::span<const uint32_t> histogram, double milliseconds)
    {
        return std::accumulate(histogram.begin() + static_cast<ptrdiff_t>(Bucket(milliseconds)), histogram.end(),
                               uint64_t{0});
    }

    /// <summary>Today, in days since 1970.</summary>
    int64_t Today()
    {
        return Backend->Now() / SecondsPerDay;
    }

    /// <summary>What the main menu shows next (it looks each frame).</summary>
    void SetPrompt(MCPrompt prompt)
    {
        Pending = prompt;
    }

    /// <summary>Whether the player has decided: seen the notice or question once (any version's), or chosen REPORTS.</summary>
    bool Decided()
    {
        return State.Seen > 0;
    }

    /// <summary>
    /// Port-only (Redux HD): whether the battle up can be reported: reports go, under the ID they went under as it loaded.
    /// One REPORTS was off for, whole or in part (on again makes another ID), never is.
    /// </summary>
    bool BattleCounts()
    {
        return MCTelemetry::Reporting() && Play.Id == State.Id;
    }

    /// <summary>
    /// Port-only (Redux HD): whether the frame that ends now goes in a report: a battle's (<see cref="BattleCounts"/>), or
    /// the menus' (a report's "menus") once reports go and not while a screen fades into another or into a load. No other
    /// frame's clocks are read.
    /// </summary>
    bool Measured()
    {
        return Play.Running ? BattleCounts()
                            : InMenus(Box.get().Phase) && MCTelemetry::Reporting() && !MCScreenChange::Running();
    }

    /// <summary>
    /// Takes back every request not answered yet, a crash's report too: nothing more of them leaves the computer. The next
    /// go under a leave of their own.
    /// </summary>
    void Withdraw()
    {
        Leave.request_stop();
        Leave = {};
        // Port-only (Redux HD): the last run's end too, while the system is asked of it.
        Unrecorded.reset();
    }

    /// <summary>
    /// Gives this copy an ID while reports go (REPORTS on, and the player decided), and drops it when they don't, with
    /// what was still to go under it.
    /// </summary>
    /// <returns>Whether it changed (the caller writes reports.cfg).</returns>
    bool KeepId()
    {
        const bool wanted = GReports != 0 && Decided();

        if (wanted)
        {
            if (!State.Id.empty())
            {
                return false;
            }

            State.Id = MCRandomId();
            return true;
        }

        Withdraw();

        // Older builds could drop the ID while keeping its unreported missions and first-report flag.
        if (State.Id.empty() && !State.FirstSent && State.Missions.Count == 0 && State.Missions.MoviesBehind == 0 &&
            State.MissionsApp.empty())
        {
            return false;
        }

        State.Id.clear();
        State.FirstSent = false;
        State.Missions = {};
        State.MissionsApp.clear();
        SendingMissions.clear();
        Menus = {};
        return true;
    }

    /// <summary>A count as reports.cfg keeps it, and as it reads it back.</summary>
    int32_t KeptCount(uint32_t count)
    {
        return static_cast<int32_t>(std::min<uint32_t>(count, std::numeric_limits<int32_t>::max()));
    }

    uint32_t CountKept(int32_t kept)
    {
        return static_cast<uint32_t>(std::max(kept, 0));
    }

    /// <summary>Counts as reports.cfg keeps them.</summary>
    std::vector<int32_t> KeptCounts(std::span<const uint32_t> counts)
    {
        std::vector<int32_t> kept(counts.size());
        std::ranges::transform(counts, kept.begin(), KeptCount);
        return kept;
    }

    /// <summary>
    /// The counts <paramref name="file"/> keeps as <paramref name="name"/>, into <paramref name="counts"/> when they're as
    /// many; whether they were.
    /// </summary>
    bool ReadCounts(MCFitIniFile& file, std::string_view name, std::span<uint32_t> counts)
    {
        const MCFitResult<std::vector<int32_t>> kept = file.ReadArray<int32_t>(name);

        if (!kept.has_value() || kept->size() != counts.size())
        {
            return false;
        }

        std::ranges::transform(*kept, counts.begin(), CountKept);
        return true;
    }

    /// <summary>
    /// Port-only (Redux HD): the freezes' sum <paramref name="file"/> keeps as <paramref name="name"/>; not there, it
    /// can't be said of the freezes kept, if <paramref name="any"/>.
    /// </summary>
    MCFreezeSum ReadSum(MCFitIniFile& file, std::string_view name, bool any)
    {
        const MCFitResult<float> kept = file.Read<float>(name);
        return kept.has_value() ? MCFreezeSum{.Milliseconds = *kept, .Said = true} : MCFreezeSum{.Missed = any};
    }

    /// <summary>Port-only (Redux HD): keeps <paramref name="sum"/> in <paramref name="file"/> as <paramref name="name"/> when it's known.</summary>
    void KeepSum(MCFitIniFile& file, std::string_view name, const MCFreezeSum& sum)
    {
        if (const std::optional<double> known = sum.Known(); known.has_value())
        {
            file.WriteIdFloat(name, static_cast<float>(*known));
        }
    }

    /// <summary>Port-only (Redux HD): keeps <paramref name="tally"/>'s freezes and late frames in <paramref name="file"/>.</summary>
    void KeepFreezes(MCFitIniFile& file, const MCTally& tally)
    {
        const MCFreezes& freezes = tally.Freezes;
        file.WriteIdFloat("FreezesMs", static_cast<float>(freezes.Milliseconds));
        file.WriteIdFloat("FreezesShowMs", static_cast<float>(freezes.ShowMilliseconds));
        file.WriteIdLongArray("FreezesSlices", KeptCounts(freezes.Slices));
        file.WriteIdLong("FreezesBursts", KeptCount(freezes.Bursts));

        if (freezes.WaitTimeouts.has_value())
        {
            file.WriteIdLong("FreezesWaitTimeouts", KeptCount(*freezes.WaitTimeouts));
        }

        KeepSum(file, "FreezesCpuMs", freezes.Thread);
        KeepSum(file, "FreezesBusyMs", freezes.Busy);
        KeepSum(file, "FreezesCapacityMs", freezes.Capacity);
        KeepSum(file, "FreezesGraphicsMs", freezes.Graphics);
        KeepSum(file, "FreezesFilesMs", freezes.Files);
        file.WriteIdLongArray("LateSlices", KeptCounts(tally.Late.Slices));
    }

    MCTally ReadTally(MCFitIniFile& file)
    {
        MCTally tally;
        tally.Count = file.Read<int32_t>("Missions").value_or(0);
        tally.Seconds = file.Read<float>("Seconds").value_or(0.0f);
        tally.LoadSeconds = file.Read<float>("LoadSeconds").value_or(0.0f);
        tally.WorstMilliseconds = file.Read<float>("Worst").value_or(0.0f);
        tally.Freezes.Milliseconds = file.Read<float>("FreezesMs").value_or(0.0f);
        tally.Freezes.ShowMilliseconds = file.Read<float>("FreezesShowMs").value_or(0.0f);
        const bool freezesKept = ReadCounts(file, "FreezesSlices", tally.Freezes.Slices);
        const bool lateKept = ReadCounts(file, "LateSlices", tally.Late.Slices);
        const bool histogramKept = ReadCounts(file, "Histogram", tally.Histogram);
        tally.FramesKnown = (freezesKept && lateKept && histogramKept) || tally.Seconds <= 0.0;
        tally.Work.resize(Buckets);

        // Not kept by an older build: none known.
        if (!ReadCounts(file, "Work", tally.Work))
        {
            tally.Work.clear();
        }

        tally.Freezes.Bursts = CountKept(file.Read<int32_t>("FreezesBursts").value_or(0));

        if (const MCFitResult<int32_t> timeouts = file.Read<int32_t>("FreezesWaitTimeouts"); timeouts.has_value())
        {
            tally.Freezes.WaitTimeouts = CountKept(*timeouts);
        }

        const bool froze = Total(tally.Freezes.Slices) > 0;
        tally.Freezes.Thread = ReadSum(file, "FreezesCpuMs", froze);
        tally.Freezes.Busy = ReadSum(file, "FreezesBusyMs", froze);
        tally.Freezes.Capacity = ReadSum(file, "FreezesCapacityMs", froze);
        tally.Freezes.Graphics = ReadSum(file, "FreezesGraphicsMs", froze);
        tally.Freezes.Files = ReadSum(file, "FreezesFilesMs", froze);
        tally.MoviesBehind = file.Read<int32_t>("MoviesBehind").value_or(0);
        tally.WeatherThinnedSeconds = file.Read<float>("WeatherThinned").value_or(0.0f);
        tally.LoggedSeconds = file.Read<float>("Logged").value_or(0.0f);
        tally.FreeMemory = {.Megabytes = file.Read<float>("FreeMemoryMb").value_or(0.0f),
                            .Readings = CountKept(file.Read<int32_t>("FreeMemoryReadings").value_or(0)),
                            .Least = file.Read<float>("FreeMemoryLeastMb").value_or(0.0f)};
        tally.WeatherLeast = file.Read<float>("WeatherLeast").value_or(1.0f);
        tally.Thermal = file.Read<int32_t>("Thermal").value_or(0);
        tally.Battery = file.Read<bool>("Battery").value_or(false);
        tally.LowPower = file.Read<bool>("LowPower").value_or(false);
        return tally;
    }

    void ReadState()
    {
        State = {};
        MCFitIniFile file;

        if (file.Open(MCFileSystem::SettingsToRead(StateFile)) != 0 || file.SeekBlock(StateBlock) != 0)
        {
            return;
        }

        State.Seen = file.Read<int32_t>("Seen").value_or(0);
        State.FirstSent = file.Read<bool>("FirstSent").value_or(false);

        if (MCFitResult<std::string> id = file.Read<std::string>("Id"); id.has_value() && MCIsRandomId(*id))
        {
            State.Id = std::move(*id);
        }

        State.Missions = ReadTally(file);

        if (MCFitResult<std::string> app = file.Read<std::string>("MissionsApp");
            app.has_value() && app->size() <= MaxTextLength)
        {
            State.MissionsApp = std::move(*app);
        }
    }

    void WriteState()
    {
        MCFitIniFile file;

        if (const int32_t result = file.Create(MCFileSystem::SettingsToWrite(StateFile)); result != 0)
        {
            SDL_Log("Reports: cannot create %.*s (%#x); what was sent isn't kept", static_cast<int>(StateFile.size()),
                    StateFile.data(), static_cast<uint32_t>(result));
            return;
        }

        MCTally tally = State.Missions;

        for (const auto& sending : SendingMissions)
        {
            tally.Add(*sending);
        }

        file.WriteBlock(StateBlock);
        file.WriteIdLong("Seen", State.Seen);
        file.WriteIdBoolean("FirstSent", State.FirstSent);

        if (!State.Id.empty())
        {
            file.WriteIdString("Id", State.Id);
        }

        if (!State.MissionsApp.empty())
        {
            file.WriteIdString("MissionsApp", State.MissionsApp);
        }

        file.WriteIdLong("Missions", tally.Count);
        file.WriteIdFloat("Seconds", static_cast<float>(tally.Seconds));
        file.WriteIdFloat("LoadSeconds", static_cast<float>(tally.LoadSeconds));
        file.WriteIdFloat("Worst", static_cast<float>(tally.WorstMilliseconds));

        if (tally.FramesKnown)
        {
            KeepFreezes(file, tally);
        }

        file.WriteIdLong("MoviesBehind", tally.MoviesBehind);
        file.WriteIdFloat("WeatherThinned", static_cast<float>(tally.WeatherThinnedSeconds));
        file.WriteIdFloat("Logged", static_cast<float>(tally.LoggedSeconds));

        if (tally.FreeMemory.Readings > 0)
        {
            file.WriteIdFloat("FreeMemoryMb", static_cast<float>(tally.FreeMemory.Megabytes));
            file.WriteIdLong("FreeMemoryReadings", KeptCount(tally.FreeMemory.Readings));
            file.WriteIdFloat("FreeMemoryLeastMb", static_cast<float>(tally.FreeMemory.Least));
        }

        file.WriteIdFloat("WeatherLeast", tally.WeatherLeast);
        file.WriteIdLong("Thermal", tally.Thermal);
        file.WriteIdBoolean("Battery", tally.Battery);
        file.WriteIdBoolean("LowPower", tally.LowPower);
        file.WriteIdLongArray("Histogram", KeptCounts(tally.Histogram));

        if (!tally.Work.empty())
        {
            file.WriteIdLongArray("Work", KeptCounts(tally.Work));
        }
    }

    /// <summary>
    /// Sends <paramref name="body"/> to the server's <paramref name="path"/>; <paramref name="handler"/> has the
    /// status and the reply on the main thread, at a frame.
    /// </summary>
    void Request(std::string_view path, std::string body, std::function<void(int32_t, const std::string&)> handler)
    {
        const uint32_t id = ++NextRequest;
        const uint32_t generation = Generation;
        Handlers.emplace(id, std::move(handler));
        Backend->Request(std::string(path), std::move(body), Leave.get_token(),
                         [generation, id](int32_t status, std::string reply)
                         {
                             MCInbox& inbox = Inbox();
                             const std::scoped_lock lock(inbox.Lock);
                             inbox.Replies.push_back({generation, id, status, std::move(reply)});
                         });
    }

    void SendUnrecorded(const MCTelemetry::MCEnding& ending);

    /// <summary>Hands the replies that came in to their handlers.</summary>
    void Pump()
    {
        std::vector<MCReply> replies;
        std::optional<MCEndingReply> ending;

        {
            MCInbox& inbox = Inbox();
            const std::scoped_lock lock(inbox.Lock);
            replies.swap(inbox.Replies);
            ending.swap(inbox.Ending);
        }

        for (MCReply& reply : replies)
        {
            if (reply.Generation != Generation)
            {
                continue;
            }

            if (auto handler = Handlers.extract(reply.Id); !handler.empty())
            {
                handler.mapped()(reply.Status, reply.Body);
            }
        }

        if (ending.has_value() && ending->Generation == Generation)
        {
            SendUnrecorded(ending->Ending);
        }
    }

    /// <summary>The text in <paramref name="field"/> (up to its NUL, or all of it).</summary>
    template <size_t Size> std::string_view FieldText(const std::array<char, Size>& field)
    {
        return {field.data(), static_cast<size_t>(std::ranges::find(field, '\0') - field.begin())};
    }

    /// <summary>Copies <paramref name="text"/> into <paramref name="field"/>, cut to leave a NUL.</summary>
    template <size_t Size> void SetField(std::array<char, Size>& field, std::string_view text)
    {
        field.fill('\0');
        std::ranges::copy(text.substr(0, field.size() - 1), field.begin());
    }

    /// <summary>
    /// Writes the driver's error in <paramref name="words"/> (MCTelemetry::DriverError) into <paramref name="field"/>,
    /// empty with none, cut to leave a NUL. It touches no heap: a crash's handler calls it (MCTelemetry::GameCrashed).
    /// </summary>
    template <size_t Size> void SetDriverError(std::array<char, Size>& field, std::string_view words)
    {
        constexpr std::string_view CallPrefix = "vk";
        constexpr std::string_view ResultPrefix = " VK_";
        constexpr std::string_view NameLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_";
        // What SDL says of a picture or a buffer the driver has no memory for (SDL_gpu_vulkan.c), the driver's result not
        // in it.
        constexpr auto NoMemory = std::to_array<std::string_view>(
            {"Unable to bind memory for texture!", "Failed to bind memory for buffer!"});
        field.fill('\0');

        if (const auto said =
                std::ranges::find_if(NoMemory, [words](std::string_view sentence) { return words.contains(sentence); });
            said != NoMemory.end())
        {
            SetField(field, *said);
            return;
        }

        for (size_t gap = words.find(ResultPrefix); gap != std::string_view::npos;
             gap = words.find(ResultPrefix, gap + 1))
        {
            // "vkQueueSubmit VK_...", the fences' "vkGetFenceStatus: VK_..." and a texture's view's, its call in quotes.
            std::string_view before = words.substr(0, gap);
            before.remove_suffix(before.ends_with(':') || before.ends_with('"') ? 1 : 0);
            const std::string_view call = before.substr(before.find_last_not_of(NameLetters) + 1);
            const std::string_view after = words.substr(gap + 1);

            if (call.starts_with(CallPrefix))
            {
                std::format_to_n(field.begin(), field.size() - 1, "{} {}", call,
                                 after.substr(0, after.find_first_not_of(NameLetters)));
                return;
            }
        }
    }

    /// <summary>The campaigns as a crash's report names them: the game's own two, and a package no release lists.</summary>
    constexpr std::string_view OriginalCampaign = "original";
    constexpr std::string_view ExpansionCampaign = "expansion";
    constexpr std::string_view OtherCampaign = "another";

    /// <summary>
    /// Port-only (Redux HD): the black box says where the player is, the campaign whose data plays and the screen shown,
    /// written only as either changes (each frame's, on the game's thread). A mission has no logistics, which it lets go
    /// of as it starts, nor have its results: their campaign is the one it was started from.
    /// </summary>
    void NotePlace()
    {
        MCBlackBox& box = Box.get();
        std::string_view campaign = box.Phase == MCPhase::Menus ? std::string_view() : FieldText(box.Campaign);

        if (const std::optional<MCFanCampaign::MCPlayed>& played = MCFanCampaign::InPlay(); played.has_value())
        {
            campaign = played->Id;
        }
        else if (const std::shared_ptr<MCLogistics> logistics = GlobalLog(); logistics != nullptr)
        {
            campaign = logistics->CurrentMission == -1 ? std::string_view()
                       : CurPlanet == 0                ? OriginalCampaign
                                                       : ExpansionCampaign;
        }

        if (FieldText(box.Campaign) != campaign)
        {
            SetField(box.Campaign, campaign);
        }

        if (const std::string_view screen = MCMenuScreens::ShownName(); FieldText(box.Screen) != screen)
        {
            SetField(box.Screen, screen);
        }
    }

    /// <summary>A frame of the game's: the replies come in, and the black box counts it and says where it is.</summary>
    void Tick()
    {
        Pump();
        Box.get().Frames++;
        Rounds.store(Rounds.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        NotePlace();
    }

    /// <summary>
    /// The computer, as a report holds it. Port-only (SPEC-memory.md's "By machine"): the card the game draws on as the
    /// system says it as the report is made: its own memory where the system says it (cardMemoryGb: Windows' dedicated
    /// video memory), what the system gives the game there (gpuBudgetGb: DXGI's budget, Metal's working set) and whether
    /// it's the machine's memory (sharedMemory: Apple silicon, integrated graphics); each left out where the system can't
    /// say (the CPU draws), never sent as 0.
    /// </summary>
    std::string MachineJson()
    {
        MCJsonObject machine;
        machine.Text("model", Machine.Model)
            .Text("cpu", Machine.Cpu)
            .Integer("performanceCores", Machine.PerformanceCores)
            .Integer("efficiencyCores", Machine.EfficiencyCores)
            .Integer("gpuCores", Machine.GpuCores)
            .Integer("memoryGb", Machine.MemoryGb)
            .Text("system", Machine.System);

        if (const std::optional<MCMemoryRoom::MCCard> card = MCMemoryRoom::DrawnCard(); card.has_value())
        {
            if (card->OwnBytes.has_value())
            {
                machine.Number("cardMemoryGb", static_cast<double>(*card->OwnBytes) / BytesPerGb);
            }

            machine.Number("gpuBudgetGb", static_cast<double>(card->Budget) / BytesPerGb)
                .Flag("sharedMemory", card->SharesMemory);
        }

        return machine.Close();
    }

    /// <summary>The window, the screen and the graphics as the game draws them now.</summary>
    std::string DisplayJson()
    {
        const std::shared_ptr<MCDisplay> display = HasGuiSystem() ? GuiSystem().Display() : nullptr;

        if (display == nullptr)
        {
            return "{}";
        }

        SDL_Window* window = &display->Window();
        int pixelWidth = 0;
        int pixelHeight = 0;
        int pointWidth = 0;
        int pointHeight = 0;
        SDL_GetWindowSizeInPixels(window, &pixelWidth, &pixelHeight);
        SDL_GetWindowSize(window, &pointWidth, &pointHeight);
        const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
        MCJsonObject json;
        json.Integer("width", pixelWidth)
            .Integer("height", pixelHeight)
            .Number("scale", pointWidth > 0 ? static_cast<double>(pixelWidth) / pointWidth : 1.0)
            .Flag("fullScreen", (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0)
            .Number("refresh", mode != nullptr ? mode->refresh_rate : 0.0)
            .Flag("vsync", GVSync)
            .Text("renderer", display->RendererName())
            // The GPU was asked for but couldn't start: the CPU draws (MCDisplay's fallback).
            .Flag("gpuFailed", GpuFellBack())
            .Integer("interfaceSize", GInterfaceSize)
            .Integer("battleLines", GBattleResolution);

        // Port-only (Redux HD): the CPU draws, so the renderer names no graphics chip: the one that shows its pictures,
        // where the system says.
        if (display->RendererKind() == MCRendererKind::Software)
        {
            if (const std::string adapter = Backend->Adapter(); !adapter.empty())
            {
                json.Text("adapter", adapter);
            }
        }

        return json.Close();
    }

    /// <summary>The HD settings, and whether an HD art pack is there.</summary>
    std::string SettingsJson()
    {
        MCJsonObject settings;

        for (const MCHdSettings::MCSetting& setting : MCHdSettings::All())
        {
            if (!setting.Player)
            {
                settings.Integer(setting.Key, setting.Value.get());
            }
        }

        std::error_code error;
        settings.Flag("pack", std::filesystem::is_directory(MCHdArt::PackFolder(), error));
        return settings.Close();
    }

    /// <summary>The copy's content: its release, the release due when one is, and its HD art's size when it has any.</summary>
    std::string ContentJson(const MCTelemetry::MCContent& content)
    {
        MCJsonObject json;
        json.Integer("release", static_cast<int64_t>(content.Release));

        if (content.Due.has_value())
        {
            json.Integer("due", static_cast<int64_t>(*content.Due));
        }

        if (content.ArtScale.has_value())
        {
            json.Integer("artScale", *content.ArtScale);
        }

        return json.Close();
    }

    /// <summary>The fields shared by every report, including a minimal opening check-in.</summary>
    MCJsonObject ReportHeader(std::string_view kind, std::string_view app)
    {
        MCJsonObject report;
        report.Integer("v", MCTelemetry::ReportVersion)
            .Text("kind", kind)
            .Flag("first", !State.FirstSent)
            .Text("platform", Machine.Platform)
            .Text("app", app)
            .Text("id", State.Id);
        return report;
    }

    /// <summary>What parts the lines of a text in the black box: its stack's calls, its mods.</summary>
    constexpr char BoxLineEnd = '\n';

    std::vector<std::string> LinesOf(std::string_view text)
    {
        std::vector<std::string> lines;

        for (const auto line : std::views::split(text, BoxLineEnd))
        {
            if (!line.empty())
            {
                lines.emplace_back(std::string_view(line));
            }
        }

        return lines;
    }

    /// <summary>
    /// Port-only (Redux HD): adds the mods played with to <paramref name="report"/> as its "mods": how many, and their
    /// fingerprints, a line each; nothing with none.
    /// </summary>
    void AddMods(MCJsonObject& report, uint32_t on, std::string_view prints)
    {
        if (on != 0)
        {
            report.Raw("mods", MCJsonObject().Integer("on", on).Raw("prints", JsonArray(LinesOf(prints))).Close());
        }
    }

    /// <summary>A full report also includes the computer and any known installed content.</summary>
    MCJsonObject ReportStart(std::string_view kind, std::string_view app)
    {
        MCJsonObject report = ReportHeader(kind, app);
        report.Raw("machine", MachineJson());

        if (Content.has_value())
        {
            report.Raw("content", ContentJson(*Content));
        }

        return report;
    }

    /// <summary>Port-only (Redux HD): <paramref name="counts"/> as a JSON array.</summary>
    std::string CountsJson(const MCMinuteCounts& counts)
    {
        std::string array;

        for (const uint32_t count : counts)
        {
            array += (array.empty() ? "" : ",") + std::to_string(count);
        }

        return "[" + array + "]";
    }

    /// <summary>
    /// Port-only (Redux HD): <paramref name="freezes"/> as a report says them; what the system or the renderer can't say is
    /// left out, never sent as 0.
    /// </summary>
    std::string FreezesJson(const MCFreezes& freezes)
    {
        MCJsonObject json;
        json.Number("ms", freezes.Milliseconds)
            .Number("showMs", freezes.ShowMilliseconds)
            .Raw("slices", CountsJson(freezes.Slices))
            .Integer("bursts", freezes.Bursts);

        if (freezes.WaitTimeouts.has_value())
        {
            json.Integer("waitTimeouts", *freezes.WaitTimeouts);
        }

        for (const auto& [name, sum] :
             {std::pair("cpuMs", &freezes.Thread), std::pair("busyMs", &freezes.Busy),
              std::pair("capacityMs", &freezes.Capacity), std::pair("graphicsMs", &freezes.Graphics),
              std::pair("filesMs", &freezes.Files)})
        {
            if (const std::optional<double> known = sum->Known(); known.has_value())
            {
                json.Number(name, *known);
            }
        }

        return json.Close();
    }

    /// <summary>
    /// A tally's frame times, added to <paramref name="json"/>: how long, the percentiles, the worst, and the frames as
    /// long as a hitch and a stall; and those stalls' "freezes" (MCFreezes) and the "late" frames (MCLate), with none too,
    /// so a report without them is one that can't say: then only how long and the worst (MCTally::FramesKnown); and
    /// "loggedMinutes", how long a frame log was being written, whose own work is in the frames' times.
    /// </summary>
    MCJsonObject& FrameTimes(MCJsonObject& json, const MCTally& tally)
    {
        json.Number("minutes", tally.Seconds / SecondsPerMinute);

        if (!tally.FramesKnown)
        {
            return json.Number("worst", tally.WorstMilliseconds);
        }

        return json.Number("p50", MCTelemetry::Percentile(tally.Histogram, MedianShare))
            .Number("p95", MCTelemetry::Percentile(tally.Histogram, SlowShare))
            .Number("p99", MCTelemetry::Percentile(tally.Histogram, 0.99))
            .Number("worst", tally.WorstMilliseconds)
            .Integer("over33", static_cast<int64_t>(FramesOver(tally.Histogram, HitchMilliseconds)))
            .Integer("over100", static_cast<int64_t>(FramesOver(tally.Histogram, StallMilliseconds)))
            .Raw("freezes", FreezesJson(tally.Freezes))
            .Raw("late", MCJsonObject()
                             .Integer("count", static_cast<int64_t>(Total(tally.Late.Slices)))
                             .Raw("slices", CountsJson(tally.Late.Slices))
                             .Close())
            .Number("loggedMinutes", tally.LoggedSeconds / SecondsPerMinute);
    }

    /// <summary>
    /// Port-only (Redux HD): a tally's frames by their work alone (CountWork), added to <paramref name="json"/> when every
    /// one of its frames says it: beside the frame times, whether slow frames are long work or a long wait.
    /// </summary>
    MCJsonObject& WorkTimes(MCJsonObject& json, const MCTally& tally)
    {
        if (!tally.FramesKnown || tally.Work.empty() || Total(tally.Work) != Total(tally.Histogram))
        {
            return json;
        }

        return json.Number("workP50", MCTelemetry::Percentile(tally.Work, MedianShare))
            .Number("workP95", MCTelemetry::Percentile(tally.Work, SlowShare));
    }

    /// <summary>
    /// A tally's play: how much, the loads, the frame times, what fell back to keep up, and the computer's heat and
    /// power; and the memory it had available where the system says (Windows): on average, and at the least.
    /// </summary>
    MCJsonObject PlayJson(const MCTally& tally)
    {
        MCJsonObject play;
        play.Integer("count", tally.Count);
        WorkTimes(FrameTimes(play, tally), tally)
            .Number("loadSeconds", tally.Count > 0 ? tally.LoadSeconds / tally.Count : 0.0)
            .Integer("moviesBehind", tally.MoviesBehind)
            .Number("weatherThinnedMinutes", tally.WeatherThinnedSeconds / SecondsPerMinute)
            .Number("weatherLeast", tally.WeatherLeast)
            .Integer("thermal", tally.Thermal)
            .Flag("battery", tally.Battery)
            .Flag("lowPower", tally.LowPower);

        if (const MCFreeMemory& memory = tally.FreeMemory; memory.Readings > 0)
        {
            play.Integer("freeMemoryMb", std::llround(memory.Megabytes / memory.Readings))
                .Integer("leastFreeMemoryMb", std::llround(memory.Least));
        }

        return play;
    }

    /// <summary>
    /// Port-only (Redux HD): the menus' frames (<see cref="Menus"/>) for a report of this version's play to carry; none
    /// when none were measured since the last report that carried them.
    /// </summary>
    std::shared_ptr<const MCTally> TakeMenus()
    {
        if (Menus.Seconds <= 0.0)
        {
            return nullptr;
        }

        return std::make_shared<const MCTally>(std::exchange(Menus, MCTally{}));
    }

    /// <summary>
    /// Port-only (Redux HD): adds the menus' frames <paramref name="menus"/> (TakeMenus) to <paramref name="report"/>
    /// as its "menus": their frame times, and their frames' work alone (CountWork).
    /// </summary>
    void AddMenus(MCJsonObject& report, const std::shared_ptr<const MCTally>& menus)
    {
        if (menus != nullptr)
        {
            MCJsonObject json;
            WorkTimes(FrameTimes(json, *menus), *menus);
            report.Raw("menus", json.Close());
        }
    }

    /// <summary>Port-only (Redux HD): a report not taken: the menus' frames it carried wait for the next.</summary>
    void KeepMenus(const std::shared_ptr<const MCTally>& menus)
    {
        if (menus != nullptr)
        {
            Menus.Add(*menus);
        }
    }

    /// <summary>Sends <paramref name="report"/>; <paramref name="done"/> learns whether the server took it.</summary>
    void SendReport(std::string report, std::function<void(bool)> done = nullptr)
    {
        Request(ReportPath, std::move(report),
                [id = State.Id, done = std::move(done)](int32_t status, const std::string&)
                {
                    // A reply to an ID cleared in Preferences cannot restore its play under a new ID.
                    if (State.Id != id)
                    {
                        return;
                    }

                    const bool sent = status == HttpOk;

                    if (sent && !State.FirstSent)
                    {
                        State.FirstSent = true;
                        WriteState();
                    }

                    if (!sent)
                    {
                        SDL_Log("Reports: the server didn't take a report (status %d)", status);
                    }

                    if (done)
                    {
                        done(sent);
                    }
                });
    }

    void SendOpenIfReady()
    {
        if (Opening == MCOpening::ScreenShown && MCTelemetry::Reporting())
        {
            Opening = MCOpening::ReportSent;
            SendReport(ReportHeader("open", Machine.AppVersion).Close());
        }
    }

    /// <summary>
    /// The missions since the last report, sent as played on <paramref name="app"/>. On failure they're kept for the
    /// next, unless that's a later version's (the game updated meanwhile): one version's play never counts as
    /// another's.
    /// </summary>
    void SendMissions(std::string app)
    {
        auto missions = std::make_shared<const MCTally>(std::exchange(State.Missions, MCTally{}));

        if (app == Machine.AppVersion)
        {
            SendingMissions.push_back(missions);
        }

        WriteState();
        // Port-only (Redux HD): the menus' frames, and the mods of the mission just played, go with this run's version's
        // play only.
        const bool isThisRuns = app == Machine.AppVersion;
        const std::shared_ptr<const MCTally> menus = isThisRuns ? TakeMenus() : nullptr;
        MCJsonObject report = ReportStart("missions", app)
                                  .Raw("display", DisplayJson())
                                  .Raw("settings", SettingsJson())
                                  .Raw("play", PlayJson(*missions).Close());

        if (isThisRuns)
        {
            AddMods(report, Play.Mods, Play.ModPrints);
        }

        AddMenus(report, menus);
        SendReport(report.Close(),
                   [missions = std::move(missions), menus, app = std::move(app)](bool sent)
                   {
                       std::erase(SendingMissions, missions);

                       if (!sent)
                       {
                           KeepMenus(menus);
                       }

                       if (!sent && State.MissionsApp != app)
                       {
                           SDL_Log("Reports: %d missions on %s weren't taken, and the game is %s now: not sent",
                                   missions->Count, app.c_str(), State.MissionsApp.c_str());
                           return;
                       }

                       if (!sent)
                       {
                           State.Missions.Add(*missions);
                       }

                       WriteState();
                   });
    }

    /// <summary>Port-only (Redux HD): a match's way to its host as its report says it; none when it isn't known.</summary>
    std::optional<std::string_view> RouteName(MCTelemetry::MCMatchRoute route)
    {
        switch (route)
        {
            case MCTelemetry::MCMatchRoute::Launcher:
                return "launcher";
            case MCTelemetry::MCMatchRoute::Direct:
                return "direct";
            case MCTelemetry::MCMatchRoute::Relay:
                return "relay";
            case MCTelemetry::MCMatchRoute::Network:
                return "network";
            case MCTelemetry::MCMatchRoute::Unknown:
                break;
        }

        return std::nullopt;
    }

    /// <summary>
    /// Port-only (Redux HD): <paramref name="delays"/>' delay at <paramref name="share"/> of them, in milliseconds: past
    /// the histogram's end, the worst.
    /// </summary>
    int64_t DelayAt(const MCDelays& delays, double share)
    {
        const size_t bucket = BucketAt(delays.Histogram, share).value_or(0);
        return bucket + 1 < DelayBuckets ? static_cast<int64_t>(bucket) : delays.Worst;
    }

    /// <summary>Port-only (Redux HD): how many <paramref name="delays"/> there were, their median and 95th percentile.</summary>
    MCJsonObject DelaysJson(const MCDelays& delays)
    {
        MCJsonObject json;
        json.Integer("count", delays.Count)
            .Integer("p50", DelayAt(delays, MedianShare))
            .Integer("p95", DelayAt(delays, SlowShare));
        return json;
    }

    /// <summary>
    /// Port-only (Redux HD): adds the match's network to <paramref name="report"/> as its "network", where there is
    /// anything to say: a guest's way to its host, the round trips (a guest's to its host; the host's to each guest,
    /// in the order of their own figures, so not even who joined first is said), and how long a guest's move orders took.
    /// </summary>
    void AddNetwork(MCJsonObject& report, const std::optional<MCMatchNetwork>& network)
    {
        if (!network.has_value())
        {
            return;
        }

        MCJsonObject json;
        const std::optional<std::string_view> route = RouteName(network->Route);

        if (route.has_value())
        {
            json.Text("route", *route);
        }

        if (!network->RoundTrips.empty())
        {
            std::vector<std::string> roundTrips;

            for (const MCDelays& delays : network->RoundTrips | std::views::values)
            {
                roundTrips.push_back(DelaysJson(delays).Integer("worst", delays.Worst).Close());
            }

            std::ranges::sort(roundTrips);
            std::string array;

            for (const std::string& roundTrip : roundTrips)
            {
                array += (array.empty() ? "" : ",") + roundTrip;
            }

            json.Raw("roundTrips", "[" + array + "]");
        }

        if (network->OrderAnswers.Count > 0)
        {
            json.Raw("orderAnswers", DelaysJson(network->OrderAnswers).Close());
        }

        if (network->OrderMoves.Count > 0)
        {
            json.Raw("orderMoves", DelaysJson(network->OrderMoves).Close());
        }

        if (const std::string text = json.Close(); text != MCJsonObject().Close())
        {
            report.Raw("network", text);
        }
    }

    /// <summary>The match just played, sent.</summary>
    void SendMatch()
    {
        const std::shared_ptr<const MCTally> menus = TakeMenus();
        MCJsonObject report = ReportStart("match", Machine.AppVersion)
                                  .Raw("display", DisplayJson())
                                  .Raw("settings", SettingsJson())
                                  .Raw("play", PlayJson(Play.Tally)
                                                   .Text("mission", Play.Mission)
                                                   .Integer("players", Play.Players)
                                                   .Flag("server", Play.Server)
                                                   .Integer("playersLost", Play.PlayersLost)
                                                   .Integer("coopDrifts", Play.CoopDrifts)
                                                   .Close());
        AddMods(report, Play.Mods, Play.ModPrints);
        AddNetwork(report, Play.Network);
        AddMenus(report, menus);
        SendReport(report.Close(),
                   [menus](bool sent)
                   {
                       if (!sent)
                       {
                           KeepMenus(menus);
                       }
                   });
    }

    /// <summary>A link's path as its report says it.</summary>
    std::string_view PathName(MCIceLink::Path path)
    {
        switch (path)
        {
            case MCIceLink::Path::DirectIpv6:
                return "direct6";
            case MCIceLink::Path::DirectIpv4:
                return "direct4";
            case MCIceLink::Path::Relay:
                return "relay";
            case MCIceLink::Path::Service:
                return "websocket";
            case MCIceLink::Path::None:
                break;
        }

        return "none";
    }

    /// <summary>How a link ended, as its report says it.</summary>
    std::string_view EndName(MCLinkEnd end)
    {
        switch (end)
        {
            case MCLinkEnd::NoGame:
                return "noGame";
            case MCLinkEnd::Unanswered:
                return "unanswered";
            case MCLinkEnd::GuestLeft:
                return "guestLeft";
            case MCLinkEnd::NoPath:
                return "noPath";
            case MCLinkEnd::NoChannel:
                return "noChannel";
            case MCLinkEnd::Closed:
                return "closed";
            case MCLinkEnd::Lost:
                return "lost";
            case MCLinkEnd::Unused:
                return "unused";
            case MCLinkEnd::CutOff:
                return "cutOff";
            case MCLinkEnd::Left:
                return "left";
        }

        return "unknown";
    }

    /// <summary>A refused load's reason, as its report names it.</summary>
    std::string_view RefusalName(MCLoadRefusal reason)
    {
        switch (reason)
        {
            case MCLoadRefusal::Other:
                return "other";
            case MCLoadRefusal::Unopened:
                return "unopened";
            case MCLoadRefusal::NotPacked:
                return "notPacked";
            case MCLoadRefusal::Unreadable:
                return "unreadable";
            case MCLoadRefusal::MissionPast:
                return "missionPast";
            case MCLoadRefusal::NoMission:
                return "noMission";
            case MCLoadRefusal::CampaignEnd:
                return "campaignEnd";
            case MCLoadRefusal::Components:
                return "components";
            case MCLoadRefusal::NoResults:
                return "noResults";
            case MCLoadRefusal::Ground:
                return "ground";
            case MCLoadRefusal::NeedsPackage:
                return "needsPackage";
            case MCLoadRefusal::Campaign:
                return "campaign";
            case MCLoadRefusal::BattleLater:
                return "battleLater";
            case MCLoadRefusal::BattleDamaged:
                return "battleDamaged";
            case MCLoadRefusal::BattleMap:
                return "battleMap";
            case MCLoadRefusal::BattleUnread:
                return "battleUnread";
        }

        return "unknown";
    }

    /// <summary>The kinds of address an end offered, as WebRTC's stats name them ("host,srflx,relay"; "" none).</summary>
    std::string OfferedNames(const MCIceLink::Offered& offered)
    {
        std::string names;

        for (const auto& [taken, name] : {std::pair{offered.Host, "host"}, std::pair{offered.Reflexive, "srflx"},
                                          std::pair{offered.Relay, "relay"}})
        {
            if (taken)
            {
                names += names.empty() ? "" : ",";
                names += name;
            }
        }

        return names;
    }

    std::string_view PhaseName(MCPhase phase)
    {
        switch (phase)
        {
            case MCPhase::Menus:
                return "menus";
            case MCPhase::Loading:
                return "loading";
            case MCPhase::Mission:
                return "mission";
            case MCPhase::Match:
                return "match";
            case MCPhase::Results:
                return "results";
            case MCPhase::Starting:
                return "starting";
        }

        return "unknown";
    }

    /// <summary>The black box's events, oldest first, as a report holds them.</summary>
    std::vector<std::string> EventLines(const MCBlackBox& box)
    {
        std::vector<std::string> lines;
        const uint32_t count = std::min<uint32_t>(box.Written, BlackBoxEvents);
        const uint32_t first = box.Written - count;

        for (uint32_t i = first; i < box.Written; i++)
        {
            const MCBlackBoxEvent& event = box.Events[i % BlackBoxEvents];
            const double seconds = event.Milliseconds / MillisecondsPerSecond;

            switch (event.Kind)
            {
                case MCEventKind::Phase:
                    lines.push_back(std::format("{:.1f}s {}", seconds, PhaseName(static_cast<MCPhase>(event.Value))));
                    break;
                case MCEventKind::MessageIn:
                case MCEventKind::MessageOut:
                    lines.push_back(std::format("{:.1f}s {} {} x{} {}B", seconds,
                                                event.Kind == MCEventKind::MessageIn ? "in" : "out", event.Value,
                                                event.Count, event.Bytes));
                    break;
                case MCEventKind::PlayerLost:
                    lines.push_back(std::format("{:.1f}s player lost", seconds));
                    break;
                case MCEventKind::LoadRefused:
                    lines.push_back(std::format("{:.1f}s load refused: {}", seconds,
                                                RefusalName(static_cast<MCLoadRefusal>(event.Value))));
                    break;
                case MCEventKind::None:
                    break;
            }
        }

        return lines;
    }

    /// <summary>
    /// Port-only (Redux HD): the campaign the black box holds as a report says it: a package's id only when the release
    /// lists it, as a folder the player made can be named for anything.
    /// </summary>
    std::string_view ReportedCampaign(const MCBlackBox& box)
    {
        const std::string_view campaign = FieldText(box.Campaign);

        if (campaign.empty() || campaign == OriginalCampaign || campaign == ExpansionCampaign ||
            (Content.has_value() && std::ranges::contains(Content->Campaigns, campaign)))
        {
            return campaign;
        }

        return OtherCampaign;
    }

    /// <summary>
    /// The crash the last run ended in, with its black box. One <paramref name="unrecorded"/> as it came also says how
    /// long the game had stood still by its end (Port-only, Redux HD): another's may be the wait at its error box.
    /// </summary>
    void SendCrash(const MCCrash& crash, const MCBlackBox& box, bool unrecorded = false)
    {
        const auto innermost = [](std::span<const std::string> frames)
        { return JsonArray(frames.first(std::min(frames.size(), MaxCrashFrames))); };
        MCJsonObject state;
        state.Text("phase", PhaseName(box.Phase))
            .Text("mission", FieldText(box.Mission))
            .Integer("players", box.Players)
            .Flag("server", box.Server != 0)
            .Integer("playersLost", box.PlayersLost)
            .Number("minutes", box.PlaySeconds / SecondsPerMinute)
            .Integer("frames", box.Frames);

        if (const std::string_view campaign = ReportedCampaign(box); !campaign.empty())
        {
            state.Text("campaign", campaign);
        }

        // A mission's loading can still hold the one it was started from.
        if (const std::string_view screen = FieldText(box.Screen); !screen.empty() && InMenus(box.Phase))
        {
            state.Text("screen", screen);
        }

        if (unrecorded)
        {
            state.Integer("still", box.StillSeconds);
        }

        MCJsonObject ended;
        ended.Text("what", crash.What).Raw("frames", innermost(crash.Frames));

        if (!crash.Calls.empty())
        {
            ended.Raw("calls", innermost(crash.Calls));
        }

        if (const std::string_view driver = FieldText(box.StopDriver); !driver.empty())
        {
            ended.Text("driver", driver);
        }

        MCJsonObject report = ReportStart("crash", FieldText(box.App));
        report.Raw("crash", ended.Close()).Raw("state", state.Close()).Raw("events", JsonArray(EventLines(box)));
        AddMods(report, box.Mods, FieldText(box.ModPrints));
        SDL_Log("Reports: the last run ended badly (%s): sending its report", crash.What.c_str());
        SendReport(report.Close());
    }

    /// <summary>
    /// How the run that left <paramref name="box"/> ended badly: on an error box of the game's own, if it met one (its code
    /// and place: its words aren't kept), else as the system recorded it; none when neither says.
    /// </summary>
    std::optional<MCCrash> CrashOf(const MCBlackBox& box)
    {
        const std::string_view site = FieldText(box.StopSite);

        if (site.empty())
        {
            return Backend->Crash(box.Started);
        }

        MCCrash crash{.What = box.StopCode == 0 ? std::string("The game's own error box")
                                                : std::format("The game's own error box (code {:08X})", box.StopCode),
                      .Frames = {std::string(site)},
                      .Calls = LinesOf(FieldText(box.StopStack))};
        return crash;
    }

    /// <summary>Puts <paramref name="calls"/> in <paramref name="field"/>, the innermost first, none cut by its end.</summary>
    template <size_t N> void SetStack(std::array<char, N>& field, std::span<const std::string> calls)
    {
        std::string stack;

        for (const std::string& call : calls)
        {
            // As much of it as a report sends (Quote): a long C++ name leaves room for the calls after it.
            const std::string_view sent = std::string_view(call).substr(0, MaxTextLength);

            if (stack.size() + sent.size() + 1 >= N)
            {
                break;
            }

            stack += sent;
            stack += BoxLineEnd;
        }

        SetField(field, stack);
    }

    /// <summary>Notes <paramref name="kind"/> in the black box (a repeat of a recent one adds to it).</summary>
    void Record(MCEventKind kind, uint16_t value, size_t bytes = 0)
    {
        const auto milliseconds = static_cast<uint32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - RunStart).count());
        const auto addedBytes = static_cast<uint32_t>(std::min<size_t>(bytes, std::numeric_limits<uint32_t>::max()));

        if (kind == MCEventKind::MessageIn || kind == MCEventKind::MessageOut)
        {
            for (uint32_t back = 1; back <= std::min(CoalesceEvents, Box.get().Written); back++)
            {
                MCBlackBoxEvent& event = Box.get().Events[(Box.get().Written - back) % BlackBoxEvents];

                if (event.Kind == kind && event.Value == value)
                {
                    event.Milliseconds = milliseconds;
                    event.Count++;
                    event.Bytes += addedBytes;
                    return;
                }
            }
        }

        Box.get().Events[Box.get().Written % BlackBoxEvents] = {milliseconds, kind, value, 1, addedBytes};
        Box.get().Written++;
    }

    void SetPhase(MCPhase phase)
    {
        Box.get().Phase = phase;
        Record(MCEventKind::Phase, static_cast<uint16_t>(phase));
    }

    /// <summary>
    /// Maps the black box, and gives back what the last run left in it when that run ended badly (no clean quit, or on an
    /// error box of the game's own).
    /// </summary>
    std::optional<MCBlackBox> OpenBlackBox()
    {
        const std::span<std::byte> mapped = Backend->MapBlackBox(sizeof(MCBlackBox));
        std::optional<MCBlackBox> last;

        if (mapped.size() >= sizeof(MCBlackBox))
        {
            MCBlackBox previous;
            std::memcpy(&previous, mapped.data(), sizeof(MCBlackBox));

            // An earlier version's, which may have written over a box of this one's: what its layout lacks isn't its own.
            const bool noStop = previous.Layout == BlackBoxNoStopLayout;
            const bool noPlace = noStop || previous.Layout == BlackBoxNoPlaceLayout;
            const bool noMods = noPlace || previous.Layout == BlackBoxNoModsLayout;
            const bool noHeartbeat = noMods || previous.Layout == BlackBoxNoHeartbeatLayout;
            const bool noStill = noHeartbeat || previous.Layout == BlackBoxNoStillLayout;

            if (noStop)
            {
                previous.StopCode = 0;
                previous.StopSite = {};
            }

            if (noPlace)
            {
                previous.Campaign = {};
                previous.Screen = {};
                previous.StopDriver = {};
                previous.StopStack = {};
            }

            if (noMods)
            {
                previous.Mods = 0;
                previous.ModPrints = {};
            }

            if (noHeartbeat)
            {
                previous.Alive = 0;
                previous.StillSeconds = 0;
                previous.Process = 0;
            }

            if (noStill)
            {
                previous.Launched = 0;
                previous.StillLooking = 0;
                previous.StillStack = {};
            }

            if (previous.Magic == BlackBoxMagic && (previous.Layout == BlackBoxLayout || noStill) &&
                (previous.Running != 0 || !FieldText(previous.StopSite).empty()))
            {
                last = previous;
            }

            // The mapping is page-aligned plain memory: the box is written in place (its layout is trivially copyable).
            Box = *reinterpret_cast<MCBlackBox*>(mapped.data());
        }

        Box.get() = {};
        Box.get().Magic = BlackBoxMagic;
        Box.get().Layout = BlackBoxLayout;
        Box.get().Running = 1;
        Box.get().Started = Backend->Now();
        Box.get().Process = Backend->Process();
        Box.get().Launched = Backend->EndsWithStarter() ? 1 : 0;
        SetField(Box.get().App, Machine.AppVersion);
        RunStart = Clock::now();
        SetPhase(MCPhase::Starting);
        return last;
    }

    /// <summary>What the last runs kept, read; a copy whose reports went before there were IDs gets one now.</summary>
    void ReadStateWithId()
    {
        ReadState();

        if (KeepId())
        {
            WriteState();
        }
    }

    /// <summary>Whether the last run's end can be reported: REPORTS on, the player decided, and the copy has its ID.</summary>
    bool EndingGoes()
    {
        return GReports != 0 && Decided() && !State.Id.empty();
    }

    /// <summary>
    /// Port-only (Redux HD): the last run ended with no crash recorded (<see cref="AskEnding"/>), and
    /// <paramref name="ending"/> is what the system knows of it: reported as its record has it, else as frozen or as ended
    /// at once. One the computer's own shutdown ended isn't, unless it was frozen: the player may have restarted for that.
    /// </summary>
    void SendUnrecorded(const MCTelemetry::MCEnding& ending)
    {
        const std::optional<MCBlackBox> run = std::exchange(Unrecorded, std::nullopt);

        if (!run.has_value() || !EndingGoes())
        {
            return;
        }

        const bool loading = run->Phase == MCPhase::Starting || run->Phase == MCPhase::Loading;
        const uint32_t frozenLoad = run->Launched != 0 ? FrozenLaunchedLoadSeconds : FrozenLoadSeconds;
        const bool frozen = run->StillSeconds >= (loading ? frozenLoad : FrozenSeconds) || run->StillLooking != 0;

        // Where it stood, a slow start or load the player gave up on too.
        const std::vector<std::string> stuckIn =
            run->StillSeconds >= FrozenSeconds ? LinesOf(FieldText(run->StillStack)) : std::vector<std::string>();

        if (ending.Record.has_value())
        {
            MCTelemetry::MCCrash crash = *ending.Record;

            if (crash.Frames.empty())
            {
                crash.Frames = stuckIn;
            }

            SendCrash(crash, *run, true);
        }
        else if (!frozen && !ending.ComputerEnded && run->Launched != 0)
        {
            // MechCommander Online's launcher closes every guest's game as the host's link ends: no fault of the game's.
            // One of the game's own has the system's record, or its own.
            SDL_Log("Reports: the last run was well when it ended: its launcher closed it");
        }
        else if (frozen || !ending.ComputerEnded)
        {
            SendCrash(
                {.What = frozen ? "No crash record: frozen" : "No crash record: ended at once", .Frames = stuckIn},
                *run, true);
        }
    }

    /// <summary>
    /// Port-only (Redux HD): the last run ended badly with no crash recorded: the system is asked what it knows, off the
    /// game's thread, and the report goes as its answer comes in (<see cref="SendUnrecorded"/>). Only a run with a
    /// heartbeat: an older version's says too little.
    /// </summary>
    void AskEnding()
    {
        if (!LastRun.has_value() || LastRun->Alive == 0 || !EndingGoes())
        {
            return;
        }

        Unrecorded = std::exchange(LastRun, std::nullopt);
        Backend->LastEnding({.Started = Unrecorded->Started,
                             .Alive = Unrecorded->Alive,
                             .Process = Unrecorded->Process,
                             .Starting = Unrecorded->Phase == MCPhase::Starting},
                            [generation = Generation](MCTelemetry::MCEnding ending)
                            {
                                MCInbox& inbox = Inbox();
                                const std::scoped_lock lock(inbox.Lock);
                                inbox.Ending = MCEndingReply{generation, std::move(ending)};
                            });
    }

    /// <summary>
    /// Sends the crash the last run ended in, once, when reports go (<see cref="EndingGoes"/>). One the system hasn't
    /// recorded yet is looked for again at the next call.
    /// </summary>
    void SendLastCrash()
    {
        if (!LastRun.has_value() || !EndingGoes())
        {
            return;
        }

        if (const std::optional<MCCrash> crash = CrashOf(*LastRun); crash.has_value())
        {
            SendCrash(*crash, *LastRun);
            LastRun.reset();
        }
    }

    /// <summary>Asks the server where the player is, and what's due: the notice or the question.</summary>
    void AskRegion()
    {
        const int64_t day = Today();

        for (const std::string& country : Backend->LocalCountries())
        {
            // The system's own settings say the question is due: nothing is sent first, not even the region's.
            if (MCTelemetry::AskFirst(country, day))
            {
                SetPrompt(MCPrompt::Ask);
                return;
            }
        }

        Request(RegionPath, {},
                [day](int32_t status, const std::string& reply)
                {
                    // The player chose REPORTS in HD OPTIONS while the server was asked: nothing is due.
                    if (Decided())
                    {
                        return;
                    }

                    if (status != HttpOk)
                    {
                        SDL_Log("Reports: the region wasn't found (status %d): the next start asks again", status);
                        return;
                    }

                    const std::string_view country = JsonValue(reply, "country").value_or("");
                    const bool ask = JsonValue(reply, "ask").value_or("true") != "false";
                    SDL_Log("Reports: the region is %.*s", static_cast<int>(country.size()), country.data());
                    const MCPrompt notice =
                        std::ranges::contains(IdNoticeCountries, country) ? MCPrompt::NoticeWithId : MCPrompt::Notice;
                    SetPrompt(ask || MCTelemetry::AskFirst(country, day) ? MCPrompt::Ask : notice);
                });
    }
}

auto MCTelemetry::SetBackend(std::unique_ptr<MCBackend> backend) -> void
{
    // The heartbeat's thread ends first: it reads the backend and writes in the box.
    Heartbeat = {};
    HeartbeatSeen.reset();
    Unrecorded.reset();
    // The box leaves the old backend's mapping before the backend (and its mapping) goes.
    Box = MemoryBox;
    MemoryBox = {};
    Backend = std::move(backend);
    Generation++;
    Handlers.clear();
    SendingMissions.clear();
    Started = false;
    Opening = MCOpening::WaitingForScreen;
    Machine = {};
    State = {};
    Play = {};
    Menus = {};
    Pending = MCPrompt::None;
    DropFrame();
    LinkReports = 0;
    LoadReports = 0;
    DataReports.clear();
    LastRun.reset();

    if (Backend != nullptr)
    {
        Machine = Backend->Machine();
        LastRun = OpenBlackBox();
    }
}

auto MCTelemetry::ContentOf(MCUpdateDisk& disk, const std::filesystem::path& gameFolder,
                            const MCInstalled::MCRecord& record, uint64_t runningBuild) -> std::optional<MCContent>
{
    if (record.Release == 0)
    {
        return std::nullopt;
    }

    const std::optional<MCInstalled::MCDue> due = MCInstalled::DueFor(disk, gameFolder, record, runningBuild);
    MCContent content{.Release = record.Release, .Due = due ? std::optional(due->Release) : std::nullopt};

    if (record.Sets.contains(MCContentList::Hd2xSet))
    {
        content.ArtScale = TwoXArtScale;
    }
    else if (record.Sets.contains(MCContentList::HdSet))
    {
        content.ArtScale = FullArtScale;
    }

    std::ranges::transform(record.Packages, std::back_inserter(content.Campaigns), &MCContentList::MCPackage::Id);
    return content;
}

auto MCTelemetry::SetContent(std::optional<MCContent> content) -> void
{
    Content = std::move(content);
}

auto MCTelemetry::Available() -> bool
{
    return Backend != nullptr;
}

auto MCTelemetry::KnownMachine() -> std::optional<MCMachine>
{
    if (Backend == nullptr)
    {
        return std::nullopt;
    }

    return Machine;
}

auto MCTelemetry::MCRunEnd::Looks(int64_t now) const -> int
{
    if (now - Alive > RecentEnd.count())
    {
        return 0;
    }

    return Starting ? StartLooks : RecordLooks;
}

auto MCTelemetry::Beat() -> void
{
    if (Backend == nullptr)
    {
        return;
    }

    const std::chrono::nanoseconds now = Backend->Awake();
    const uint32_t rounds = Rounds.load(std::memory_order_relaxed);

    if (!HeartbeatSeen.has_value() || HeartbeatSeen->Rounds != rounds || Resting.load(std::memory_order_relaxed))
    {
        HeartbeatSeen = MCHeartbeatSeen{.Rounds = rounds, .Changed = now};
        Box.get().StillStack.front() = '\0';
    }

    Box.get().StillSeconds =
        static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(now - HeartbeatSeen->Changed).count());
    Box.get().Alive = Backend->Now();

    // After what says it's frozen: a look at its calls may itself wait for what the game holds.
    if (Box.get().StillSeconds >= FrozenSeconds && now >= HeartbeatSeen->NextStack)
    {
        HeartbeatSeen->NextStack = now + StillStackPeriod;
        Box.get().StillLooking = 1;

        // One that said nothing leaves what the last did.
        if (const std::vector<std::string> calls = Backend->GameStack(); !calls.empty())
        {
            SetStack(Box.get().StillStack, calls);
        }

        Box.get().StillLooking = 0;
    }
}

MCTelemetry::MCRest::MCRest()
{
    Resting.store(true, std::memory_order_relaxed);
}

MCTelemetry::MCRest::~MCRest()
{
    Resting.store(false, std::memory_order_relaxed);
}

auto MCTelemetry::StartHeartbeat() -> void
{
    if (Backend == nullptr)
    {
        return;
    }

    Backend->WatchGame();

    try
    {
        Heartbeat = std::jthread(
            [](const std::stop_token& stop)
            {
                std::mutex lock;
                std::condition_variable_any stopped;
                std::unique_lock held(lock);

                for (uint32_t beat = 0; !stop.stop_requested(); beat++)
                {
                    Beat();

                    if (beat % KeepBeats == 0)
                    {
                        Backend->KeepBlackBox();
                    }

                    stopped.wait_for(held, stop, HeartbeatPeriod, [] { return false; });
                }
            });
    }
    catch (const std::system_error& error)
    {
        SDL_Log("Reports: no heartbeat (%s): a run that ends with no crash recorded goes unreported", error.what());
    }
}

auto MCTelemetry::SendLastRun() -> void
{
    if (Backend == nullptr || Started || !LastRun.has_value())
    {
        return;
    }

    const bool starting = LastRun->Phase == MCPhase::Starting;
    ReadStateWithId();
    SendLastCrash();

    // Port-only (Redux HD): a start may never get as far as Start: straight into a mission, or ended before it again.
    AskEnding();

    // Nothing to wait for when none was sent.
    for (const Clock::time_point end = Clock::now() + LastRunWait;
         starting && (Unrecorded.has_value() || !Handlers.empty()) && Clock::now() < end; Pump())
    {
        std::this_thread::sleep_for(LastRunLook);
    }
}

auto MCTelemetry::Start() -> void
{
    if (Backend == nullptr || Started)
    {
        return;
    }

    Started = true;
    SetPhase(MCPhase::Menus);
    ReadStateWithId();
    SendLastCrash();
    AskEnding();
    LastRun.reset();

    if (!Decided())
    {
        AskRegion();
    }

    SendOpenIfReady();
}

auto MCTelemetry::OpeningScreenShown() -> void
{
    if (Opening == MCOpening::WaitingForScreen)
    {
        Opening = MCOpening::ScreenShown;
        SendOpenIfReady();
    }
}

auto MCTelemetry::Quit() -> void
{
    Pump();
    Box.get().Running = 0;
}

auto MCTelemetry::DriverError(std::string_view words) -> std::string
{
    decltype(MCBlackBox::StopDriver) error;
    SetDriverError(error, words);
    return std::string(FieldText(error));
}

auto MCTelemetry::GameStopped(uint32_t code, const std::source_location& where, std::string_view report) -> void
{
    MCBlackBox& box = Box.get();

    if (!FieldText(box.StopSite).empty())
    {
        return;
    }

    // The file's name without its folder, which is the building machine's, or its extension.
    std::string_view file = where.file_name();
    file.remove_prefix(file.find_last_of("/\\") + 1);
    box.StopCode = code;
    SetField(box.StopSite, std::format("{}:{}", file.substr(0, file.find('.')), where.line()));
    SetDriverError(box.StopDriver, report);
    SetStack(box.StopStack, Backend != nullptr ? Backend->Stack() : std::vector<std::string>());
}

auto MCTelemetry::GameCrashed(std::string_view words) -> void
{
    MCBlackBox& box = Box.get();

    // An error box's report is of the box, not of a crash as the game ends after it: its own driver's error, or none, stays.
    if (FieldText(box.StopSite).empty())
    {
        SetDriverError(box.StopDriver, words);
    }
}

auto MCTelemetry::Prompt() -> MCPrompt
{
    return Pending;
}

auto MCTelemetry::Answered(bool send) -> void
{
    // Only an answer to what was shown counts (a late one never overrides REPORTS chosen in HD OPTIONS).
    if (Backend == nullptr || Pending == MCPrompt::None)
    {
        return;
    }

    SDL_Log("Reports: %s", send ? "on" : "off (the player's answer)");
    GReports = send ? 1 : 0;
    Chosen();
}

auto MCTelemetry::Chosen() -> void
{
    if (Backend == nullptr)
    {
        return;
    }

    State.Seen = ReportVersion;
    KeepId();
    WriteState();
    SetPrompt(MCPrompt::None);
    SendOpenIfReady();
}

auto MCTelemetry::Reporting() -> bool
{
    // The ID is made as the player accepts (KeepId). REPORTS turned on in Preferences and not yet kept isn't leave: an
    // internet game's link ending behind the screen, or a player kept out over the game's data, was reported there and
    // then, under no ID, and CANCEL couldn't take it back.
    return Backend != nullptr && Started && GReports != 0 && Decided() && !State.Id.empty();
}

auto MCTelemetry::ReportingId() -> std::string
{
    return Reporting() ? State.Id : std::string();
}

auto MCTelemetry::SendFrameLog(std::string_view log, std::function<void(MCTaken)> done) -> void
{
    if (!Reporting())
    {
        done(MCTaken::NotNow);
        return;
    }

    Request(ReportPath,
            ReportStart("frames", Machine.AppVersion)
                .Raw("display", DisplayJson())
                .Raw("settings", SettingsJson())
                // Base64 needs no escaping, and Text cuts what's long.
                .Raw("log", std::format("\"{}\"", log))
                .Close(),
            [done = std::move(done)](int32_t status, const std::string&)
            {
                if (status != HttpOk)
                {
                    SDL_Log("Reports: the server didn't take a frame log (status %d)", status);
                }

                done(status == HttpOk                                     ? MCTaken::Taken
                     : status == HttpBadRequest || status == HttpTooLarge ? MCTaken::Refused
                                                                          : MCTaken::NotNow);
            });
}

auto MCTelemetry::MCProcessorTimes::Since(const MCProcessorTimes& start) const -> MCProcessorTimes
{
    // Never less than none: the computer's idle time and its whole aren't read at one instant.
    const auto since = [](std::chrono::nanoseconds now, std::chrono::nanoseconds then)
    { return std::max(now - then, std::chrono::nanoseconds{}); };
    MCProcessorTimes used;

    if (Thread.has_value() && start.Thread.has_value())
    {
        used.Thread = since(*Thread, *start.Thread);
    }

    if (Computer.has_value() && start.Computer.has_value())
    {
        used.Computer = MCComputer{.Busy = since(Computer->Busy, start.Computer->Busy),
                                   .Capacity = since(Computer->Capacity, start.Computer->Capacity)};
    }

    return used;
}

auto MCTelemetry::Frame() -> void
{
    // No clock is read for a frame no report can come of.
    if (Backend == nullptr || !Measured())
    {
        Unseen();
        return;
    }

    const MCFrameLog::MCWaits waits = MCFrameLog::TakeWaits();
    const std::optional<double> files = MCFirstUses::TakeFileWait();
    MCFrameLog::TimeWaits(true);
    // By the time awake, so a frame across the machine asleep counts only its waking part.
    const MCFrameStart now{.Awake = Backend->Awake(), .Used = Backend->ProcessorTimes()};
    const std::optional<MCFrameStart> last = std::exchange(LastFrame, now);

    if (last.has_value())
    {
        Frame(std::chrono::duration<double, std::milli>(now.Awake - last->Awake).count(),
              {.ShowMilliseconds = waits.ShowMilliseconds,
               .WaitTimeouts = waits.Timeouts,
               .HeldMilliseconds = waits.HeldMilliseconds,
               .GraphicsMilliseconds = waits.GraphicsMilliseconds,
               .FilesMilliseconds = files,
               .Logged = MCFrameLog::Enabled(),
               .Used = now.Used.Since(last->Used)});
    }
    else
    {
        // Nothing to measure from: the first frame, the first after a load (the load isn't a frame), or the first the
        // player saw after some they didn't.
        FrameWeather = 1.0f;
        Tick();
    }
}

auto MCTelemetry::Unseen() -> void
{
    // Its waits are taken, so never counted in the next frame's, and none is timed until a frame is measured again.
    MCFrameLog::TakeWaits();
    MCFirstUses::TakeFileWait();
    MCFrameLog::TimeWaits(false);
    FrameWeather = 1.0f;
    DropFrame();

    if (Backend != nullptr)
    {
        Tick();
    }
}

auto MCTelemetry::Frame(double milliseconds, const MCFrameParts& parts) -> void
{
    const float weather = std::exchange(FrameWeather, 1.0f);

    if (Backend == nullptr)
    {
        return;
    }

    // Before the replies are handled: a freeze's place in the minute is when it ended, not when reports.cfg was written.
    if (!Measured())
    {
        DropFrame();
    }
    else if (Play.Running)
    {
        CountBattleFrame(milliseconds, parts, weather);
    }
    else
    {
        CountFrame(Menus, milliseconds, parts);
        CountWork(Menus, milliseconds, parts);
    }

    Tick();
}

auto MCTelemetry::PlayLoading(std::string_view mission, bool match) -> void
{
    // A name only, should a mission ever be loaded by its path (which can hold the player's name).
    mission = mission.substr(mission.find_last_of("/\\") + 1);
    Play = {};
    Play.Loading = true;
    Play.Match = match;
    Play.Id = Reporting() ? State.Id : std::string();
    Play.Mission = mission;
    Play.LoadStart = Clock::now();
    SetField(Box.get().Mission, mission);
    Box.get().Players = 0;
    Box.get().Server = 0;
    Box.get().PlayersLost = 0;
    Box.get().PlaySeconds = 0.0f;
    SetPhase(MCPhase::Loading);
}

auto MCTelemetry::LauncherStarted() -> void
{
    Box.get().Launched = 1;
}

auto MCTelemetry::ModsPlayed(std::span<const std::string> fingerprints) -> void
{
    std::string prints;

    for (const std::string& fingerprint : fingerprints.first(std::min(fingerprints.size(), MostModPrints)))
    {
        prints += fingerprint + BoxLineEnd;
    }

    Box.get().Mods = static_cast<uint32_t>(fingerprints.size());
    SetField(Box.get().ModPrints, prints);
}

auto MCTelemetry::PlayLoaded() -> void
{
    if (Play.Loading)
    {
        Play.LoadEnd = Clock::now();
    }
}

auto MCTelemetry::PlayStarted(int32_t players, bool server) -> void
{
    if (!Play.Loading)
    {
        return;
    }

    Play.Loading = false;
    Play.Running = true;
    Play.Players = players;
    Play.Server = server;
    Play.Mods = Box.get().Mods;
    Play.ModPrints = FieldText(Box.get().ModPrints);
    Play.Tally.Count = 1;
    Play.Tally.LoadSeconds =
        std::chrono::duration<double>(Play.LoadEnd.value_or(Clock::now()) - Play.LoadStart).count();
    // The frame the load took isn't play: the next frame measures from the next.
    DropFrame();
    Box.get().Players = static_cast<uint8_t>(std::clamp(players, 0, static_cast<int32_t>(UINT8_MAX)));
    Box.get().Server = server ? 1 : 0;
    SetPhase(Play.Match ? MCPhase::Match : MCPhase::Mission);
}

auto MCTelemetry::PlayEnded() -> void
{
    // Port-only (Redux HD): the frame the play ends in (the battle's last, or its world taken down) isn't the menus':
    // they're measured from the next.
    DropFrame();

    if (!Play.Running)
    {
        Play = {};
        SetPhase(MCPhase::Menus);
        return;
    }

    SetPhase(MCPhase::Results);

    if (BattleCounts() && Play.Tally.Seconds >= MinimumPlaySeconds)
    {
        if (Play.Match)
        {
            SendMatch();
        }
        else
        {
            // The first mission on a new version (the game updated): the play before it goes under the version it was
            // played on, and this one's at once, so a copy's update shows the day it plays. A tally kept by an older
            // build has no version: it goes with this one's, as before.
            const bool updated = State.MissionsApp != Machine.AppVersion;

            if (updated && !State.MissionsApp.empty() && State.Missions.Count > 0)
            {
                SendMissions(State.MissionsApp);
            }

            State.Missions.Add(Play.Tally);
            State.MissionsApp = Machine.AppVersion;
            SendMissions(Machine.AppVersion);
        }
    }

    Play = {};
}

auto MCTelemetry::PlayerLost() -> void
{
    if (Play.Running)
    {
        Play.PlayersLost++;
    }

    Box.get().PlayersLost = static_cast<uint8_t>(std::min<int32_t>(Box.get().PlayersLost + 1, UINT8_MAX));
    Record(MCEventKind::PlayerLost, 0);
}

auto MCTelemetry::CoopDrift() -> void
{
    if (Play.Running)
    {
        Play.CoopDrifts++;
    }
}

auto MCTelemetry::MatchBegan(bool server, MCMatchRoute route) -> void
{
    // The host's start may come before this game's own play begins (PlayStarted).
    if ((Play.Loading || Play.Running) && Play.Match)
    {
        Play.Network = MCMatchNetwork{.Server = server, .Route = route, .Began = MCPort::Milliseconds()};
    }
}

auto MCTelemetry::RoundTrip(uint32_t player, std::chrono::milliseconds took, bool toGuest) -> void
{
    if (!Play.Running || !Play.Network.has_value() || Play.Network->Server != toGuest ||
        took > std::chrono::milliseconds(MCPort::Milliseconds() - Play.Network->Began))
    {
        return;
    }

    std::map<uint32_t, MCDelays>& roundTrips = Play.Network->RoundTrips;

    if (roundTrips.contains(player) || roundTrips.size() < MaxRoundTripPlayers)
    {
        roundTrips[player].Add(took);
    }
}

auto MCTelemetry::OrderAnswered(std::chrono::milliseconds took) -> void
{
    if (Play.Running && Play.Network.has_value())
    {
        Play.Network->OrderAnswers.Add(took);
    }
}

auto MCTelemetry::OrderMoved(std::chrono::milliseconds took) -> void
{
    if (Play.Running && Play.Network.has_value())
    {
        Play.Network->OrderMoves.Add(took);
    }
}

auto MCTelemetry::MovieFellBehind() -> void
{
    if (Reporting())
    {
        State.Missions.MoviesBehind++;
        WriteState();
    }
}

auto MCTelemetry::WeatherDrawn(float share) -> void
{
    FrameWeather = share;
}

auto MCTelemetry::LinkEnded(const MCLink& link) -> void
{
    if (!Reporting())
    {
        return;
    }

    if (LinkReports >= MaxLinkReports)
    {
        if (LinkReports++ == MaxLinkReports)
        {
            SDL_Log("Reports: %d links reported this run: no more are", MaxLinkReports);
        }

        return;
    }

    LinkReports++;
    SendReport(ReportStart("link", Machine.AppVersion).Raw("link", LinkJson(link)).Close());
}

auto MCTelemetry::LinkJson(const MCLink& link) -> std::string
{
    MCJsonObject json;
    json.Text("role", link.Guest ? "guest" : "host").Flag("opened", link.Opened);

    if (link.Opened)
    {
        json.Text("path", PathName(link.Path));
    }

    json.Integer("setupMs", link.Setup.count())
        .Number("openMinutes", std::chrono::duration<double>(link.Open).count() / SecondsPerMinute)
        .Integer("bytesSent", static_cast<int64_t>(link.Carried.BytesSent))
        .Integer("bytesReceived", static_cast<int64_t>(link.Carried.BytesReceived));

    if (link.Carried.RoundTrip.has_value())
    {
        json.Integer("rttMs", link.Carried.RoundTrip->count());
    }

    json.Text("here", OfferedNames(link.Here)).Text("there", OfferedNames(link.There)).Text("end", EndName(link.End));
    return json.Close();
}

auto MCTelemetry::LoadRefused(const MCRefusedLoad& load) -> void
{
    Record(MCEventKind::LoadRefused, static_cast<uint16_t>(load.Reason));

    if (!Reporting())
    {
        return;
    }

    if (LoadReports >= MaxLoadReports)
    {
        if (LoadReports++ == MaxLoadReports)
        {
            SDL_Log("Reports: %d refused loads reported this run: no more are", MaxLoadReports);
        }

        return;
    }

    LoadReports++;
    MCJsonObject json;
    json.Text("reason", RefusalName(load.Reason)).Text("file", load.Kind).Flag("player", load.Player);
    const auto optional = [&json](std::string_view name, const auto& value)
    {
        if (value.has_value())
        {
            json.Integer(name, *value);
        }
    };

    optional("bytes", load.Bytes);
    optional("packets", load.Packets);
    optional("planet", load.Planet);
    optional("mission", load.Mission);
    optional("scenarios", load.Scenarios);
    optional("at", load.At);
    optional("entries", load.Entries);
    optional("format", load.Save.Format);

    // (Each already held to the form the reports take: see MCSaveDetail.)
    const auto text = [&json](std::string_view name, const std::string& value)
    {
        if (!value.empty())
        {
            json.Text(name, value);
        }
    };

    text("made", load.Save.MadeVersion);
    text("commit", load.Save.MadeCommit);

    if (load.Save.Quick.has_value())
    {
        json.Flag("quick", *load.Save.Quick);
    }

    text("fault", load.Save.Fault);
    text("section", load.Save.Section);
    text("field", load.Save.Field);
    text("driver", load.Driver);
    optional("tries", load.Tries);

    if (load.Up.has_value())
    {
        json.Flag("up", *load.Up);
    }

    MCJsonObject report = ReportStart("load", Machine.AppVersion);
    report.Raw("load", json.Close());
    AddMods(report, Box.get().Mods, FieldText(Box.get().ModPrints));
    SendReport(report.Close());
}

auto MCTelemetry::DataRefused(const MCDataRefusal& refusal) -> void
{
    if (!Reporting())
    {
        return;
    }

    const auto side = [](const MCDataSide& data)
    {
        return MCJsonObject()
            .Integer("release", data.Release)
            .Flag("copy", data.Copy)
            .Integer("others", data.Others)
            .Close();
    };

    MCJsonObject json;
    json.Text("mission", refusal.Mission).Raw("ours", side(refusal.Ours));

    if (refusal.Theirs.has_value())
    {
        json.Raw("theirs", side(*refusal.Theirs))
            .Flag("sharedDiffers", refusal.SharedDiffers)
            .Flag("missionDiffers", refusal.MissionDiffers);
    }

    std::string files;

    for (const MCDataRefusedFile& file : refusal.Files)
    {
        files += files.empty() ? "" : ",";
        files += MCJsonObject().Text("path", file.Path).Text("ours", file.Ours).Text("theirs", file.Theirs).Close();
    }

    const std::string data = json.Raw("files", "[" + files + "]").Close();

    if (DataReports.contains(data))
    {
        return;
    }

    if (DataReports.size() >= MaxDataReports)
    {
        SDL_Log("Reports: %zu refusals over the game's data reported this run: no more are", MaxDataReports);
        return;
    }

    DataReports.insert(data);
    SendReport(ReportStart("data", Machine.AppVersion).Raw("data", data).Close());
}

auto MCTelemetry::MessageIn(uint16_t type, size_t bytes) -> void
{
    Record(MCEventKind::MessageIn, type, bytes);
}

auto MCTelemetry::MessageOut(uint16_t type, size_t bytes) -> void
{
    Record(MCEventKind::MessageOut, type, bytes);
}

auto MCTelemetry::Percentile(std::span<const uint32_t> histogram, double share) -> double
{
    // The bucket that holds the frame at that share, by its upper edge.
    const std::optional<size_t> bucket = BucketAt(histogram, share);
    return bucket.has_value() ? static_cast<double>(*bucket + 1) * BucketMilliseconds : 0.0;
}

auto MCTelemetry::AskFirst(std::string_view country, int64_t day) -> bool
{
    constexpr size_t codeLength = 2;

    if (country.size() != codeLength || std::ranges::contains(AskCountries, country))
    {
        return true;
    }

    return country == India && day >= IndiaConsentDay;
}
