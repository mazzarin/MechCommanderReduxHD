// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "logistics/MCModChanges.h"

#include "abl/MCAblIncludes.h"
#include "lib/MCFitText.h"
#include "lib/MCSha256.h"
#include "logistics/MCMapPackage.h"
#include "mission/MCMissionForce.h"
#include "object/MCMasterComponent.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
#include <ranges>
#include <set>
#include <tuple>
#include <utility>

using MCMapPackage::Lowered;
using MCModPackage::MCLeftOut;
using MCModPackage::MCMod;

namespace
{
    constexpr std::string_view OrderPath = "data/objects/objsort.rsp";
    constexpr std::string_view PicturesPath = "data/art/logart/comp.rsp";
    constexpr std::string_view AllPartsPath = "data/objects/allcomp.fit";
    constexpr std::string_view DescriptionsPath = "data/objects/desc.fit";
    constexpr std::string_view SystemPath = "data/missions/gamesys.fit";
    constexpr std::string_view MissionFolder = "data/missions/";
    constexpr std::string_view WarriorFolder = "data/missions/warriors/";
    constexpr std::string_view ProfileFolder = "data/missions/profiles/";
    constexpr std::string_view SaveFolder = "data/savegame/";
    constexpr std::string_view FitType = ".fit";
    constexpr std::string_view ScriptType = ".abl";
    constexpr std::string_view IncludeType = ".abi";
    /// <summary>What the names of shops' files have: ispur, clanpur, purchase01, xpur.</summary>
    constexpr std::string_view ShopWord = "pur";

    constexpr std::string_view General = "General";
    constexpr std::string_view CrewEntry = "Crew";
    constexpr std::string_view BrainEntry = "Brain";
    constexpr std::string_view EquipmentHeader = "InventoryInfo";
    constexpr std::string_view EquipmentItem = "Item:";
    constexpr std::string_view PartEntry = "MasterID";
    constexpr std::string_view WeaponCount = "NumWeapons";
    constexpr std::string_view PointsBlock = "ResourcePoints";
    constexpr std::string_view PointsEntry = "numPoints";
    constexpr std::string_view StockBlock = "Componant";
    /// <summary>The only list a shop may have no count of.</summary>
    constexpr std::string_view GiftBlock = "Gift";
    constexpr std::string_view PartId = "ComponantID";
    constexpr std::string_view Copies = "NumAvailable";
    constexpr std::string_view CopiesType = "l";
    constexpr std::string_view PacketEntry = "PacketNum";
    constexpr std::string_view ProfileEntry = "Profile";
    /// <summary>What a 'Mech's critical slots are called: which of what it carries is in each, or 255.</summary>
    constexpr std::string_view SlotEntry = "component:";
    constexpr double EmptySlot = 255;
    /// <summary>The largest block file read, and its longest block's name: the game's are a tenth of these.</summary>
    constexpr size_t MostFitBytes = 1 << 20;
    constexpr size_t LongestBlock = 64;
    /// <summary>What a unit without a crew has for one, as 1998's own does.</summary>
    constexpr std::string_view NoCrew = "null";
    /// <summary>What a vehicle's or a 'Mech's file name starts with in the match shops' lists, which leave it out.</summary>
    constexpr std::string_view VehiclePrefix = "pv";

    /// <summary>The most of anything a shop or a new campaign has: more takes minutes to make.</summary>
    constexpr double MostSold = MCForceLimit::Copies;
    constexpr uint64_t MostStartBytes = 16ull << 20;
    /// <summary>The place of a part's form in its row.</summary>
    constexpr size_t FormField = 3;
    /// <summary>The longest line the game reads of the parts list (MCMasterComponent.cpp).</summary>
    constexpr size_t LongestRow = 0x1fe;

    std::string TextOf(std::span<const uint8_t> bytes)
    {
        return {bytes.begin(), bytes.end()};
    }

