#include "stdafx.h"

#include "logistics/MCMods.h"

#include "lib/MCFitIniFile.h"
#include "lib/MCPacketFile.h"
#include "logistics/MCMapPackage.h"
#include "logistics/MCPackedFiles.h"
#include "platform/MCFileSystem.h"
#include "platform/MCTrash.h"

namespace
{
    constexpr std::string_view RecordPrint = "Print";
    constexpr std::string_view RecordCount = "Count";
    constexpr std::string_view RecordName = "Name";
    constexpr std::string_view RecordVersion = "Version";
    constexpr int32_t MostRecorded = 1000;
    /// <summary>The most of a name a save's record takes.</summary>
    constexpr size_t MostNameBytes = 120;
    /// <summary>In the player's folder while a start or load with mods is under way: their names, a line each.</summary>
    constexpr std::string_view LoadingName = "mods-loading.txt";
    constexpr uint64_t MostSaveBytes = 64ull << 20;
    constexpr int32_t MostSettingsBytes = 16 << 20;
    constexpr size_t MostListed = 3;

    using MCShared = std::shared_ptr<const MCModSet>;

    /// <summary>What a FIT text can't hold left out, and no letter of UTF-8 cut in two.</summary>
    std::string Recorded(std::string_view text)
    {
        std::string held;
        std::ranges::copy_if(text, std::back_inserter(held), MCFitIniFile::TextHolds);

        if (held.size() > MostNameBytes)
        {
            size_t end = MostNameBytes;

            while (end > 0 && (static_cast<uint8_t>(held[end]) & 0xC0) == 0x80)
            {
                end--;
            }

            held.resize(end);
        }

        return held;
    }

    std::span<const uint8_t> SpanOf(std::string_view text)
    {
        return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
    }

    /// <summary>The set <paramref name="mods"/> make together, its files written; or why it can't be.</summary>
    std::expected<MCShared, std::string> SetOf(std::span<const MCModRead> mods, const MCModJoined& joined,
                                               const std::filesystem::path& user)
    {
        if (mods.empty())
        {
            return MCShared();
        }

        std::expected<MCAddedFiles, std::string> files = MCModsFolder::Unpack(user, joined.Files);

        if (!files.has_value())
        {
            SDL_Log("Mods: what they make can't be written: %s", files.error().c_str());
            return std::unexpected("The mods can't be written to the disk. It may be full.");
        }

        auto set = std::make_shared<MCModSet>();

        for (const MCModRead& mod : mods)
        {
            set->Names.push_back(mod.Facts.Name);
            set->Versions.push_back(mod.Facts.Version);
            set->Fingerprints.push_back(MCModChanges::Fingerprint(mod));
        }

        set->Print = MCModsSave::PrintOf(mods);
        set->Packed = MCModsSave::Packed(mods);
        set->Files = std::move(*files);
        return set;
    }

    /// <summary>The record and the set of the save whose packets are <paramref name="packets"/>; no mods without one.</summary>
    std::expected<std::vector<MCModRead>, std::string> ModsIn(const std::vector<std::vector<uint8_t>>& packets)
    {
        MCFitIniFile settings;

        if (packets.empty() || settings.OpenImage("save", packets.front()) != 0)
        {
            return std::unexpected("it has no settings");
        }

        const std::optional<MCModsRecord> record = MCMods::ReadSaveRecord(settings);

        if (!record.has_value())
        {
            return std::vector<MCModRead>();
        }

        if (record->Packet <= 0 || std::cmp_greater_equal(record->Packet, packets.size()))
        {
            return std::unexpected("its mods' packet isn't there");
        }

        return MCModsSave::Unpacked(packets[static_cast<size_t>(record->Packet)]);
    }

    std::vector<std::string> PathsOf(const MCModJoined& a, const MCModJoined& b)
    {
        std::set<std::string> paths;

        for (const MCModJoined* const joined : {&a, &b})
        {
            std::ranges::copy(joined->Files | std::views::keys, std::inserter(paths, paths.end()));
        }

        return {paths.begin(), paths.end()};
    }

