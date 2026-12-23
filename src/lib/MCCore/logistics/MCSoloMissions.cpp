#include "stdafx.h"
#include "logistics/MCSoloMissions.h"
#include "lib/MCFile.h"
#include "logistics/MCMissionNames.h"
#include "main/MCFanCampaign.h"
#include "main/MCGamePaths.h"
#include "main/MCUpdater.h"
#include "platform/MCFileSystem.h"

#include <nlohmann/json.hpp>

// xxHash, header-only: its functions inline in this file alone.
#define XXH_INLINE_ALL
#include "xxhash.h"

#include <charconv>
#include <chrono>
#include <fstream>
#include <set>
#include <unordered_map>

namespace
{
    using MCMissionNames::Lowered;

    constexpr std::string_view SoloExtension = ".sol";
    constexpr std::string_view ScriptExtension = ".abl";
    /// <summary>The wins' file: its format, and its members.</summary>
    constexpr int WinsFormat = 1;
    constexpr const char* FormatMember = "format";
    constexpr const char* WinsMember = "wins";
    constexpr const char* KeyMember = "key";
    constexpr const char* PackageMember = "package";
    constexpr const char* FileMember = "file";
    constexpr const char* WhenMember = "won";
    /// <summary>The most wins kept (one a mission: every package's is under 700), and the file's most bytes read.</summary>
    constexpr size_t MostWins = 4096;
    constexpr std::uintmax_t MostWinsBytes = 1024 * 1024;
    /// <summary>The written file's name while it's written, before it takes the file's place.</summary>
    constexpr std::string_view WritingSuffix = ".new";
    /// <summary>Beside it, the wins' file found not to be a list of wins, set aside before a win writes over it.</summary>
    constexpr std::string_view SetAsideSuffix = ".bad";
    /// <summary>The file's indent: one space a level, readable and small.</summary>
    constexpr int WinsIndent = 1;
    /// <summary>The most files a mission's script includes followed (its own, then those it names, and theirs).</summary>
    constexpr size_t MostScriptFiles = 64;
    /// <summary>A file a key's read found missing, hashed in its place.</summary>
    constexpr uint64_t MissingFile = 0x6d697373696e6721ULL;
    /// <summary>The extensions of the files a script names that it includes (as tools/fan-maps' scan follows them).</summary>
    constexpr std::array<std::string_view, 3> IncludedExtensions = {".abi", ".abl", ".fit"};
    /// <summary>The parts of a look before its packages: the release's own.</summary>
    constexpr size_t ReleaseParts = 1;
    /// <summary>For the tests: a held look's wait before the packages, asked again after each of these.</summary>
    constexpr auto HeldWait = std::chrono::milliseconds(1);

    /// <summary>For the tests (MCSoloMissions::HoldPackagesForTests): looks wait before the packages while set.</summary>
    std::atomic<bool> HeldForTests = false;

    /// <summary>The tests' packages taken as changing, in place of the updater's (MCSoloMissions::SetChangingForTests).</summary>
    std::optional<std::vector<std::string>> ChangingForTests;

    /// <summary>
    /// Port-only (the Astra review's a7-6): the packages whose files the updater's change of sets may be moving now
    /// (MCUpdater::PackagesChanging).
    /// </summary>
    std::vector<std::string> Changing()
    {
        return ChangingForTests.has_value() ? *ChangingForTests : MCUpdater::PackagesChanging();
    }

    bool Holds(const std::vector<std::string>& ids, const std::string& id)
    {
        return std::ranges::find(ids, id) != ids.end();
    }

    /// <summary>
    /// The files a script's text <paramref name="text"/> includes: each quoted name ending in an included file's
    /// extension, as the mission's files name it ("include.abi").
    /// </summary>
    std::vector<std::string> IncludedBy(std::string_view text)
    {
        std::vector<std::string> named;
        size_t at = 0;

        while ((at = text.find('"', at)) != std::string_view::npos)
        {
            const size_t end = text.find_first_of("\"\n", at + 1);

            if (end == std::string_view::npos)
            {
                break;
            }

            if (text[end] == '\n')
            {
                at = end + 1;
                continue;
            }

            const std::string word = Lowered(text.substr(at + 1, end - at - 1));
            at = end + 1;

            if (std::ranges::any_of(IncludedExtensions, [&word](std::string_view extension)
                                    { return word.size() > extension.size() && word.ends_with(extension); }))
            {
                named.push_back(word);
            }
        }

        return named;
    }