    std::vector<uint8_t> BytesOf(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    /// <summary>The lines of <paramref name="text"/> with their ends.</summary>
    std::vector<std::string> LinesOf(std::string_view text)
    {
        std::vector<std::string> lines;

        while (!text.empty())
        {
            const size_t end = (std::min)(text.find('\n'), text.size() - 1) + 1;
            lines.emplace_back(text.substr(0, end));
            text.remove_prefix(end);
        }

        return lines;
    }

    std::string_view WithoutEnd(std::string_view line)
    {
        while (line.ends_with('\n') || line.ends_with('\r'))
        {
            line.remove_suffix(1);
        }

        return line;
    }

    std::optional<double> NumberOf(std::string_view text)
    {
        // std::from_chars reads no double on the Macs the game runs on. Of what strtod takes, only plain numbers: no
        // blank or plus before one, no "inf" or "nan", nothing in base 16, and no power of ten, which atoi misreads.
        constexpr std::string_view Written = "0123456789.-";

        if (text.empty() || text.find_first_not_of(Written) != std::string_view::npos)
        {
            return std::nullopt;
        }

        const std::string whole(text);
        char* end = nullptr;
        const double number = std::strtod(whole.c_str(), &end);
        return end == whole.c_str() + whole.size() && std::isfinite(number) ? std::optional(number) : std::nullopt;
    }

    /// <summary>A value's words: what blanks and commas part, a text in quotes being one.</summary>
    std::vector<std::string_view> WordsOf(std::string_view text)
    {
        constexpr std::string_view Between = " \t\r\n,";

        if (text.starts_with('"'))
        {
            return {text};
        }

        std::vector<std::string_view> words;

        for (size_t at = text.find_first_not_of(Between); at != std::string_view::npos;
             at = text.find_first_not_of(Between, at))
        {
            const size_t end = (std::min)(text.find_first_of(Between, at), text.size());
            words.push_back(text.substr(at, end - at));
            at = end;
        }

        return words;
    }

    /// <summary>Yes or no, as a block file has them ("T", "FALSE").</summary>
    std::optional<bool> TruthOf(std::string_view text)
    {
        const std::string word = Lowered(text);
        return word == "t" || word == "true"    ? std::optional(true)
               : word == "f" || word == "false" ? std::optional(false)
                                                : std::nullopt;
    }

    std::string Unquoted(std::string_view value)
    {
        if (value.starts_with('"'))
        {
            value.remove_prefix(1);
            value.remove_suffix(value.ends_with('"') ? 1 : 0);
        }

        return std::string(value);
    }

    /// <summary>The numbers an entry of a type may have; none for a text or yes and no.</summary>
    std::optional<std::pair<double, double>> RangeOf(std::string_view type)
    {
        const std::string_view plain = type.substr(0, type.find('['));
        constexpr std::array<std::tuple<std::string_view, double, double>, 7> Ranges = {
            {{"uc", 0, UINT8_MAX},
             {"c", INT8_MIN, INT8_MAX},
             {"us", 0, UINT16_MAX},
             {"s", INT16_MIN, INT16_MAX},
             {"ul", 0, UINT32_MAX},
             {"l", INT32_MIN, INT32_MAX},
             {"f", std::numeric_limits<float>::lowest(), (std::numeric_limits<float>::max)()}}};
        const auto found = std::ranges::find(Ranges, plain, [](const auto& range) { return std::get<0>(range); });
        return found == Ranges.end() ? std::nullopt
                                     : std::optional(std::pair(std::get<1>(*found), std::get<2>(*found)));
    }

    /// <summary>The number a word of a block file is, in base 16 after 0x; none for one that isn't.</summary>
    std::optional<double> FitNumberOf(std::string_view word)
    {
        constexpr std::string_view Sixteen = "0x";
        constexpr int Base = 16;

        if (!word.starts_with(Sixteen))
        {
            return NumberOf(word);
        }

        word.remove_prefix(Sixteen.size());
        uint32_t number = 0;
        const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), number, Base);
        return error == std::errc() && end == word.data() + word.size() ? std::optional<double>(number) : std::nullopt;
    }

    /// <summary>What's wrong with an entry's value for its type, to follow it in a sentence; or nothing.</summary>
    std::optional<std::string> ValueMistake(const MCFitEntry& entry)
    {
        const std::optional<std::pair<double, double>> range = RangeOf(entry.Type);

        if (!range.has_value())
        {
            return std::nullopt;
        }

        for (const std::string_view word : WordsOf(entry.Value))
        {
            const std::optional<double> number = FitNumberOf(word);

            if (!number.has_value())
            {
                return std::format("is \"{}\", which isn't a number", MCPackedFiles::Shown(word));
            }

            if (*number < range->first || *number > range->second)
            {
                return std::format("is {}, and must be from {} to {}", word, range->first, range->second);
            }
        }

        return std::nullopt;
    }

    /// <summary>A numbered run of blocks that each list a thing: [Componant0], [Componant1].</summary>
    struct MCFamily
    {
        std::string_view Block;
        /// <summary>The entry that says how many there are, and its block.</summary>
        std::string_view CountBlock;
        std::string_view Count;
        std::string_view CountType;
        /// <summary>The entry that names the thing.</summary>
        std::string_view Key;
        std::string_view KeyType;
        /// <summary>Whether the game stops on a thing without its number of copies.</summary>
        bool NeedsCopies = false;
    };

    constexpr std::array<MCFamily, 5> ShopFamilies = {
        {{GiftBlock, "Header", "NumGifts", "l", "Filename", "st", true},
         {"Mech", "Header", "NumMechs", "l", "TypeAFile", "st"},
         {"Vehicle", "Header", "NumVehicles", "l", "Filename", "st", true},
         {StockBlock, "Header", "NumComponants", "l", PartId, "uc", true},
         {"Warrior", "Header", "NumWarriors", "l", "Profile", "st"}}};
    constexpr std::array<MCFamily, 1> StockFamilies = {
        {{StockBlock, "Components", "NumComponents", "ul", PartId, "uc", true}}};

    /// <summary>A thing a family lists: its lines, by what names it.</summary>
    using MCListed = std::vector<std::pair<std::string, std::vector<MCFitEntry>>>;

    std::string LineOf(const MCFitEntry& entry)
    {
        return std::format("{} {} = {}\n", entry.Type, entry.Name, entry.Value);
    }

    std::string LinesOf(std::span<const MCFitEntry> entries)
    {
        std::string lines;
        std::ranges::for_each(entries, [&lines](const MCFitEntry& entry) { lines += LineOf(entry); });
        return lines;
    }

    /// <summary>The entries <see cref="LinesOf"/> wrote.</summary>
    std::vector<MCFitEntry> EntriesOf(std::string_view lines)
    {
        return MCFitText(std::format("[{}]\n{}", General, lines)).Entries();
    }

    /// <summary>Whether the game reads the same from both: it looks for an entry by its type too.</summary>
    bool SameEntries(std::span<const MCFitEntry> a, std::span<const MCFitEntry> b)
    {
        std::map<std::pair<std::string_view, std::string>, std::reference_wrapper<const MCFitEntry>> values;
        std::ranges::for_each(
            b, [&values](const MCFitEntry& entry)
            { values.emplace(std::pair(std::string_view(entry.Block), Lowered(entry.Name)), entry); });
        return a.size() == b.size() &&
               std::ranges::all_of(a,
                                   [&values](const MCFitEntry& entry)
                                   {
                                       const auto other = values.find({entry.Block, Lowered(entry.Name)});
                                       return other != values.end() &&
                                              Lowered(other->second.get().Type) == Lowered(entry.Type) &&
                                              MCModChanges::SaysSame(other->second.get().Value, entry.Value);
                                   });
    }

    size_t CountedIn(const MCFitText& fit, const MCFamily& family)
    {
        constexpr double Most = 1000;
        return static_cast<size_t>(std::clamp(fit.Number(family.CountBlock, family.Count).value_or(0), 0.0, Most));
    }

    std::string BlockAt(const MCFamily& family, size_t place)
    {
        return std::format("{}{}", family.Block, place);
    }

    /// <summary>Whether <paramref name="block"/> is one of the family's.</summary>
    bool IsOf(const MCFamily& family, std::string_view block)
    {
        const std::string_view number = block.substr((std::min)(family.Block.size(), block.size()));
        return block.starts_with(family.Block) && !number.empty() &&
               std::ranges::all_of(number, [](char c) { return c >= '0' && c <= '9'; });
    }

    /// <summary>What a family lists; or why the game would stop on it, a sentence.</summary>
    std::expected<MCListed, std::string> ListedIn(const MCFitText& fit, const MCFamily& family)
    {
        const std::vector<MCFitEntry> entries = fit.Entries();
        std::map<std::string, std::vector<MCFitEntry>, std::less<>> blocks;
        std::ranges::for_each(entries, [&blocks](const MCFitEntry& entry) { blocks[entry.Block].push_back(entry); });
        MCListed listed;
        std::map<std::string, size_t> times;

        for (size_t i = 0; i < CountedIn(fit, family); i++)
        {
            const auto block = blocks.find(BlockAt(family, i));
            const auto key = block == blocks.end() ? std::optional<std::string>() : fit.Value(block->first, family.Key);

            if (!key.has_value())
            {
                return std::unexpected(std::format("It says {} is {}, but {} isn't there.", family.Count,
                                                   CountedIn(fit, family), BlockAt(family, i)));
            }

            // The game reads a part's "03" as 3.
            const std::optional<double> part = family.Block == StockBlock ? NumberOf(*key) : std::nullopt;
            const std::string name = part.has_value() ? std::format("{}", *part) : Lowered(*key);
            const size_t time = ++times[name];
            listed.emplace_back(time == 1 ? name : std::format("{}#{}", name, time), block->second);
            std::ranges::for_each(listed.back().second, [](MCFitEntry& entry) { entry.Block = General; });
        }

        return listed;
    }

    /// <summary>What a thing listed is called to a mod's author: "part 105", "'Mech pm10101".</summary>
    std::string ShownItem(const MCFamily& family, std::string_view key)
    {
        constexpr std::array<std::pair<std::string_view, std::string_view>, 5> Words = {{{GiftBlock, "gift"},
                                                                                         {"Mech", "'Mech"},
                                                                                         {"Vehicle", "vehicle"},
                                                                                         {StockBlock, "part"},
                                                                                         {"Warrior", "pilot"}}};
        const auto word = std::ranges::find(Words, family.Block, &std::pair<std::string_view, std::string_view>::first);
        return std::format("{} {}", word == Words.end() ? family.Block : word->second, MCPackedFiles::Shown(key));
    }

    /// <summary>What names a thing listed in its <see cref="MCModChange::Item"/>: "Componant:105".</summary>
    std::string ItemOf(const MCFamily& family, std::string_view key)
    {
        return std::format("{}:{}", family.Block, key);
    }

    bool IsCarried(std::string_view block)
    {
        return block == EquipmentHeader || block.starts_with(EquipmentItem);
    }

    bool IsSlot(const MCFitEntry& entry)
    {
        return Lowered(entry.Name).starts_with(SlotEntry);
    }

    /// <summary>Whether <paramref name="entry"/> is of what a unit carries, or of where it is, which goes by its number.</summary>
    bool IsEquipment(const MCFitEntry& entry)
    {
        return IsCarried(entry.Block) || IsSlot(entry);
    }

    /// <summary>Whether a start file's <paramref name="block"/> is of the units and pilots the company has.</summary>
    bool IsRoster(std::string_view block)
    {
        const MCFamily& stock = StockFamilies.front();
        return block != General && block != PointsBlock && block != stock.CountBlock && !IsOf(stock, block);
    }

    std::vector<MCFitEntry> RosterIn(const MCFitText& state)
    {
        const std::vector<MCFitEntry> entries = state.Entries();
        std::vector<MCFitEntry> roster;
        std::ranges::copy_if(entries, std::back_inserter(roster),
                             [](const MCFitEntry& entry) { return IsRoster(entry.Block); });
        return roster;
    }

    /// <summary>Why the game wouldn't read a block file; or nothing.</summary>
    std::optional<std::string> FitMistake(std::string_view text)
    {
        constexpr std::string_view FitStart = "fitini";
        constexpr size_t MostBefore = 11;

        if (!Lowered(text.substr(0, MostBefore)).contains(FitStart))
        {
            return "It doesn't start with FITini, and the game doesn't read it.";
        }

        if (text.size() > MostFitBytes ||
            std::ranges::any_of(
                LinesOf(text), [](std::string_view line)
                { return line.starts_with('[') && line.find(']') > LongestBlock && line.contains(']'); }))
        {
            return "It's too large, or a block's name is too long.";
        }

        return std::nullopt;
    }

    std::vector<MCFitEntry> EquipmentIn(std::span<const MCFitEntry> entries)
    {
        std::vector<MCFitEntry> equipment;
        std::ranges::copy_if(entries, std::back_inserter(equipment), IsEquipment);
        return equipment;
    }

    /// <summary>Entries as blocks of a file, each ending in a blank line (OB-136: the game misses an entry on a block's last).</summary>
    std::string BlocksOf(std::span<const MCFitEntry> entries)
    {
        std::string text;
        std::string_view block;

        for (const MCFitEntry& entry : entries)
        {
            if (entry.Block != block)
            {
                text += std::format("{}[{}]\n", text.empty() ? "" : "\n", entry.Block);
                block = entry.Block;
            }

            text += LineOf(entry);
        }

        return text + "\n";
    }

    /// <summary>How a file's changes are told apart.</summary>
    enum class MCForm : uint8_t
    {
        Whole,
        Parts,
        Order,
        Pictures,
        /// <summary>A block file: its values alone, or with a shop's or a stock's lists.</summary>
        Entries,
        Shop,
        Stock,
        Start
    };

    MCForm FormOf(std::string_view path)
    {
        const std::string_view folder = path.substr(0, path.rfind('/') + 1);
        const std::string_view name = path.substr(folder.size());

        if (path == MCModParts::Path || path == OrderPath || path == PicturesPath)
        {
            return path == OrderPath ? MCForm::Order : path == PicturesPath ? MCForm::Pictures : MCForm::Parts;
        }

        if (folder == SaveFolder)
        {
            return MCForm::Start;
        }

        if (!name.ends_with(FitType))
        {
            return MCForm::Whole;
        }

        if (path == AllPartsPath)
        {
            return MCForm::Stock;
        }

        if (folder == MissionFolder && name.contains(ShopWord))
        {
            return MCForm::Shop;
        }

        return folder == WarriorFolder || folder == ProfileFolder || path == DescriptionsPath || path == SystemPath
                   ? MCForm::Entries
                   : MCForm::Whole;
    }

    std::span<const MCFamily> FamiliesOf(MCForm form)
    {
        return form == MCForm::Shop    ? std::span<const MCFamily>(ShopFamilies)
               : form == MCForm::Stock ? std::span<const MCFamily>(StockFamilies)
                                       : std::span<const MCFamily>();
    }

    /// <summary>The number a line of a sort list starts with, as the game's atoi reads it.</summary>
    int32_t LineNumber(std::string_view line)
    {
        return std::atoi(std::string(line).c_str());
    }

    /// <summary>Whether the game reads two values of a part's column as one: a text's "1" and "1.0" are two.</summary>
    bool SameField(const MCModParts::MCColumn& column, std::string_view a, std::string_view b)
    {
        return column.IsText ? a == b : MCModChanges::SaysSame(a, b);
    }

    /// <summary>A mod being compared with the game.</summary>
    class MCComparing
    {
    public:
        MCComparing(MCMod mod, const MCModBase& base) : _Mod(std::move(mod)), _Base(base)
        {
            _Read.Facts = _Mod.Facts;
            _Read.LeftOut = std::move(_Mod.LeftOut);
        }

        MCModRead Done()
        {
            // The parts first, and then the pilots and units, as what comes after names them.
            CompareParts();
            AddScripts();
            AddNew(WarriorFolder);
            AddNew(ProfileFolder);

            for (const auto& [path, bytes] : _Mod.Files)
            {
                const std::optional<std::vector<uint8_t>> own = _Base.Read(path);

                if (_Done.contains(path))
                {
                    continue;
                }

                switch (own.has_value() ? FormOf(path) : MCForm::Whole)
                {
                    case MCForm::Whole:
                        AddWhole(path);
                        break;
                    case MCForm::Parts:
                        break;
                    case MCForm::Order:
                    case MCForm::Pictures:
                        CompareLines(path, TextOf(*own), TextOf(bytes));
                        break;
                    case MCForm::Entries:
                    case MCForm::Shop:
                    case MCForm::Stock:
                        CompareFit(path, TextOf(*own), TextOf(bytes));
                        break;
                    case MCForm::Start:
                        CompareStart(path, *own, bytes);
                        break;
                }
            }

            return std::move(_Read);
        }

    private:
        void Leave(std::string_view what, std::string_view why)
        {
            _Read.LeftOut.push_back({.File = std::string(what), .Why = std::string(why)});
        }

        bool Has(const std::string& path) const { return _Base.Has(path) || _Read.Files.contains(path); }

        /// <summary>Whether the pilot <paramref name="crew"/> of a unit, in small letters, is there, or is nobody.</summary>
        bool HasCrew(std::string_view crew) const
        {
            return crew == NoCrew || Has(std::format("{}{}{}", WarriorFolder, crew, FitType));
        }

        /// <summary>Whether the script <paramref name="brain"/> of a pilot, in small letters, is there.</summary>
        bool HasBrain(std::string_view brain) const
        {
            return Has(std::format("{}{}{}", WarriorFolder, brain, ScriptType));
        }

        void AddWhole(const std::string& path)
        {
            const std::vector<uint8_t>& bytes = _Mod.Files.at(path);
            const std::optional<std::vector<uint8_t>> own = _Base.Read(path);
            _Done.insert(path);

            if (own == bytes)
            {
                return;
            }

            const auto hashOf = [](std::span<const uint8_t> of) { return MCSha256::Hex(MCSha256::Of(of)); };
            _Read.Changes.push_back({.Kind = MCModKind::File,
                                     .Path = path,
                                     .Was = own.has_value() ? std::optional(hashOf(*own)) : std::nullopt,
                                     .Now = hashOf(bytes)});
            _Read.Files.emplace(path, bytes);
        }

        void CompareParts()
        {
            const std::optional<std::vector<uint8_t>> own = _Base.Read(MCModParts::Path);
            _Parts.emplace(own.has_value() ? TextOf(*own) : std::string());
            const auto brought = _Mod.Files.find(MCModParts::Path);

            if (brought == _Mod.Files.end())
            {
                return;
            }

            const MCModParts theirs(TextOf(brought->second));

            if (theirs.Count() < _Parts->Count())
            {
                Leave(MCModParts::Path,
                      std::format("It has {} parts, and the game's has {}.", theirs.Count(), _Parts->Count()));
                return;
            }

            // The special parts' numbers, above the rows: a mod changes the parts themselves.
            if (theirs.SpecialParts() != _Parts->SpecialParts())
            {
                Leave(std::format("{}, its first lines", MCModParts::Path), "The game's own are used.");
            }

            for (size_t part = 0; part < _Parts->Count(); part++)
            {
                ComparePart(theirs, part);
            }
        }

        void ComparePart(const MCModParts& theirs, size_t part)
        {
            const std::vector<std::string> was = _Parts->Fields(part);
            const std::vector<std::string> now = theirs.Fields(part);
            const std::string item = std::to_string(part);
            const std::string named =
                std::format("Part {}{}{}", part, theirs.IsUsed(part) ? ", " : "", theirs.NameOf(part));

            if (now.empty() || NumberOf(now[0]) != static_cast<double>(part))
            {
                Leave(named, std::format("Its line is numbered \"{}\".",
                                         MCPackedFiles::Shown(now.empty() ? std::string() : now[0])));
                return;
            }

            if (!theirs.IsUsed(part))
            {
                if (_Parts->IsUsed(part))
                {
                    Leave(std::format("Part {}, {}", part, _Parts->NameOf(part)),
                          "The mod takes it out of the game, and units have it.");
                }

                return;
            }

            const std::vector<MCModParts::MCColumn> columns =
                MCModParts::ColumnsOf(now.size() > FormField ? now[FormField] : std::string());

            // A part 1998 took out ("removed") is read no further than its name, and nothing has it.
            if (columns.empty() && was.size() > FormField && now.size() > FormField && was[FormField] == now[FormField])
            {
                return;
            }

            // The game skips an empty cell, and reads each after it as the one before.
            if (columns.empty() || now.size() < columns.size() || theirs.Row(part).size() > LongestRow)
            {
                Leave(named, columns.empty()               ? "The game has no such form of part."
                             : now.size() < columns.size() ? "Its line has too few values: one may be empty."
                                                           : "Its line is too long.");
                return;
            }

            const bool isNew = !_Parts->IsUsed(part) || was.size() < columns.size() || was[FormField] != now[FormField];
            bool isRight = true;

            for (size_t field = 0; field < columns.size(); field++)
            {
                if (!isNew && SameField(columns[field], was[field], now[field]))
                {
                    continue;
                }

                if (const std::optional<std::string> mistake = FieldMistake(columns[field], now[field]);
                    mistake.has_value())
                {
                    Leave(named, *mistake);
                    isRight = false;
                }
                else if (!isNew)
                {
                    _Read.Changes.push_back({.Kind = MCModKind::PartValue,
                                             .Path = std::string(MCModParts::Path),
                                             .Item = item,
                                             .Name = std::string(columns[field].Name),
                                             .Was = was[field],
                                             .Now = now[field]});
                }
            }

            if (isNew && isRight)
            {
                _Read.Changes.push_back({.Kind = MCModKind::Part,
                                         .Path = std::string(MCModParts::Path),
                                         .Item = item,
                                         .Was = _Parts->IsUsed(part) ? std::optional(_Parts->Row(part)) : std::nullopt,
                                         .Now = theirs.Row(part)});
                _Parts->SetRow(part, theirs.Row(part));
            }
        }

        static std::optional<std::string> FieldMistake(const MCModParts::MCColumn& column, std::string_view value)
        {
            if (column.IsText)
            {
                return std::nullopt;
            }

            // Words where a number goes ("na", in 1998's own rows) are read as 0, by the game's atof. Of "9x" it reads the 9.
            constexpr std::string_view Digits = "0123456789";
            const std::optional<double> read = NumberOf(value);

            if (!read.has_value() && (value.find_first_of(Digits) != std::string_view::npos ||
                                      !std::isfinite(std::strtod(std::string(value).c_str(), nullptr))))
            {
                return std::format("Its {} is \"{}\", which isn't a number.", column.Name, MCPackedFiles::Shown(value));
            }

            const double number = read.value_or(0);
            return number >= column.Least && number <= column.Most
                       ? std::nullopt
                       : std::optional(std::format("Its {} is {}, and must be from {} to {}.", column.Name, value,
                                                   column.Least, column.Most));
        }

        /// <summary>
        /// A file that <paramref name="script"/> includes, itself or by another of the mod's, that's nowhere; or nothing.
        /// A module's folder is where its includes' own includes are looked for too.
        /// </summary>
        std::optional<std::string> LackingIn(const std::string& script, std::string_view folder,
                                             const std::set<std::string>& scripts) const
        {
            std::vector<std::string> reached = {script};

            for (size_t i = 0; i < reached.size(); i++)
            {
                for (const std::string& included : MCAblIncludes(TextOf(_Mod.Files.at(reached[i])), folder))
                {
                    std::string path = Lowered(included);
                    std::ranges::replace(path, '\\', '/');

                    if (!scripts.contains(path))
                    {
                        if (!_Base.Has(path))
                        {
                            return path;
                        }
                    }
                    else if (!std::ranges::contains(reached, path))
                    {
                        reached.push_back(std::move(path));
                    }
                }
            }

            return std::nullopt;
        }

        /// <summary>Takes the scripts, but one that includes a file that's nowhere: the game stops on it.</summary>
        void AddScripts()
        {
            std::set<std::string> scripts;
            std::set<std::string> folders;

            for (const std::string& path : std::views::keys(_Mod.Files))
            {
                if (path.ends_with(ScriptType) || path.ends_with(IncludeType))
                {
                    scripts.insert(path);
                    folders.insert(path.substr(0, path.rfind('/') + 1));
                }
            }

            // One left out may leave out those that include it: looked at until no more are.
            for (bool isChanged = true; isChanged;)
            {
                isChanged = false;

                for (auto script = scripts.begin(); script != scripts.end();)
                {
                    const std::string own = script->substr(0, script->rfind('/') + 1);
                    std::optional<std::string> lacking = LackingIn(*script, own, scripts);

                    // An include is read from its module's folder, which may be any of the mod's.
                    if (lacking.has_value() && script->ends_with(IncludeType) &&
                        std::ranges::any_of(folders, [&](const std::string& folder)
                                            { return !LackingIn(*script, folder, scripts).has_value(); }))
                    {
                        lacking.reset();
                    }

                    if (lacking.has_value())
                    {
                        Leave(*script,
                              std::format("It includes {}, which isn't there.", MCPackedFiles::Shown(*lacking)));
                        _Done.insert(*script);
                        isChanged = true;
                        script = scripts.erase(script);
                    }
                    else
                    {
                        ++script;
                    }
                }
            }

            std::ranges::for_each(scripts, [this](const std::string& path) { AddWhole(path); });
        }

        /// <summary>
        /// Takes the pilots, or the units, that the game hasn't, but one whose script or crew isn't there: the game stops
        /// on it.
        /// </summary>
        void AddNew(std::string_view folder)
        {
            const bool isUnits = folder == ProfileFolder;
            const std::string_view needed = isUnits ? CrewEntry : BrainEntry;

            for (const auto& [path, bytes] : _Mod.Files)
            {
                if (!path.starts_with(folder) || !path.ends_with(FitType) || _Base.Has(path))
                {
                    continue;
                }

                if (const std::optional<std::string> mistake = FitMistake(TextOf(bytes)); mistake.has_value())
                {
                    Leave(path, *mistake);
                    _Done.insert(path);
                    continue;
                }

                const MCFitText fit(TextOf(bytes));
                const std::optional<std::string> name = fit.Value(General, needed);
                const bool lacks = name.has_value() && !(isUnits ? HasCrew(Lowered(*name)) : HasBrain(Lowered(*name)));
                const std::optional<std::string> mistake =
                    lacks ? std::optional(
                                std::format("Its {} is {}, which isn't there.", needed, MCPackedFiles::Shown(*name)))
                          : EquipmentMistake(EquipmentIn(fit.Entries()));

                if (mistake.has_value())
                {
                    Leave(path, *mistake);
                    _Done.insert(path);
                }
                else
                {
                    AddWhole(path);
                }
            }
        }

        bool IsPart(std::string_view number) const
        {
            const std::optional<double> part = NumberOf(number);
            return part.has_value() && *part >= 0 && *part < static_cast<double>(_Parts->Count()) &&
                   _Parts->IsUsed(static_cast<size_t>(*part));
        }

        std::optional<std::string> EquipmentMistake(std::span<const MCFitEntry> equipment) const
        {
            std::map<std::string, std::map<std::string, std::string_view>, std::less<>> blocks;

            for (const MCFitEntry& entry : equipment)
            {
                blocks[entry.Block].emplace(Lowered(entry.Name), entry.Value);

                if (Lowered(entry.Name) == Lowered(PartEntry) && !IsPart(entry.Value))
                {
                    return std::format("It carries part {}, which the game hasn't.", MCPackedFiles::Shown(entry.Value));
                }
            }

            // What a unit carries is numbered through: its other things, its weapons, then its ammunition.
            const auto countOf = [&blocks](std::string_view name)
            {
                constexpr double Most = UINT8_MAX;
                const auto& counts = blocks[std::string(EquipmentHeader)];
                const auto count = counts.find(Lowered(name));
                return count == counts.end()
                           ? 0
                           : static_cast<size_t>(std::clamp(NumberOf(count->second).value_or(Most), 0.0, Most));
            };

            const size_t others = countOf("NumOther");
            const size_t weapons = countOf(WeaponCount);
            const size_t all = others + weapons + countOf("NumAmmo");

            if (weapons > static_cast<size_t>(MCForceLimit::Weapons))
            {
                return std::format("It has {} weapons, and a unit can have {}.", weapons, MCForceLimit::Weapons);
            }

            for (size_t i = 0; i < all; i++)
            {
                const auto item = blocks.find(std::format("{}{}", EquipmentItem, i));
                const std::string more = i < others             ? Lowered(PartEntry)
                                         : i < others + weapons ? "facesforward"
                                                                : "amount";

                if (item == blocks.end() || !item->second.contains(Lowered(PartEntry)) || !item->second.contains(more))
                {
                    return std::format("It says it carries {} things, but {}{} isn't there or lacks a value.", all,
                                       EquipmentItem, i);
                }
            }

            for (const MCFitEntry& entry : equipment)
            {
                const std::vector<std::string_view> words = WordsOf(entry.Value);
                const double held = words.empty() ? EmptySlot : NumberOf(words.front()).value_or(EmptySlot);

                if (IsSlot(entry) && held != EmptySlot && (held < 0 || held >= static_cast<double>(all)))
                {
                    return std::format("[{}] {} holds thing {}, and it carries {}.", entry.Block, entry.Name, held,
                                       all);
                }
            }

            return std::nullopt;
        }

        void CompareLines(const std::string& path, std::string_view own, std::string_view theirs)
        {
            const bool isOrder = path == OrderPath;
            const std::vector<std::string> was =
                LinesOf(own.substr((std::min)(own.find_first_not_of("\r\n"), own.size())));
            const std::vector<std::string> now =
                LinesOf(theirs.substr((std::min)(theirs.find_first_not_of("\r\n"), theirs.size())));

            for (size_t line = 0; line < now.size(); line++)
            {
                const int32_t number = LineNumber(now[line]);
                const bool isThere = line < was.size();

                if ((isThere && LineNumber(was[line]) == number) || WithoutEnd(now[line]).empty())
                {
                    continue;
                }

                // In the order list a line past the parts' is nobody's.
                if (isOrder ? line >= _Parts->Count() : !IsPart(std::to_string(number)))
                {
                    Leave(std::format("{}, line {}", path, line + 1), "It's of a part the game hasn't.");
                    continue;
                }

                _Read.Changes.push_back(
                    {.Kind = isOrder ? MCModKind::Order : MCModKind::Picture,
                     .Path = path,
                     .Item = std::to_string(line),
                     .Was = isThere ? std::optional(std::to_string(LineNumber(was[line]))) : std::nullopt,
                     .Now = std::to_string(number)});
            }
        }

        /// <summary>What's wrong with a thing a shop or a stock lists; or nothing.</summary>
        std::optional<std::string> ListedMistake(const MCFamily& family, std::span<const MCFitEntry> entries) const
        {
            const auto lacks = [entries](std::string_view type, std::string_view name)
            {
                return std::ranges::none_of(
                    entries, [&](const MCFitEntry& entry)
                    { return Lowered(entry.Name) == Lowered(name) && Lowered(entry.Type) == type; });
            };

            // The game looks for an entry by its type too.
            if (lacks(family.KeyType, family.Key) || (family.NeedsCopies && lacks(CopiesType, Copies)))
            {
                return std::format("The game reads \"{} {}\"{}, and it isn't there.", family.KeyType, family.Key,
                                   family.NeedsCopies ? std::format(" and \"{} {}\"", CopiesType, Copies) : "");
            }

            for (const MCFitEntry& entry : entries)
            {
                const std::string name = Lowered(entry.Name);
                const std::string value = Lowered(Unquoted(entry.Value));

                if (const std::optional<std::string> mistake = ValueMistake(entry); mistake.has_value())
                {
                    return std::format("Its {} {}.", entry.Name, *mistake);
                }

                if (name == Lowered(PartId) && !IsPart(entry.Value))
                {
                    return "The game has no such part.";
                }

                if (name.ends_with("available") && FitNumberOf(entry.Value).value_or(0) > MostSold)
                {
                    return std::format("It has {}, and the most is {}.", entry.Value, MostSold);
                }

                const std::string_view folder = family.Block == "Warrior" ? WarriorFolder : ProfileFolder;

                if ((name.ends_with("file") || name == "filename" || name == "profile") &&
                    !Has(std::format("{}{}{}", folder, value, FitType)) &&
                    !Has(std::format("{}{}{}{}", folder, VehiclePrefix, value, FitType)))
                {
                    return std::format("The game has no {}.", MCPackedFiles::Shown(value));
                }
            }

            return std::nullopt;
        }

        void CompareFamily(const std::string& path, const MCFitText& was, const MCFitText& now, const MCFamily& family,
                           MCModKind kind)
        {
            // A list with no count isn't an empty one.
            if (family.Block != GiftBlock && was.Value(family.CountBlock, family.Count).has_value() &&
                !now.Value(family.CountBlock, family.Count).has_value())
            {
                Leave(path, std::format("It hasn't {}.", family.Count));
                return;
            }

            const std::expected<MCListed, std::string> own = ListedIn(was, family);
            const std::expected<MCListed, std::string> theirs = ListedIn(now, family);

            if (!own.has_value() || !theirs.has_value())
            {
                Leave(path, own.has_value() ? theirs.error() : own.error());
                return;
            }

            const auto find = [](const MCListed& listed, const std::string& key)
            { return std::ranges::find(listed, key, &MCListed::value_type::first); };

            for (const auto& [key, entries] : *theirs)
            {
                const auto before = find(*own, key);

                if (before != own->end() && SameEntries(before->second, entries))
                {
                    continue;
                }

                if (const std::optional<std::string> mistake = ListedMistake(family, entries); mistake.has_value())
                {
                    Leave(std::format("{}, {}", path, ShownItem(family, key)), *mistake);
                    continue;
                }

                _Read.Changes.push_back(
                    {.Kind = kind,
                     .Path = path,
                     .Item = ItemOf(family, key),
                     .Was = before != own->end() ? std::optional(LinesOf(before->second)) : std::nullopt,
                     .Now = LinesOf(entries)});
            }

            for (const auto& [key, entries] : *own)
            {
                if (find(*theirs, key) == theirs->end())
                {
                    _Read.Changes.push_back(
                        {.Kind = kind, .Path = path, .Item = ItemOf(family, key), .Was = LinesOf(entries)});
                }
            }
        }

        void CompareFit(const std::string& path, const std::string& own, const std::string& theirs)
        {
            if (const std::optional<std::string> mistake = FitMistake(theirs); mistake.has_value())
            {
                Leave(path, *mistake);
                return;
            }

            const MCFitText was(own);
            const MCFitText now(theirs);
            const std::span<const MCFamily> families = FamiliesOf(FormOf(path));

            for (const MCFamily& family : families)
            {
                CompareFamily(path, was, now, family, families.size() > 1 ? MCModKind::Sold : MCModKind::Stock);
            }

            const std::vector<MCFitEntry> before = was.Entries();
            const std::vector<MCFitEntry> after = now.Entries();
            const std::vector<MCFitEntry> carried = EquipmentIn(before);
            const std::vector<MCFitEntry> carries = EquipmentIn(after);

            if (!carries.empty() && !SameEntries(carried, carries))
            {
                if (const std::optional<std::string> mistake = EquipmentMistake(carries); mistake.has_value())
                {
                    Leave(std::format("{}, its equipment", path), *mistake);
                }
                else
                {
                    _Read.Changes.push_back({.Kind = MCModKind::Equipment,
                                             .Path = path,
                                             .Was = BlocksOf(carried),
                                             .Now = BlocksOf(carries)});
                }
            }

            NoteLacking(path, before, after);

            for (const MCFitEntry& entry : after)
            {
                const auto isInList = [&entry](const MCFamily& family)
                {
                    return IsOf(family, entry.Block) ||
                           (family.CountBlock == entry.Block && Lowered(family.Count) == Lowered(entry.Name));
                };

                if (!IsEquipment(entry) && std::ranges::none_of(families, isInList))
                {
                    CompareEntry(path, before, entry);
                }
            }
        }

        /// <summary>Tells of the game's values a mod's file hasn't: they stay, as the game stops on many it misses.</summary>
        void NoteLacking(const std::string& path, std::span<const MCFitEntry> before, std::span<const MCFitEntry> after)
        {
            std::set<std::pair<std::string, std::string>> there;
            std::ranges::for_each(after, [&there](const MCFitEntry& entry)
                                  { there.emplace(entry.Block, Lowered(entry.Name)); });
            const bool hasEquipment = !EquipmentIn(after).empty();
            size_t count = 0;
            std::string first;

            for (const MCFitEntry& entry : before)
            {
                const std::span<const MCFamily> families = FamiliesOf(FormOf(path));
                const bool isListed =
                    std::ranges::any_of(families,
                                        [&entry](const MCFamily& family)
                                        {
                                            return IsOf(family, entry.Block) ||
                                                   (family.CountBlock == entry.Block && family.Count == entry.Name);
                                        });

                // A shorter list, or fewer things carried, is a change of its own.
                if (isListed || (hasEquipment && IsCarried(entry.Block)) ||
                    there.contains({entry.Block, Lowered(entry.Name)}))
                {
                    continue;
                }

                if (count++ == 0)
                {
                    first = std::format("[{}] {}", entry.Block, entry.Name);
                }
            }

            if (count > 0)
            {
                _Read.Lacking.push_back(
                    {.File = path,
                     .Why = std::format("{} {}, {} first.", count, count == 1 ? "value" : "values", first)});
            }
        }

        void CompareEntry(const std::string& path, std::span<const MCFitEntry> before, const MCFitEntry& entry)
        {
            const auto own = std::ranges::find_if(
                before, [&entry](const MCFitEntry& other)
                { return other.Block == entry.Block && Lowered(other.Name) == Lowered(entry.Name); });
            const std::string what = std::format("{}, [{}] {}", path, entry.Block, entry.Name);

            if (own != before.end() && MCModChanges::SaysSame(own->Value, entry.Value))
            {
                return;
            }

            if (own != before.end() && Lowered(own->Type) != Lowered(entry.Type))
            {
                Leave(what, std::format("Its type is {}, and the game reads {}.", MCPackedFiles::Shown(entry.Type),
                                        own->Type));
                return;
            }

            if (const std::optional<std::string> mistake = ValueMistake(entry); mistake.has_value())
            {
                Leave(what, std::format("It {}.", *mistake));
                return;
            }

            const std::string value = Lowered(Unquoted(entry.Value));
            const bool lacksFile =
                entry.Block == General &&
                ((path.starts_with(ProfileFolder) && Lowered(entry.Name) == Lowered(CrewEntry) && !HasCrew(value)) ||
                 (path.starts_with(WarriorFolder) && Lowered(entry.Name) == Lowered(BrainEntry) && !HasBrain(value)));

            if (lacksFile)
            {
                Leave(what, std::format("It is {}, which isn't there.", MCPackedFiles::Shown(value)));
                return;
            }

            _Read.Changes.push_back({.Kind = MCModKind::Entry,
                                     .Path = path,
                                     .Item = entry.Block,
                                     .Name = entry.Name,
                                     .Type = entry.Type,
                                     .Was = own != before.end() ? std::optional(own->Value) : std::nullopt,
                                     .Now = entry.Value});
        }

        void CompareStart(const std::string& path, std::span<const uint8_t> own, std::span<const uint8_t> theirs)
        {
            const auto was = MCPackedFiles::PacketsIn(own, MostStartBytes);
            const auto now = MCPackedFiles::PacketsIn(theirs, MostStartBytes);

            // What the company has comes first, and what the shop sells last.
            if (!was.has_value() || !now.has_value() || was->size() < 2 || now->size() < 2 ||
                FitMistake(TextOf(now->front())).has_value() || FitMistake(TextOf(now->back())).has_value())
            {
                Leave(path, "It isn't a file a campaign can start from.");
                return;
            }

            const MCFitText before(TextOf(was->front()));
            const MCFitText after(TextOf(now->front()));
            const MCFitText shopBefore(TextOf(was->back()));
            const MCFitText shopAfter(TextOf(now->back()));

            for (const MCFamily& family : ShopFamilies)
            {
                CompareFamily(path, shopBefore, shopAfter, family, MCModKind::Sold);
            }

            CompareFamily(path, before, after, StockFamilies.front(), MCModKind::Stock);
            const std::optional<std::string> pointsBefore = before.Value(PointsBlock, PointsEntry);
            const std::optional<std::string> pointsAfter = after.Value(PointsBlock, PointsEntry);

            if (pointsAfter.has_value() && !MCModChanges::SaysSame(pointsBefore.value_or(""), *pointsAfter))
            {
                if (const std::optional<std::string> mistake =
                        ValueMistake({.Type = "l", .Name = std::string(PointsEntry), .Value = *pointsAfter});
                    mistake.has_value())
                {
                    Leave(std::format("{}, its points", path), std::format("It {}.", *mistake));
                }
                else
                {
                    _Read.Changes.push_back(
                        {.Kind = MCModKind::Points, .Path = path, .Was = pointsBefore, .Now = pointsAfter});
                }
            }

            const std::vector<MCFitEntry> stateBefore = before.Entries();

            for (const MCFitEntry& entry : after.Entries())
            {
                if (entry.Block == General)
                {
                    CompareEntry(path, stateBefore, entry);
                }
            }

            const auto companyOf = [](const std::vector<std::vector<uint8_t>>& packets)
            {
                // The lists of what it has, then each unit's and pilot's packet, by their values alone.
                std::string company = BlocksOf(RosterIn(MCFitText(TextOf(packets.front()))));

                for (const std::vector<uint8_t>& packet : CompanyIn(packets))
                {
                    company += BlocksOf(MCFitText(TextOf(packet)).Entries());
                }

                return company;
            };

            const std::string companyBefore = companyOf(*was);
            const std::string companyAfter = companyOf(*now);

            if (MCModChanges::SaysSame(companyBefore, companyAfter))
            {
                return;
            }

            if (const std::optional<std::string> mistake = CompanyMistake(RosterIn(after), CompanyIn(*now));
                mistake.has_value())
            {
                Leave(std::format("{}, its 'Mechs, vehicles and pilots", path), *mistake);
                return;
            }

            _Read.Changes.push_back(
                {.Kind = MCModKind::Company, .Path = path, .Was = companyBefore, .Now = companyAfter});
            _Read.Files.emplace(path, std::vector<uint8_t>(theirs.begin(), theirs.end()));
        }

        /// <summary>What's wrong with the units and pilots a campaign starts with; or nothing.</summary>
        std::optional<std::string> CompanyMistake(std::span<const MCFitEntry> roster,
                                                  std::span<const std::vector<uint8_t>> packets) const
        {
            for (const MCFitEntry& entry : roster)
            {
                const std::string name = Lowered(entry.Name);
                const std::string value = Lowered(Unquoted(entry.Value));
                const double number = FitNumberOf(entry.Value).value_or(-1);

                if (name == Lowered(PacketEntry) && (number < 0 || number >= static_cast<double>(packets.size())))
                {
                    return std::format("[{}] is packet {}, and it has {}.", entry.Block, MCPackedFiles::Shown(value),
                                       packets.size());
                }

                if (name == Lowered(ProfileEntry) && !Has(std::format("{}{}{}", ProfileFolder, value, FitType)) &&
                    !Has(std::format("{}{}{}", WarriorFolder, value, FitType)))
                {
                    return std::format("The game has no {}.", MCPackedFiles::Shown(value));
                }

                if (name == Lowered(Copies) && number > MostSold)
                {
                    return std::format("[{}] has {}, and the most is {}.", entry.Block, value, MostSold);
                }
            }

            for (const std::vector<uint8_t>& packet : packets)
            {
                const std::string text = TextOf(packet);
                std::optional<std::string> mistake = FitMistake(text);
                mistake = mistake.has_value() ? mistake : EquipmentMistake(EquipmentIn(MCFitText(text).Entries()));

                if (mistake.has_value())
                {
                    return mistake;
                }
            }

            return std::nullopt;
        }

        /// <summary>The packets of a start file's units and pilots: all but its first and its last.</summary>
        static std::span<const std::vector<uint8_t>> CompanyIn(const std::vector<std::vector<uint8_t>>& packets)
        {
            return std::span(packets).subspan(1, packets.size() - 2);
        }

        MCMod _Mod;
        const MCModBase& _Base;
        MCModRead _Read;
        /// <summary>The game's parts with those the mod adds.</summary>
        std::optional<MCModParts> _Parts;
        /// <summary>The files looked at before the others.</summary>
        std::set<std::string, std::less<>> _Done;
    };

    /// <summary>The changes to one file, made to it.</summary>
    class MCMaking
    {
    public:
        MCMaking(std::string path, const MCModBase& base) : _Path(std::move(path)), _Base(base) {}

        void Add(const MCModChange& change) { _Changes.emplace_back(change); }

        std::vector<uint8_t> Made(std::span<const uint8_t> company) const
        {
            const std::vector<uint8_t> own = _Base.Read(_Path).value_or(std::vector<uint8_t>());

            switch (FormOf(_Path))
            {
                case MCForm::Parts:
                    return BytesOf(MadeParts(TextOf(own)));
                case MCForm::Order:
                case MCForm::Pictures:
                    return BytesOf(MadeLines(TextOf(own)));
                case MCForm::Start:
                    return MadeStart(own, company);
                default:
                    return BytesOf(MadeFit(TextOf(own), FamiliesOf(FormOf(_Path))));
            }
        }

    private:
        std::string MadeParts(std::string_view own) const
        {
            MCModParts parts(own);
            std::vector<std::reference_wrapper<const MCModChange>> late;

            for (const MCModChange& change : _Changes)
            {
                const size_t part = static_cast<size_t>(LineNumber(change.Item));

                if (change.Kind == MCModKind::Part)
                {
                    parts.SetRow(part, *change.Now);
                    continue;
                }

                const std::vector<std::string> fields = parts.Fields(part);

                // A save's change may be to a part that this release's list no longer has.
                if (fields.size() <= FormField)
                {
                    continue;
                }

                const std::vector<MCModParts::MCColumn> columns = MCModParts::ColumnsOf(fields[FormField]);
                const auto column = std::ranges::find(columns, change.Name, &MCModParts::MCColumn::Name);

                if (column != columns.end() &&
                    !SetWithin(parts, part, static_cast<size_t>(column - columns.begin()), *change.Now))
                {
                    late.emplace_back(change);
                }
            }

            // What a row had no room for, another of its changes may have made room for since.
            for (const MCModChange& change : late)
            {
                const size_t part = static_cast<size_t>(LineNumber(change.Item));
                const std::vector<MCModParts::MCColumn> columns = MCModParts::ColumnsOf(parts.Fields(part)[FormField]);
                const auto column = std::ranges::find(columns, change.Name, &MCModParts::MCColumn::Name);

                if (column != columns.end())
                {
                    SetWithin(parts, part, static_cast<size_t>(column - columns.begin()), *change.Now);
                }
            }

            return parts.Text();
        }

        /// <summary>
        /// Sets a value of a part, unless its row would be too long, as two mods' long names together are: the game would
        /// read the rest of the line as the next part.
        /// </summary>
        static bool SetWithin(MCModParts& parts, size_t part, size_t field, std::string_view value)
        {
            const std::string before = parts.Row(part);
            parts.SetField(part, field, value);

            if (parts.Row(part).size() <= LongestRow)
            {
                return true;
            }

            parts.SetRow(part, before);
            return false;
        }

        std::string MadeLines(std::string_view own) const
        {
            const size_t start = (std::min)(own.find_first_not_of("\r\n"), own.size());
            std::vector<std::string> lines = LinesOf(own.substr(start));
            constexpr std::string_view LineEnd = "\r\n";

            for (const MCModChange& change : _Changes)
            {
                const size_t line = static_cast<size_t>(LineNumber(change.Item));

                while (lines.size() <= line)
                {
                    if (!lines.empty() && !lines.back().ends_with('\n'))
                    {
                        lines.back() += LineEnd;
                    }

                    lines.emplace_back(LineEnd);
                }

                std::string& text = lines[line];
                const size_t from = (std::min)(text.find_first_not_of(" \t"), text.size());
                const size_t to = (std::min)(text.find_first_not_of("-0123456789", from), text.size());
                text.replace(from, to - from, *change.Now);
            }

            std::string made(own.substr(0, start));
            std::ranges::for_each(lines, [&made](const std::string& line) { made += line; });
            return made;
        }

        /// <summary>The file's lists of <paramref name="family"/> with the changes of <paramref name="kind"/> made.</summary>
        void MakeFamily(MCFitText& fit, const MCFamily& family, MCModKind kind) const
        {
            std::expected<MCListed, std::string> listed = ListedIn(fit, family);
            const std::string before = ItemOf(family, "");
            bool isChanged = false;

            for (const MCModChange& change : _Changes)
            {
                if (change.Kind != kind || !change.Item.starts_with(before) || !listed.has_value())
                {
                    continue;
                }

                const std::string key = change.Item.substr(before.size());
                const auto found = std::ranges::find(*listed, key, &MCListed::value_type::first);
                isChanged = true;

                if (found == listed->end())
                {
                    if (change.Now.has_value())
                    {
                        listed->emplace_back(key, EntriesOf(*change.Now));
                    }
                }
                else if (change.Now.has_value())
                {
                    found->second = EntriesOf(*change.Now);
                }
                else
                {
                    listed->erase(found);
                }
            }

            if (!isChanged)
            {
                return;
            }

            fit.RemoveBlocks([&family](std::string_view block) { return IsOf(family, block); });
            fit.Set(family.CountBlock, family.CountType, family.Count, std::to_string(listed->size()));
            std::string blocks;

            for (size_t i = 0; i < listed->size(); i++)
            {
                blocks += std::format("[{}]\n{}\n", BlockAt(family, i), LinesOf((*listed)[i].second));
            }

            fit.Add(blocks);
        }

        std::string MadeFit(std::string_view own, std::span<const MCFamily> families) const
        {
            MCFitText fit(own);
            std::ranges::for_each(
                families, [&](const MCFamily& family)
                { MakeFamily(fit, family, families.size() > 1 ? MCModKind::Sold : MCModKind::Stock); });

            for (const MCModChange& change : _Changes)
            {
                if (change.Kind == MCModKind::Equipment)
                {
                    std::vector<MCFitEntry> carried = MCFitText(*change.Now).Entries();
                    const auto slots = std::ranges::stable_partition(carried, std::not_fn(IsSlot));
                    std::ranges::for_each(slots, [&fit](const MCFitEntry& slot)
                                          { fit.Set(slot.Block, slot.Type, slot.Name, slot.Value); });
                    carried.erase(slots.begin(), slots.end());
                    fit.RemoveBlocks(IsCarried);
                    fit.Add(BlocksOf(carried));
                }
            }

            SetEntries(fit);
            return fit.Text();
        }

        /// <summary>
        /// Sets the values changed. A new one goes to the head of its block, so each block's last is set first: they stand
        /// in the mod's order, which some of the game's reading goes by, and stay in it when what's made is read again.
        /// </summary>
        void SetEntries(MCFitText& fit) const
        {
            std::vector<std::string_view> blocks;
            std::map<std::string_view, std::vector<std::reference_wrapper<const MCModChange>>> entries;

            for (const MCModChange& change : _Changes)
            {
                if (change.Kind == MCModKind::Entry)
                {
                    std::vector<std::reference_wrapper<const MCModChange>>& block = entries[change.Item];

                    if (block.empty())
                    {
                        blocks.push_back(change.Item);
                    }

                    block.emplace_back(change);
                }
            }

            for (const std::string_view block : blocks)
            {
                for (const MCModChange& change : entries[block] | std::views::reverse)
                {
                    fit.Set(block, change.Type, change.Name, *change.Now);
                }
            }
        }

        std::vector<uint8_t> MadeStart(std::span<const uint8_t> own, std::span<const uint8_t> company) const
        {
            const std::optional<std::vector<std::vector<uint8_t>>> ours = MCPackedFiles::PacketsIn(own, MostStartBytes);
            std::optional<std::vector<std::vector<uint8_t>>> packets =
                company.empty() ? ours : MCPackedFiles::PacketsIn(company, MostStartBytes);

            if (!ours.has_value() || !packets.has_value())
            {
                return {own.begin(), own.end()};
            }

            MCFitText state(TextOf(ours->front()));
            MCFitText shop(TextOf(ours->back()));

            // Of another's company only its units and pilots: its points and parts are changes of their own.
            if (!company.empty())
            {
                state.RemoveBlocks(IsRoster);
                state.Add(BlocksOf(RosterIn(MCFitText(TextOf(packets->front())))));
            }

            MakeFamily(state, StockFamilies.front(), MCModKind::Stock);
            std::ranges::for_each(ShopFamilies,
                                  [&](const MCFamily& family) { MakeFamily(shop, family, MCModKind::Sold); });

            for (const MCModChange& change : _Changes)
            {
                if (change.Kind == MCModKind::Points)
                {
                    state.Set(PointsBlock, "ul", PointsEntry, *change.Now);
                }
            }

            SetEntries(state);

            packets->front() = BytesOf(state.Text());
            packets->back() = BytesOf(shop.Text());
            return MCPackedFiles::PacketFileOf(*packets);
        }

        std::string _Path;
        const MCModBase& _Base;
        std::vector<std::reference_wrapper<const MCModChange>> _Changes;
    };

    /// <summary>What one change is of: its file, thing and value.</summary>
    using MCKey = std::tuple<std::string_view, std::string_view, std::string>;

    /// <summary>Changes of several mods, the first to come for each thing being the one used.</summary>
    class MCJoining
    {
    public:
        /// <summary>Takes <paramref name="change"/> of mod <paramref name="mod"/>, unless a mod before it changes the same.</summary>
        /// <returns>Whether it's used.</returns>
        bool Take(const MCModChange& change, size_t mod)
        {
            const MCKey key = {change.Path, ThingOf(change), Lowered(change.Name)};

            if (const auto same = _Taken.find(key); same != _Taken.end())
            {
                if (!SameNow(same->second.Change, change))
                {
                    Clash(change, NamesOf(same->second.Change, change), same->second.Mod, mod);
                }

                return false;
            }

            // A part's whole line and values of it are the same thing told in two ways.
            if (change.Kind == MCModKind::Part || change.Kind == MCModKind::PartValue)
            {
                std::set<size_t> others;

                for (auto other = _Taken.lower_bound({change.Path, change.Item, std::string()});
                     other != _Taken.end() && std::get<0>(other->first) == change.Path &&
                     std::get<1>(other->first) == change.Item;
                     ++other)
                {
                    if (other->second.Change.get().Kind != change.Kind)
                    {
                        others.insert(other->second.Mod);
                    }
                }

                std::ranges::for_each(others, [&](size_t other) { Clash(change, {}, other, mod); });

                if (!others.empty())
                {
                    return false;
                }
            }

            _Taken.emplace(key, MCTaken{.Change = change, .Mod = mod});
            return true;
        }

        std::vector<MCModClash> Clashes;

    private:
        struct MCTaken
        {
            std::reference_wrapper<const MCModChange> Change;
            size_t Mod = 0;
        };

        /// <summary>What a change's kind and item name: two kinds of change to one file have items alike.</summary>
        std::string_view ThingOf(const MCModChange& change)
        {
            if (change.Kind == MCModKind::Part || change.Kind == MCModKind::PartValue)
            {
                return change.Item;
            }

            return *_Things.insert(std::format("{}|{}", static_cast<int>(change.Kind), change.Item)).first;
        }

        static bool SameNow(const MCModChange& a, const MCModChange& b)
        {
            if (!a.Now.has_value() || !b.Now.has_value())
            {
                return a.Now.has_value() == b.Now.has_value();
            }

            const bool isList = a.Kind == MCModKind::Sold || a.Kind == MCModKind::Stock;
            return a.Kind == MCModKind::Part ? NamesOf(a, b).empty()
                   : isList                  ? SameEntries(EntriesOf(*a.Now), EntriesOf(*b.Now))
                   : a.Kind == MCModKind::Equipment
                       ? SameEntries(MCFitText(*a.Now).Entries(), MCFitText(*b.Now).Entries())
                       : MCModChanges::SaysSame(*a.Now, *b.Now);
        }

        /// <summary>The names of what differs between two changes of one thing.</summary>
        static std::vector<std::string> NamesOf(const MCModChange& a, const MCModChange& b)
        {
            if (a.Kind != MCModKind::Part || b.Kind != MCModKind::Part)
            {
                return a.Name.empty() ? std::vector<std::string>() : std::vector{a.Name};
            }

            const std::vector<std::string> one = MCModParts::FieldsOf(*a.Now);
            const std::vector<std::string> other = MCModParts::FieldsOf(*b.Now);
            std::vector<std::string> names;
            const std::vector<MCModParts::MCColumn> columns = MCModParts::ColumnsOf(one[FormField]);

            for (size_t field = 0; field < columns.size(); field++)
            {
                if (field >= other.size() || !SameField(columns[field], one[field], other[field]))
                {
                    names.emplace_back(columns[field].Name);
                }
            }

            return names;
        }

        void Clash(const MCModChange& change, std::vector<std::string> names, size_t used, size_t unused)
        {
            const auto same = std::ranges::find_if(Clashes,
                                                   [&](const MCModClash& clash)
                                                   {
                                                       return clash.Path == change.Path && clash.Item == change.Item &&
                                                              clash.Kind == change.Kind && clash.Used == used &&
                                                              clash.Unused == unused;
                                                   });

            if (same == Clashes.end())
            {
                Clashes.push_back({.Kind = change.Kind,
                                   .Path = change.Path,
                                   .Item = change.Item,
                                   .Names = std::move(names),
                                   .Used = used,
                                   .Unused = unused});
            }
            else
            {
                std::ranges::move(names, std::back_inserter(same->Names));
            }
        }

        std::map<MCKey, MCTaken> _Taken;
        std::set<std::string, std::less<>> _Things;
    };

    /// <summary>The columns every part has, by their places.</summary>
    constexpr std::array<MCModParts::MCColumn, 23> CommonColumns = {{{"number", false, 0, UINT8_MAX},
                                                                     {"name", true},
                                                                     {"short name", true},
                                                                     {"form", true},
                                                                     {"spaces", false, 0, UINT8_MAX},
                                                                     {"health", false, 0, UINT8_MAX},
                                                                     {"weight", false, -100, 1000},
                                                                     {"price", false, 0, 10'000'000},
                                                                     {"fits the head", true},
                                                                     {"fits the center torso", true},
                                                                     {"fits the left torso", true},
                                                                     {"fits the right torso", true},
                                                                     {"fits the left arm", true},
                                                                     {"fits the right arm", true},
                                                                     {"fits the left leg", true},
                                                                     {"fits the right leg", true},
                                                                     {"fits vehicles", true},
                                                                     {"fits both sides", true},
                                                                     {"side", true},
                                                                     {"fits the Inner Sphere", true},
                                                                     {"art", false, 0, INT16_MAX},
                                                                     {"disable level", false, 0, UINT8_MAX},
                                                                     {"battle rating", false, -1'000'000, 1'000'000}}};

    // The numbers a weapon's values may have: a recharge of 0 divides by zero, and an effect past the game's table
    // (WeaponFXTable) reads outside it.
    constexpr double LongestRange = 10'000;
    constexpr double MostDamage = 10'000;
    constexpr double LeastRecharge = 0.01;
    constexpr double MostEffect = 31;
    constexpr std::array<MCModParts::MCColumn, 13> WeaponColumns = {{{"damage", false, 0, MostDamage},
                                                                     {"recharge", false, LeastRecharge, 1000},
                                                                     {"heat", false, 0, 1000},
                                                                     {"missiles", false, 0, UINT8_MAX},
                                                                     {"missile kind", true},
                                                                     {"shortest range", false, 0, LongestRange},
                                                                     {"short range", false, 0, LongestRange},
                                                                     {"medium range", false, 0, LongestRange},
                                                                     {"long range", false, 0, LongestRange},
                                                                     {"shot", false, 0, INT16_MAX},
                                                                     {"effect", false, 0, MostEffect},
                                                                     {"ammunition", false, 0, UINT8_MAX},
                                                                     {"special", false, 0, UINT8_MAX}}};
    constexpr std::array<MCModParts::MCColumn, 2> AmmoColumns = {
        {{"shots a ton", false, 0, 1'000'000}, {"damage", false, 0, MostDamage}}};
    constexpr std::array<MCModParts::MCColumn, 1> RangeColumns = {{{"range", false, 0, LongestRange}}};
    constexpr std::array<MCModParts::MCColumn, 1> StrengthColumns = {{{"strength", false, 0, INT16_MAX}}};
    constexpr std::array<MCModParts::MCColumn, 2> EcmColumns = {
        {{"strength", false, 0, INT16_MAX}, {"range", false, 0, LongestRange}}};
}