    std::filesystem::path& TestsRoot()
    {
        static std::filesystem::path root;
        return root;
    }

    std::filesystem::path LoadingFile()
    {
        return MCFileSystem::UserRoot() / MCFileSystem::FromUtf8(LoadingName);
    }
}

/// <summary>What was read of a mod.</summary>
struct MCMods::MCKept
{
    std::string Stamp;
    /// <summary>Its changes; its files too for one that's on, which alone needs them.</summary>
    MCModRead Read;
    bool HasFiles = false;
    std::string Fault;
    std::string Line;
    std::vector<MCModsRow> Page;
};

struct MCMods::MCJob
{
    // What it's asked.
    std::filesystem::path Game;
    /// <summary>The folder with Mods in it: the game's.</summary>
    std::filesystem::path Root;
    std::filesystem::path User;
    std::vector<MCModsFolder::MCListed> List;

    // What it has and finds.
    std::shared_ptr<const MCModBase> Base;
    std::map<std::string, std::shared_ptr<const MCKept>, std::less<>> Kept;
    std::vector<MCRow> Rows;
    std::vector<std::string> Loose;
    std::vector<std::string> LooseInGame;
    std::shared_ptr<const MCModSet> Set;
    std::string Fault;

    std::atomic<bool> Done = false;
    std::jthread Thread;

    void Run();
    void ReadMod(const MCModsFolder::MCListed& listed, const MCModsWords& words, MCRow& row);
    void Join(const MCModsWords& words);
};

void MCMods::MCJob::ReadMod(const MCModsFolder::MCListed& listed, const MCModsWords& words, MCRow& row)
{
    const std::filesystem::path path =
        Root / MCFileSystem::FromUtf8(MCModsFolder::Folder) / MCFileSystem::FromUtf8(listed.Name);
    const std::string stamp = MCModsFolder::StampOf(path);
    std::shared_ptr<const MCKept>& kept = Kept[listed.Name];

    if (kept == nullptr || kept->Stamp != stamp || stamp.empty() || (listed.On && !kept->HasFiles))
    {
        auto read = std::make_shared<MCKept>();
        read->Stamp = stamp;
        read->HasFiles = listed.On;

        if (std::expected<MCModPackage::MCMod, std::string> mod = MCModPackage::Read(path, *Base); mod.has_value())
        {
            read->Read = MCModChanges::Read(std::move(*mod), *Base);
            read->Line = words.LineOf(read->Read);
            read->Page = words.PageOf(read->Read);

            // One that's off plays nothing: what it changes is enough.
            if (!listed.On)
            {
                read->Read.Files.clear();
            }
        }
        else
        {
            SDL_Log("Mods: %s can't be read: %s", listed.Name.c_str(), mod.error().c_str());
            read->Fault = mod.error();
        }

        kept = std::move(read);
    }

    if (!listed.On && kept->HasFiles)
    {
        auto lighter = std::make_shared<MCKept>(*kept);
        lighter->HasFiles = false;
        lighter->Read.Files.clear();
        kept = std::move(lighter);
    }

    row.State = kept->Fault.empty() ? MCState::Read : MCState::Damaged;
    row.Fault = kept->Fault;
    row.Facts = kept->Read.Facts;
    row.Line = kept->Line;
    row.Page = kept->Page;
    row.LeftOut = kept->Read.LeftOut;
}

