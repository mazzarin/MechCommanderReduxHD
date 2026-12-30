#include "mission/MCMissionForce.h"

#include "lib/MCFitText.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <numeric>
#include <ranges>
#include <span>

// The game's reader takes an entry on a block's last line for missing (OB-136), so every block here ends in a blank one.

namespace
{
    constexpr std::string_view Header = "Header";
    /// <summary>A purchase file's counts of its blocks.</summary>
    constexpr std::string_view NumMechs = "NumMechs";
    constexpr std::string_view NumVehicles = "NumVehicles";
    constexpr std::string_view NumParts = "NumComponants";
    constexpr std::string_view NumPilots = "NumWarriors";
    constexpr std::string_view NumAvailable = "NumAvailable";
    constexpr std::string_view VehicleFile = "Filename";
    constexpr std::string_view PartID = "ComponantID";
    constexpr std::string_view Profile = "Profile";
    /// <summary>A pilot's in a purchase file, and that of one the player can hire (MCPurPilotData::ForHire).</summary>
    constexpr std::string_view PilotStatus = "Status";
    constexpr int32_t ForHire = 0;
    /// <summary>A shop's variants, in the order of <see cref="MCShopFile::MCMech"/>.</summary>
    constexpr std::array<char, 3> Variants = {'A', 'W', 'J'};

    std::string CountName(char variant)
    {
        return std::format("Type{}Available", variant);
    }

    std::string FileName(char variant)
    {
        return std::format("Type{}File", variant);
    }

    /// <summary>A block for each of <paramref name="things"/>, numbered from 0, with the lines <paramref name="lines"/> gives.</summary>
    template <typename T, typename Lines>
    void AddBlocks(std::string& text, std::string_view name, std::span<const T> things, Lines&& lines)
    {
        for (size_t i = 0; i < things.size(); i++)
        {
            text += std::format("[{}{}]\n{}\n", name, i, lines(things[i]));
        }
    }

    /// <summary>The blocks of a number of parts, the same in a start file and a purchase file.</summary>
    void AddParts(std::string& text, std::span<const MCPartCount> parts)
    {
        AddBlocks(text, "Componant", parts, [](const MCPartCount& part)
                  { return std::format("uc {} = {}\nl {} = {}\n", PartID, part.MasterID, NumAvailable, part.Count); });
    }

    /// <summary>A block's number that must be a whole one; 0 without it.</summary>
    int32_t WholeOf(const MCFitText& fit, std::string_view block, std::string_view name)
    {
        constexpr double Most = INT32_MAX;
        return static_cast<int32_t>(std::clamp(fit.Number(block, name).value_or(0.0), -Most, Most));
    }

    /// <summary>The blocks a header counts: no more than a file of 1998's could have.</summary>
    int32_t BlocksOf(const MCFitText& fit, std::string_view count, std::string_view header = Header)
    {
        constexpr int32_t Most = 1000;
        return std::clamp(WholeOf(fit, header, count), 0, Most);
    }

    /// <summary>
    /// The units or pilots of a start file, whose blocks start with <paramref name="block"/>: those the player owns, of
    /// which an entry may have several, then one for each entry of those in the force already, numbered on.
    /// </summary>
    std::vector<MCProfileCount> EntriesOf(const MCFitText& fit, std::string_view block, std::string_view header,
                                          std::string_view assigned)
    {
        const int32_t owned = BlocksOf(fit, std::format("Num{}", header), header);
        const int32_t all = owned + BlocksOf(fit, std::format("Num{}", assigned), assigned);
        std::vector<MCProfileCount> entries;

        for (int32_t i = 0; i < all; i++)
        {
            const std::string name = std::format("{}{}", block, i);

            // The game doesn't start with one that isn't there.
            if (!fit.HasBlock(name))
            {
                break;
            }

            const bool hasCount = i < owned && fit.Number(name, NumAvailable).has_value();
            entries.push_back({.Profile = fit.Value(name, Profile).value_or(name),
                               .Count = hasCount ? WholeOf(fit, name, NumAvailable) : 1});
        }

        return entries;
    }

    /// <summary>The number of parts of a file, whose <paramref name="count"/> is in <paramref name="header"/>.</summary>
    std::vector<MCPartCount> PartsOf(const MCFitText& fit, std::string_view count, std::string_view header = Header)
    {
        std::vector<MCPartCount> parts;

        for (int32_t i = 0; i < BlocksOf(fit, count, header); i++)
        {
            const std::string block = std::format("Componant{}", i);
            parts.push_back(
                {.MasterID = static_cast<uint8_t>(std::clamp<int32_t>(WholeOf(fit, block, PartID), 0, UINT8_MAX)),
                 .Count = WholeOf(fit, block, NumAvailable)});
        }

        return parts;
    }
}

int32_t MCUnitsIn(const MCMissionForce& force)
{
    return std::accumulate(force.Units.begin(), force.Units.end(), 0,
                           [](int32_t sum, const MCStartingUnit& unit) { return sum + unit.Number; });
}

std::optional<std::string> MCTooManyUnits(const MCMissionForce& force)
{
    const int32_t units = MCUnitsIn(force);
    return units > MCForceLimit::Owned
               ? std::optional(std::format("it has {} units, and a player may own {}", units, MCForceLimit::Owned))
               : std::nullopt;
}