std::string MCModChanges::Fingerprint(const MCModRead& mod)
{
    std::string all;

    // Each text after its length: no two lists of changes read as one.
    for (const MCModChange& change : mod.Changes)
    {
        all += std::format("{}\n", static_cast<uint32_t>(change.Kind));

        for (const std::string* const text : {&change.Path, &change.Item, &change.Name, &change.Type})
        {
            all += std::format("{}:{}", text->size(), *text);
        }

        for (const std::optional<std::string>& value : {change.Was, change.Now})
        {
            all += value.has_value() ? std::format("{}:{}", value->size(), *value) : "-";
        }
    }

    return MCSha256::Hex(MCSha256::Of(std::span(reinterpret_cast<const uint8_t*>(all.data()), all.size())))
        .substr(0, FingerprintDigits);
}

bool MCModChanges::SaysSame(std::string_view a, std::string_view b)
{
    const std::vector<std::string_view> one = WordsOf(a);
    const std::vector<std::string_view> other = WordsOf(b);
    return std::ranges::equal(one, other,
                              [](std::string_view x, std::string_view y)
                              {
                                  const std::optional<double> number = NumberOf(x);
                                  const std::optional<bool> truth = TruthOf(x);
                                  return x == y || (number.has_value() && number == NumberOf(y)) ||
                                         (truth.has_value() && truth == TruthOf(y));
                              });
}