void MCMods::MCJob::Join(const MCModsWords& words)
{
    // The rows of the mods that play: on, whole, and no later copy of theirs in the list.
    std::vector<size_t> playing;

    for (size_t row = 0; row < Rows.size(); row++)
    {
        if (Rows[row].On && Rows[row].State == MCState::Read)
        {
            playing.push_back(row);
        }
    }

    for (const size_t row : playing)
    {
        const MCModPackage::MCFacts& own = Rows[row].Facts;

        for (const size_t other : playing)
        {
            const MCModPackage::MCFacts& its = Rows[other].Facts;
            // Of two of one version, the higher in the list.
            const bool isLater = MCMapPackage::IsEarlier(own.Version, its.Version) ||
                                 (!MCMapPackage::IsEarlier(its.Version, own.Version) && other < row);

            if (other != row && !own.Id.empty() && own.Id == its.Id && isLater)
            {
                Rows[row].LaterCopy = its.Version.empty() ? Rows[other].Key : its.Version;
            }
        }
    }

    std::erase_if(playing, [this](size_t row) { return !Rows[row].LaterCopy.empty(); });
    std::vector<MCModRead> mods;
    std::ranges::transform(playing, std::back_inserter(mods), [this](size_t row) { return Kept[Rows[row].Key]->Read; });
    const MCModJoined joined = MCModChanges::Join(mods, *Base);

    for (size_t used = 0; used < mods.size(); used++)
    {
        for (size_t unused = 0; unused < mods.size(); unused++)
        {
            std::vector<MCModClash> clashes;
            std::ranges::copy_if(joined.Clashes, std::back_inserter(clashes),
                                 [&](const MCModClash& clash) { return clash.Used == used && clash.Unused == unused; });

            if (!clashes.empty())
            {
                const std::string things = words.ThingsOf(clashes, mods);
                MCRow& first = Rows[playing[used]];
                MCRow& second = Rows[playing[unused]];
                first.Clashes.push_back(
                    {.Key = second.Key, .Name = second.Name(), .Things = things, .OthersUsed = false});
                second.Clashes.push_back(
                    {.Key = first.Key, .Name = first.Name(), .Things = things, .OthersUsed = true});
            }
        }
    }

    if (std::expected<MCShared, std::string> set = SetOf(mods, joined, User); set.has_value())
    {
        Set = std::move(*set);
    }
    else
    {
        Fault = set.error();
    }
}

void MCMods::MCJob::Run()
{
    const auto start = std::chrono::steady_clock::now();
    MCModsFolder::MCHeld held = MCModsFolder::In(Root);
    Loose = std::move(held.Loose);
    LooseInGame = MCModsFolder::LooseInGame(Game);
    const std::vector<MCModsFolder::MCListed> list = MCModsFolder::Ordered(List, held.Mods);
    std::erase_if(Kept, [&held](const auto& kept) { return !std::ranges::contains(held.Mods, kept.first); });

    if (list.empty())
    {
        return;
    }

    for (const MCModsFolder::MCListed& listed : list)
    {
        // One that can't be looked at is a zip that can't be read.
        std::error_code error;
        Rows.push_back(
            {.Key = listed.Name,
             .IsZip = !std::filesystem::is_directory(
                 Root / MCFileSystem::FromUtf8(MCModsFolder::Folder) / MCFileSystem::FromUtf8(listed.Name), error),
             .On = listed.On});
    }

    if (Base == nullptr)
    {
        std::expected<MCModBase, std::string> base = MCModBase::Open(Game);

        if (!base.has_value())
        {
            SDL_Log("Mods: the game's own files can't be read: %s", base.error().c_str());
            Fault = "The game's own files can't be read.";

            // They stay in the list, on or off as they were.
            for (MCRow& row : Rows)
            {
                row.State = MCState::Damaged;
                row.Fault = Fault;
            }

            return;
        }

        Base = std::make_shared<const MCModBase>(std::move(*base));
    }

    const MCModsWords words(*Base);

    for (size_t row = 0; row < Rows.size(); row++)
    {
        ReadMod(list[row], words, Rows[row]);
    }

    Join(words);
    SDL_Log("Mods: %zu looked at in %.0f ms%s%s", Rows.size(),
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
            Set != nullptr ? "; on: " : "", Set != nullptr ? MCMods::NamesText(Set->Names).c_str() : "");
}

MCMods::MCMods() = default;
MCMods::~MCMods() = default;

MCMods& MCMods::Game()
{
    static MCMods mods;
    return mods;
}

void MCMods::SetRootForTests(std::filesystem::path root)
{
    TestsRoot() = std::move(root);
}

std::filesystem::path MCMods::Root()
{
    return TestsRoot().empty() ? MCFileSystem::GameRoot() : TestsRoot();
}

