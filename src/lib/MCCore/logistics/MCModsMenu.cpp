#include "stdafx.h"

#include "logistics/MCModsMenu.h"

#include "logistics/MCMenuScreens.h"
#include "platform/MCFileSystem.h"
#include "platform/MCTrash.h"
#include "platform/MCUtf8Path.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/ElementDocument.h>
#include <SDL3/SDL_keyboard.h>

namespace
{
    constexpr const char* ScreenDocument = "mods.rml";
    constexpr const char* ScreenModel = "mods";
    constexpr const char* KindName = "mods";
    constexpr const char* ListId = "rows";
    constexpr const char* PageId = "page-words";
    constexpr const char* RowClass = "mod-row";
    constexpr const char* FocusVisible = "focus-visible";
    constexpr std::string_view Place = "Mods";
    constexpr std::string_view OnWord = "On";
    constexpr std::string_view OffWord = "Off";
    constexpr std::string_view TurnOnWord = "Turn on";
    constexpr std::string_view TurnOffWord = "Turn off";
    constexpr std::string_view RemoveWord = "Remove";
    constexpr std::string_view ReadingLine = "Reading it";
    constexpr std::string_view LooseName = "Loose files in Mods";
    constexpr std::string_view LooseLine = "Put each mod in its own folder";
    constexpr std::string_view InGameName = "Files in the game's folder";
    constexpr std::string_view InGameLine = "Updates put the game's own back";
    constexpr std::string_view InGameText =
        "Updates put the game's own files back over these. To keep them, move them to a "
        "folder in Mods.";
    /// <summary>The names of loose files shown on their page.</summary>
    constexpr size_t MostNamed = 40;

    bool OpensFresh = true;

    MCGuiHandle<MCModsScreen>& TheScreen()
    {
        static MCGuiHandle<MCModsScreen> screen;
        return screen;
    }

    MCGuiHandle<MCRmlScreen> KeptScreen(MCRmlLayer& layer)
    {
        if (const std::shared_ptr<MCModsScreen> screen = TheScreen().Lock();
            screen == nullptr || screen->WasDestroyed())
        {
            TheScreen() = layer.CreateChild<MCModsScreen>([](MCModsScreen&) {});
        }

        return TheScreen();
    }

    std::string NamesOf(const std::vector<std::string>& files)
    {
        std::string names;

        for (size_t file = 0; file < files.size() && file < MostNamed; file++)
        {
            names += file == 0 ? "" : ", ";
            names += files[file];
        }

        return files.size() > MostNamed ? std::format("{} and {} more", names, files.size() - MostNamed) : names;
    }

    /// <summary>A sentence as a row's line has it, without its full stop.</summary>
    std::string LineOf(std::string text)
    {
        if (text.ends_with('.'))
        {
            text.pop_back();
        }

        return text;
    }

    /// <summary>A mod's line in the list: what's wrong first, else what it changes.</summary>
    std::string LineOf(const MCMods::MCRow& mod)
    {
        if (mod.State == MCMods::MCState::Reading)
        {
            return std::string(ReadingLine);
        }

        if (mod.State == MCMods::MCState::Damaged)
        {
            return LineOf(mod.Fault);
        }

        if (!mod.LaterCopy.empty())
        {
            return std::format("{} is used in its place", mod.LaterCopy);
        }

        if (const auto clash = std::ranges::find(mod.Clashes, true, &MCMods::MCClashNote::OthersUsed);
            clash != mod.Clashes.end())
        {
            return std::format("{} goes before it", clash->Name);
        }

        if (mod.On && !mod.LeftOut.empty())
        {
            return mod.LeftOut.size() == 1 ? std::string("1 thing left out")
                                           : std::format("{} things left out", mod.LeftOut.size());
        }

        return mod.Line;
    }

    std::filesystem::path ModsFolder()
    {
        return MCMods::Root() / MCFileSystem::FromUtf8(MCModsFolder::Folder);
    }
}

MCModsScreen::MCModsScreen()
{
    SetDocument(ScreenDocument);
}

MCModsScreen::~MCModsScreen() = default;