MCModRead MCModChanges::Read(MCMod mod, const MCModBase& base)
{
    return MCComparing(std::move(mod), base).Done();
}

bool MCModChanges::IsWhole(const MCModChange& change)
{
    // Past any list of the game's: the parts are 255 at most.
    constexpr double MostLines = 4096;
    constexpr std::string_view LineEnds = "\r\n";
    const MCForm form = FormOf(change.Path);
    const bool isStart = form == MCForm::Start;
    const bool isFit = isStart || form == MCForm::Entries || form == MCForm::Shop || form == MCForm::Stock;
    const auto isLine = [LineEnds](std::string_view text)
    { return text.find_first_of(LineEnds) == std::string_view::npos && !text.contains('\0'); };
    const auto isPlace = [&isLine](const std::string& text)
    {
        const std::optional<double> number = isLine(text) ? NumberOf(text) : std::nullopt;
        return number.has_value() && *number >= 0 && *number < MostLines && *number == std::floor(*number);
    };

    // The order list's -1 is a part with no place in it.
    const auto isNumber = [&isLine](const std::string& text)
    {
        const std::optional<double> number = isLine(text) ? NumberOf(text) : std::nullopt;
        return number.has_value() && *number >= std::numeric_limits<int32_t>::min() &&
               *number <= std::numeric_limits<int32_t>::max() && *number == std::floor(*number);
    };

    // A list goes on over further lines: written into a file, it's still the one entry.
    const auto isList = [](const MCModChange& entry)
    {
        const MCFitEntry written{
            .Block = entry.Item, .Type = entry.Type, .Name = entry.Name, .Value = entry.Now.value_or("")};
        return MCFitText(BlocksOf(std::span(&written, 1))).Entries() == std::vector{written};
    };

    if (!isLine(change.Item) || !isLine(change.Name) || !isLine(change.Type))
    {
        return false;
    }

    // Something of a list may be taken out of it; nothing else has nothing for its new value.
    if (!change.Now.has_value())
    {
        return (change.Kind == MCModKind::Sold && (isStart || form == MCForm::Shop)) ||
               (change.Kind == MCModKind::Stock && (isStart || form == MCForm::Stock));
    }

    switch (change.Kind)
    {
        case MCModKind::PartValue:
            return form == MCForm::Parts && isPlace(change.Item) && isLine(*change.Now) && !change.Now->empty() &&
                   !change.Now->contains(',');
        case MCModKind::Part:
        {
            const std::vector<std::string> fields = MCModParts::FieldsOf(*change.Now);
            const size_t columns = fields.size() > FormField ? MCModParts::ColumnsOf(fields[FormField]).size() : 0;
            return form == MCForm::Parts && isPlace(change.Item) && isLine(*change.Now) && columns > 0 &&
                   fields.size() >= columns && change.Now->size() <= LongestRow;
        }
        case MCModKind::Order:
        case MCModKind::Picture:
            return form == (change.Kind == MCModKind::Order ? MCForm::Order : MCForm::Pictures) &&
                   isPlace(change.Item) && isNumber(*change.Now);
        case MCModKind::Entry:
            return isFit && !change.Item.contains(']') && (isLine(*change.Now) || isList(change));
        case MCModKind::Equipment:
            return isFit && !isStart;
        case MCModKind::Sold:
            return isStart || form == MCForm::Shop;
        case MCModKind::Stock:
            return isStart || form == MCForm::Stock;
        case MCModKind::Points:
            return isStart && isLine(*change.Now);
        case MCModKind::Company:
            return isStart;
        case MCModKind::File:
            return true;
    }

    return false;
}