void MCMods::Start()
{
    const std::filesystem::path user = MCFileSystem::UserRoot();
    _Rows.clear();

    for (const MCModsFolder::MCListed& listed : MCModsFolder::Read(user))
    {
        _Rows.push_back({.Key = listed.Name, .On = listed.On});
    }

    // The game closed with a load under way: what was on, for the main menu to ask about.
    if (const std::optional<std::vector<uint8_t>> loading = MCMapPackage::BytesOf(LoadingFile()); loading.has_value())
    {
        const std::string text(loading->begin(), loading->end());

        for (const auto line : text | std::views::split('\n'))
        {
            if (const std::string name(line.begin(), line.end()); !name.empty())
            {
                _ClosedWith.push_back(name);
            }
        }

        LoadEnds();
        SDL_Log("Mods: the game closed while it loaded with %s", NamesText(_ClosedWith).c_str());
    }

    if (AnyOn())
    {
        Look();
    }
}

void MCMods::Begin()
{
    if (const std::shared_ptr<MCModsOpening> opening = _Opening.lock(); opening != nullptr && opening->_Started)
    {
        opening->Finish();
    }

    _Again = false;
    _Job = std::make_unique<MCJob>();
    MCJob& job = *_Job;
    job.Game = MCFileSystem::GameRoot();
    job.Root = Root();
    job.User = MCFileSystem::UserRoot();
    job.Base = _Base;
    job.Kept = _Kept;
    std::ranges::transform(_Rows, std::back_inserter(job.List),
                           [](const MCRow& row) { return MCModsFolder::MCListed{.Name = row.Key, .On = row.On}; });
    job.Thread = std::jthread(
        [&job]
        {
            job.Run();
            job.Done.store(true, std::memory_order_release);
        });
}

void MCMods::Look()
{
    if (_Job != nullptr)
    {
        _Again = true;
        return;
    }

    Begin();
}

void MCMods::TakeIn()
{
    _Job->Thread.join();
    const std::unique_ptr<MCJob> job = std::move(_Job);
    _Base = job->Base;
    _Kept = std::move(job->Kept);

    // The list changed meanwhile: what was read of the mods stands, not what they make together.
    if (_Again)
    {
        for (MCRow& row : _Rows)
        {
            if (const auto read = std::ranges::find(job->Rows, row.Key, &MCRow::Key); read != job->Rows.end())
            {
                const bool isOn = row.On;
                row = *read;
                row.On = isOn;
            }
        }

        _Revision++;
        Begin();
        return;
    }

    if (_Rows != job->Rows || _Loose != job->Loose || _LooseInGame != job->LooseInGame || _Fault != job->Fault ||
        _Revision == 0)
    {
        _Revision++;
    }

    _Rows = std::move(job->Rows);
    _Loose = std::move(job->Loose);
    _LooseInGame = std::move(job->LooseInGame);
    _Fault = std::move(job->Fault);
    _Set = std::move(job->Set);
}

void MCMods::Update()
{
    if (_Job != nullptr && _Job->Done.load(std::memory_order_acquire))
    {
        TakeIn();
    }
}

void MCMods::Settle()
{
    while (_Job != nullptr)
    {
        TakeIn();
    }
}

void MCMods::Save()
{
    std::vector<MCModsFolder::MCListed> list;
    std::ranges::transform(_Rows, std::back_inserter(list),
                           [](const MCRow& row) { return MCModsFolder::MCListed{.Name = row.Key, .On = row.On}; });

    if (!MCModsFolder::Write(MCFileSystem::UserRoot(), list))
    {
        SDL_Log("Mods: the list can't be written; it's as it was at the next start");
    }
}

void MCMods::ListChanged()
{
    // What was found of them together is another list's now.
    for (MCRow& row : _Rows)
    {
        row.Clashes.clear();
        row.LaterCopy.clear();
    }

    _Set.reset();
    _Revision++;
    Save();
    Look();
}