    /// <summary>A package's campaign.json's stamp now; none when it can't be told (read again each look).</summary>
    template <typename TStamp> std::optional<TStamp> ManifestStampOf(const std::filesystem::path& folder)
    {
        const std::filesystem::path manifest = folder / MCFileSystem::FromUtf8(MCFanCampaign::Manifest);
        std::error_code error;
        TStamp stamp{.Size = std::filesystem::file_size(manifest, error)};

        if (!error)
        {
            stamp.Written = std::filesystem::last_write_time(manifest, error);
        }

        if (error)
        {
            SDL_Log("Solo missions: %s's stamp can't be told (%s): its missions are read again",
                    MCFileSystem::ToUtf8(manifest).c_str(), error.message().c_str());
            return std::nullopt;
        }

        return stamp;
    }

    /// <summary>Whether <paramref name="file"/> lies in <paramref name="folder"/> (a package's own, not the release's).</summary>
    bool Within(const std::filesystem::path& file, const std::filesystem::path& folder)
    {
        const std::filesystem::path relative = file.lexically_normal().lexically_relative(folder.lexically_normal());
        return !relative.empty() && *relative.begin() != "..";
    }

    bool IsGold(std::string_view name)
    {
        return std::ranges::any_of(MCSoloMissions::GoldFiles, [lowered = Lowered(name)](std::string_view gold)
                                   { return Lowered(gold) == lowered; });
    }

    /// <summary>By their files' names, so a series stays together (The ComStar Contract Parts 1 to 4).</summary>
    void SortByFile(std::vector<MCSoloMissions::MCMission>& missions)
    {
        std::ranges::sort(missions, [](const MCSoloMissions::MCMission& a, const MCSoloMissions::MCMission& b)
                          { return Lowered(a.Solo.Name) < Lowered(b.Solo.Name); });
    }

    /// <summary>Whether two lists of sources show the same (a look that changed nothing isn't shown again).</summary>
    bool SameSources(const std::vector<MCSoloMissions::MCSource>& a, const std::vector<MCSoloMissions::MCSource>& b)
    {
        const auto sameMission = [](const MCSoloMissions::MCMission& x, const MCSoloMissions::MCMission& y)
        {
            return x.Key == y.Key && x.Solo.Name == y.Solo.Name && x.Solo.MissionName == y.Solo.MissionName &&
                   x.Solo.Stop.Fault == y.Solo.Stop.Fault && x.AlsoIn == y.AlsoIn;
        };

        const auto sameSource = [&](const MCSoloMissions::MCSource& x, const MCSoloMissions::MCSource& y)
        {
            return x.From == y.From && x.Package == y.Package &&
                   std::ranges::equal(x.Missions, y.Missions, sameMission);
        };

        return std::ranges::equal(a, b, sameSource);
    }

    std::filesystem::path WinsPath()
    {
        const std::filesystem::path& user = MCFileSystem::UserRoot();
        return user.empty() ? std::filesystem::path() : user / MCFileSystem::FromUtf8(MCSoloMissions::WinsFile);
    }
}

MCSoloMissions::MCSoloMissions() = default;

MCSoloMissions::~MCSoloMissions()
{
    Stop();
}

MCSoloMissions& MCSoloMissions::Game()
{
    static MCSoloMissions missions;
    return missions;
}