MCModJoined MCModChanges::JoinChecked(std::span<const MCModRead> mods, const MCModBase& base)
{
    MCModJoined whole = Join(mods, base);
    const MCModRead made = Read({.Files = whole.Files}, base);

    MCModJoined joined = Join(std::span(&made, 1), base);
    joined.LeftOut = made.LeftOut;

    for (auto& [path, file] : whole.Files)
    {
        if (path.starts_with(SaveFolder))
        {
            joined.Starts.emplace(path, std::move(file));
        }
    }

    return joined;
}

MCModJoined MCModChanges::Join(std::span<const MCModRead> mods, const MCModBase& base)
{
    MCJoining joining;
    MCModJoined joined;
    std::map<std::string, MCMaking, std::less<>> made;
    std::map<std::string, std::span<const uint8_t>, std::less<>> companies;

    for (size_t mod = 0; mod < mods.size(); mod++)
    {
        for (const MCModChange& change : mods[mod].Changes)
        {
            if (!joining.Take(change, mod))
            {
                continue;
            }

            if (change.Kind == MCModKind::File)
            {
                joined.Files.emplace(change.Path, mods[mod].Files.at(change.Path));
                continue;
            }

            if (change.Kind == MCModKind::Company)
            {
                companies.emplace(change.Path, mods[mod].Files.at(change.Path));
            }

            made.try_emplace(change.Path, change.Path, base).first->second.Add(change);
        }
    }

    for (const auto& [path, file] : made)
    {
        const auto company = companies.find(path);
        joined.Files.emplace(path,
                             file.Made(company == companies.end() ? std::span<const uint8_t>() : company->second));
    }

    joined.Clashes = std::move(joining.Clashes);
    return joined;
}

