// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH).

#include "logistics/MCModsSave.h"

#include "logistics/MCMapPackage.h"
#include "lib/MCFitText.h"
#include "lib/MCSha256.h"
#include "logistics/MCPackedFiles.h"
#include "platform/MCSafePath.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

using MCMapPackage::Lowered;

namespace
{
    /// <summary>What a set of mods starts with, its form's number last.</summary>
    constexpr std::string_view Magic = "MCMODS1\n";
    constexpr uint32_t MostMods = 1000;
    constexpr uint32_t MostChanges = 1'000'000;
    constexpr uint32_t MostText = 1 << 20;
    constexpr uint32_t MostAuthors = 1000;
    constexpr uint32_t MostFiles = 10'000;
    constexpr uint32_t MostFile = 16 << 20;
    constexpr std::string_view OutsideWhy = "one of its mods changes a file outside the game's data";
    constexpr std::string_view DataFolder = "data/";
    constexpr std::string_view WarriorFolder = "data/missions/warriors/";
    constexpr std::string_view TextType = "st";
    constexpr std::string_view ProfileFolder = "data/missions/profiles/";
    /// <summary>Where a new campaign starts: 1998's, and the expansion's.</summary>
    constexpr std::string_view StartPath = "data/savegame/start0.pkk";
    constexpr std::string_view ExpansionStartPath = "data/savegame/xstart0.pkk";
    /// <summary>What a campaign with its tech base ALL sells beside its start's, as MCLogistics::AddOtherTechToShop reads them.</summary>
    constexpr std::array<std::string_view, 2> TechBaseLists = {"data/missions/ispur.fit", "data/missions/clanpur.fit"};
    /// <summary>MCLogistics::AllTechEntry.</summary>
    constexpr std::string_view AllTechEntry = "AllTech";
    constexpr uint64_t MostStartBytes = 16ull << 20;

    constexpr std::string_view HeaderBlock = "Header";
    constexpr std::string_view FileTypeEntry = "FileType";
    constexpr std::string_view GeneralBlock = "General";
    constexpr std::string_view PointsBlock = "ResourcePoints";
    constexpr std::string_view PointsEntry = "numPoints";
    constexpr std::string_view PointsType = "ul";
    constexpr std::string_view EquipmentBlock = "InventoryInfo";
    constexpr std::string_view ItemBlock = "Item:";
    constexpr std::string_view PartEntry = "MasterID";
    constexpr std::string_view SlotEntry = "component:";
    constexpr std::string_view SmallType = "uc";
    constexpr std::string_view CountType = "l";
    constexpr std::string_view CopiesEntry = "NumAvailable";
    constexpr std::string_view PartIdEntry = "ComponantID";
    constexpr int32_t EmptySlot = 255;
    /// <summary>A part's price, by its place in its row (MCModParts::ColumnsOf).</summary>
    constexpr size_t PriceField = 7;

    std::string TextOf(std::span<const uint8_t> bytes)
    {
        return {bytes.begin(), bytes.end()};
    }