void MCSoloMissions::Look(const std::vector<std::string>& order)
{
    // Asked while a look runs (a package's install ending meanwhile, which that look may have missed): looked again
    // once that one is taken in.
    if (_Job != nullptr)
    {
        _Again = order;
        return;
    }

    // The installed packages, the list's order first: each read again only once its campaign.json changed.
    std::vector<MCFanCampaign::MCPackage> installed = MCFanCampaign::Installed(MCFileSystem::GameRoot());
    std::ranges::stable_sort(installed,
                             [&order](const MCFanCampaign::MCPackage& a, const MCFanCampaign::MCPackage& b)
                             {
                                 const auto place = [&order](const std::string& id)
                                 { return std::ranges::find(order, id) - order.begin(); };
                                 return place(a.Id) < place(b.Id);
                             });
    std::vector<MCToRead> toRead;
    auto job = std::make_unique<MCJob>();
    const std::vector<std::string> changing = Changing();

    for (const MCFanCampaign::MCPackage& package : installed)
    {
        job->Looked.Order.push_back(package.Id);
        job->Looked.Over.emplace(package.Id, package.Over);

        // Port-only (the Astra review's a7-6): one the updater may be swapping now isn't read (its files half moved):
        // what was read of it shows meanwhile, read again by the first look after.
        if (Holds(changing, package.Id))
        {
            if (const auto kept = std::ranges::find(_Kept, package.Id, &MCKept::Package); kept != _Kept.end())
            {
                kept->Stamp = Forgotten();
            }

            continue;
        }

        const std::optional<MCStamp> stamp = ManifestStampOf<MCStamp>(package.Folder);

        if (const auto kept = std::ranges::find(_Kept, package.Id, &MCKept::Package);
            kept != _Kept.end() && stamp.has_value() && kept->Stamp == *stamp)
        {
            continue;
        }

        // Readers made on the game's thread, read on the look's; each package's place in what it finds made here, so
        // the game's thread can take in one read while the look reads the next. Port-only (the r16 review): made from
        // the one look at the installed packages above, not each looking at them again.
        toRead.push_back(MCToRead{.Package = package.Id,
                                  .Folder = package.Folder,
                                  .Stamp = stamp.value_or(MCStamp{.Written = std::filesystem::file_time_type::max()}),
                                  .Reader = std::make_shared<MCFanCampaign::MCReader>(package.Id, installed)});
        job->Looked.Read.push_back(MCKept{.Package = package.Id, .Stamp = toRead.back().Stamp});
    }

    // The missions' names (MCMissionNames, read at their first use) read on the game's thread, so the look only reads them.
    MCMissionNames::Operation(std::string_view());
    auto release = std::make_shared<MCFanCampaign::MCReader>(std::nullopt);
    MCJob& running = *job;
    job->Thread = std::jthread(
        [&running, release = std::move(release), kept = _KeptRelease, toRead = std::move(toRead)]
        {
            LookIn(running, release, kept, toRead);
            running.Done.store(true, std::memory_order_release);
        });
    _Job = std::move(job);
}

void MCSoloMissions::HoldPackagesForTests(bool hold)
{
    HeldForTests.store(hold, std::memory_order_release);
}

void MCSoloMissions::SetChangingForTests(std::optional<std::vector<std::string>> changing)
{
    ChangingForTests = std::move(changing);
}

auto MCSoloMissions::Forgotten() -> MCStamp
{
    return MCStamp{.Written = std::filesystem::file_time_type::min()};
}

void MCSoloMissions::LookIn(MCJob& job, const std::shared_ptr<MCFanCampaign::MCReader>& release,
                            const std::vector<MCKeptMission>& kept, const std::vector<MCToRead>& packages)
{
    MCLooked& looked = job.Looked;

    const auto stopped = [&job] { return job.Stopped.load(std::memory_order_acquire); };

    // The release's own: Gold's three by their names (a copy in the user folder too), any other the player's; each read
    // again only once a file its read opened changed. Stopped part way, none of it is counted.
    for (const MCFoundFile& found : release->FindFileSources(GamePath(SavePath, "*", SoloExtension)))
    {
        if (stopped())
        {
            return;
        }

        std::string name = MCFileSystem::ToUtf8(MCFileSystem::FromUtf8(found.Name).stem());
        const bool gold = IsGold(name);
        const auto was = std::ranges::find_if(kept, [&name](const MCKeptMission& mission)
                                              { return Lowered(mission.Mission.Solo.Name) == Lowered(name); });

        // Port-only (the r16 review): its script and what that includes stamped too, so an .abl added (a mission whose
        // script was missing) makes it playable at the next look, not the next start.
        if (was != kept.end() && was->Gold == gold && StampsOf(*release, was->Mission) == was->Stamps)
        {
            looked.Release.push_back(*was);
            continue;
        }

        MCKeptMission read{.Mission = ReadMission(std::move(name), *release), .Gold = gold};
        read.Stamps = StampsOf(*release, read.Mission);
        looked.Release.push_back(std::move(read));
        looked.Reads++;
    }

    // The release's own counted: the game's thread's from here (SOLO MISSIONS shows with them).
    job.Parts.store(ReleaseParts, std::memory_order_release);

    while (HeldForTests.load(std::memory_order_acquire) && !stopped())
    {
        std::this_thread::sleep_for(HeldWait);
    }

    // Each package counted once read whole: one cut short by a stop is left to the next look.
    for (size_t index = 0; index < packages.size(); index++)
    {
        std::optional<std::vector<MCMission>> missions = ReadPackage(job, packages[index], looked.Reads);

        if (!missions.has_value())
        {
            return;
        }

        looked.Read[index].Missions = std::move(*missions);
        job.Parts.store(ReleaseParts + index + 1, std::memory_order_release);
    }
}