auto MCMods::Find(std::string_view key) -> MCRow*
{
    const auto row = std::ranges::find(_Rows, key, &MCRow::Key);
    return row != _Rows.end() ? &*row : nullptr;
}

void MCMods::SetOn(std::string_view key, bool on)
{
    if (MCRow* const row = Find(key); row != nullptr && row->On != on)
    {
        row->On = on;
        ListChanged();
    }
}

void MCMods::TurnOff(std::span<const std::string> names)
{
    bool isChanged = false;

    for (MCRow& row : _Rows)
    {
        if (row.On && std::ranges::contains(names, row.Name()))
        {
            row.On = false;
            isChanged = true;
        }
    }

    if (isChanged)
    {
        ListChanged();
    }
}

void MCMods::Move(std::string_view key, size_t to)
{
    const auto row = std::ranges::find(_Rows, key, &MCRow::Key);
    to = (std::min)(to, _Rows.empty() ? 0 : _Rows.size() - 1);

    if (row == _Rows.end() || row == _Rows.begin() + static_cast<ptrdiff_t>(to))
    {
        return;
    }

    if (const auto place = _Rows.begin() + static_cast<ptrdiff_t>(to); place < row)
    {
        std::rotate(place, row, row + 1);
    }
    else
    {
        std::rotate(row, row + 1, place + 1);
    }

    ListChanged();
}

void MCMods::MoveAbove(std::string_view key, std::string_view other)
{
    const auto row = std::ranges::find(_Rows, key, &MCRow::Key);
    const auto its = std::ranges::find(_Rows, other, &MCRow::Key);

    if (row != _Rows.end() && its < row)
    {
        Move(key, static_cast<size_t>(its - _Rows.begin()));
    }
}

bool MCMods::Remove(std::string_view named)
{
    // Nothing of ours has it open as it goes; and the list is the folder's.
    const std::string key(named);
    Settle();

    if (Find(key) == nullptr)
    {
        return false;
    }

    if (MCModsFolder::LeadsToGame(Root()))
    {
        SDL_Log("Mods: %s stays: the Mods folder is a link to files of the game", key.c_str());
        return false;
    }

    const std::filesystem::path path =
        Root() / MCFileSystem::FromUtf8(MCModsFolder::Folder) / MCFileSystem::FromUtf8(key);

    if (const std::expected<void, std::string> trashed = MCTrash::Put(path); !trashed.has_value())
    {
        SDL_Log("Mods: %s can't be put in the Trash: %s", key.c_str(), trashed.error().c_str());
        return false;
    }

    std::erase_if(_Rows, [&key](const MCRow& row) { return row.Key == key; });
    ListChanged();
    return true;
}

bool MCMods::AnyOn() const
{
    return std::ranges::any_of(_Rows, &MCRow::On);
}

auto MCMods::Wanted() -> std::shared_ptr<const MCModSet>
{
    if (!AnyOn())
    {
        return nullptr;
    }

    if (_Job == nullptr && _Set == nullptr && _Fault.empty())
    {
        Look();
    }

    Settle();
    return _Set;
}

SDL_Time MCMods::Changed() const
{
    const std::string path =
        MCFileSystem::ToUtf8(MCFileSystem::UserRoot() / MCFileSystem::FromUtf8(MCModsFolder::ListName));
    SDL_PathInfo info{};
    return SDL_GetPathInfo(path.c_str(), &info) ? info.modify_time : 0;
}

auto MCMods::Open() -> std::shared_ptr<MCModsOpening>
{
    return Open({}, true);
}

auto MCMods::Open(std::vector<uint8_t> save, bool listed) -> std::shared_ptr<MCModsOpening>
{
    auto opening = std::make_shared<MCModsOpening>();
    opening->_Save = std::move(save);
    opening->_Listed = listed;
    return opening;
}

bool MCModsOpening::Done()
{
    if (!_Started)
    {
        MCMods& mods = MCMods::Game();
        mods.Update();

        if (mods._Job != nullptr)
        {
            return false;
        }

        // On in the list, and never looked at yet.
        if (mods.AnyOn() && mods._Set == nullptr && mods._Fault.empty() && mods._Base == nullptr)
        {
            mods.Look();
            return false;
        }

        mods._Opening = weak_from_this();
        Start();
    }

    return _Done.load(std::memory_order_acquire);
}