    std::vector<uint8_t> BytesOf(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    // ---- The mods as bytes: numbers of four bytes, the low one first, and texts after their lengths. ----

    class MCPacking
    {
    public:
        void Number(uint32_t number)
        {
            for (int32_t shift = 0; shift < 32; shift += 8)
            {
                Bytes.push_back(static_cast<uint8_t>(number >> shift));
            }
        }

        void Text(std::string_view text)
        {
            Number(static_cast<uint32_t>(text.size()));
            Bytes.insert(Bytes.end(), text.begin(), text.end());
        }

        void Perhaps(const std::optional<std::string>& text)
        {
            Bytes.push_back(text.has_value() ? 1 : 0);

            if (text.has_value())
            {
                Text(*text);
            }
        }

        std::vector<uint8_t> Bytes;
    };

    /// <summary>Reads what <see cref="MCPacking"/> wrote. Past the end, or a limit, it's broken: all it reads is empty.</summary>
    class MCUnpacking
    {
    public:
        explicit MCUnpacking(std::span<const uint8_t> bytes) : _Bytes(bytes) {}

        uint32_t Number(uint32_t most)
        {
            const std::span<const uint8_t> four = Take(4);
            uint32_t number = 0;

            for (size_t i = 0; i < four.size(); i++)
            {
                number |= static_cast<uint32_t>(four[i]) << (8 * i);
            }

            if (number > most)
            {
                Break();
                return 0;
            }

            return number;
        }

        std::string Text(uint32_t most = MostText) { return TextOf(Take(Number(most))); }

        std::optional<std::string> Perhaps()
        {
            const std::span<const uint8_t> has = Take(1);
            return !has.empty() && has.front() != 0 ? std::optional(Text()) : std::nullopt;
        }

        void Break()
        {
            _Broken = true;
            _Bytes = {};
        }

        bool Broken() const { return _Broken; }
        bool AtEnd() const { return _Bytes.empty(); }

    private:
        std::span<const uint8_t> Take(size_t count)
        {
            if (count > _Bytes.size())
            {
                Break();
                return {};
            }

            const std::span<const uint8_t> taken = _Bytes.first(count);
            _Bytes = _Bytes.subspan(count);
            return taken;
        }

        std::span<const uint8_t> _Bytes;
        bool _Broken = false;
    };

    /// <summary>Whether <paramref name="path"/> is of the game's data as a mod's reading writes one.</summary>
    bool IsDataPath(std::string_view path)
    {
        return path.starts_with(DataFolder) && MCSafePath::Problem(path).empty() &&
               std::ranges::none_of(path,
                                    [](char c)
                                    {
                                        return static_cast<uint8_t>(c) < 0x20 || (c >= 'A' && c <= 'Z') ||
                                               std::string_view("\\:*?\"<>|").contains(c);
                                    });
    }

    /// <summary>Whether a file only shows or sounds: the game plays the same without it.</summary>
    bool OnlyShows(std::string_view path)
    {
        constexpr std::array<std::string_view, 3> Folders = {"data/art/", "data/movies/", "data/sound/"};
        return std::ranges::any_of(Folders, [path](std::string_view folder) { return path.starts_with(folder); });
    }

    /// <summary>The mods as bytes, with their files that play when they're carried (<paramref name="files"/>).</summary>
    std::vector<uint8_t> PackedWith(std::span<const MCModRead> mods, bool files)
    {
        MCPacking packing;
        packing.Bytes.assign(Magic.begin(), Magic.end());
        packing.Number(static_cast<uint32_t>(mods.size()));

        for (const MCModRead& mod : mods)
        {
            packing.Text(mod.Facts.Id);
            packing.Text(mod.Facts.Name);
            packing.Text(mod.Facts.Version);
            packing.Number(static_cast<uint32_t>(mod.Facts.Authors.size()));
            std::ranges::for_each(mod.Facts.Authors, [&packing](const std::string& author) { packing.Text(author); });
            packing.Number(static_cast<uint32_t>(mod.Changes.size()));

            for (const MCModChange& change : mod.Changes)
            {
                packing.Number(static_cast<uint32_t>(change.Kind));
                packing.Text(change.Path);
                packing.Text(change.Item);
                packing.Text(change.Name);
                packing.Text(change.Type);
                packing.Perhaps(change.Was);
                packing.Perhaps(change.Now);
            }

            std::vector<std::string_view> carried;

            for (const auto& [path, file] : mod.Files)
            {
                if (files && !OnlyShows(path))
                {
                    carried.push_back(path);
                }
            }

            packing.Number(static_cast<uint32_t>(carried.size()));

            for (const std::string_view path : carried)
            {
                const std::vector<uint8_t>& file = mod.Files.find(path)->second;
                packing.Text(path);
                packing.Text({reinterpret_cast<const char*>(file.data()), file.size()});
            }
        }

        return std::move(packing.Bytes);
    }

    // ---- A save fitted to other data. ----

    /// <summary>A numbered run of a shop's or a company's blocks, each a thing.</summary>
    struct MCRun
    {
        std::string_view Block;
        std::string_view CountBlock;
        std::string_view Count;
        std::string_view CountType;
        std::string_view Key;
    };

    constexpr std::string_view PartBlock = "Componant";
    constexpr MCRun ShopParts = {PartBlock, HeaderBlock, "NumComponants", CountType, PartIdEntry};
    constexpr MCRun ShopMechs = {"Mech", HeaderBlock, "NumMechs", CountType, "TypeAFile"};
    constexpr std::array<MCRun, 4> ShopRuns = {{ShopMechs,
                                                {"Vehicle", HeaderBlock, "NumVehicles", CountType, "Filename"},
                                                ShopParts,
                                                {"Warrior", HeaderBlock, "NumWarriors", CountType, "Profile"}}};
    /// <summary>A 'Mech row's other two variants: each one's file and how many there are.</summary>
    constexpr std::array<std::pair<std::string_view, std::string_view>, 2> MechVariants = {
        {{"TypeJFile", "TypeJAvailable"}, {"TypeWFile", "TypeWAvailable"}}};
    constexpr MCRun SpareParts = {PartBlock, "Components", "NumComponents", "ul", PartIdEntry};

    struct MCThing
    {
        std::string Key;
        std::vector<MCFitEntry> Entries;
    };

    bool IsNumberedBlock(std::string_view block, std::string_view name)
    {
        return block.size() > name.size() && Lowered(block.substr(0, name.size())) == Lowered(name) &&
               std::ranges::all_of(block.substr(name.size()), [](char c) { return c >= '0' && c <= '9'; });
    }

    std::vector<MCThing> ThingsIn(const MCFitText& fit, const MCRun& run)
    {
        std::map<std::string, std::vector<MCFitEntry>> blocks;

        for (MCFitEntry& entry : fit.Entries())
        {
            if (IsNumberedBlock(entry.Block, run.Block))
            {
                blocks[Lowered(entry.Block)].push_back(std::move(entry));
            }
        }

        std::vector<MCThing> things;
        const double count = fit.Number(run.CountBlock, run.Count).value_or(0);

        for (size_t i = 0; std::cmp_less(i, blocks.size()) && static_cast<double>(i) < count; i++)
        {
            const std::string block = std::format("{}{}", run.Block, i);
            const auto found = blocks.find(Lowered(block));
            const std::optional<std::string> key = fit.Value(block, run.Key);

            if (found != blocks.end() && key.has_value())
            {
                // The game reads a part's "0105" as 105.
                const std::optional<double> part = run.Key == PartIdEntry ? fit.Number(block, run.Key) : std::nullopt;
                things.push_back({.Key = part.has_value() ? std::format("{}", *part) : Lowered(*key),
                                  .Entries = std::move(found->second)});
            }
        }

        return things;
    }

    void SetThings(MCFitText& fit, const MCRun& run, const std::vector<MCThing>& things)
    {
        fit.RemoveBlocks([&run](std::string_view block) { return IsNumberedBlock(block, run.Block); });
        fit.Set(run.CountBlock, run.CountType, run.Count, std::format("{}", things.size()));
        std::string lines;

        for (size_t i = 0; i < things.size(); i++)
        {
            lines += std::format("\n[{}{}]\n", run.Block, i);

            for (const MCFitEntry& entry : things[i].Entries)
            {
                lines += std::format("{} {}={}\n", entry.Type, entry.Name, entry.Value);
            }
        }

        fit.Add(lines);
    }

    class MCFitting
    {
    public:
        MCFitting(const MCModBase& from, const MCModBase& to) : _From(from), _To(to) {}

        MCModsSave::MCFitted Done(std::vector<std::vector<uint8_t>> packets, std::span<const std::string> changed)
        {
            // The campaign's file, and the shop: no save has less.
            if (packets.size() < 2)
            {
                return {.Packets = std::move(packets)};
            }

            _Changed = changed;
            FindGone(changed);
            FindProfiles(changed);
            MCFitText settings(TextOf(packets.front()));
            _IsAllTech = settings.Number(GeneralBlock, AllTechEntry).value_or(0) != 0;

            // The set of mods is no unit, though it has units' texts in it.
            const double set = settings.Number(MCModsSave::RecordBlock, MCModsSave::RecordPacket).value_or(0);

            for (size_t packet = 1; packet + 1 < packets.size(); packet++)
            {
                if (static_cast<double>(packet) != set)
                {
                    FitUnit(packets[packet]);
                }
            }

            TakeOutSpares(settings);

            if (const std::string_view start =
                    settings.Number("Planet", "Setting").value_or(0) == 0 ? StartPath : ExpansionStartPath;
                std::ranges::contains(changed, start) ||
                (_IsAllTech && std::ranges::any_of(TechBaseLists, [changed](std::string_view list)
                                                   { return std::ranges::contains(changed, list); })))
            {
                FitShop(packets.back(), start);
            }

            TakeOffMissing(packets.back());

            if (!_Gone.empty())
            {
                TakeOffSale(packets.back());
            }

            if (_Fitted.PaidBack > 0)
            {
                const double points = settings.Number(PointsBlock, PointsEntry).value_or(0);
                settings.Set(PointsBlock, PointsType, PointsEntry,
                             std::format("{}", (std::min)(static_cast<int64_t>(points) + _Fitted.PaidBack,
                                                          int64_t{std::numeric_limits<int32_t>::max()})));
                _SettingsChanged = true;
            }

            if (_SettingsChanged)
            {
                packets.front() = BytesOf(settings.Text());
            }

            _Fitted.Packets = std::move(packets);
            return std::move(_Fitted);
        }

    private:
        struct MCProfile
        {
            MCFitText Was;
            MCFitText Now;
        };

        static std::string WordOf(const MCFitText& unit, std::string_view block, std::string_view name)
        {
            return Lowered(unit.Value(block, name).value_or(std::string()));
        }

        static bool IsUnit(const MCFitText& unit) { return !WordOf(unit, HeaderBlock, FileTypeEntry).empty(); }

        /// <summary>The parts the new data leaves unused.</summary>
        void FindGone(std::span<const std::string> changed)
        {
            if (!std::ranges::contains(changed, MCModParts::Path))
            {
                return;
            }

            _Parts.emplace(TextOf(_From.Read(MCModParts::Path).value_or(std::vector<uint8_t>())));
            const MCModParts now(TextOf(_To.Read(MCModParts::Path).value_or(std::vector<uint8_t>())));

            for (size_t part = 0; part < _Parts->Count(); part++)
            {
                if (_Parts->IsUsed(part) && !now.IsUsed(part))
                {
                    _Gone.insert(static_cast<int32_t>(part));
                }
            }
        }

        void FindProfiles(std::span<const std::string> changed)
        {
            for (const std::string& path : changed)
            {
                const std::optional<std::vector<uint8_t>> was =
                    path.starts_with(ProfileFolder) ? _From.Read(path) : std::nullopt;
                const std::optional<std::vector<uint8_t>> now = was.has_value() ? _To.Read(path) : std::nullopt;

                if (now.has_value() && now != was)
                {
                    _Profiles.push_back({.Was = MCFitText(TextOf(*was)), .Now = MCFitText(TextOf(*now))});
                }
            }
        }

        /// <summary>
        /// Whether <paramref name="unit"/> was made from <paramref name="profile"/>. A save doesn't name it, but a unit
        /// keeps what the game tells its kind by.
        /// </summary>
        static bool IsOf(const MCFitText& unit, const MCFitText& profile)
        {
            constexpr std::array<std::string_view, 4> Kind = {"Chassis", "DescIndex", "NameIndex", "NameVariant"};
            return WordOf(unit, HeaderBlock, FileTypeEntry) == WordOf(profile, HeaderBlock, FileTypeEntry) &&
                   std::ranges::all_of(Kind,
                                       [&](std::string_view entry)
                                       {
                                           const std::optional<std::string> own = unit.Value(GeneralBlock, entry);
                                           const std::optional<std::string> its = profile.Value(GeneralBlock, entry);
                                           return !own.has_value() || !its.has_value() ||
                                                  MCModChanges::SaysSame(*own, *its);
                                       });
        }

        /// <summary>What a unit has of its profile's for good, and not of its own story: its wounds, its pilot, its load.</summary>
        static bool IsKinds(std::string_view block, std::string_view entry)
        {
            constexpr std::array<std::string_view, 8> Generals = {"curtonnage", "icon", "crew",     "nameindex",
                                                                  "descindex",  "name", "mechtype", "namevariant"};
            constexpr std::array<std::string_view, 3> Wholes = {"engine", "armor", "maxarmorpoints"};
            const std::string of = Lowered(block);
            const std::string name = Lowered(entry);
            return std::ranges::contains(Wholes, of) || name == "maxarmorpoints" ||
                   (of == "general" && std::ranges::contains(Generals, name));
        }

        /// <summary>
        /// A pilot's script, or a vehicle's crew, that the new data hasn't: the one every player's has in the game's own,
        /// or its battle would stop as it loads.
        /// </summary>
        void FitCrew(std::vector<uint8_t>& packet) const
        {
            struct MCStandIn
            {
                std::string_view Entry;
                std::string_view Type;
                std::string_view Own;
            };

            constexpr std::array<MCStandIn, 2> StandIns = {{{"Brain", ".abl", "pbrain"}, {"Crew", ".fit", "pcrewa"}}};
            MCFitText unit(TextOf(packet));
            bool isFitted = false;

            for (const MCStandIn& standIn : StandIns)
            {
                const std::string named = WordOf(unit, GeneralBlock, standIn.Entry);

                const std::string path = std::format("{}{}{}", WarriorFolder, named, standIn.Type);

                // Only one the mods had: the game also plays files loose in its folder, which aren't in this data.
                if (std::ranges::contains(_Changed, path) && !_To.Has(path))
                {
                    unit.Set(GeneralBlock, TextType, standIn.Entry, std::format("\"{}\"", standIn.Own));
                    isFitted = true;
                }
            }

            if (isFitted)
            {
                packet = BytesOf(unit.Text());
            }
        }

        void FitUnit(std::vector<uint8_t>& packet)
        {
            // A pilot has no kind of file.
            if (!_Gone.empty() || !_Profiles.empty())
            {
                MCFitText unit(TextOf(packet));

                if (IsUnit(unit))
                {
                    const bool isFitted = TakeOutParts(unit);

                    if (FitToProfile(unit) || isFitted)
                    {
                        packet = BytesOf(unit.Text());
                    }
                }
            }

            FitCrew(packet);
        }

        bool FitToProfile(MCFitText& unit)
        {
            const MCProfile* best = nullptr;
            size_t most = 0;

            // Two profiles may be of one kind (the Atlas A's): the one more of whose values the unit has.
            for (const MCProfile& profile : _Profiles)
            {
                if (!IsOf(unit, profile.Was))
                {
                    continue;
                }

                const std::vector<MCFitEntry> entries = profile.Was.Entries();
                const auto same = static_cast<size_t>(
                    std::ranges::count_if(entries, [&unit](const MCFitEntry& entry)
                                          { return IsKinds(entry.Block, entry.Name) && Has(unit, entry); }));

                if (best == nullptr || same > most)
                {
                    best = &profile;
                    most = same;
                }
            }

            if (best == nullptr)
            {
                return false;
            }

            bool isFitted = false;

            for (const MCFitEntry& was : best->Was.Entries())
            {
                const std::optional<std::string> now = best->Now.Value(was.Block, was.Name);

                if (!IsKinds(was.Block, was.Name) || !now.has_value() || !Has(unit, was) ||
                    MCModChanges::SaysSame(*now, *best->Was.Value(was.Block, was.Name)))
                {
                    continue;
                }

                FitArmor(unit, was, best->Now.Number(was.Block, was.Name));
                const bool isText = was.Value.starts_with('"');
                unit.Set(was.Block, was.Type, was.Name, isText ? std::format("\"{}\"", *now) : *now);
                isFitted = true;
            }

            return isFitted;
        }

        static bool Has(const MCFitText& unit, const MCFitEntry& entry)
        {
            const std::optional<std::string> own = unit.Value(entry.Block, entry.Name);
            const std::string value = entry.Value.starts_with('"') && entry.Value.size() > 1
                                          ? entry.Value.substr(1, entry.Value.size() - 2)
                                          : entry.Value;
            return own.has_value() && MCModChanges::SaysSame(*own, value);
        }

        /// <summary>The armor left at a place whose most changes to <paramref name="now"/>: whole stays whole.</summary>
        static void FitArmor(MCFitText& unit, const MCFitEntry& most, std::optional<double> now)
        {
            const bool isMechs = Lowered(most.Block) == "maxarmorpoints";

            if (!isMechs && Lowered(most.Name) != "maxarmorpoints")
            {
                return;
            }

            const std::string_view block = isMechs ? std::string_view("CurArmorPoints") : std::string_view(most.Block);
            const std::string_view name = isMechs ? std::string_view(most.Name) : std::string_view("CurArmorPoints");
            const std::optional<double> left = unit.Number(block, name);
            const std::optional<double> was = unit.Number(most.Block, most.Name);

            if (left.has_value() && was.has_value() && now.has_value() && (*left >= *was || *left > *now))
            {
                unit.Set(block, SmallType, name,
                         std::format("{}", static_cast<int32_t>(std::clamp(*now, 0.0, double{UINT8_MAX}))));
            }
        }

        static std::from_chars_result NumberFrom(std::string_view text, double& number)
        {
            // A whole number: a price is no other, and this library's from_chars for others needs a newer macOS.
            int32_t whole = 0;
            const std::from_chars_result read = std::from_chars(text.data(), text.data() + text.size(), whole);
            number = whole;
            return read;
        }

        void Pay(int32_t part, int64_t copies)
        {
            const std::vector<std::string> fields = _Parts->Fields(static_cast<size_t>(part));
            double price = 0;

            if (PriceField < fields.size())
            {
                NumberFrom(fields[PriceField], price);
            }

            _Fitted.PaidBack += copies * static_cast<int64_t>((std::max)(price, 0.0));

            if (const std::string name = _Parts->NameOf(static_cast<size_t>(part));
                !std::ranges::contains(_Fitted.TakenOut, name))
            {
                _Fitted.TakenOut.push_back(name);
            }
        }

        /// <summary>Takes a unit's parts that are gone out of it, the others' numbers moved up.</summary>
        bool TakeOutParts(MCFitText& unit)
        {
            constexpr std::array<std::string_view, 3> Counts = {"NumOther", "NumWeapons", "NumAmmo"};
            std::array<int32_t, Counts.size()> counts{};
            int32_t items = 0;

            for (size_t kind = 0; kind < Counts.size(); kind++)
            {
                counts[kind] = static_cast<int32_t>(
                    std::clamp(unit.Number(EquipmentBlock, Counts[kind]).value_or(0), 0.0, double{UINT8_MAX}));
                items += counts[kind];
            }

            // Each item's new number; none for one that goes.
            std::vector<std::optional<int32_t>> places;
            std::array<int32_t, Counts.size()> kept = counts;
            int32_t next = 0;

            for (int32_t item = 0; item < items; item++)
            {
                const auto part = static_cast<int32_t>(
                    unit.Number(std::format("{}{}", ItemBlock, item), PartEntry).value_or(EmptySlot));
                const bool goes = _Gone.contains(part);
                places.push_back(goes ? std::nullopt : std::optional(next));

                if (goes)
                {
                    const size_t kind = item < counts[0] ? 0 : item < counts[0] + counts[1] ? 1 : 2;
                    kept[kind]--;
                    Pay(part, 1);
                }
                else
                {
                    next++;
                }
            }

            if (next == items)
            {
                return false;
            }

            const std::vector<MCFitEntry> entries = unit.Entries();
            std::string lines;
            std::string last;

            for (const MCFitEntry& entry : entries)
            {
                if (!IsNumberedBlock(entry.Block, ItemBlock))
                {
                    continue;
                }

                int32_t item = 0;
                const std::string_view number = std::string_view(entry.Block).substr(ItemBlock.size());
                std::from_chars(number.data(), number.data() + number.size(), item);

                if (item < items && places[static_cast<size_t>(item)].has_value())
                {
                    if (entry.Block != last)
                    {
                        lines += std::format("\n[{}{}]\n", ItemBlock, *places[static_cast<size_t>(item)]);
                        last = entry.Block;
                    }

                    lines += std::format("{} {}={}\n", entry.Type, entry.Name, entry.Value);
                }
            }

            // Where a 'Mech has each: "13, 0," is the item's number and its place in it.
            for (const MCFitEntry& entry : entries)
            {
                if (!Lowered(entry.Name).starts_with(SlotEntry))
                {
                    continue;
                }

                int32_t item = EmptySlot;
                const char* const end = entry.Value.data() + entry.Value.size();
                const auto [rest, error] = std::from_chars(entry.Value.data(), end, item);

                if (error == std::errc() && item >= 0 && item < items)
                {
                    const std::optional<int32_t> place = places[static_cast<size_t>(item)];
                    unit.Set(entry.Block, entry.Type, entry.Name,
                             place.has_value() ? std::format("{}{}", *place, std::string_view(rest, end))
                                               : std::format("{}, 0,", EmptySlot));
                }
            }

            unit.RemoveBlocks([](std::string_view block) { return IsNumberedBlock(block, ItemBlock); });

            for (size_t kind = 0; kind < Counts.size(); kind++)
            {
                unit.Set(EquipmentBlock, SmallType, Counts[kind], std::format("{}", kept[kind]));
            }

            unit.Add(lines);
            return true;
        }

        bool IsGone(const std::string& key) const
        {
            int32_t part = 0;
            const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), part);
            return error == std::errc() && _Gone.contains(part);
        }

