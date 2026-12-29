#pragma once

// Port-only (SPEC-menus.md's stage 8): the 'MECH BAY's rules, the original's (logistics\logrep.cpp's RepairScreen and
// mrblock.cpp's MechRepairBlock, the inventory blocks' drops on it), in one place both the 1998 repair screen's blocks
// and the remade 'MECH BAY (logistics/MCLogisticsTabs) call: the repair knobs (armour, internal structure, the engine: where
// the mech arrived is the floor, a knob moved back refunds), REPAIR ALL (the engine, then structure, then armour, as
// far as the resource points go), the refit (each damaged part swapped for a spare, what has none stripped), what
// fits in a mech and why not, a part fitted, taken out and put back, the order a mech's fitted parts are listed in, a
// MechWarrior boarding and leaving, a unit joining and leaving the force, each with the lists' rows numbered again after
// it. Both menu styles and a co-op host's copy of a guest's order (MCCoopOrders) call them; the sounds, the words and the
// screens' own rows are the caller's.

#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"

class MCLogVehicle;
class MCLogWarrior;
struct MCLogInventoryItem;
struct MCLogInventoryStat;

namespace MCMechBay
{
    /// <summary>
    /// The most units the force holds (a game rule: the original turns back the unit just assigned to it past this,
    /// <see cref="ForceFull"/>).
    /// </summary>
    inline constexpr int32_t ForceUnits = 0xf;

    /// <summary>
    /// A repair knob. A co-op guest's order names it by its number (MCCoopOp::MoveKnob): never reused or renumbered.
    /// </summary>
    enum class MCKnob : uint8_t
    {
        Armor = 0,
        Internal = 1,
        Engine = 2
    };

    /// <summary>The knobs' track: the original's 61 pixels (a knob's position), empty to whole.</summary>
    inline constexpr int32_t KnobLeft = 0xea;
    inline constexpr int32_t KnobRight = 0x127;

    /// <summary>The most engine damage the knob shows (an engine past it is set to it).</summary>
    inline constexpr uint8_t MostEngineHits = 3;

    /// <summary>The engine knob's place for engine damage <paramref name="hits"/> (0 whole, to 3).</summary>
    int32_t EngineKnob(uint8_t hits);

    /// <summary>
    /// Port-only (Redux HD): where <paramref name="knob"/>'s slider stands for a drag at <paramref name="position"/>: on
    /// the track, the engine's at one of its levels. <see cref="MoveKnob"/> does the same for both, and a co-op host
    /// takes a guest's knob only at such a place.
    /// </summary>
    int32_t SliderPlace(MCKnob knob, int32_t position);

    /// <summary>Where a mech's knobs start (where it arrived) and how many track pixels a point takes.</summary>
    struct MCKnobs
    {
        float ArmorScale = 0.0f;
        int32_t ArmorStart = 0;
        float InternalScale = 0.0f;
        int32_t InternalStart = 0;
        int32_t EngineStart = 0;
    };

    /// <summary>Takes <paramref name="mech"/> out of the drop, as every change in the 'MECH BAY does first.</summary>
    void OutOfDrop(MCLogMech& mech);

    /// <summary>The current (or maximum) points of <paramref name="points"/> added up.</summary>
    int32_t Points(std::span<const MCLogMech::ArmorPoints> points, bool maximum);

    /// <summary>The engine's damage record in <paramref name="mech"/>'s inventory.</summary>
    std::shared_ptr<MCLogInventoryStat> EngineOf(const MCLogMech& mech);

    /// <summary><paramref name="mech"/>'s knobs' floors and scales, from where it arrived (<see cref="MCLogMech::Arrived"/>).</summary>
    MCKnobs KnobsOf(const MCLogMech& mech);

    /// <summary>Where <paramref name="knob"/> of <paramref name="mech"/> is (<see cref="MCLogMech::RepairSliders"/>).</summary>
    int32_t KnobAt(const MCLogMech& mech, MCKnob knob);

    /// <summary>
    /// Puts <paramref name="mech"/>'s three knobs at its engine damage, armour and internal structure, as the original's
    /// block did when it was made (when the mech joins the lists). An engine past damage level 3 is set to 3.
    /// </summary>
    void PlaceKnobs(MCLogMech& mech);

    /// <summary>Puts one knob of <paramref name="mech"/> at its level (after a repair of everything).</summary>
    void PlaceKnob(MCLogMech& mech, MCKnob knob);

