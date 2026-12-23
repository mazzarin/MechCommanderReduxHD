#pragma once

// Port-only (SPEC-menus.md's stage 8): PURCHASING's rules, the original's (logistics\logpur.cpp's purchase blocks and
// inventory blocks), in one place both the 1998 purchase screen's blocks and the remade PURCHASING
// (logistics/MCPurchasing) call: what a thing costs and pays back, how many may be bought, why one can't be, and the
// purchases and sales themselves (the force's lists, the store's stock and the resource points changed as the
// original's confirmed dialogs did, the lists' rows numbered again); which parts the store lists, and a part's texts.
// Whether something can be bought is decided here alone (WhyNotBuy, in one order, said in RefusalText's words), and what
// sells, and for how much (Offer, Sell): both menu styles and a co-op host's orders ask it. The sounds are the caller's.
#include <map>

class MCLogPart;
class MCLogWarrior;
class MCPurMech;
class MCPurMechData;
class MCPurPilotData;
class MCPurVehicle;
class MCPurVehicleData;
struct MCLogInventoryItem;

namespace MCStore
{
    /// <summary>Why something can't be bought or sold.</summary>
    enum class MCRefusal : uint8_t
    {
        /// <summary>It can.</summary>
        None,
        /// <summary>The resource points don't pay for one (the original's message 0x4d).</summary>
        TooPoor,
        /// <summary>The player owns as many mechs and vehicles as the game allows (<c>MaxUnits</c>).</summary>
        Full,
        /// <summary>The store has none left.</summary>
        SoldOut,
        /// <summary>The store has some left, but fewer than asked for.</summary>
        FewerLeft,
        /// <summary>The mission requires the unit: the original never offers its sale.</summary>
        Required,
        /// <summary>
        /// Port-only: not among the spares (a unit in the force, a MechWarrior aboard, a part fitted), or not the
        /// player's: only a spare sells (the original's inventory alone sold).
        /// </summary>
        NotSpare
    };

    /// <summary>
    /// The parts for sale the store lists, every one: those placed in objsort.rsp in their places, then the others in
    /// the store's order (the highest master id first). OB-292 (fixed): the original listed the parts placed 0 to 49
    /// only, so a part placed past them (LosTech places 101) or not at all (a patch's new part) was never on sale.
    /// </summary>
    std::vector<std::shared_ptr<MCLogInventoryItem>> ListedParts();

    /// <summary>The texts a part's row and details show, worked out from the master component.</summary>
    struct MCComponentTexts
    {
        /// <summary>The range: "%.1f m", a short/medium/long word for weapons, "N/A" for probes.</summary>
        std::string Range;
        /// <summary>The weight ("%.1f tons").</summary>
        std::string Weight;
        /// <summary>The recycle time ("%.2f s"), or "N/A".</summary>
        std::string Recycle;
        /// <summary>The damage ("%.2f", tripled for one weapon kind), or "N/A".</summary>
        std::string Damage;
    };

    /// <summary>
    /// The texts of master component <paramref name="masterID"/> (the original's inventory block worked them out in its
    /// init).
    /// </summary>
    MCComponentTexts ComponentTexts(uint8_t masterID);

    /// <summary>
    /// What a sale pays for something worth <paramref name="value"/>: half in a campaign, all of it in a match or a solo
    /// mission, as the original's.
    /// </summary>
    int32_t SalePrice(int32_t value);

    /// <summary>
    /// How many of a mech or vehicle may be bought with <paramref name="available"/> in the store: the room under the
    /// unit limit, or the stock when that is less (<c>MaxPurchase</c>).
    /// </summary>
    int32_t MostUnits(int32_t available);

    /// <summary>
    /// The most one deal counts to: where 1998's purchase dialog's count stopped (its spinner's most), which a part the
    /// store has no limit of counts to.
    /// </summary>
    inline constexpr int32_t MostInADeal = 199;

    /// <summary>
    /// How many of the store's part, <paramref name="inStore"/> in stock, one deal may buy: the stock, or
    /// <see cref="MostInADeal"/> where the store has no limit of it (a stock below zero), as 1998's purchase dialog
    /// counted.
    /// </summary>
    int32_t MostParts(int32_t inStore);

    /// <summary>Whether <paramref name="each"/> resource points pay for one more after <paramref name="quantity"/>.</summary>
    bool PaysFor(int32_t each, int32_t quantity);

    /// <summary>Port-only: a store 'Mech's name, as its type's: its first variant's file.</summary>
    std::string MechFile(const MCPurMech& purMech);

    /// <summary>
    /// Port-only (co-op): the variant each store 'Mech shows, by its <see cref="MechFile"/>; and put back on the store's
    /// 'Mechs, which a seat's state read makes anew. Both menu styles' PURCHASING keep them over it.
    /// </summary>
    std::map<std::string, int32_t> ShownVariants();
    void ShowVariants(const std::map<std::string, int32_t>& shown);

    /// <summary>
    /// Why <paramref name="quantity"/> of a 'Mech's variant, a vehicle or a part can't be bought now, in one order: no room
    /// for that many units (the player's limit), none left, fewer left than that, too dear.
    /// </summary>
    MCRefusal WhyNotBuy(const MCPurMechData& variant, int32_t quantity);
    MCRefusal WhyNotBuy(const MCPurVehicleData& vehicle, int32_t quantity);
    MCRefusal WhyNotBuy(const MCLogInventoryItem& part, int32_t quantity);

    /// <summary>Why <paramref name="pilot"/> can't be hired: hired already (none left), too dear.</summary>
    MCRefusal WhyNotHire(const MCPurPilotData& pilot);