MCModParts::MCModParts(std::string_view table)
{
    for (std::string& line : LinesOf(table))
    {
        std::vector<std::string>& to = _Header.size() < ComponentRowsStart                     ? _Header
                                       : _Rows.size() < static_cast<size_t>(GameComponentRows) ? _Rows
                                                                                               : _Rest;
        to.push_back(std::move(line));
    }
}

std::vector<std::string> MCModParts::FieldsOf(std::string_view row)
{
    std::vector<std::string> fields;

    for (const auto field : std::views::split(WithoutEnd(row), ','))
    {
        if (!field.empty())
        {
            fields.emplace_back(field.begin(), field.end());
        }
    }

    return fields;
}

std::vector<std::string> MCModParts::Fields(size_t part) const
{
    return part < _Rows.size() ? FieldsOf(_Rows[part]) : std::vector<std::string>();
}

bool MCModParts::IsUsed(size_t part) const
{
    const std::vector<std::string> fields = Fields(part);
    return fields.size() > 1 && fields[1] != "undefined";
}

std::string MCModParts::NameOf(size_t part) const
{
    return IsUsed(part) ? Fields(part)[1] : std::string();
}

std::string MCModParts::Row(size_t part) const
{
    return part < _Rows.size() ? std::string(WithoutEnd(_Rows[part])) : std::string();
}