void MCModsOpening::Finish()
{
    if (!_Started)
    {
        MCMods& mods = MCMods::Game();
        static_cast<void>(mods.Wanted());
        mods.Settle();
        Start();
    }

    if (_Thread.joinable())
    {
        _Thread.join();
    }
}

void MCModsOpening::Start()
{
    MCMods& mods = MCMods::Game();
    _Started = true;
    const MCShared wanted = mods.AnyOn() ? mods._Set : nullptr;

    if (_Listed && mods.AnyOn() && !mods._Fault.empty())
    {
        Refused = mods._Fault;
        _Done = true;
        return;
    }

    // A start, or a save of none with none on: nothing to fit.
    if (_Save.empty())
    {
        Set = wanted;
        _Done = true;
        return;
    }

    // The list's own, in its order, for the fitting.
    std::vector<std::shared_ptr<const MCMods::MCKept>> playing;

    for (const MCMods::MCRow& row : mods._Rows)
    {
        if (row.On && row.State == MCMods::MCState::Read && row.LaterCopy.empty())
        {
            playing.push_back(mods._Kept.at(row.Key));
        }
    }

    _Thread = std::jthread(
        [this, wanted, all = mods._Kept, playing = std::move(playing), base = mods._Base,
         game = MCFileSystem::GameRoot(), root = MCMods::Root(), user = MCFileSystem::UserRoot()]() mutable
        {
            const auto done = [this] { _Done.store(true, std::memory_order_release); };
            std::optional<std::vector<std::vector<uint8_t>>> packets = MCPackedFiles::PacketsIn(_Save, MostSaveBytes);
            std::expected<std::vector<MCModRead>, std::string> own =
                packets.has_value() ? ModsIn(*packets) : std::vector<MCModRead>();

            if (!own.has_value())
            {
                SDL_Log("Mods: a save's own can't be read: %s", own.error().c_str());

                // Without them its units are what they are: only the player's own choice of mods opens it.
                if (!_Listed)
                {
                    Refused = "This save's mods can't be read.";
                    done();
                    return;
                }

                own = std::vector<MCModRead>();
            }

            const std::string ownPrint = MCModsSave::PrintOf(*own);

            // What it was played with is what's on (or a save that isn't one: its load says why).
            if (!packets.has_value() || ownPrint == (wanted != nullptr ? wanted->Print : std::string()))
            {
                Set = wanted;
                done();
                return;
            }

            if (!_Listed && own->empty())
            {
                done();
                return;
            }

            if (base == nullptr)
            {
                std::expected<MCModBase, std::string> opened = MCModBase::Open(game);

                if (!opened.has_value())
                {
                    SDL_Log("Mods: the game's own files can't be read: %s", opened.error().c_str());
                    Refused = "The game's own files can't be read.";
                    done();
                    return;
                }

                base = std::make_shared<const MCModBase>(std::move(*opened));
            }

            // The files it doesn't carry, from mods off in the list too.
            std::vector<MCModRead> there;
            std::set<std::string> read;

            for (const auto& [key, kept] : all)
            {
                if (kept->HasFiles)
                {
                    there.push_back(kept->Read);
                    read.insert(key);
                }
            }

            const auto usesFiles = [](const MCModRead& mod)
            { return std::ranges::contains(mod.Changes, MCModKind::File, &MCModChange::Kind); };

            for (const std::string& name :
                 std::ranges::any_of(*own, usesFiles) ? MCModsFolder::In(root).Mods : std::vector<std::string>())
            {
                if (!read.contains(name))
                {
                    const std::filesystem::path path =
                        root / MCFileSystem::FromUtf8(MCModsFolder::Folder) / MCFileSystem::FromUtf8(name);

                    if (std::expected<MCModPackage::MCMod, std::string> mod = MCModPackage::Read(path, *base);
                        mod.has_value())
                    {
                        there.push_back(MCModChanges::Read(std::move(*mod), *base));
                    }
                }
            }

            const std::vector<uint8_t> ownPacked = MCModsSave::Packed(*own);
            std::vector<std::string> ownFingerprints;
            std::ranges::transform(*own, std::back_inserter(ownFingerprints), MCModChanges::Fingerprint);
            const auto changes = [&own]
            {
                size_t count = 0;
                std::ranges::for_each(*own, [&count](const MCModRead& mod) { count += mod.Changes.size(); });
                return count;
            };

            const size_t before = changes();
            // Its own whole files, those gone among them: a pilot may still name one.
            std::set<std::string> named;

            for (const MCModRead& mod : *own)
            {
                for (const MCModChange& change : mod.Changes)
                {
                    if (change.Kind == MCModKind::File)
                    {
                        named.insert(change.Path);
                    }
                }
            }

            const std::vector<std::string> missing = MCModsSave::Complete(*own, there);
            const bool lacks = changes() != before;
            MCModJoined ownJoined = MCModChanges::JoinChecked(*own, *base);

            for (const MCModPackage::MCLeftOut& left : ownJoined.LeftOut)
            {
                SDL_Log("Mods: of a save's, %s is left out: %s", MCPackedFiles::Shown(left.File).c_str(),
                        left.Why.c_str());
            }

            if (!_Listed)
            {
                if (!missing.empty())
                {
                    Refused = std::format("This save needs {}. Put {} back in Mods.", MCMods::NamesText(missing),
                                          missing.size() == 1 ? "it" : "them");
                }
                else if (std::expected<MCShared, std::string> set = SetOf(*own, ownJoined, user); set.has_value())
                {
                    // The next save of it says and carries what this one does, though a picture of it is lost.
                    auto same = std::make_shared<MCModSet>(**set);
                    same->Print = ownPrint;
                    same->Packed = ownPacked;
                    same->Fingerprints = ownFingerprints;
                    same->Lacks = lacks;
                    Set = std::move(same);
                }
                else
                {
                    Refused = set.error();
                }

                done();
                return;
            }

            std::vector<MCModRead> listed;
            std::ranges::transform(playing, std::back_inserter(listed), &MCMods::MCKept::Read);
            const MCModJoined toJoined = MCModChanges::Join(listed, *base);
            std::ranges::copy(PathsOf(ownJoined, toJoined), std::inserter(named, named.end()));

            // What its shop sold is taken off sale by its names alone, so also what isn't whole any more.
            for (auto& [path, file] : ownJoined.Starts)
            {
                ownJoined.Files.insert_or_assign(path, std::move(file));
                named.insert(path);
            }

            const std::vector<std::string> changed(named.begin(), named.end());
            MCModsSave::MCFitted fitted = MCModsSave::FitTo(std::move(*packets), base->With(ownJoined.Files),
                                                            base->With(toJoined.Files), changed);
            TakenOut = std::move(fitted.TakenOut);
            PaidBack = fitted.PaidBack;
            Image = std::make_shared<const std::vector<uint8_t>>(MCPackedFiles::PacketFileOf(fitted.Packets));
            Set = wanted;
            done();
        });
}