        /// <summary>The company's spares that are gone, paid for as many as it has.</summary>
        void TakeOutSpares(MCFitText& settings)
        {
            if (_Gone.empty())
            {
                return;
            }

            std::vector<MCThing> things = ThingsIn(settings, SpareParts);
            const size_t before = things.size();
            std::erase_if(things,
                          [&](const MCThing& thing)
                          {
                              if (!IsGone(thing.Key))
                              {
                                  return false;
                              }

                              const auto copies =
                                  std::ranges::find_if(thing.Entries, [](const MCFitEntry& entry)
                                                       { return Lowered(entry.Name) == Lowered(CopiesEntry); });
                              double count = 0;

                              if (copies != thing.Entries.end())
                              {
                                  NumberFrom(copies->Value, count);
                              }

                              if (count > 0)
                              {
                                  int32_t part = 0;
                                  std::from_chars(thing.Key.data(), thing.Key.data() + thing.Key.size(), part);
                                  Pay(part, static_cast<int64_t>(count));
                              }

                              return true;
                          });

            if (things.size() != before)
            {
                SetThings(settings, SpareParts, things);
                _SettingsChanged = true;
            }
        }

        std::optional<MCFitText> ShopAt(const MCModBase& data, std::string_view start) const
        {
            const std::optional<std::vector<uint8_t>> file = data.Read(start);
            const std::optional<std::vector<std::vector<uint8_t>>> packets =
                file.has_value() ? MCPackedFiles::PacketsIn(*file, MostStartBytes) : std::nullopt;
            return packets.has_value() && !packets->empty() ? std::optional(MCFitText(TextOf(packets->back())))
                                                            : std::nullopt;
        }

