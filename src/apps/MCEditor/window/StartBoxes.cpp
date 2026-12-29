#include "stdafx.h"
#include "window/StartBoxes.h"
#include "window/WindowNumbers.h"

#include "MCVersion.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
    // The documents' elements, and what their buttons stand for.
    constexpr char FIRST[] = "first";
    constexpr char CAPTION[] = "caption";
    constexpr char ACCEPT[] = "ok";
    constexpr char VERSION[] = "version";
    constexpr std::string_view CHOOSE = "choose";
    constexpr std::string_view MATCH_EDITOR = "match";
    constexpr std::string_view CAMPAIGN_EDITOR = "campaign";
    constexpr std::string_view NEW_MISSION = "new";
    constexpr char MATCH_CAPTION[] = "Multiplayer Mission Editor";
    constexpr char SOLO_CAPTION[] = "Solo Mission Editor";
    constexpr char BANNER[] = "banner";
    /// <summary>The banner's file, 32 bits a pixel, its colours multiplied by the alpha.</summary>
    constexpr char BANNER_FILE[] = "choose_editor.bmp";
    constexpr int32_t PIXEL_BYTES = 4;

    constexpr char SIZE_GROUP[] = "size";
    constexpr char LOCALE_GROUP[] = "locale";
    constexpr char GROUND_GROUP[] = "ground";

    struct CoverPart
    {
        std::string_view id;
        NewMapModel::Cover cover;
    };

    constexpr CoverPart COVERS[] = {
        {"water", NewMapModel::Cover::Water},
        {"forest", NewMapModel::Cover::Forest},
        {"hills", NewMapModel::Cover::Hills},
    };
}

void ButtonsBox::opened(Rml::ElementDocument& document)
{
    document.GetElementById(FIRST)->Focus();
}

void ButtonsBox::act(const UiAct& act)
{
    if (act.name == CHOOSE && act.kind == Rml::EventId::Click)
    {
        _pressed = act.value;
        end(true);
    }
}

bool ChooseEditorBox::isMatch() const
{
    return pressed() == MATCH_EDITOR;
}

bool ChooseEditorBox::isCampaign() const
{
    return pressed() == CAMPAIGN_EDITOR;
}

void ChooseEditorBox::opened(Rml::ElementDocument& document)
{
    // Named here, not in the document, which looks for its pictures before the box is asked for them.
    document.GetElementById(BANNER)->SetAttribute("src", BANNER);
    ButtonsBox::opened(document);
}

std::optional<WindowUi::Picture> ChooseEditorBox::picture(std::string_view name) const
{
    if (name != BANNER)
    {
        return std::nullopt;
    }

    const std::filesystem::path file = WindowUi::folder() / BANNER_FILE;
    const MCSdlHandle<SDL_Surface> read(SDL_LoadBMP(file.string().c_str()));
    const MCSdlHandle<SDL_Surface> banner(read != nullptr ? SDL_ConvertSurface(read.get(), SDL_PIXELFORMAT_RGBA32)
                                                          : nullptr);

    if (banner == nullptr)
    {
        SDL_Log("The map editor's picture %s can't be read: %s", file.string().c_str(), SDL_GetError());
        return std::nullopt;
    }

    WindowUi::Picture picture{.width = banner->w, .height = banner->h, .isSmooth = true};
    const auto rowBytes = static_cast<size_t>(banner->w * PIXEL_BYTES);

    for (int32_t y = 0; y < banner->h; y++)
    {
        const uint8_t* row = static_cast<const uint8_t*>(banner->pixels) + static_cast<ptrdiff_t>(y) * banner->pitch;
        picture.pixels.insert(picture.pixels.end(), row, row + rowBytes);
    }

    return picture;
}

void ChooseMissionBox::opened(Rml::ElementDocument& document)
{
    document.GetElementById(CAPTION)->SetInnerRML(_isMatch ? MATCH_CAPTION : SOLO_CAPTION);
    ButtonsBox::opened(document);
}

bool ChooseMissionBox::isNew() const
{
    return pressed() == NEW_MISSION;
}

void NewMapBox::opened(Rml::ElementDocument& document)
{
    _shown = &document;
    show();
    find(std::format("{}-0", SIZE_GROUP)).Focus();
}

void NewMapBox::showChoice(const char* group, int32_t count, int32_t chosen)
{
    for (int32_t i = 0; i < count; i++)
    {
        find(std::format("{}-{}", group, i)).SetClass("on", i == chosen);
    }
}

void NewMapBox::show()
{
    showChoice(SIZE_GROUP, NewMapModel::SIZES, _model.size);
    showChoice(LOCALE_GROUP, NewMapModel::LOCALES, _model.locale);
    showChoice(GROUND_GROUP, NewMapModel::GROUNDS, _model.ground);

    for (int32_t i = 0; i < NewMapModel::GROUNDS; i++)
    {
        find(std::format("{}-name-{}", GROUND_GROUP, i)).SetInnerRML(uiText(_model.groundName(i)));
    }

    for (const CoverPart& part : COVERS)
    {
        find(std::string(part.id)).SetAttribute("value", _model.coverage(part.cover));
    }
}

void NewMapBox::act(const UiAct& act)
{
    if (act.kind == Rml::EventId::Change)
    {
        const CoverPart* part = std::ranges::find(COVERS, act.name, &CoverPart::id);
        const std::optional<float> percent = numberOf(act.typed);

        if (part != std::end(COVERS) && percent.has_value())
        {
            _model.setCoverage(part->cover, static_cast<int32_t>(std::lround(*percent)));
            show();
        }

        return;
    }

    if (act.kind != Rml::EventId::Click)
    {
        return;
    }

    const int32_t chosen = wholeNumberOf(act.value).value_or(0);

    if (act.name == SIZE_GROUP)
    {
        _model.size = chosen;
    }
    else if (act.name == LOCALE_GROUP)
    {
        _model.locale = chosen;
    }
    else if (act.name == GROUND_GROUP)
    {
        _model.ground = chosen;
    }

    show();
}

void AboutBox::opened(Rml::ElementDocument& document)
{
    document.GetElementById(VERSION)->SetInnerRML(MC_VERSION_SHOWN);
    document.GetElementById(ACCEPT)->Focus();
}
