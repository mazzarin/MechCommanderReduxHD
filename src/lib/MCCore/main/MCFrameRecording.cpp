#include "stdafx.h"
#include "main/MCFrameRecording.h"
#include "gui/MCGuiSystem.h"
#include "iface/MCKeyBindings.h"
#include "lib/MCNewestJob.h"
#include "main/MCTelemetry.h"
#include "platform/MCFileSystem.h"
#include "platform/MCFrameLog.h"
#include "platform/MCThreadPriority.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "update/MCUpdateJson.h"

#include <miniz.h>

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/StringUtilities.h>

#include <deque>
#include <fstream>
#include <limits>

namespace
{
    using Clock = std::chrono::steady_clock;

    constexpr std::string_view FolderName = "frame logs";
    constexpr std::string_view LogExtension = ".log";
    /// <summary>
    /// Beside a log that waits to be sent: a file that holds the ID its reports went under as it was made. Made as the
    /// log starts, so one a crash ended goes at the next start.
    /// </summary>
    constexpr std::string_view UnsentExtension = ".unsent";
    constexpr size_t BytesPerKb = 1024;
    /// <summary>A packed log's base64, at most: with the rest of its report under the server's limit (its MAX_LOG_BODY_BYTES).</summary>
    constexpr size_t MostPackedBytes = 480 * BytesPerKb;
    constexpr std::chrono::seconds FailureShowsFor{4};

    constexpr const char* PlateDocument = "frame_log.rml";
    const std::string TimeId = "time";
    const std::string KeyId = "key";

    /// <summary>The log's time over the window (<c>ui/frame_log.rml</c>), over every screen (MCRmlMenus::Over).</summary>
    class MCFrameLogPlate final : public MCRmlScreen
    {
    public:
        MCFrameLogPlate() { SetDocument(PlateDocument); }

        bool OnlyWords() const override { return true; }

        void Say(const std::string& id, const std::string& words)
        {
            if (const MCOptionalRef<Rml::Element> place = ElementById(id); place.has_value())
            {
                place->get().SetInnerRML(Rml::StringUtilities::EncodeRml(words));
            }
        }
    };

    MCGuiHandle<MCFrameLogPlate> Plate;
    /// <summary>The plate's words (its time, its key's line), as last said.</summary>
    std::pair<std::string, std::string> Said;

    std::function<Clock::time_point()> TestClock;
    /// <summary>When the log running started; none while none runs.</summary>
    std::optional<Clock::time_point> Started;
    /// <summary>When a log's file couldn't be made, while that's said.</summary>
    std::optional<Clock::time_point> Failed;

    /// <summary>The logs that wait to be sent (their unsent files), once looked for.</summary>
    std::optional<std::deque<std::filesystem::path>> Unsent;
    /// <summary>The job packing the first of them, while it runs; whether it's on its way to the server.</summary>
    std::optional<uint64_t> Packing;
    /// <summary>The reports' ID that log was made under.</summary>
    std::string PackingId;
    bool Sending = false;

    /// <summary>Why a log isn't sent, and whether it may be at a later start.</summary>
    struct MCNotSent
    {
        std::string Why;
        bool Later = false;
    };

    Clock::time_point Now()
    {
        return TestClock ? TestClock() : Clock::now();
    }

    MCNewestJob<std::expected<std::string, MCNotSent>>& Packer()
    {
        static MCNewestJob<std::expected<std::string, MCNotSent>> packer;
        return packer;
    }