        /// <summary>
        /// What a campaign started on <paramref name="data"/> sells of <paramref name="run"/>: its start's, and with its tech
        /// base ALL each list's 'Mechs and parts too, but a list's whose 'Mechs it sells already
        /// (MCLogistics::AddOtherTechToShop).
        /// </summary>
        std::vector<MCThing> SoldAt(const MCModBase& data, const MCFitText& shop, const MCRun& run) const
        {
            std::vector<MCThing> things = ThingsIn(shop, run);

            if (!_IsAllTech || (run.Block != ShopMechs.Block && run.Block != ShopParts.Block))
            {
                return things;
            }

            const auto isIn = [](const std::vector<MCThing>& in, const MCThing& thing)
            { return std::ranges::contains(in, thing.Key, &MCThing::Key); };
            const std::vector<MCThing> mechs = ThingsIn(shop, ShopMechs);

            for (const std::string_view path : TechBaseLists)
            {
                const std::optional<std::vector<uint8_t>> file = data.Read(path);
                const MCFitText list(file.has_value() ? TextOf(*file) : std::string());

                if (std::ranges::any_of(ThingsIn(list, ShopMechs),
                                        [&](const MCThing& mech) { return isIn(mechs, mech); }))
                {
                    continue;
                }

                for (MCThing& thing : ThingsIn(list, run))
                {
                    if (!isIn(things, thing))
                    {
                        things.push_back(std::move(thing));
                    }
                }
            }

            return things;
        }