auto MCSoloMissions::StampOf(MCFanCampaign::MCReader& reader, const std::string& gamePath) -> MCFileStamp
{
    MCFileStamp stamp{.File = reader.Resolve(gamePath)};
    std::error_code error;
    stamp.There = std::filesystem::is_regular_file(stamp.File, error);

    // One in the game's archives (no file of its own) is there as long as they are: it stamps as missing, unchanged. The
    // file system tells a missing file (or folder on its way) as an error, which here it isn't: each look read Gold's
    // three again, logging their files.
    if (error == std::errc::no_such_file_or_directory || error == std::errc::not_a_directory)
    {
        error.clear();
    }

    if (stamp.There)
    {
        stamp.Size = std::filesystem::file_size(stamp.File, error);
        stamp.Written = error ? std::filesystem::file_time_type{} : std::filesystem::last_write_time(stamp.File, error);
    }

    if (error)
    {
        SDL_Log("Solo missions: %s's size and time can't be told (%s): read again each time", gamePath.c_str(),
                error.message().c_str());
        // Never equal to a stamp taken before: the single mission reads again.
        stamp.There = false;
        stamp.Written = std::filesystem::file_time_type::max();
    }

    return stamp;
}

auto MCSoloMissions::StampsOf(MCFanCampaign::MCReader& reader, const MCMission& mission) -> std::vector<MCFileStamp>
{
    std::vector<MCFileStamp> stamps;
    stamps.reserve(mission.Solo.Files.size() + mission.Scripts.size());

    for (const std::vector<std::string>& files : {std::cref(mission.Solo.Files), std::cref(mission.Scripts)})
    {
        std::ranges::transform(files, std::back_inserter(stamps),
                               [&reader](const std::string& file) { return StampOf(reader, file); });
    }

    return stamps;
}

auto MCSoloMissions::ReadPackage(const MCJob& job, const MCToRead& package, uint64_t& reads)
    -> std::optional<std::vector<MCMission>>
{
    std::vector<MCMission> missions;
    MCFanCampaign::MCReader& reader = *package.Reader;

    // Its own: the .sol files in its folder (the release's and the player's are listed apart).
    for (const MCFoundFile& found : reader.FindFileSources(GamePath(SavePath, "*", SoloExtension)))
    {
        if (job.Stopped.load(std::memory_order_acquire))
        {
            return std::nullopt;
        }

        std::string name = MCFileSystem::ToUtf8(MCFileSystem::FromUtf8(found.Name).stem());

        if (!Within(reader.Resolve(GamePath(SavePath, name, SoloExtension)), package.Folder))
        {
            continue;
        }

        missions.push_back(ReadMission(std::move(name), reader));
        reads++;
    }

    SortByFile(missions);
    return missions;
}

auto MCSoloMissions::ReadMission(std::string name, MCFanCampaign::MCReader& reader) -> MCMission
{
    MCMission mission{.Solo = MCSaves::ReadSolo(std::move(name), reader)};
    mission.Key = KeyOf(mission.Solo, reader, mission.Scripts);
    return mission;
}

uint64_t MCSoloMissions::KeyOf(const MCSaves::MCSolo& solo, MCFanCampaign::MCReader& reader,
                               std::vector<std::string>& scripts)
{
    // Each file's hash, then its script's and the files that includes', in the order met: hashed together.
    std::vector<uint64_t> parts;
    const auto add = [&](const std::string& gamePath) -> std::optional<std::vector<uint8_t>>
    {
        std::optional<std::vector<uint8_t>> bytes = reader.Read(gamePath);
        const std::string lowered = Lowered(gamePath);
        parts.push_back(XXH3_64bits(lowered.data(), lowered.size()));
        parts.push_back(bytes.has_value() ? XXH3_64bits(bytes->data(), bytes->size()) : MissingFile);
        return bytes;
    };

    for (const std::string& file : solo.Files)
    {
        add(file);
    }

    std::vector<std::string> queue;
    std::set<std::string> seen;

    if (!solo.Scenario.empty())
    {
        queue.push_back(
            Lowered(std::format("{}{}", solo.Script.empty() ? solo.Scenario : solo.Script, ScriptExtension)));
    }

    while (!queue.empty() && seen.size() < MostScriptFiles)
    {
        const std::string file = std::move(queue.front());
        queue.erase(queue.begin());

        if (!seen.insert(file).second)
        {
            continue;
        }

        std::string gamePath = GamePath(MissionPath, file);
        const std::optional<std::vector<uint8_t>> bytes = add(gamePath);
        scripts.push_back(std::move(gamePath));

        if (bytes.has_value())
        {
            std::ranges::move(IncludedBy(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size())),
                              std::back_inserter(queue));
        }
    }

    return XXH3_64bits(parts.data(), parts.size() * sizeof(uint64_t));
}