    /// <summary>A new log's name: when it starts, by the computer's clock.</summary>
    std::string NameNow()
    {
        SDL_Time now = 0;
        SDL_DateTime local{};
        constexpr bool LocalTime = true;

        if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &local, LocalTime))
        {
            SDL_Log("Frame log: the computer's clock can't be read: %s", SDL_GetError());
        }

        return std::format("{:04}-{:02}-{:02} {:02}-{:02}-{:02}", local.year, local.month, local.day, local.hour,
                           local.minute, local.second);
    }

    /// <summary>A file's bytes. One that's there but can't be read, as another program holds it, may be later.</summary>
    std::expected<std::string, MCNotSent> ReadWhole(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};

        if (!file.is_open() || file.bad())
        {
            std::error_code error;
            const bool there = std::filesystem::exists(path, error) || error;
            return std::unexpected(
                MCNotSent{.Why = std::format("{} can't be read", MCFileSystem::ToUtf8(path)), .Later = there});
        }

        return bytes;
    }

    void Remove(const std::filesystem::path& path)
    {
        if (std::error_code error; !std::filesystem::remove(path, error) && error)
        {
            SDL_Log("Frame log: %s can't be removed: %s", MCFileSystem::ToUtf8(path).c_str(), error.message().c_str());
        }
    }

    void ShowPlate(const std::string& time, const std::string& key)
    {
        if (Plate.Lock() == nullptr)
        {
            const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();

            if (!menus.has_value())
            {
                return;
            }

            Plate = menus->get().Over().CreateChild<MCFrameLogPlate>([](MCFrameLogPlate&) {});

            // The log runs without it: said, not stopped.
            if (const std::expected<void, std::string> opened = Plate.Lock()->Open(); !opened.has_value())
            {
                SDL_Log("Frame log: its time can't be shown: %s", opened.error().c_str());
                Plate.Lock()->Close();
                Plate.reset();
                return;
            }

            Said = {};
        }

        if (const std::pair said{time, key}; Said != said)
        {
            const std::shared_ptr<MCFrameLogPlate> plate = Plate.Lock();
            plate->Say(TimeId, time);
            plate->Say(KeyId, key);
            Said = said;
        }
    }

    void HidePlate()
    {
        if (const std::shared_ptr<MCFrameLogPlate> plate = Plate.Lock(); plate != nullptr)
        {
            plate->Close();
        }

        Plate.reset();
        Said = {};
    }

    void ShowTime()
    {
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(Now() - *Started).count();
        constexpr int64_t SecondsAMinute = 60;
        const std::string key = MCFrameRecording::KeyLabel();
        ShowPlate(std::format("Frame log {}:{:02}", seconds / SecondsAMinute, seconds % SecondsAMinute),
                  key.empty() ? std::string() : std::format("{} stops it.", key));
    }

    void Start()
    {
        // The command line's (-framelog), or a benchmark's: left to run.
        if (MCFrameLog::Enabled())
        {
            SDL_Log("Frame log: one is being written already");
            return;
        }

        const std::filesystem::path folder = MCFrameRecording::Folder();
        const std::filesystem::path log = folder / (NameNow() + std::string(LogExtension));
        // A folder that can't be made is said as the log that can't be written there.
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        Started = Now();
        // Before the log: what reading its document takes isn't the game's.
        ShowTime();

        if (!MCFrameLog::Open(log))
        {
            SDL_Log("Frame log: %s can't be written", MCFileSystem::ToUtf8(log).c_str());
            Started.reset();
            Failed = Now();
            ShowPlate(std::string(MCFrameRecording::FailedText), {});
            return;
        }

        Failed.reset();
        const std::optional<MCTelemetry::MCMachine> machine = MCTelemetry::KnownMachine();
        MCFrameLog::Line(std::format("game: {}, {}", machine.has_value() ? machine->AppVersion : std::string("a build"),
                                     DisplayDescription()));

        if (const std::string id = MCTelemetry::ReportingId(); !id.empty())
        {
            std::filesystem::path unsent = log;
            unsent.replace_extension(UnsentExtension);
            std::ofstream file(unsent, std::ios::binary);
            file << id;
            file.close();

            if (!file)
            {
                SDL_Log("Frame log: %s can't be written, so the log won't be sent",
                        MCFileSystem::ToUtf8(unsent).c_str());
            }

            // Looked for already: this one after them.
            else if (Unsent.has_value())
            {
                Unsent->push_back(std::move(unsent));
            }
        }
    }

    /// <summary>The logs in the folder that wait to be sent, the oldest first.</summary>
    std::deque<std::filesystem::path> FindUnsent()
    {
        std::vector<std::filesystem::path> found;
        std::error_code error;

        for (std::filesystem::directory_iterator at(MCFrameRecording::Folder(), error), end; !error && at != end;
             at.increment(error))
        {
            if (at->path().extension() == UnsentExtension)
            {
                found.push_back(at->path());
            }
        }

        std::ranges::sort(found);
        return {found.begin(), found.end()};
    }

    /// <summary>The log that <paramref name="unsent"/> marks to be sent.</summary>
    std::filesystem::path LogOf(std::filesystem::path unsent)
    {
        unsent.replace_extension(LogExtension);
        return unsent;
    }

    bool Deleted(const std::filesystem::path& path)
    {
        std::error_code error;
        return !std::filesystem::exists(path, error) && !error;
    }

    /// <summary>The first of the logs that wait is dealt with: its unsent file gone unless <paramref name="kept"/>.</summary>
    void NextUnsent(bool kept)
    {
        if (!kept)
        {
            Remove(Unsent->front());
        }

        Unsent->pop_front();
    }

    /// <summary>The first of the logs that wait isn't sent: its unsent file is kept only for a later start's try.</summary>
    void DontSend(const MCNotSent& reason)
    {
        SDL_Log("Frame log: one isn't sent%s: %s", reason.Later ? " yet" : "", reason.Why.c_str());
        Packing.reset();
        NextUnsent(reason.Later);
    }

    /// <summary>The first of the logs that wait on its way: packed on a thread of its own, then sent.</summary>
    void SendUnsent()
    {
        // The menus' every frame: with none waiting, not even the ID is copied.
        if (Sending || (Unsent.has_value() && Unsent->empty()))
        {
            return;
        }

        const std::string id = MCTelemetry::ReportingId();

        if (id.empty())
        {
            return;
        }

        if (!Unsent.has_value())
        {
            Unsent = FindUnsent();
        }

        if (Unsent->empty())
        {
            return;
        }

        const std::expected<std::string, MCNotSent> madeUnder =
            Packing.has_value() ? PackingId : ReadWhole(Unsent->front());

        if (!madeUnder.has_value())
        {
            DontSend(madeUnder.error());
            return;
        }

        // Made under an ID the player let go of since (REPORTS off, before or while it was packed): never sent.
        if (*madeUnder != id)
        {
            DontSend({.Why = "reports went off since"});
            return;
        }

        if (!Packing.has_value())
        {
            PackingId = id;
            Packing = Packer().Ask(
                [log = LogOf(Unsent->front()), like = MCCurrentThreadPriority()]
                {
                    constexpr bool Below = true;

                    if (!MCSetCurrentThreadPriority(like, Below))
                    {
                        SDL_Log("Frame log: the packing's thread stays at the game's priority");
                    }

                    const Clock::time_point start = Clock::now();
                    auto packed = ReadWhole(log)
                                      .transform(MCFrameRecording::Sendable)
                                      .and_then(
                                          [](const std::string& text)
                                          {
                                              return MCFrameRecording::Packed(text).transform_error(
                                                  [](std::string why) { return MCNotSent{.Why = std::move(why)}; });
                                          });
                    const std::chrono::duration<double, std::milli> took = Clock::now() - start;
                    SDL_Log("Frame log: packed to %zu KB in %.0f ms",
                            packed.has_value() ? packed->size() / BytesPerKb : 0, took.count());
                    return packed;
                });
            return;
        }

        const std::optional<std::expected<std::string, MCNotSent>> packed = Packer().Ended(*Packing);

        if (!packed.has_value())
        {
            return;
        }

        if (!packed->has_value() || (*packed)->size() > MostPackedBytes)
        {
            DontSend(packed->has_value() ? MCNotSent{.Why = "it's too large"} : packed->error());
            return;
        }

        // Its log, or the file that marks it, deleted since it was read (a new log puts off this one's sending).
        if (Deleted(LogOf(Unsent->front())) || Deleted(Unsent->front()))
        {
            DontSend({.Why = "it was deleted"});
            return;
        }

        Packing.reset();
        Sending = true;
        MCTelemetry::SendFrameLog(**packed,
                                  [](MCTelemetry::MCTaken taken)
                                  {
                                      Sending = false;
                                      // Not taken now: at the next start.
                                      NextUnsent(taken == MCTelemetry::MCTaken::NotNow);
                                  });
    }
}