void MCModsScreen::MakeModels(Rml::Context& context)
{
    _Model = std::make_unique<MCRmlModel>(context, ScreenModel);
    MCRmlModel& model = *_Model;
    model.Value("count", _Count);
    model.Value("picked", _Picked);
    model.Value("empty", _Empty);
    model.Value("usable", _Usable);
    model.Value("removable", _Removable);
    model.Value("mainWord", _MainWord);
    model.Value("pageName", _PageName);
    model.Value("pageBy", _PageBy);
    model.List("rows", _Rows, std::pair{"name", &MCRow::Name}, std::pair{"line", &MCRow::Line},
               std::pair{"word", &MCRow::Word}, std::pair{"on", &MCRow::On}, std::pair{"drags", &MCRow::Drags},
               std::pair{"above", &MCRow::Above}, std::pair{"under", &MCRow::Under});
    model.List("clashes", _Clashes, std::pair{"with", &MCClash::With}, std::pair{"text", &MCClash::Text},
               std::pair{"usable", &MCClash::Usable});
    model.List("leftOut", _LeftOut, std::pair{"what", &MCModPackage::MCLeftOut::File},
               std::pair{"why", &MCModPackage::MCLeftOut::Why});
    model.List("page", _Page, std::pair{"group", &MCModsRow::Group}, std::pair{"columns", &MCModsRow::Columns},
               std::pair{"text", &MCModsRow::Text}, std::pair{"item", &MCModsRow::Item},
               std::pair{"what", &MCModsRow::What}, std::pair{"was", &MCModsRow::Was},
               std::pair{"now", &MCModsRow::Now});
    model.List("says", _Says);
    const auto onRow = [&model](const char* name, std::function<void(int)> act)
    {
        model.Event(name,
                    [act = std::move(act)](const Rml::VariantList& arguments)
                    {
                        if (!arguments.empty())
                        {
                            act(arguments.front().Get<int>());
                        }
                    });
    };

    onRow("pick", [this](int row) { Pick(row); });
    onRow("toggle", [this](int row) { Toggle(row); });
    onRow("use", [this](int clash) { UseThis(clash); });
    onRow("lift", [this](int row) { _Dragged = row; });
    onRow("over", [this](int row) { DragOver(row); });
    onRow("drop",
          [this](int row)
          {
              const int from = std::exchange(_Dragged, -1);
              DragOver(-1);
              Move(from, row);
          });
    onRow("let_go",
          [this](int)
          {
              DragOver(-1);
              _Dragged = -1;
          });
}

void MCModsScreen::OnLoaded(Rml::ElementDocument& /*document*/)
{
    OnClick("back",
            [this]
            {
                if (Back)
                {
                    Back();
                }
            });
    OnClick("main", [this] { Toggle(_Picked); });
    OnClick("remove", [this] { PressRemove(); });
    OnClick("folder", [] { OpenFolder(); });
    OnClick("empty-folder", [] { OpenFolder(); });
    TakeKeysFirst();
}

void MCModsScreen::OnShow()
{
    MCRmlDialogs::SetPlace(std::string(Place));
}

MCOptionalRef<Rml::Element> MCModsScreen::FirstFocus(Rml::ElementDocument& document)
{
    Rml::ElementList rows;

    if (Rml::Element* list = document.GetElementById(ListId); list != nullptr)
    {
        list->GetElementsByClassName(rows, RowClass);
    }

    // The list's rows as RmlUi made them from the model (its template, hidden, left out).
    std::erase_if(rows, [](Rml::Element* row) { return !row->IsVisible(); });

    if (_Picked >= 0 && static_cast<size_t>(_Picked) < rows.size())
    {
        Rml::Element& row = *rows[static_cast<size_t>(_Picked)];
        row.ScrollIntoView(Rml::ScrollAlignment::Nearest);
        return row;
    }

    return MCRmlScreen::FirstFocus(document);
}

void MCModsScreen::SetUp(bool fresh)
{
    const std::string kept = !fresh && _Picked >= 0 && static_cast<size_t>(_Picked) < _Rows.size()
                                 ? (PickedMod().has_value() ? PickedMod()->get().Key : _Rows[_Picked].Name)
                                 : std::string();
    SetUpKeeping(kept);
}