void MCModParts::SetRow(size_t part, std::string_view row)
{
    if (part < _Rows.size())
    {
        std::string& line = _Rows[part];
        line.replace(0, WithoutEnd(line).size(), row);
    }
}

void MCModParts::SetField(size_t part, size_t field, std::string_view value)
{
    if (part >= _Rows.size())
    {
        return;
    }

    std::string& line = _Rows[part];
    const size_t whole = WithoutEnd(line).size();
    size_t at = 0;

    for (size_t passed = 0; at < whole; passed++)
    {
        at = (std::min)(line.find_first_not_of(',', at), whole);
        const size_t end = (std::min)(line.find(',', at), whole);

        if (passed == field)
        {
            line.replace(at, end - at, value);
            return;
        }

        at = end;
    }
}

std::vector<int32_t> MCModParts::SpecialParts() const
{
    std::vector<int32_t> parts;

    for (const std::string& line : _Header)
    {
        if (const size_t equals = line.find('='); equals != std::string::npos)
        {
            parts.push_back(LineNumber(std::string_view(line).substr(equals + 1)));
        }
    }

    return parts;
}

std::string MCModParts::Text() const
{
    std::string text;

    for (const std::vector<std::string>* lines : {&_Header, &_Rows, &_Rest})
    {
        std::ranges::for_each(*lines, [&text](const std::string& line) { text += line; });
    }

    return text;
}