        void FitShop(std::vector<uint8_t>& packet, std::string_view start)
        {
            const std::optional<MCFitText> was = ShopAt(_From, start);
            const std::optional<MCFitText> now = ShopAt(_To, start);

            if (!was.has_value() || !now.has_value())
            {
                return;
            }

            MCFitText shop(TextOf(packet));
            bool isFitted = false;

            for (const MCRun& run : ShopRuns)
            {
                const std::vector<MCThing> sold = SoldAt(_From, *was, run);
                const std::vector<MCThing> sells = SoldAt(_To, *now, run);
                std::vector<MCThing> things = ThingsIn(shop, run);
                const auto isIn = [](const std::vector<MCThing>& in, const std::string& key)
                { return std::ranges::contains(in, key, &MCThing::Key); };
                bool isOther = std::erase_if(things, [&](const MCThing& thing)
                                             { return isIn(sold, thing.Key) && !isIn(sells, thing.Key); }) != 0;

                for (const MCThing& thing : sells)
                {
                    if (!isIn(sold, thing.Key) && !isIn(things, thing.Key))
                    {
                        things.push_back(thing);
                        isOther = true;
                    }
                }

                if (isOther)
                {
                    SetThings(shop, run, things);
                    isFitted = true;
                }
            }

            if (isFitted)
            {
                packet = BytesOf(shop.Text());
            }
        }