    /// <summary>
    /// Moves <paramref name="knob"/> of <paramref name="mech"/> to <paramref name="position"/>, as the original's drag did
    /// on every step: the mech out of the drop, what the knob repaired since it arrived undone and refunded, then repaired
    /// up to the position as far as the resource points go (the engine by whole levels), the battle rating worked out.
    /// </summary>
    /// <returns>Where the drag now is (the original's last position), or none when the engine's level is out of reach.</returns>
    std::optional<int32_t> MoveKnob(MCLogMech& mech, const MCKnobs& knobs, MCKnob knob, int32_t position);

    /// <summary>What repairing the rest of <paramref name="knob"/>'s points (or the engine's levels) costs.</summary>
    int32_t RestCost(const MCLogMech& mech, MCKnob knob);

    /// <summary>Whether the engine, the internal structure or the armour is damaged.</summary>
    bool StructureDamaged(const MCLogMech& mech);

    /// <summary>
    /// Repairs <paramref name="points"/> of <paramref name="mech"/>'s armour points (all of it when negative): the head
    /// first, then one point at a time to the location most damaged (the centre torso, the rear and the cockpit count
    /// as more damaged).
    /// </summary>
    void RepairArmor(MCLogMech& mech, int32_t points);

    /// <summary>
    /// Repairs <paramref name="points"/> of <paramref name="mech"/>'s internal structure points (all of it when
    /// negative), most damaged first.
    /// </summary>
    void RepairInternal(MCLogMech& mech, int32_t points);

    /// <summary>
    /// REPAIR ALL: the mech out of the drop, the engine level by level, then the internal structure, then the armour, as
    /// far as the resource points go; the knobs placed at the levels.
    /// </summary>
    /// <returns>Whether the points ran short (the original's message 0x57).</returns>
    bool RepairAll(MCLogMech& mech);

    /// <summary>
    /// Port-only (the remade 'MECH BAY's REPAIR FORCE): the force mechs of the player's own whose engine, internal
    /// structure or armour is damaged (<see cref="StructureDamaged"/>), in the force's order.
    /// </summary>
    std::vector<std::shared_ptr<MCLogMech>> ForceToRepair();

    /// <summary>
    /// Port-only (the remade 'MECH BAY's REPAIR FORCE): each of <paramref name="mechs"/> in turn out of the drop and
    /// repaired (<see cref="RepairAll"/>) until the resource points run short, the rest left as they are.
    /// </summary>
    /// <returns>Whether the points ran short (REPAIR ALL's message, said once).</returns>
    bool RepairEach(const std::vector<std::shared_ptr<MCLogMech>>& mechs);

    /// <summary>Whether component <paramref name="masterID"/> is a part the player owns by itself: a weapon, equipment or a jammer.</summary>
    bool IsPart(uint8_t masterID);

    /// <summary>
    /// Whether any of <paramref name="mech"/>'s weapons, equipment or jammers is damaged: REFIT ALL works only then
    /// (1998's MCMechRepairBlock::ItemsDamaged, its button's CanRepairItems).
    /// </summary>
    bool ItemsDamaged(const MCLogMech& mech);

    /// <summary>
    /// REFIT ALL: the mech out of the drop, the other damage (not the engine) cleared, each damaged weapon or piece of
    /// equipment swapped for a spare; the spares used, in order, go to <paramref name="used"/>.
    /// </summary>
    /// <returns>The names of the damaged parts with no spare, comma-separated (the original's refit question).</returns>
    std::string Refit(MCLogMech& mech, std::vector<std::shared_ptr<MCLogInventoryItem>>& used);

    /// <summary>The refit question's OK: every damaged weapon or piece of equipment with no spare leaves the mech.</summary>
    void StripUnrepaired(MCLogMech& mech);

    /// <summary>
    /// Port-only (the remade 'MECH BAY's REFIT FORCE): the force mechs of the player's own with a weapon, piece of
    /// equipment or jammer damaged (<see cref="ItemsDamaged"/>), in the force's order.
    /// </summary>
    std::vector<std::shared_ptr<MCLogMech>> ForceToRefit();

    /// <summary>
    /// Each of <paramref name="mechs"/> out of the drop and refitted from the spares (<see cref="Refit"/>, 1998's REFIT
    /// ALL); with <paramref name="strip"/>, what is still damaged then comes off (1998's question's OK). The component
    /// inventory listed again after.
    /// </summary>
    /// <returns>Each mech's parts that had no spare, by name, in its order.</returns>
    std::vector<std::vector<std::string>> RefitEach(const std::vector<std::shared_ptr<MCLogMech>>& mechs, bool strip);

