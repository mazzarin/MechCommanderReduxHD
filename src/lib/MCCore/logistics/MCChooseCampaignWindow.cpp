#include "stdafx.h"
#include "logistics/MCChooseCampaignWindow.h"
#include "logistics/MCMainMenuModel.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlModel.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Input.h>

#include <format>

namespace
{
    constexpr const char* WindowDocument = "choose_campaign.rml";
    constexpr const char* ModelName = "choose_campaign";
    /// <summary>
    /// The document's places (choose_campaign.rml's): the campaigns' list and the co-op campaigns', their rows (each
    /// list's own kind), the buttons, the map.
    /// </summary>
    constexpr const char* CampaignsId = "campaigns";
    constexpr const char* RowsId = "coop-rows";
    constexpr const char* RowClass = "list-row";
    constexpr const char* CampaignRowClass = "camp-row";
    constexpr const char* CoopRowClass = "coop-row";
    constexpr const char* CancelId = "cancel";
    constexpr const char* ChooseId = "pick-campaign";
    constexpr const char* PictureId = "pick-picture";
    /// <summary>The briefing map at its own shape (square) at its box's top left, as CHOOSE MAP's map.</summary>
    constexpr const char* PictureFit = "contain left top";
    /// <summary>The keys' focus ring (the kit's pseudo-class).</summary>
    constexpr const char* FocusVisible = "focus-visible";
    /// <summary>The hint line's keys.</summary>
    constexpr std::string_view EnterKey = "ENTER";
    constexpr std::string_view EscapeKey = "ESC";
    constexpr std::string_view ChooseWord = "Choose";
    constexpr std::string_view CancelWord = "Cancel";
    /// <summary>What the tests read a row as: its name, then its line.</summary>
    constexpr std::string_view SeenRowFormat = "{} | {}";

    MCGuiHandle<MCChooseCampaignWindow>& Made()
    {
        static MCGuiHandle<MCChooseCampaignWindow> made;
        return made;
    }

    /// <summary>The model's value <paramref name="name"/> set to <paramref name="now"/>, said when it changed.</summary>
    template <typename T> void Keep(const std::unique_ptr<MCRmlModel>& model, const char* name, T& value, T now)
    {
        if (value == now)
        {
            return;
        }

        value = std::move(now);

        if (model != nullptr)
        {
            model->Changed(name);
        }
    }

    /// <summary>
    /// Row <paramref name="at"/> of the list <paramref name="list"/> in <paramref name="document"/>, as laid out (its
    /// rows come with the model's next update); none before.
    /// </summary>
    Rml::Element* RowIn(const MCOptionalRef<Rml::ElementDocument>& document, const char* list, int at)
    {
        Rml::Element* rows = document.has_value() ? document->get().GetElementById(list) : nullptr;

        if (rows == nullptr || at < 0)
        {
            return nullptr;
        }

        Rml::ElementList shown;
        rows->GetElementsByClassName(shown, RowClass);
        std::erase_if(shown, [](Rml::Element* row) { return !row->IsVisible(); });
        return static_cast<size_t>(at) < shown.size() ? shown[static_cast<size_t>(at)] : nullptr;
    }

    /// <summary>The index a document's action was called with (a row's); -1 without one.</summary>
    int IndexOf(const Rml::VariantList& arguments)
    {
        return arguments.empty() ? -1 : arguments.front().Get<int>();
    }
}

MCChooseCampaignWindow::MCChooseCampaignWindow() : _Picture(PictureId, PictureFit)
{
    SetDocument(WindowDocument);
    Modal = true;
    Keys = {{std::string(EnterKey), std::string(ChooseWord)}, {std::string(EscapeKey), std::string(CancelWord)}};
    Back = [this] { Hide(); };
    _Group = std::string(MCMainMenuModel::ReleaseGroup);
}

MCChooseCampaignWindow::~MCChooseCampaignWindow() = default;