        /// <summary>
        /// Whether a profile was the mods' and is there no more. Only theirs: the game also plays files loose in its folder,
        /// which aren't in this data.
        /// </summary>
        bool IsLost(std::string_view folder, std::string_view name) const
        {
            const std::string path = std::format("{}{}.fit", folder, Lowered(name));
            return std::ranges::contains(_Changed, path) && !_To.Has(path);
        }

        /// <summary>
        /// Takes off sale what has no file any more, however its mod came to sell it: the game stops as it's bought. A
        /// 'Mech's variant without one is its first, sold out: the game reads a variant the row leaves out from another row.
        /// </summary>
        void TakeOffMissing(std::vector<uint8_t>& packet) const
        {
            const auto withoutQuotes = [](std::string_view value)
            {
                constexpr std::string_view Quote = "\"";
                const size_t start = (std::min)(value.find_first_not_of(Quote), value.size());
                return value.substr(start, value.find_first_of(Quote, start) - start);
            };

            MCFitText shop(TextOf(packet));
            bool isOther = false;

            for (const MCRun& run : ShopRuns)
            {
                if (run.Block == ShopParts.Block)
                {
                    continue;
                }

                const std::string_view folder = run.Block == "Warrior" ? WarriorFolder : ProfileFolder;
                std::vector<MCThing> things = ThingsIn(shop, run);
                bool isRunOther =
                    std::erase_if(things, [&](const MCThing& thing) { return IsLost(folder, thing.Key); }) != 0;

                for (MCThing& thing : things)
                {
                    for (const auto& [file, available] : MechVariants)
                    {
                        const auto entryOf = [&thing](std::string_view name)
                        {
                            return std::ranges::find_if(thing.Entries, [name](const MCFitEntry& entry)
                                                        { return Lowered(entry.Name) == Lowered(name); });
                        };

                        const auto named = run.Block == ShopMechs.Block ? entryOf(file) : thing.Entries.end();

                        if (named == thing.Entries.end() || !IsLost(folder, withoutQuotes(named->Value)))
                        {
                            continue;
                        }

                        named->Value = entryOf(run.Key)->Value;
                        isRunOther = true;

                        if (const auto count = entryOf(available); count != thing.Entries.end())
                        {
                            count->Value = "0";
                        }
                    }
                }

                if (isRunOther)
                {
                    SetThings(shop, run, things);
                    isOther = true;
                }
            }

            if (isOther)
            {
                packet = BytesOf(shop.Text());
            }
        }