void MCSoloMissions::Update()
{
    if (_Job == nullptr)
    {
        return;
    }

    // What the look has read so far, taken in as it comes (each package's missions shown once read).
    if (!_Job->Done.load(std::memory_order_acquire))
    {
        TakeParts(_Job->Parts.load(std::memory_order_acquire));
        return;
    }

    Settle();

    if (std::optional<std::vector<std::string>> again = std::exchange(_Again, std::nullopt); again.has_value())
    {
        Look(*again);
    }
}

void MCSoloMissions::Settle()
{
    if (_Job == nullptr)
    {
        return;
    }

    _Job->Thread.join();
    TakeParts(_Job->Parts.load(std::memory_order_acquire));
    _Reads += _Job->Looked.Reads;
    _Job.reset();
}

void MCSoloMissions::Stop()
{
    if (_Job == nullptr)
    {
        return;
    }

    _Job->Stopped.store(true, std::memory_order_release);
    Settle();
}

void MCSoloMissions::TakeParts(size_t parts)
{
    MCJob& job = *_Job;

    if (parts <= job.Taken)
    {
        return;
    }

    // The release's own, then the packages read, kept in place of what was.
    const std::vector<std::string> changing = Changing();

    for (; job.Taken < parts; job.Taken++)
    {
        if (job.Taken < ReleaseParts)
        {
            _KeptRelease = std::move(job.Looked.Release);
            continue;
        }

        MCKept& read = job.Looked.Read[job.Taken - ReleaseParts];

        // Port-only (the Astra review's a7-6): read while the updater may have been swapping it: shown, but read again
        // by the next look.
        if (Holds(changing, read.Package))
        {
            read.Stamp = Forgotten();
        }

        std::erase_if(_Kept, [&read](const MCKept& kept) { return kept.Package == read.Package; });
        _Kept.push_back(std::move(read));
    }

    // Those gone (removed) let go of.
    std::erase_if(_Kept, [&job](const MCKept& kept)
                  { return std::ranges::find(job.Looked.Order, kept.Package) == job.Looked.Order.end(); });
    MakeSources(job.Looked.Order, job.Looked.Over);
}