std::vector<MCModParts::MCColumn> MCModParts::ColumnsOf(std::string_view form)
{
    const auto found = std::ranges::find(ComponentFormString, form);
    std::vector<MCColumn> columns(CommonColumns.begin(), CommonColumns.end());
    const auto with = [&columns](std::span<const MCColumn> more)
    {
        columns.insert(columns.end(), more.begin(), more.end());
        return std::move(columns);
    };

    if (found == ComponentFormString.end())
    {
        return {};
    }

    switch (static_cast<MCComponentForm>(found - ComponentFormString.begin()))
    {
        case MCComponentForm::WeaponEnergy:
        case MCComponentForm::WeaponBallistic:
        case MCComponentForm::WeaponMissile:
            return with(WeaponColumns);
        case MCComponentForm::Ammo:
            return with(AmmoColumns);
        case MCComponentForm::Sensor:
        case MCComponentForm::Probe:
        case MCComponentForm::Jammer:
            return with(RangeColumns);
        case MCComponentForm::Engine:
        case MCComponentForm::HeatSink:
        case MCComponentForm::JumpJet:
            return with(StrengthColumns);
        case MCComponentForm::Ecm:
            return with(EcmColumns);
        // One with no numbers of its own: the game doesn't take it.
        case MCComponentForm::Weapon:
            return {};
        default:
            return columns;
    }
}