        void TakeOffSale(std::vector<uint8_t>& packet) const
        {
            MCFitText shop(TextOf(packet));
            std::vector<MCThing> things = ThingsIn(shop, ShopParts);

            if (std::erase_if(things, [&](const MCThing& thing) { return IsGone(thing.Key); }) != 0)
            {
                SetThings(shop, ShopParts, things);
                packet = BytesOf(shop.Text());
            }
        }

        const MCModBase& _From;
        const MCModBase& _To;
        std::span<const std::string> _Changed;
        std::optional<MCModParts> _Parts;
        std::set<int32_t> _Gone;
        std::vector<MCProfile> _Profiles;
        bool _SettingsChanged = false;
        bool _IsAllTech = false;
        MCModsSave::MCFitted _Fitted;
    };
}

std::vector<uint8_t> MCModsSave::Packed(std::span<const MCModRead> mods)
{
    size_t bytes = 0;

    for (const MCModRead& mod : mods)
    {
        for (const auto& [path, file] : mod.Files)
        {
            bytes += OnlyShows(path) ? 0 : file.size();
        }
    }

    return PackedWith(mods, bytes <= MostCarried);
}

std::expected<std::vector<MCModRead>, std::string> MCModsSave::Unpacked(std::span<const uint8_t> bytes)
{
    if (bytes.size() < Magic.size() || !std::equal(Magic.begin(), Magic.end(), bytes.begin()))
    {
        return std::unexpected("its mods are in a form this version doesn't read");
    }

    MCUnpacking unpacking(bytes.subspan(Magic.size()));
    std::vector<MCModRead> mods;

    for (uint32_t left = unpacking.Number(MostMods); left > 0 && !unpacking.Broken(); left--)
    {
        MCModRead& mod = mods.emplace_back();
        mod.Facts.Id = unpacking.Text();
        mod.Facts.Name = unpacking.Text();
        mod.Facts.Version = unpacking.Text();

        for (uint32_t authors = unpacking.Number(MostAuthors); authors > 0 && !unpacking.Broken(); authors--)
        {
            mod.Facts.Authors.push_back(unpacking.Text());
        }

        for (uint32_t changes = unpacking.Number(MostChanges); changes > 0 && !unpacking.Broken(); changes--)
        {
            MCModChange& change = mod.Changes.emplace_back();
            change.Kind = static_cast<MCModKind>(unpacking.Number(static_cast<uint32_t>(MCModKind::File)));
            change.Path = unpacking.Text();
            change.Item = unpacking.Text();
            change.Name = unpacking.Text();
            change.Type = unpacking.Text();
            change.Was = unpacking.Perhaps();
            change.Now = unpacking.Perhaps();

            if (!unpacking.Broken() && !IsDataPath(change.Path))
            {
                return std::unexpected(std::string(OutsideWhy));
            }

            if (!unpacking.Broken() && !MCModChanges::IsWhole(change))
            {
                unpacking.Break();
            }
        }

        for (uint32_t files = unpacking.Number(MostFiles); files > 0 && !unpacking.Broken(); files--)
        {
            const std::string path = unpacking.Text();
            const std::string file = unpacking.Text(MostFile);

            if (!unpacking.Broken() && !IsDataPath(path))
            {
                return std::unexpected(std::string(OutsideWhy));
            }

            mod.Files.emplace(path, BytesOf(file));
        }
    }

    return unpacking.Broken() || !unpacking.AtEnd()
               ? std::expected<std::vector<MCModRead>, std::string>(std::unexpected("its mods are damaged"))
               : std::move(mods);
}