void MCSoloMissions::MakeSources(const std::vector<std::string>& order,
                                 const std::unordered_map<std::string, std::vector<std::string>>& over)
{
    std::vector<MCMission> gold;
    std::vector<MCMission> yours;

    for (const MCKeptMission& kept : _KeptRelease)
    {
        (kept.Gold ? gold : yours).push_back(kept.Mission);
    }

    SortByFile(gold);
    SortByFile(yours);

    // The sources in their order: Gold's, each package's as kept, the player's.
    struct MCFound
    {
        MCFrom From = MCFrom::Gold;
        std::optional<std::string> Package;
        const std::vector<MCMission>& Missions;
    };

    std::vector<MCFound> found{{.From = MCFrom::Gold, .Missions = gold}};

    for (const std::string& id : order)
    {
        if (const auto kept = std::ranges::find(_Kept, id, &MCKept::Package); kept != _Kept.end())
        {
            found.push_back(MCFound{.From = MCFrom::Package, .Package = id, .Missions = kept->Missions});
        }
    }

    found.push_back(MCFound{.From = MCFrom::Yours, .Missions = yours});

    // Each content's sources that hold it, in their order.
    std::unordered_map<uint64_t, std::vector<size_t>> holders;

    for (size_t index = 0; index < found.size(); index++)
    {
        for (const MCMission& mission : found[index].Missions)
        {
            std::vector<size_t>& held = holders[mission.Key];

            if (held.empty() || held.back() != index)
            {
                held.push_back(index);
            }
        }
    }

    // Each copy listed once, under the first source that holds it; when that's a package over others, under the first
    // of its bases that holds it, where it comes from (you, 6 Dec: "list them under Prometheus").
    const auto ownerOf = [&found, &over](const std::vector<size_t>& held)
    {
        const MCFound& first = found[held.front()];
        const auto bases = first.Package.has_value() ? over.find(*first.Package) : over.end();

        if (bases != over.end())
        {
            for (const size_t holder : held)
            {
                if (found[holder].Package.has_value() &&
                    std::ranges::find(bases->second, *found[holder].Package) != bases->second.end())
                {
                    return holder;
                }
            }
        }

        return held.front();
    };

    std::vector<MCSource> sources;
    std::unordered_map<uint64_t, std::pair<size_t, size_t>> listed;

    for (size_t index = 0; index < found.size(); index++)
    {
        MCSource source{.From = found[index].From, .Package = found[index].Package};

        for (const MCMission& mission : found[index].Missions)
        {
            // Two of one source's with one content are only a collision of keys (each holds its file's path): the first.
            if (ownerOf(holders.at(mission.Key)) == index && !listed.contains(mission.Key))
            {
                listed.emplace(mission.Key, std::pair{index, source.Missions.size()});
                source.Missions.push_back(MCMission{.Solo = mission.Solo, .Key = mission.Key});
            }
        }

        sources.push_back(std::move(source));
    }

    // The other packages carrying each named on it.
    for (const auto& [key, at] : listed)
    {
        MCMission& shown = sources[at.first].Missions[at.second];

        for (const size_t holder : holders.at(key))
        {
            if (holder != at.first && found[holder].Package.has_value())
            {
                shown.AlsoIn.push_back(*found[holder].Package);
            }
        }
    }

    if (sources.back().Missions.empty())
    {
        sources.pop_back();
    }

    if (!SameSources(sources, _Sources))
    {
        _Sources = std::move(sources);
        _Revision++;
    }
}

std::optional<SDL_Time> MCSoloMissions::WonAt(const MCMission& mission, const MCSource& source)
{
    ReadWins();
    const std::string file = Lowered(mission.Solo.Name);
    const std::string package = source.Package.value_or(std::string());
    std::optional<SDL_Time> won;

    for (const MCWin& win : _Wins)
    {
        const bool carried =
            win.Package == package || std::ranges::find(mission.AlsoIn, win.Package) != mission.AlsoIn.end();

        if ((win.Key == mission.Key || (carried && Lowered(win.File) == file)) && (!won.has_value() || win.When > *won))
        {
            won = win.When;
        }
    }

    return won;
}

void MCSoloMissions::Won(std::string_view name, const std::optional<std::string>& package)
{
    ReadWins();
    // Its key as listed; one not listed (started elsewhere than SOLO MISSIONS) kept by its file alone.
    uint64_t key = 0;

    for (const MCSource& source : _Sources)
    {
        for (const MCMission& mission : source.Missions)
        {
            const bool carried =
                source.Package == package ||
                (package.has_value() && std::ranges::find(mission.AlsoIn, *package) != mission.AlsoIn.end());

            if (carried && Lowered(mission.Solo.Name) == Lowered(name))
            {
                key = mission.Key;
            }
        }
    }

    MCWin win{.Key = key,
              .Package = package.value_or(std::string()),
              .File = std::string(name),
              .When = MCSaves::Game().Now()};
    std::erase_if(_Wins, [&win](const MCWin& kept)
                  { return kept.Package == win.Package && Lowered(kept.File) == Lowered(win.File); });
    _Wins.push_back(std::move(win));

    if (_Wins.size() > MostWins)
    {
        _Wins.erase(_Wins.begin());
    }

    _Revision++;
    WriteWins();
}