auto MCFrameRecording::Folder() -> std::filesystem::path
{
    return MCFileSystem::UserRoot() / FolderName;
}

auto MCFrameRecording::OpenFolder() -> void
{
    // A folder that can't be made is said as one that doesn't open.
    std::error_code error;
    std::filesystem::create_directories(Folder(), error);
    MCFileSystem::ShowFolder(Folder());
}

auto MCFrameRecording::KeyLabel() -> std::string
{
    return MCKeyBindings::KeyLabel(MCKeyBindings::Player()[static_cast<size_t>(MCKeyCommand::FrameLog)]);
}

auto MCFrameRecording::Press() -> void
{
    if (Running())
    {
        Stop();
    }
    else
    {
        Start();
    }
}

auto MCFrameRecording::TakeKey(const SDL_KeyboardEvent& key) -> bool
{
    const uint32_t bound = MCKeyBindings::Player()[static_cast<size_t>(MCKeyCommand::FrameLog)];

    if (bound == MCKeyBindings::NoKey || MCKeyBindings::FromKeyEvent(key) != bound)
    {
        return false;
    }

    // Once a press, not at a held key's repeats.
    if (key.down && !key.repeat)
    {
        Press();
    }

    return true;
}

auto MCFrameRecording::Running() -> bool
{
    return Started.has_value();
}