    /// <summary>
    /// Why the store has none of a thing to sell the player, for its row's BUY: as one of them bought
    /// (<see cref="WhyNotBuy(const MCPurMechData&, int32_t)"/>), but for the unit limit, which its press says.
    /// </summary>
    MCRefusal WhyNotBuy(const MCPurMech& purMech);
    MCRefusal WhyNotBuy(const MCLogInventoryItem& part);
    MCRefusal WhyNotBuy(const MCPurVehicle& purVehicle);

    /// <summary>What a purchase refused wasn't, after its thing's name.</summary>
    inline constexpr std::string_view NotBought = "wasn't bought";
    inline constexpr std::string_view NotHired = "wasn't hired";

    /// <summary>A purchase's refusal, as a sentence ends with it ("none left"); empty for none.</summary>
    std::string_view ReasonWords(MCRefusal why);
    /// <summary>
    /// What both menu styles say of a purchase refused: the original's message for too few points (0x4d) and for the unit
    /// limit (0x374), else a sentence naming <paramref name="thing"/> ("SR Missile Pack wasn't bought: none left.").
    /// </summary>
    std::string RefusalText(MCRefusal why, std::string_view thing, std::string_view notDone = NotBought);

    /// <summary>
    /// Port-only: what the store gives for a thing of the player's (<see cref="Offer"/>), or why it doesn't sell.
    /// </summary>
    struct MCSale
    {
        /// <summary>Why it doesn't sell.</summary>
        MCRefusal Why = MCRefusal::None;
        /// <summary>The resource points each pays back; 0 when it doesn't sell.</summary>
        int32_t Each = 0;
        /// <summary>How many sell in one deal; 0 when it doesn't sell.</summary>
        int32_t Most = 0;

        /// <summary>Whether it sells.</summary>
        explicit operator bool() const { return Why == MCRefusal::None; }
    };

    /// <summary>
    /// Port-only: what a sale of <paramref name="unit"/> gives now, the one rule both menu styles' PURCHASING and a co-op
    /// host's orders ask: a spare 'Mech or vehicle the mission doesn't need (a 'Mech's value worked out again first, as
    /// the original's offer did).
    /// </summary>
    MCSale Offer(MCLogPart& unit);
    /// <summary>What dismissing <paramref name="warrior"/> pays back (their rank's cost): a spare MechWarrior's.</summary>
    MCSale Offer(const MCLogWarrior& warrior);
    /// <summary>What a spare <paramref name="part"/> sells for, and how many there are.</summary>
    MCSale Offer(const MCLogInventoryItem& part);

    /// <summary>
    /// Buys <paramref name="quantity"/> of <paramref name="purMech"/>'s shown variant at <paramref name="each"/>: they
    /// join the spare mechs, the store's stock goes down and the resource points pay.
    /// </summary>
    void BuyMechs(MCPurMech& purMech, int32_t quantity, int32_t each);

    /// <summary>
    /// Hires <paramref name="pilot"/> at <paramref name="cost"/>: they join the spare MechWarriors, leave the store
    /// (hired) and the resource points pay.
    /// </summary>
    void HirePilot(MCPurPilotData& pilot, int32_t cost);

    /// <summary>What a purchase of parts did to the inventory's rows.</summary>
    enum class MCPartRow : uint8_t
    {
        /// <summary>The spare part's row is new, or back from none: the inventory's rows are numbered again.</summary>
        Listed,
        /// <summary>The spare part's count went up: its rows take it.</summary>
        Counted
    };

    /// <summary>
    /// Buys <paramref name="quantity"/> of the store's <paramref name="part"/> at <paramref name="each"/>: the store's
    /// count goes down, the spare part's up (a new spare made for the first) and the resource points pay.
    /// </summary>
    /// <param name="spare">The spare part bought into.</param>
    MCPartRow BuyParts(MCLogInventoryItem& part, int32_t quantity, int32_t each,
                       std::shared_ptr<MCLogInventoryItem>& spare);

    /// <summary>
    /// Buys <paramref name="quantity"/> of <paramref name="purVehicle"/> at <paramref name="each"/>: they join the spare
    /// vehicles, the store's stock goes down and the resource points pay.
    /// </summary>
    void BuyVehicles(MCPurVehicle& purVehicle, int32_t quantity, int32_t each);

    /// <summary>
    /// Sells <paramref name="unit"/> at its <see cref="Offer"/>, asked again here (it may have changed since a screen
    /// showed it): it leaves the player's spares, a 'Mech's undamaged weapons and equipment going to the spare parts, the
    /// INVENTORY's rows are numbered again and the resource points take the price.
    /// </summary>
    /// <returns>Why it wasn't sold, nothing changed; <see cref="MCRefusal::None"/> when it was.</returns>
    [[nodiscard]] MCRefusal Sell(MCLogPart& unit);

    /// <summary>
    /// Dismisses <paramref name="warrior"/> at their <see cref="Offer"/>: sold back to the store's list, out of the
    /// player's MechWarriors. The caller says the pilot's line.
    /// </summary>
    /// <returns>As the unit's.</returns>
    [[nodiscard]] MCRefusal Sell(MCLogWarrior& warrior);

    /// <summary>Sells <paramref name="quantity"/> of the spare <paramref name="part"/> at its <see cref="Offer"/>.</summary>
    /// <returns>As the unit's; <see cref="MCRefusal::SoldOut"/> when there aren't that many.</returns>
    [[nodiscard]] MCRefusal Sell(MCLogInventoryItem& part, int32_t quantity);
}