void MCSoloMissions::ReadWins()
{
    if (std::exchange(_WinsRead, true))
    {
        return;
    }

    const std::filesystem::path path = WinsPath();
    std::error_code error;

    if (path.empty() || !std::filesystem::exists(path, error))
    {
        return;
    }

    const std::uintmax_t bytes = std::filesystem::file_size(path, error);
    std::ifstream file;

    if (!error && bytes <= MostWinsBytes)
    {
        file.open(path, std::ios::binary);
    }

    // One that can't be read now (held by another program): the wins of this run aren't written over it.
    if (error || (bytes <= MostWinsBytes && !file.is_open()))
    {
        SDL_Log("Solo missions: the wins in %s can't be read (%s): this run's aren't kept",
                MCFileSystem::ToUtf8(path).c_str(), error ? error.message().c_str() : "it can't be opened");
        _WinsHeld = true;
        return;
    }

    const std::string text = file.is_open()
                                 ? std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>())
                                 : std::string();

    if (file.bad())
    {
        SDL_Log("Solo missions: the wins in %s can't be read: this run's aren't kept",
                MCFileSystem::ToUtf8(path).c_str());
        _WinsHeld = true;
        return;
    }

    // Closed before it may be set aside: Windows moves no file that's still open.
    file.close();
    const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);

    // One too long or not a list of wins: set aside (the next win would write over it), none kept.
    if (bytes > MostWinsBytes || json.is_discarded() || !json.is_object() || !json.contains(WinsMember) ||
        !json[WinsMember].is_array())
    {
        std::filesystem::path aside = path;
        aside += MCFileSystem::FromUtf8(SetAsideSuffix);
        std::filesystem::rename(path, aside, error);

        if (error)
        {
            SDL_Log("Solo missions: the wins in %s aren't a list of wins and can't be set aside (%s): this run's "
                    "aren't kept",
                    MCFileSystem::ToUtf8(path).c_str(), error.message().c_str());
            _WinsHeld = true;
            return;
        }

        SDL_Log("Solo missions: the wins in %s aren't a list of wins: set aside as %s, none kept",
                MCFileSystem::ToUtf8(path).c_str(), MCFileSystem::ToUtf8(aside).c_str());
        return;
    }

    for (const nlohmann::json& entry : json[WinsMember])
    {
        if (!entry.is_object() || !entry.contains(KeyMember) || !entry[KeyMember].is_string() ||
            !entry.contains(PackageMember) || !entry[PackageMember].is_string() || !entry.contains(FileMember) ||
            !entry[FileMember].is_string() || !entry.contains(WhenMember) || !entry[WhenMember].is_number_integer())
        {
            SDL_Log("Solo missions: a win in %s isn't one: left out", MCFileSystem::ToUtf8(path).c_str());
            continue;
        }

        const std::string key = entry[KeyMember].get<std::string>();
        uint64_t value = 0;

        if (const auto [end, failed] = std::from_chars(key.data(), key.data() + key.size(), value, 16);
            failed != std::errc() || end != key.data() + key.size())
        {
            SDL_Log("Solo missions: a win's key in %s (\"%s\") isn't one: left out", MCFileSystem::ToUtf8(path).c_str(),
                    key.c_str());
            continue;
        }

        _Wins.push_back(MCWin{.Key = value,
                              .Package = entry[PackageMember].get<std::string>(),
                              .File = entry[FileMember].get<std::string>(),
                              .When = entry[WhenMember].get<SDL_Time>()});

        if (_Wins.size() == MostWins)
        {
            break;
        }
    }
}

void MCSoloMissions::WriteWins() const
{
    const std::filesystem::path path = WinsPath();

    if (path.empty() || _WinsHeld)
    {
        SDL_Log("Solo missions: %s: the win is kept until the game ends",
                path.empty() ? "no user folder" : "the wins' file couldn't be read");
        return;
    }

    nlohmann::json wins = nlohmann::json::array();

    for (const MCWin& win : _Wins)
    {
        wins.push_back({{KeyMember, std::format("{:016x}", win.Key)},
                        {PackageMember, win.Package},
                        {FileMember, win.File},
                        {WhenMember, win.When}});
    }

    const std::string text = nlohmann::json{{FormatMember, WinsFormat}, {WinsMember, std::move(wins)}}.dump(WinsIndent);
    // Written beside it, then in its place: a write cut short leaves the wins as they were.
    std::filesystem::path writing = path;
    writing += MCFileSystem::FromUtf8(WritingSuffix);
    std::ofstream file(writing, std::ios::binary | std::ios::trunc);
    file << text;
    file.close();
    std::error_code error;

    if (!file)
    {
        SDL_Log("Solo missions: the wins can't be written to %s", MCFileSystem::ToUtf8(writing).c_str());
        return;
    }

    std::filesystem::rename(writing, path, error);

    if (error)
    {
        SDL_Log("Solo missions: the wins can't take %s's place (%s)", MCFileSystem::ToUtf8(path).c_str(),
                error.message().c_str());
    }
}