    /// <summary>One of the store's parts a refit buys: how many, at its price.</summary>
    struct MCRefitBuy
    {
        std::shared_ptr<MCLogInventoryItem> StorePart;
        int32_t Count = 0;
        int32_t Each = 0;
    };

    /// <summary>A mech's damaged parts a refit can't replace (no spare, none in the store): they come off.</summary>
    struct MCRefitDrop
    {
        std::shared_ptr<MCLogMech> Mech;
        std::vector<std::string> Parts;
    };

    /// <summary>
    /// Port-only (the user's, 27 Nov: REFIT FORCE "also offers to buy what you need from the store ... a price then an
    /// itemized list of what mechs would drop components because they aren't available in the store"; REFIT ALL the
    /// same): what refitting <paramref name="mechs"/>, in order, takes. Each damaged weapon or piece of equipment from a
    /// spare while one is left, else bought from the store while it has one (a part it has no limit of always), else it
    /// comes off.
    /// </summary>
    struct MCRefitPlan
    {
        /// <summary>Whether any of the mechs has a damaged weapon, piece of equipment or jammer (<see cref="ItemsDamaged"/>).</summary>
        bool Damaged = false;
        std::vector<MCRefitBuy> Buys;
        /// <summary>What the buys cost.</summary>
        int32_t Cost = 0;
        std::vector<MCRefitDrop> Drops;
        /// <summary>
        /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): each mech's damaged parts with no
        /// spare, what a refit from the spares alone leaves (<see cref="RefitEach"/>'s), for a co-op guest's question
        /// asked before its order.
        /// </summary>
        std::vector<MCRefitDrop> Unspared;
    };

    MCRefitPlan PlanRefit(const std::vector<std::shared_ptr<MCLogMech>>& mechs);

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): what <paramref name="plan"/>'s question
    /// asks the player's OK to, in short: what it costs and whether the resource points pay it, how many parts are
    /// bought, come off and have no spare. A plan whose quote has changed since isn't the one answered.
    /// </summary>
    std::string RefitQuote(const MCRefitPlan& plan);

    /// <summary>The plan's buys: each part into the spares, the store's count down and the resource points paying.</summary>
    void BuyForRefit(const MCRefitPlan& plan);

    /// <summary>What a refit asks its player before it's done.</summary>
    enum class MCRefitAsk : uint8_t
    {
        /// <summary>Nothing is damaged: no refit.</summary>
        Nothing,
        /// <summary>A spare for every part: done, nothing asked.</summary>
        AtOnce,
        /// <summary>
        /// The points don't pay for the store's parts: the spares go in whatever is answered, and what they leave damaged
        /// comes off on OK (1998's question).
        /// </summary>
        Strip,
        /// <summary>The store's parts bought and what neither has off on OK; nothing done on CANCEL.</summary>
        Buy
    };

    MCRefitAsk RefitAsks(const MCRefitPlan& plan);

    /// <summary>
    /// The refit <paramref name="plan"/> of <paramref name="mechs"/> (<see cref="PlanRefit"/> of them now) done as its
    /// player answered (<paramref name="ok"/>; <see cref="RefitAsks"/>).
    /// </summary>
    void RefitAnswered(const std::vector<std::shared_ptr<MCLogMech>>& mechs, const MCRefitPlan& plan, bool ok);

    /// <summary>Why a part can't go into a mech, and the parts only a few mechs take (the refit's rules).</summary>
    using MCRefitRules::MCFit;
    using MCRefitRules::RestrictedComps;

    /// <summary>What a part weighs fitted, with its ammunition.</summary>
    float FittedTons(uint8_t masterID);

    /// <summary>
    /// A weapon's long range under this is short range, under <see cref="MediumRangeUnder"/> medium, else long (the
    /// original's lists, range words and colours).
    /// </summary>
    inline constexpr float ShortRangeUnder = 76.0f;
    inline constexpr float MediumRangeUnder = 151.0f;

    /// <summary>The lists of a mech's fitted parts, in the order the 'MECH BAY shows them (1998's weapon list's).</summary>
    enum class MCFitList : uint8_t
    {
        ShortRange,
        MediumRange,
        LongRange,
        Equipment
    };

    /// <summary>
    /// The list the part <paramref name="masterID"/> is in: a weapon's by its long range (<see cref="ShortRangeUnder"/>,
    /// <see cref="MediumRangeUnder"/>), equipment's; none for the rest (ammunition, the engine), which no list shows.
    /// </summary>
    std::optional<MCFitList> FitListOf(uint8_t masterID);

    /// <summary>
    /// The order a weapon list shows weapons of <paramref name="damages"/> in, each as its index: by damage, lowest first,
    /// as the original's exchange sort (not stable: weapons of equal damage can change places).
    /// </summary>
    std::vector<size_t> DamageOrder(std::span<const float> damages);

    /// <summary>A copy of a weapon or piece of equipment fitted in a mech: its item, and that copy's record.</summary>
    struct MCFittedCopy
    {
        std::shared_ptr<MCLogInventoryItem> Item;
        std::shared_ptr<MCLogInventoryStat> Copy;
    };

    /// <summary>
    /// <paramref name="unit"/>'s fitted weapons and equipment, a copy each, in 1998's order (MCMechRepairBlock's weapon
    /// list): the short-, medium- and long-range weapons, each list by damage (<see cref="DamageOrder"/>), then the
    /// equipment in the inventory's order. Each copy keeps its own record (its damage, its item number).
    /// </summary>
    std::vector<MCFittedCopy> FittedCopies(const MCLogPart& unit);

    /// <summary>
    /// Why the part <paramref name="masterID"/> (<paramref name="tonnage"/> fitted) can't go into
    /// <paramref name="selected"/> (the original's greyed rows).
    /// </summary>
    MCFit WhyNotFit(uint8_t masterID, float tonnage, MCOptionalRef<const MCLogMech> selected);

    /// <summary>
    /// Adds a spare component of <paramref name="masterID"/> with no copies counted yet (one copy record) to the
    /// component inventory (1998's CompInventoryBlock::AddSpare, which made its inventory row too).
    /// </summary>
    /// <returns>The new item.</returns>
    std::shared_ptr<MCLogInventoryItem> AddSpare(uint8_t masterID);

    /// <summary>
    /// <paramref name="copies"/> more of component <paramref name="masterID"/> among the spares, its item made when there is
    /// none (<see cref="AddSpare"/>). Its row is the caller's (MCLogistics::ReIndexInventory), once all are in.
    /// </summary>
    void AddSpares(uint8_t masterID, int32_t copies);

    /// <summary>
    /// Fits a new copy of the part <paramref name="masterID"/> (with a weapon's ammunition) into <paramref name="mech"/>,
    /// out of the drop, if its tons are free: the original's drop of a spare on the mech. The spare's count is the
    /// caller's (the original took it at the pick-up).
    /// </summary>
    /// <returns>Whether it went in.</returns>
    bool Fit(MCLogMech& mech, uint8_t masterID);

    /// <summary>
    /// A copy of the spare <paramref name="part"/> fitted into <paramref name="mech"/> whole (<see cref="Fit"/>): off its row
    /// first, as 1998's pick-up took it (the last one's row goes), back on it when it doesn't go in.
    /// </summary>
    /// <returns>Whether it went in.</returns>
    bool FitSpare(MCLogMech& mech, MCLogInventoryItem& part);

    /// <summary>A part taken out of a mech, on its way to the spares or back.</summary>
    struct MCTaken
    {
        uint8_t MasterID = 0;
        /// <summary>Which copy it was (its stat's item number).</summary>
        uint8_t ItemNum = 0;
        /// <summary>Its damage: a damaged part is thrown away when it goes to the spares.</summary>
        uint8_t Hits = 0;
        /// <summary>Port-only: its record and, a weapon's that uses it, its ammunition's, as they were in the 'Mech.</summary>
        MCInventoryList::MCLifted Copy;
        std::optional<MCInventoryList::MCLifted> Ammo;
    };

    /// <summary>
    /// Takes copy <paramref name="itemNum"/> of <paramref name="item"/> (and a weapon's ammunition) out of
    /// <paramref name="mech"/>, its tons freed and the battle rating worked out: the original's pick-up off the weapon
    /// list. None when the mech holds no such copy.
    /// </summary>
    std::optional<MCTaken> TakeOut(MCLogMech& mech, const MCLogInventoryItem& item, uint8_t itemNum);
    /// <summary>
    /// Port-only (Redux HD): <see cref="TakeOut"/> of the copy <paramref name="copy"/> lifted before (its record,
    /// wherever it stands now: put back, its number changed since). None when the mech doesn't hold it.
    /// </summary>
    std::optional<MCTaken> TakeOut(MCLogMech& mech, const MCInventoryList::MCLifted& copy);

    /// <summary>What a part going to the spares did to the inventory's rows.</summary>
    enum class MCSpareRow : uint8_t
    {
        /// <summary>A damaged part, thrown away.</summary>
        Thrown,
        /// <summary>The spare's row is new, or back from none: the inventory's rows are numbered again.</summary>
        Listed,
        /// <summary>The spare's count went up: its rows take it.</summary>
        Counted
    };

    /// <summary>
    /// A part taken out goes to the spares (a damaged one is thrown away); <paramref name="spare"/> is the spare it
    /// joined.
    /// </summary>
    MCSpareRow ToSpares(const MCTaken& taken, std::shared_ptr<MCLogInventoryItem>& spare);

    /// <summary>
    /// A part taken out of <paramref name="mech"/> goes back into it as it was (with a weapon's ammunition), in its old
    /// place among the copies of its kind.
    /// </summary>
    void PutBack(MCLogMech& mech, const MCTaken& taken);

    /// <summary>
    /// <paramref name="mech"/>'s MechWarrior leaves it for the spares (the mech out of the drop, its battle rating worked
    /// out): the original's pilot dropped on the inventory.
    /// </summary>
    /// <returns>The pilot, or null when the mech had none.</returns>
    std::shared_ptr<MCLogWarrior> PilotOut(MCLogMech& mech);

    /// <summary>
    /// Whether a MechWarrior may board <paramref name="mech"/>: a force mech of the player's own (one already aboard
    /// leaves it for the INVENTORY first: <see cref="PilotOut"/>).
    /// </summary>
    bool CanBoard(const MCLogMech& mech);

    /// <summary>
    /// A spare <paramref name="warrior"/> taken for a mech: assigned, the force's pilot numbers moved past them (the
    /// original's pick-up).
    /// </summary>
    void Assign(MCLogWarrior& warrior);

    /// <summary>An assigned <paramref name="warrior"/> back to the spares (the original's drop anywhere else).</summary>
    void Unassign(MCLogWarrior& warrior);

    /// <summary>
    /// An assigned <paramref name="warrior"/> boards <paramref name="mech"/> (force row <paramref name="row"/>), its
    /// battle rating worked out: the original's drop on the picked mech.
    /// </summary>
    void Board(MCLogWarrior& warrior, MCLogMech& mech, int32_t row);

    /// <summary>
    /// The spare <paramref name="warrior"/> aboard the force's <paramref name="mech"/> whole (1998's pick-up and drop): one
    /// aboard goes back to the spares first.
    /// </summary>
    void BoardOver(MCLogWarrior& warrior, MCLogMech& mech);

    /// <summary>
    /// A unit joins the force at its head: the drop slots' mech (or <paramref name="vehicle"/>) rows move one on.
    /// </summary>
    void MakeRoomInDrop(bool vehicle);

    /// <summary>
    /// Whether the force is past its size with the unit just assigned to it counted (the original's check after the
    /// pick-up assigned it: <c>0xf</c> units).
    /// </summary>
    bool ForceFull();

    /// <summary>
    /// A spare mech joins the force (assigned, the drop's slots numbered past it), or with the force full goes back to
    /// the spares.
    /// </summary>
    /// <returns>Whether it joined (else the original's message 0x285).</returns>
    bool JoinForce(MCLogMech& mech);

    /// <summary>A spare vehicle joins the force, or with the force full goes back.</summary>
    /// <returns>Whether it joined (else the original's message 0x285).</returns>
    bool JoinForce(MCLogVehicle& vehicle);

    /// <summary>
    /// <paramref name="mech"/> leaves the force for the spares: out of the drop, its pilot freed, the drop's slots
    /// numbered again.
    /// </summary>
    /// <returns>Whether a pilot was freed (the pilots are listed again).</returns>
    bool LeaveForce(MCLogMech& mech);

    /// <summary><paramref name="vehicle"/> leaves the force for the spares.</summary>
    void LeaveForce(MCLogVehicle& vehicle);

    /// <summary>
    /// Port-only (Redux HD): the spare mechs into the force while it has room, and each of its mechs without a pilot one
    /// of the spare MechWarriors fit to fight, in their order: a force ready to drop with nobody choosing
    /// (main/MCMapTrial.h, the campaign walks).
    /// </summary>
    /// <returns>How many MechWarriors went aboard.</returns>
    size_t CrewSpares();
}