void MCModsScreen::SetUpKeeping(const std::string& kept)
{
    const MCMods& mods = MCMods::Game();
    _Revision = mods.Revision();
    _Keys.clear();
    _Rows.clear();

    for (const MCMods::MCRow& mod : mods.Rows())
    {
        const bool canBe = mod.State != MCMods::MCState::Damaged;
        _Keys.push_back(mod.Key);
        _Rows.push_back({.Name = mod.Name(),
                         .Line = LineOf(mod),
                         .Word = canBe || mod.On ? std::string(mod.On ? OnWord : OffWord) : std::string(),
                         .On = mod.On,
                         .Drags = true});
    }

    for (const auto& [files, name, line] :
         {std::tuple{&mods.Loose(), LooseName, LooseLine}, std::tuple{&mods.LooseInGame(), InGameName, InGameLine}})
    {
        if (!files->empty())
        {
            _Keys.emplace_back();
            _Rows.push_back({.Name = std::string(name), .Line = std::string(line)});
        }
    }

    const size_t count = mods.Rows().size();
    const auto on = std::ranges::count_if(mods.Rows(), &MCMods::MCRow::On);
    _Count = count == 0 ? std::string() : std::format("{} mod{} · {} on", count, count == 1 ? "" : "s", on);
    _Empty = _Rows.empty() && !mods.Looking();
    const auto found = std::ranges::find(_Keys, kept);
    const auto named = std::ranges::find(_Rows, kept, &MCRow::Name);
    _Picked = _Rows.empty()                           ? -1
              : !kept.empty() && found != _Keys.end() ? static_cast<int>(found - _Keys.begin())
              : !kept.empty() && named != _Rows.end() ? static_cast<int>(named - _Rows.begin())
              : std::cmp_less(_Picked, _Rows.size())  ? (std::max)(_Picked, 0)
                                                      : static_cast<int>(_Rows.size()) - 1;
    ShowPick();
    Changed();
}

MCOptionalRef<const MCMods::MCRow> MCModsScreen::PickedMod() const
{
    if (_Picked < 0 || static_cast<size_t>(_Picked) >= _Keys.size() || _Keys[_Picked].empty())
    {
        return std::nullopt;
    }

    const std::vector<MCMods::MCRow>& mods = MCMods::Game().Rows();
    const auto mod = std::ranges::find(mods, _Keys[_Picked], &MCMods::MCRow::Key);
    return mod != mods.end() ? MCOptionalRef<const MCMods::MCRow>(*mod) : std::nullopt;
}

void MCModsScreen::ShowPick()
{
    const MCMods& mods = MCMods::Game();
    const MCOptionalRef<const MCMods::MCRow> picked = PickedMod();
    _PageName = _Picked >= 0 ? _Rows[static_cast<size_t>(_Picked)].Name : std::string();
    _PageBy.clear();
    _Says.clear();
    _Clashes.clear();
    _LeftOut.clear();
    _Page.clear();
    _Usable = false;
    _Removable = picked.has_value();
    _MainWord.clear();

    if (picked.has_value())
    {
        const MCMods::MCRow& mod = picked->get();
        // One that can't be read can still be turned off.
        _Usable = mod.State != MCMods::MCState::Damaged || mod.On;
        _MainWord = mod.On ? TurnOffWord : TurnOnWord;

        if (!mod.Facts.Version.empty())
        {
            _PageBy = std::format("Version {}", mod.Facts.Version);
        }

        if (!mod.Facts.Authors.empty())
        {
            _PageBy += std::format("{}{}", _PageBy.empty() ? "By " : " · By ", MCMods::NamesText(mod.Facts.Authors));
        }

        const auto say = [this](const std::string& text)
        {
            if (!text.empty())
            {
                _Says.push_back(text);
            }
        };

        say(mod.Facts.Summary);
        say(mod.Fault);
        say(mod.On ? mods.Fault() : std::string());
        say(mod.LaterCopy.empty()
                ? std::string()
                : std::format("Another copy of it is in Mods. {} is used in its place.", mod.LaterCopy));

        for (const MCMods::MCClashNote& clash : mod.Clashes)
        {
            _Clashes.push_back({.With = std::format("With {}", clash.Name),
                                .Text = std::format("Both change {}. {} are used.", clash.Things,
                                                    clash.OthersUsed ? std::format("{}'s", clash.Name) : "This mod's"),
                                .Usable = clash.OthersUsed});
        }

        _LeftOut = mod.LeftOut;
        _Page = mod.Page;
    }
    else if (_Picked >= 0)
    {
        const bool isLoose = _PageName == LooseName;
        _Says = {isLoose ? std::format("{}.", LooseLine) : std::string(InGameText),
                 NamesOf(isLoose ? mods.Loose() : mods.LooseInGame())};
    }

    Keys.clear();

    if (_Usable)
    {
        Keys.push_back({"Enter", _MainWord});
    }

    if (picked.has_value() && mods.Rows().size() > 1)
    {
        Keys.push_back({"Shift ↑ ↓", "Move"});
    }

    if (_Removable)
    {
        Keys.push_back({"Del", std::string(RemoveWord)});
    }

    if (_Empty)
    {
        Keys.push_back({"Enter", "Open folder"});
    }

    Keys.push_back({"Esc", "Back"});
    ShowKeys();
}