void MCChooseCampaignWindow::MakeModels(Rml::Context& context)
{
    _Model = std::make_unique<MCRmlModel>(context, ModelName);
    MCRmlModel& model = *_Model;
    model.Value("group", _Group);
    model.List("campaigns", _Campaigns, std::pair{"name", &MCChooseCampaignEntry::Name},
               std::pair{"line", &MCChooseCampaignEntry::Line});
    model.Value("picked_campaign", _PickedCampaign);
    model.Value("title", _Title);
    model.Value("authors", _Authors);
    // The co-op HOST GAME's rows' type, its fields named as it names them (RmlUi's one register of types a context).
    model.List("rows", _Rows, std::pair{"name", &MCCoopRow::Name}, std::pair{"line", &MCCoopRow::Line});
    model.Value("picked_row", _PickedRow);
    model.Value("can_choose", _CanChoose);
    model.Event("pick_campaign", [this](const Rml::VariantList& arguments) { PickCampaign(IndexOf(arguments)); });
    model.Event("pick_row", [this](const Rml::VariantList& arguments) { PickRow(IndexOf(arguments)); });
    model.Event("choose_row",
                [this](const Rml::VariantList& arguments)
                {
                    PickRow(IndexOf(arguments));
                    PressChoose();
                });
}

void MCChooseCampaignWindow::OnLoaded(Rml::ElementDocument& /*document*/)
{
    OnClick(CancelId, [this] { PressCancel(); });
    OnClick(ChooseId, [this] { PressChoose(); });
    // The first opening's picture, set as its document is read: its preparation reads it ahead with the others.
    _Picture.Want(*this,
                  _Choose.Scenario().empty() ? std::string() : MCRmlArt::MapSource(_Choose.Scenario(), std::nullopt));
}

bool MCChooseCampaignWindow::OnKey(int key, int /*modifiers*/)
{
    // Enter chooses the co-op campaign picked, wherever the keys' focus is, as CHOOSE MAP's.
    if (key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER)
    {
        PressChoose();
        return true;
    }

    return false;
}

void MCChooseCampaignWindow::OnFrame()
{
    if (_FocusPicked)
    {
        FocusPicked();
    }

    _Picture.Frame(*this);
}

void MCChooseCampaignWindow::FocusPicked()
{
    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (!document.has_value() || _PickedRow < 0)
    {
        _FocusPicked = false;
        return;
    }

    Rml::Element* row = RowIn(document, RowsId, _PickedRow);

    if (row == nullptr)
    {
        return;
    }

    _FocusPicked = false;
    Rml::Context* context = document->get().GetContext();
    Rml::Element* focused = context != nullptr ? context->GetFocusElement() : nullptr;
    // The ring as it was: a keys player sees it on the row, a mouse player sees none.
    row->Focus(focused != nullptr && focused->IsPseudoClassSet(FocusVisible));
    row->ScrollIntoView(Rml::ScrollAlignment::Nearest);
}

bool MCChooseCampaignWindow::OnTyped(const SDL_KeyboardEvent& key)
{
    // Left and Right between the lists, onto the other's picked row (RmlUi's own moves stay within a list that
    // scrolls): from a campaign Right, from a co-op campaign Left.
    if (key.key != SDLK_LEFT && key.key != SDLK_RIGHT)
    {
        return false;
    }

    const MCOptionalRef<Rml::ElementDocument> document = Document();
    Rml::Context* context = document.has_value() ? document->get().GetContext() : nullptr;
    const Rml::Element* focused = context != nullptr ? context->GetFocusElement() : nullptr;
    const bool fromCampaigns = focused != nullptr && focused->IsClassSet(CampaignRowClass) && key.key == SDLK_RIGHT;
    const bool fromRows = focused != nullptr && focused->IsClassSet(CoopRowClass) && key.key == SDLK_LEFT;

    if (!fromCampaigns && !fromRows)
    {
        return false;
    }

    Rml::Element* row =
        fromCampaigns ? RowIn(document, RowsId, _PickedRow) : RowIn(document, CampaignsId, _PickedCampaign);

    if (row == nullptr)
    {
        return false;
    }

    row->Focus(true);
    row->ScrollIntoView(Rml::ScrollAlignment::Nearest);
    return true;
}