auto MCMods::ChangePiece(std::optional<std::string> package, const std::shared_ptr<MCModsOpening>& opening,
                         std::vector<MCScreenChange::MCPiece> then, std::function<void(const std::string&)> refused)
    -> MCScreenChange::MCPiece
{
    if (package.has_value())
    {
        return MCFanCampaign::ChangePiece(std::move(package), std::move(then), std::move(refused));
    }

    return {.Part = "change.mods",
            .Until = [opening, then = std::move(then), refused = std::move(refused)]
            {
                if (!opening->Done())
                {
                    return false;
                }

                if (!opening->Refused.empty())
                {
                    refused(opening->Refused);
                    return true;
                }

                MCScreenChange::RunNext(
                    {MCFanCampaign::ChangePiece(MCFanCampaign::MCData(opening->Set), then, refused)});
                return true;
            }};
}

void MCMods::WriteSaveRecord(MCFitIniFile& file, const std::shared_ptr<const MCModSet>& set, int32_t packet)
{
    if (set == nullptr)
    {
        return;
    }

    file.WriteBlock(MCModsSave::RecordBlock);
    file.WriteIdString(RecordPrint, set->Print);
    file.WriteIdLong(MCModsSave::RecordPacket, packet);
    file.WriteIdLong(RecordCount, static_cast<int32_t>(set->Names.size()));

    for (size_t mod = 0; mod < set->Names.size(); mod++)
    {
        file.WriteIdString(std::format("{}{}", RecordName, mod), Recorded(set->Names[mod]));

        if (!set->Versions[mod].empty())
        {
            file.WriteIdString(std::format("{}{}", RecordVersion, mod), Recorded(set->Versions[mod]));
        }
    }
}