std::vector<std::string> MCModsSave::Complete(std::span<MCModRead> mods, std::span<const MCModRead> there)
{
    // A file is told by what it holds: the mod that brings it may have been renamed since.
    std::map<std::string_view, std::reference_wrapper<const std::vector<uint8_t>>> files;

    for (const MCModRead& mod : there)
    {
        for (const MCModChange& change : mod.Changes)
        {
            if (const auto file = mod.Files.find(change.Path);
                change.Kind == MCModKind::File && change.Now.has_value() && file != mod.Files.end())
            {
                files.emplace(*change.Now, file->second);
            }
        }
    }

    std::vector<std::string> missing;

    for (MCModRead& mod : mods)
    {
        const auto lacks = [&mod](const MCModChange& change)
        { return change.Kind == MCModKind::File && !mod.Files.contains(change.Path); };

        for (const MCModChange& change : mod.Changes)
        {
            if (const auto found = lacks(change) ? files.find(*change.Now) : files.end(); found != files.end())
            {
                mod.Files.emplace(change.Path, found->second.get());
            }
        }

        // Who a new campaign starts with is nothing to one under way.
        std::erase_if(mod.Changes,
                      [&](const MCModChange& change)
                      {
                          return (lacks(change) && OnlyShows(change.Path)) ||
                                 (change.Kind == MCModKind::Company && !mod.Files.contains(change.Path));
                      });

        // One it plays with that isn't anywhere: named, and left out of what the mods make.
        if (std::erase_if(mod.Changes, lacks) != 0)
        {
            missing.push_back(mod.Facts.Name);
        }
    }

    return missing;
}

std::string MCModsSave::PrintOf(std::span<const MCModRead> mods)
{
    return mods.empty() ? std::string() : MCSha256::Hex(MCSha256::Of(PackedWith(mods, false)));
}

auto MCModsSave::FitTo(std::vector<std::vector<uint8_t>> packets, const MCModBase& from, const MCModBase& to,
                       std::span<const std::string> changed) -> MCFitted
{
    return MCFitting(from, to).Done(std::move(packets), changed);
}
