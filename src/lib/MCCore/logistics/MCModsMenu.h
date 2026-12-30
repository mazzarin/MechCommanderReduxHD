#pragma once

// Port-only (Redux HD; the workspace's SPEC-mods.md, "MODS, the screen"): MODS, a screen of its own in CAMPAIGNS' place
// (ui/mods.rml): the mods of the Mods folder in the player's order, the top one's changes used where two differ; the
// picked one's page beside them, what it changes with the game's own values; its actions along the foot. A row is dragged
// to another place, or moved with Shift and the arrows; its ON or OFF turns it. The list is the player's wish for the next
// campaign started or loaded (logistics/MCMods.h): nothing in play changes here.

#include "gui/MCScreenFlow.h"
#include "logistics/MCMods.h"
#include "ui/MCRmlScreen.h"

class MCRmlModel;

/// <summary>MODS.</summary>
class MCModsScreen final : public MCRmlScreen
{
public:
    /// <summary>A row of the list, as it shows.</summary>
    struct MCRow
    {
        std::string Name;
        std::string Line;
        /// <summary>"On" or "Off"; empty for one that can't be turned on.</summary>
        std::string Word;
        bool On = false;
        /// <summary>A mod, which can be dragged; else the files loose in Mods or in the game's folder.</summary>
        bool Drags = false;
        /// <summary>The one dragged is let go above it, or under it.</summary>
        bool Above = false;
        bool Under = false;
    };

    /// <summary>What the picked mod and another both change, and whose is used.</summary>
    struct MCClash
    {
        std::string With;
        std::string Text;
        /// <summary>The other's is used: USE THIS MOD'S shows.</summary>
        bool Usable = false;
    };

    MCModsScreen();
    ~MCModsScreen() override;

    /// <summary>The screen filled from the mods as they are, <paramref name="fresh"/>: the first one picked.</summary>
    void SetUp(bool fresh);

    const std::vector<MCRow>& Rows() const { return _Rows; }
    int Picked() const { return _Picked; }
    const std::string& Count() const { return _Count; }
    const std::string& MainWord() const { return _MainWord; }
    const std::string& PageName() const { return _PageName; }
    const std::vector<std::string>& Says() const { return _Says; }
    const std::vector<MCClash>& Clashes() const { return _Clashes; }

    /// <summary>Row <paramref name="row"/> picked, as a click does.</summary>
    void Pick(int row);
    /// <summary>The mod in row <paramref name="row"/> turned on or off.</summary>
    void Toggle(int row);
    /// <summary>The mod in row <paramref name="from"/> put in row <paramref name="to"/>'s place, and picked.</summary>
    void Move(int from, int to);
    /// <summary>USE THIS MOD'S on the picked mod's clash <paramref name="clash"/>: it goes just above the other.</summary>
    void UseThis(int clash);
    /// <summary>REMOVE: asks, then puts it in the system's Trash.</summary>
    void PressRemove();
    /// <summary>OPEN FOLDER: the Mods folder in the system's own window, made when there's none.</summary>
    static void OpenFolder();

    bool OnKey(int key, int modifiers) override;
    void OnFrame() override;
    void OnDestroy() override;

protected:
    void MakeModels(Rml::Context& context) override;
    void OnLoaded(Rml::ElementDocument& document) override;
    void OnShow() override;
    /// <summary>The picked mod's row, scrolled into the list's room.</summary>
    MCOptionalRef<Rml::Element> FirstFocus(Rml::ElementDocument& document) override;

private:
    /// <summary>Filled, the row of the mod (or files) <paramref name="kept"/> picked.</summary>
    void SetUpKeeping(const std::string& kept);
    void ShowPick();
    void Changed();
    /// <summary>Where a row dragged over <paramref name="row"/> would go, shown on it; -1 for none.</summary>
    void DragOver(int row);
    /// <summary>The picked mod; none on another row.</summary>
    MCOptionalRef<const MCMods::MCRow> PickedMod() const;

    std::unique_ptr<MCRmlModel> _Model;
    /// <summary>The mods' revision the screen shows (MCMods::Revision).</summary>
    uint32_t _Revision = 0;
    /// <summary>The row being dragged; -1 for none.</summary>
    int _Dragged = -1;
    /// <summary>The keys' focus goes to the picked row once its elements are made again.</summary>
    bool _FocusPicked = false;
    /// <summary>Another program was in front: what it did in the folder is looked for as the game comes back.</summary>
    bool _WasAway = false;

    /// <summary>Each row's mod, by its key; empty for loose files'.</summary>
    std::vector<std::string> _Keys;

    // The model's values.
    std::vector<MCRow> _Rows;
    int _Picked = -1;
    std::string _Count;
    /// <summary>Nothing in the folder: how to put a mod there, in the list's place.</summary>
    bool _Empty = false;
    bool _Usable = false;
    bool _Removable = false;
    std::string _MainWord;
    std::string _PageName;
    /// <summary>Its version and authors, and its summary.</summary>
    std::string _PageBy;
    std::vector<std::string> _Says;
    std::vector<MCClash> _Clashes;
    std::vector<MCModPackage::MCLeftOut> _LeftOut;
    std::vector<MCModsRow> _Page;
};

namespace MCModsMenu
{
    /// <summary>The flow's kind for MODS ("mods"), kept: each showing looks at the folder again.</summary>
    MCScreenFlow::MCScreenKind Kind();

    /// <summary>The screen, while the game's menus have it.</summary>
    MCOptionalRef<MCModsScreen> Screen();

    /// <summary>The main menu's MODS.</summary>
    void Open();
}