void MCModsScreen::Changed()
{
    if (_Model != nullptr)
    {
        _Model->Changed();
    }
}

void MCModsScreen::Pick(int row)
{
    if (row < 0 || static_cast<size_t>(row) >= _Rows.size() || row == _Picked)
    {
        return;
    }

    _Picked = row;
    ShowPick();

    if (const MCOptionalRef<Rml::Element> page = ElementById(PageId); page.has_value())
    {
        page->get().SetScrollTop(0);
    }

    Changed();
}

void MCModsScreen::Toggle(int row)
{
    if (row < 0 || static_cast<size_t>(row) >= _Rows.size() || _Rows[static_cast<size_t>(row)].Word.empty())
    {
        return;
    }

    Pick(row);
    MCMods::Game().SetOn(_Keys[static_cast<size_t>(row)], !_Rows[static_cast<size_t>(row)].On);
    SetUp(false);
}

void MCModsScreen::Move(int from, int to)
{
    if (from < 0 || to < 0 || from == to || static_cast<size_t>(from) >= _Keys.size())
    {
        return;
    }

    // By their names: the folder may have been read again since the rows were drawn.
    const std::vector<MCMods::MCRow>& mods = MCMods::Game().Rows();
    const std::string key = _Keys[static_cast<size_t>(from)];
    const std::string place = static_cast<size_t>(to) < _Keys.size() ? _Keys[static_cast<size_t>(to)] : std::string();

    if (std::ranges::find(mods, key, &MCMods::MCRow::Key) == mods.end())
    {
        return;
    }

    // Under the last mod: a row of loose files keeps its place at the foot. A mod gone meanwhile is no place at all.
    const auto at = std::ranges::find(mods, place, &MCMods::MCRow::Key);

    if (!place.empty() && at == mods.end())
    {
        return;
    }

    MCMods::Game().Move(key, at != mods.end() ? static_cast<size_t>(at - mods.begin()) : mods.size() - 1);
    SetUpKeeping(key);
    _FocusPicked = true;
}

void MCModsScreen::UseThis(int clash)
{
    const MCOptionalRef<const MCMods::MCRow> mod = PickedMod();

    if (!mod.has_value() || clash < 0 || static_cast<size_t>(clash) >= mod->get().Clashes.size())
    {
        return;
    }

    const std::string key = mod->get().Key;
    const std::string other = mod->get().Clashes[static_cast<size_t>(clash)].Key;
    MCMods::Game().MoveAbove(key, other);
    SetUpKeeping(key);
    _FocusPicked = true;
}

void MCModsScreen::PressRemove()
{
    const MCOptionalRef<const MCMods::MCRow> mod = PickedMod();

    if (!mod.has_value())
    {
        return;
    }

    const std::string name = mod->get().Name();
    MCRmlDialogs::Show({.Heading = std::format("Remove {}?", name),
                        .Text = std::format("It goes to the {}.", MCTrash::Name),
                        .Main = std::string(RemoveWord),
                        .Other = "Cancel",
                        .OnMain = [self = weak_from_this(), key = mod->get().Key, name]
                        {
                            const bool isGone = MCMods::Game().Remove(key);

                            if (const std::shared_ptr<MCRmlScreen> screen = self.lock(); screen != nullptr)
                            {
                                auto& mods = static_cast<MCModsScreen&>(*screen);
                                mods.SetUp(false);
                                mods._FocusPicked = true;
                            }

                            if (!isGone)
                            {
                                MCRmlDialogs::Show({.Heading = std::format("{} is still in Mods", name),
                                                    .Text = std::format("It couldn't be put in the {}.", MCTrash::Name),
                                                    .Main = "OK"});
                            }
                        }});
}