std::string MCStartWithForce(std::string_view start, const MCForceFile& force)
{
    MCFitText fit(start);
    std::string blocks;
    const auto unit = [](const MCProfileCount& line)
    { return std::format("st {} = \"{}\"\nl {} = {}\n", Profile, line.Profile, NumAvailable, line.Count); };

    fit.Set("Warriors", "ul", "NumWarriors", std::to_string(force.Pilots.size()));
    fit.Set("Mechs", "ul", "NumMechs", std::to_string(force.Mechs.size()));
    fit.Set("Vehicles", "ul", "NumVehicles", std::to_string(force.Vehicles.size()));
    fit.Set("Components", "ul", "NumComponents", std::to_string(force.Parts.size()));
    AddBlocks(blocks, "Warrior", std::span(force.Pilots),
              [](const std::string& pilot) { return std::format("st {} = \"{}\"\n", Profile, pilot); });
    AddBlocks(blocks, "Mech", std::span(force.Mechs), unit);
    AddBlocks(blocks, "Vehicle", std::span(force.Vehicles), unit);
    AddParts(blocks, force.Parts);
    fit.Add(blocks);
    return fit.Text();
}

MCForceFile MCForceOf(std::string_view start)
{
    const MCFitText fit(start);
    MCForceFile force{.Mechs = EntriesOf(fit, "Mech", "Mechs", "AssMechs"),
                      .Vehicles = EntriesOf(fit, "Vehicle", "Vehicles", "AssVehicles"),
                      .Pilots = {},
                      .Parts = PartsOf(fit, "NumComponents", "Components")};
    std::ranges::transform(EntriesOf(fit, "Warrior", "Warriors", "AssWarriors"), std::back_inserter(force.Pilots),
                           &MCProfileCount::Profile);
    return force;
}

MCShopFile MCShopOf(std::string_view purchases)
{
    const MCFitText fit(purchases);
    MCShopFile shop;
    // Read last first: a block without a count, or its file, has the one's after it (MCLogistics' ReadMechBlock).
    MCShopFile::MCMech carried;

    for (int32_t i = BlocksOf(fit, NumMechs) - 1; i >= 0; i--)
    {
        const std::string block = std::format("Mech{}", i);

        for (size_t variant = 0; variant < Variants.size(); variant++)
        {
            MCProfileCount& sold = carried[variant];

            if (const std::string count = CountName(Variants[variant]); fit.Number(block, count).has_value())
            {
                sold.Count = WholeOf(fit, block, count);
                sold.Profile = fit.Value(block, FileName(Variants[variant])).value_or(sold.Profile);
            }
        }

        shop.Mechs.push_back(carried);
    }

    std::ranges::reverse(shop.Mechs);

    for (int32_t i = 0; i < BlocksOf(fit, NumVehicles); i++)
    {
        const std::string block = std::format("Vehicle{}", i);
        shop.Vehicles.push_back(
            {.Profile = fit.Value(block, VehicleFile).value_or(""), .Count = WholeOf(fit, block, NumAvailable)});
    }

    shop.Parts = PartsOf(fit, NumParts);

    for (int32_t i = 0; i < BlocksOf(fit, NumPilots); i++)
    {
        // One hired, dead, sold or taken off the shop is in its list too (MCPurPilotData).
        if (const std::string block = std::format("Warrior{}", i); WholeOf(fit, block, PilotStatus) == ForHire)
        {
            shop.Pilots.push_back(fit.Value(block, Profile).value_or(""));
        }
    }

    return shop;
}

std::string MCPurchasesOf(const MCShopFile& shop)
{
    std::vector<MCShopFile::MCMech> mechs;
    std::ranges::copy_if(shop.Mechs, std::back_inserter(mechs),
                         [](const MCShopFile::MCMech& mech)
                         {
                             return std::ranges::any_of(mech, [](const MCProfileCount& variant)
                                                        { return variant.Count != MCShopCount::None; });
                         });
    const auto isSold = [](const auto& thing) { return thing.Count != MCShopCount::None; };
    std::vector<MCProfileCount> vehicles;
    std::ranges::copy_if(shop.Vehicles, std::back_inserter(vehicles), isSold);
    std::vector<MCPartCount> parts;
    std::ranges::copy_if(shop.Parts, std::back_inserter(parts), isSold);
    // 1998's line ends, the first line's, for all of it (MCFitText).
    std::string text = std::format(
        "FITini\r\n{}\n\n[{}]\nl NumGifts = 0\nl {} = {}\nl {} = {}\nl {} = {}\nl {} = {}\n\n", MCOwnShopMark, Header,
        NumMechs, mechs.size(), NumVehicles, vehicles.size(), NumParts, parts.size(), NumPilots, shop.Pilots.size());
    AddBlocks(text, "Mech", std::span<const MCShopFile::MCMech>(mechs),
              [](const MCShopFile::MCMech& mech)
              {
                  std::string lines;

                  for (size_t variant = 0; variant < Variants.size(); variant++)
                  {
                      lines += std::format("l {} = {}\nst {} = \"{}\"\n", CountName(Variants[variant]),
                                           mech[variant].Count, FileName(Variants[variant]), mech[variant].Profile);
                  }

                  return lines;
              });
    AddBlocks(text, "Vehicle", std::span<const MCProfileCount>(vehicles),
              [](const MCProfileCount& vehicle)
              {
                  return std::format("l {} = {}\nst {} = \"{}\"\n", NumAvailable, vehicle.Count, VehicleFile,
                                     vehicle.Profile);
              });
    AddParts(text, parts);
    AddBlocks(text, "Warrior", std::span(shop.Pilots), [](const std::string& pilot)
              { return std::format("st {} = \"{}\"\nl {} = {}\n", Profile, pilot, PilotStatus, ForHire); });
    return MCFitText(text + "FITend\n").Text();
}