void MCChooseCampaignWindow::OnHide()
{
    _Picture.Drop();
}

void MCChooseCampaignWindow::OnDestroy()
{
    _Picture.Drop();
    _Model.reset();
    MCRmlScreen::OnDestroy();
}

void MCChooseCampaignWindow::OpenOver(const std::optional<MCCoopChoice>& pick)
{
    _Choose.Read(pick);
    ShowModel();
    _FocusPicked = true;

    if (!Document().has_value())
    {
        if (const auto opened = Open(); !opened)
        {
            SDL_Log("Menus: CHOOSE CAMPAIGN's window can't open: %s", opened.error().c_str());
        }

        return;
    }

    Show();
}

void MCChooseCampaignWindow::ShowModel()
{
    Keep(_Model, "campaigns", _Campaigns, _Choose.Campaigns());
    Keep(_Model, "picked_campaign", _PickedCampaign, _Choose.PickedCampaign());
    Keep(_Model, "title", _Title, _Choose.Title());
    Keep(_Model, "authors", _Authors, _Choose.Authors());
    Keep(_Model, "rows", _Rows, _Choose.Rows());
    Keep(_Model, "picked_row", _PickedRow, _Choose.PickedRow());
    Keep(_Model, "can_choose", _CanChoose, _Choose.Choice().has_value());
    _Picture.Want(*this,
                  _Choose.Scenario().empty() ? std::string() : MCRmlArt::MapSource(_Choose.Scenario(), std::nullopt));
}

void MCChooseCampaignWindow::PickCampaign(int at)
{
    if (_Choose.PickCampaign(at))
    {
        ShowModel();
    }
}

void MCChooseCampaignWindow::PickRow(int at)
{
    if (_Choose.PickRow(at))
    {
        ShowModel();
    }
}

void MCChooseCampaignWindow::PressChoose()
{
    const std::optional<MCCoopChoice> choice = _Choose.Choice();

    if (!choice.has_value())
    {
        return;
    }

    SDL_Log("CHOOSE CAMPAIGN: %s chosen", MCChooseCampaignModel::Logged(*choice).c_str());
    Hide();

    if (Choosing)
    {
        Choosing(*choice);
    }
}

void MCChooseCampaignWindow::PressCancel()
{
    if (Back)
    {
        Back();
    }
}

MCChooseCampaignWindow::MCSeen MCChooseCampaignWindow::Seen() const
{
    MCSeen seen{.PickedCampaign = _PickedCampaign,
                .Title = _Title,
                .Authors = _Authors,
                .PickedRow = _PickedRow,
                .Picture = _Picture.Wanted(),
                .CanChoose = _CanChoose};

    for (const MCChooseCampaignEntry& campaign : _Campaigns)
    {
        seen.Campaigns.push_back(std::format(SeenRowFormat, campaign.Name, campaign.Line));
    }

    for (const MCCoopRow& row : _Rows)
    {
        seen.Rows.push_back(std::format(SeenRowFormat, row.Name, row.Line));
    }

    return seen;
}

void ShowChooseCampaignWindow(const std::optional<MCCoopChoice>& pick,
                              std::function<void(const MCCoopChoice& choice)> choosing)
{
    if (!Made())
    {
        Made() = MCRmlFlow::Menus().Menus().CreateChild<MCChooseCampaignWindow>([](MCChooseCampaignWindow&) {});
    }

    Made()->Choosing = std::move(choosing);
    Made()->OpenOver(pick);

    if (!Made()->Error().empty())
    {
        MCRmlFlow::Broken(std::format("CHOOSE CAMPAIGN's window can't show: {}", Made()->Error()));
    }
}

MCGuiHandle<MCChooseCampaignWindow> ChooseCampaignWindow()
{
    return Made();
}

bool ChooseCampaignWindowShown()
{
    return Made() && Made()->Shown();
}