auto MCFrameRecording::Stop() -> void
{
    if (Started.has_value())
    {
        MCFrameLog::Close();
        Started.reset();
        HidePlate();
    }
}

auto MCFrameRecording::Tend(bool inBattle) -> void
{
    if (Running())
    {
        if (Now() - *Started >= Longest)
        {
            Stop();
        }
        else
        {
            ShowTime();
        }

        return;
    }

    if (Failed.has_value() && Now() - *Failed >= FailureShowsFor)
    {
        Failed.reset();
        HidePlate();
    }

    if (!inBattle)
    {
        SendUnsent();
    }
}

auto MCFrameRecording::Sendable(std::string_view log) -> std::string
{
    // As the log writes a note (MCFrameLog's writeFrame).
    const std::string label = std::format("* {}", MCFrameLog::LabelNote);
    std::string kept;
    kept.reserve(log.size());

    while (!log.empty())
    {
        const size_t end = log.find('\n');
        const std::string_view line = log.substr(0, end == std::string_view::npos ? log.size() : end + 1);
        log.remove_prefix(line.size());

        if (const size_t start = line.find_first_not_of(' ');
            start == std::string_view::npos || !line.substr(start).starts_with(label))
        {
            kept += line;
        }
    }

    return kept;
}

auto MCFrameRecording::Packed(std::string_view text) -> std::expected<std::string, std::string>
{
    if (text.size() > std::numeric_limits<mz_uint32>::max())
    {
        return std::unexpected("it's too long to pack");
    }

    const auto size = static_cast<mz_ulong>(text.size());
    mz_ulong packedSize = mz_compressBound(size);
    std::vector<uint8_t> packed(packedSize);

    if (const int result = mz_compress(packed.data(), &packedSize, reinterpret_cast<const uint8_t*>(text.data()), size);
        result != MZ_OK)
    {
        return std::unexpected(std::format("it can't be packed ({})", result));
    }

    packed.resize(packedSize);
    return MCUpdateJson::ToBase64(packed);
}

auto MCFrameRecording::Words() -> std::string
{
    return Said.second.empty() ? Said.first : std::format("{} {}", Said.first, Said.second);
}

auto MCFrameRecording::SetClockForTests(std::function<std::chrono::steady_clock::time_point()> clock) -> void
{
    TestClock = std::move(clock);
}

auto MCFrameRecording::StartAgainForTests() -> void
{
    Unsent.reset();
    Packing.reset();
    Sending = false;
}