void MCModsScreen::OpenFolder()
{
    std::error_code error;
    std::filesystem::create_directories(ModsFolder(), error);

    if (error)
    {
        SDL_Log("Mods: the folder can't be made: %s", error.message().c_str());
        MCRmlDialogs::Show({.Heading = "The Mods folder can't be made",
                            .Text = "The game's folder can't be written to.",
                            .Main = "OK"});
        return;
    }

    MCFileSystem::ShowFolder(ModsFolder());
}

void MCModsScreen::DragOver(int row)
{
    const auto count = static_cast<int>(MCMods::Game().Rows().size());
    const int to = _Dragged >= 0 && row >= 0 ? (std::min)(row, count - 1) : -1;

    for (int each = 0; each < static_cast<int>(_Rows.size()); each++)
    {
        _Rows[static_cast<size_t>(each)].Above = each == to && to < _Dragged;
        _Rows[static_cast<size_t>(each)].Under = each == to && to > _Dragged;
    }

    Changed();
}

bool MCModsScreen::OnKey(int key, int modifiers)
{
    if (key == Rml::Input::KI_DELETE)
    {
        PressRemove();
        return true;
    }

    if ((modifiers & Rml::Input::KM_SHIFT) != 0 && (key == Rml::Input::KI_UP || key == Rml::Input::KI_DOWN))
    {
        Move(_Picked, key == Rml::Input::KI_UP ? _Picked - 1 : _Picked + 1);
        return true;
    }

    return false;
}

void MCModsScreen::OnFrame()
{
    MCMods& mods = MCMods::Game();
    mods.Update();

    // Back from another program, as from the folder's window: it may have put a mod there.
    if (SDL_GetKeyboardFocus() == nullptr)
    {
        _WasAway = true;
    }
    else if (std::exchange(_WasAway, false))
    {
        mods.Look();
    }

    // Not under a row being dragged: its elements would be made again.
    if ((mods.Revision() != _Revision || _Empty != (_Rows.empty() && !mods.Looking())) && _Dragged < 0)
    {
        SetUp(false);
    }

    if (_FocusPicked)
    {
        _FocusPicked = false;
        Layer().Context().Update();

        if (const MCOptionalRef<Rml::ElementDocument> document = Document(); document.has_value())
        {
            const Rml::Element* const focused = Layer().Context().GetFocusElement();
            const bool isRinged = focused != nullptr && focused->IsPseudoClassSet(FocusVisible);

            if (const MCOptionalRef<Rml::Element> row = FirstFocus(document->get()); row.has_value())
            {
                row->get().Focus(isRinged);
            }
        }
    }
}

void MCModsScreen::OnDestroy()
{
    _Model.reset();
    MCRmlScreen::OnDestroy();
}

// MCModsMenu

MCScreenFlow::MCScreenKind MCModsMenu::Kind()
{
    MCScreenFlow::MCScreenKind kind = MCRmlFlow::Kind(KindName, KeptScreen, MCRmlFlow::MCKeep::Kept);
    kind.Prepare = [made = std::move(kind.Prepare)]
    {
        MCMods::Game().Look();
        std::vector<MCScreenChange::MCPiece> pieces = made();
        const auto fill = []
        {
            if (const MCOptionalRef<MCModsScreen> screen = Screen();
                screen.has_value() && screen->get().Error().empty())
            {
                MCModsScreen& mods = screen->get();
                mods.Back = [] { MCScreenFlow::Back(); };
                MCMods::Game().Update();
                mods.SetUp(std::exchange(OpensFresh, false));
                mods.Layer().Context().Update();
            }
        };

        pieces.push_back(MCScreenChange::MCPiece{.Part = "mods.fill", .Run = fill});
        return pieces;
    };

    return kind;
}

MCOptionalRef<MCModsScreen> MCModsMenu::Screen()
{
    const std::shared_ptr<MCModsScreen> screen = TheScreen().Lock();
    return screen != nullptr && !screen->WasDestroyed() ? MCOptionalRef<MCModsScreen>(*screen) : std::nullopt;
}

void MCModsMenu::Open()
{
    OpensFresh = true;

    // Refused while another change runs: the press goes no further.
    if (!MCScreenFlow::Open(MCMenuScreens::Mods()))
    {
        OpensFresh = false;
    }
}