auto MCMods::ReadSaveRecord(MCFitIniFile& file) -> std::optional<MCModsRecord>
{
    if (file.SeekBlock(MCModsSave::RecordBlock) != 0)
    {
        return std::nullopt;
    }

    MCModsRecord record{.Print = file.Read<std::string>(RecordPrint).value_or(""),
                        .Packet = file.Read<int32_t>(MCModsSave::RecordPacket).value_or(0)};
    const int32_t count = std::clamp(file.Read<int32_t>(RecordCount).value_or(0), 0, MostRecorded);

    for (int32_t mod = 0; mod < count; mod++)
    {
        if (MCFitResult<std::string> name = file.Read<std::string>(std::format("{}{}", RecordName, mod));
            name.has_value())
        {
            record.Names.push_back(MCFileSystem::MendUtf8(*name));
            record.Versions.push_back(MCFileSystem::MendUtf8(
                file.Read<std::string>(std::format("{}{}", RecordVersion, mod)).value_or(std::string())));
        }
    }

    return record.Print.empty() ? std::nullopt : std::optional(std::move(record));
}

auto MCMods::RecordIn(std::span<const uint8_t> save) -> std::optional<MCModsRecord>
{
    MCPacketFile packets;
    MCFitIniFile settings;

    if (packets.OpenImage("save", {save.begin(), save.end()}) != 0)
    {
        return std::nullopt;
    }

    packets.SetMostUnpacked(MostSettingsBytes);

    if (packets.SeekPacket(0) != 0)
    {
        return std::nullopt;
    }

    std::vector<uint8_t> bytes(static_cast<size_t>((std::max)(packets.GetPacketSize(), 0)));
    return !bytes.empty() && packets.ReadPacket(0, std::span(bytes)) > 0 &&
                   settings.OpenImage("save", std::move(bytes)) == 0
               ? ReadSaveRecord(settings)
               : std::nullopt;
}

const std::vector<uint8_t>* MCMods::PacketToSave()
{
    const std::shared_ptr<const MCModSet>& set = MCFanCampaign::InPlayData().Mods;
    return set != nullptr ? &set->Packed : nullptr;
}

void MCMods::LoadBegins(const MCModSet& set)
{
    std::string names;
    std::ranges::for_each(set.Names, [&names](const std::string& name) { names += name + "\n"; });

    if (!MCMapPackage::WriteBytes(LoadingFile(), SpanOf(names)))
    {
        SDL_Log("Mods: a load with them can't be noted; should the game close in it, the next start won't ask");
    }
}

void MCMods::LoadEnds()
{
    std::error_code error;
    std::filesystem::remove(LoadingFile(), error);

    if (error)
    {
        SDL_Log("Mods: the note of a load can't be taken away, so the next start asks: %s", error.message().c_str());
    }
}

std::string MCMods::NamesText(std::span<const std::string> names)
{
    std::string text;
    const size_t shown = names.size() > MostListed ? MostListed - 1 : names.size();

    for (size_t name = 0; name < shown; name++)
    {
        text += name == 0 ? "" : name + 1 == names.size() ? " and " : ", ";
        text += names[name];
    }

    return shown < names.size() ? std::format("{} and {} more", text, names.size() - shown) : text;
}
