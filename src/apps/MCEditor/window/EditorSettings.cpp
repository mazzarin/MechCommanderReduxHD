#include "stdafx.h"
#include "window/EditorSettings.h"
#include "lib/MCJsonText.h"
#include "window/WindowSdl.h"

#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>

namespace
{
    // The file's members.
    constexpr char WINDOW[] = "window";
    constexpr char WIDTH[] = "width";
    constexpr char HEIGHT[] = "height";
    constexpr char MAXIMIZED[] = "maximized";
    constexpr char THEME[] = "theme";
    constexpr char DARK[] = "dark";
    constexpr char LIGHT[] = "light";
    constexpr char PANES[] = "panes";
    constexpr char PLACES[] = "panePlaces";
    constexpr char SIZE[] = "size";
    constexpr char PANE[] = "pane";
    /// <summary>The sides' members, by <see cref="PaneSide"/>.</summary>
    constexpr const char* SIDES[] = {"left", "right", "top", "bottom"};
    static_assert(std::size(SIDES) == PANE_SIDES);
    constexpr char RECENT[] = "recentMaps";
    constexpr char DISTRIBUTION[] = "distributionFolder";

    /// <summary>What ends the name the file is written as before it takes the last one's place.</summary>
    constexpr char UNFINISHED[] = ".new";

    std::string utf8Of(const std::filesystem::path& path)
    {
        const std::u8string text = path.u8string();
        return {text.begin(), text.end()};
    }

    /// <summary>The member <paramref name="name"/> of <paramref name="object"/>; null without one.</summary>
    const MCOrderedJson& member(const MCOrderedJson& object, const char* name)
    {
        static const MCOrderedJson none;
        const auto found = object.is_object() ? object.find(name) : object.end();
        return object.is_object() && found != object.end() ? *found : none;
    }

    /// <summary>The whole path <paramref name="value"/> says; empty for anything else.</summary>
    std::filesystem::path pathOf(const MCOrderedJson& value)
    {
        if (!value.is_string())
        {
            return {};
        }

        const auto& text = value.get_ref<const std::string&>();
        std::filesystem::path path(std::u8string(text.begin(), text.end()));
        return path.is_absolute() ? path : std::filesystem::path();
    }

    std::optional<EditorSettings::Size> sizeOf(const MCOrderedJson& window)
    {
        const MCOrderedJson& width = member(window, WIDTH);
        const MCOrderedJson& height = member(window, HEIGHT);

        if (!width.is_number_integer() || !height.is_number_integer() ||
            !EditorSettings::isSide(width.get<int64_t>()) || !EditorSettings::isSide(height.get<int64_t>()))
        {
            return std::nullopt;
        }

        return EditorSettings::Size{width.get<int32_t>(), height.get<int32_t>()};
    }

    /// <summary>A side's or a pane's size; 0, which none can be, for anything else.</summary>
    int32_t paneSizeOf(const MCOrderedJson& object)
    {
        const MCOrderedJson& size = member(object, SIZE);
        return size.is_number_integer() && size.get<int64_t>() <= PaneLayout::LARGEST && size.get<int64_t>() > 0
                   ? size.get<int32_t>()
                   : 0;
    }

    /// <summary>The panes' places; none unless they're all as they must be.</summary>
    std::optional<PaneLayout> layoutOf(const MCOrderedJson& places)
    {
        PaneLayout::Sides sides;

        for (size_t i = 0; i < PANE_SIDES; i++)
        {
            const MCOrderedJson& side = member(places, SIDES[i]);
            sides[i].breadth = paneSizeOf(side);

            for (const MCOrderedJson& pane : member(side, PANES))
            {
                const MCOrderedJson& id = member(pane, PANE);
                sides[i].panes.push_back(
                    {.id = id.is_string() ? id.get<std::string>() : std::string(), .length = paneSizeOf(pane)});
            }
        }

        return PaneLayout::of(std::move(sides));
    }

    MCOrderedJson writtenLayout(const PaneLayout& layout)
    {
        MCOrderedJson places = MCOrderedJson::object();

        for (size_t i = 0; i < PANE_SIDES; i++)
        {
            const PaneLayout::Side& side = layout.sides()[i];
            MCOrderedJson panes = MCOrderedJson::array();

            for (const PaneLayout::Pane& pane : side.panes)
            {
                panes.push_back({{PANE, pane.id}, {SIZE, pane.length}});
            }

            places[SIDES[i]] = {{SIZE, side.breadth}, {PANES, std::move(panes)}};
        }

        return places;
    }
}

EditorSettings EditorSettings::read(const std::filesystem::path& file)
{
    EditorSettings settings;
    std::ifstream stream(file, std::ios::binary);

    if (!stream)
    {
        return settings;
    }

    const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    const MCOrderedJson all = MCOrderedJson::parse(text, nullptr, false);

    if (!all.is_object())
    {
        SDL_Log("The map editor's settings %s aren't as they must be: it starts without them", utf8Of(file).c_str());
        return settings;
    }

    const MCOrderedJson& window = member(all, WINDOW);
    settings.size = sizeOf(window);
    settings.isMaximized = member(window, MAXIMIZED) == true;

    if (const MCOrderedJson& theme = member(all, THEME); theme == DARK || theme == LIGHT)
    {
        settings.isDark = theme == DARK;
    }

    if (const MCOrderedJson& panes = member(all, PANES); panes.is_object())
    {
        for (const auto& [id, isShown] : panes.items())
        {
            if (isShown.is_boolean())
            {
                settings.panes.emplace(id, isShown.get<bool>());
            }
        }
    }

    settings.layout = layoutOf(member(all, PLACES)).value_or(PaneLayout());

    if (const MCOrderedJson& recent = member(all, RECENT); recent.is_array())
    {
        for (const MCOrderedJson& map : recent)
        {
            if (std::filesystem::path path = pathOf(map); !path.empty() && settings.recentMaps.size() < MOST_RECENT)
            {
                settings.recentMaps.push_back(std::move(path));
            }
        }
    }

    settings.distributionFolder = pathOf(member(all, DISTRIBUTION));
    return settings;
}

std::expected<void, std::string> EditorSettings::write(const std::filesystem::path& file) const
{
    MCOrderedJson all = MCOrderedJson::object();

    all[WINDOW] = {{MAXIMIZED, isMaximized}};

    if (size.has_value())
    {
        all[WINDOW][WIDTH] = size->width;
        all[WINDOW][HEIGHT] = size->height;
    }

    if (isDark.has_value())
    {
        all[THEME] = *isDark ? DARK : LIGHT;
    }

    all[PANES] = MCOrderedJson::object();

    for (const auto& [id, isShown] : panes)
    {
        all[PANES][id] = isShown;
    }

    all[PLACES] = writtenLayout(layout);
    all[RECENT] = MCOrderedJson::array();

    for (const std::filesystem::path& map : recentMaps)
    {
        all[RECENT].push_back(utf8Of(map));
    }

    if (!distributionFolder.empty())
    {
        all[DISTRIBUTION] = utf8Of(distributionFolder);
    }

    // Beside the last one, which stays when this can't be written whole. Another editor may write the file now too: each
    // has a name of its own.
    std::random_device random;
    std::filesystem::path unfinished = file;
    unfinished += std::format(".{:08x}{}", random(), UNFINISHED);
    std::ofstream stream(unfinished, std::ios::binary | std::ios::trunc);
    stream << MCJsonText::Written(all);
    stream.close();
    std::error_code error;

    if (stream)
    {
        std::filesystem::rename(unfinished, file, error);
    }

    if (!stream || error)
    {
        std::error_code ignored;
        std::filesystem::remove(unfinished, ignored);
        return std::unexpected(std::format("The map editor's settings {} can't be written{}{}", utf8Of(file),
                                           error ? ": " : "", error ? error.message() : std::string()));
    }

    return {};
}

void EditorSettings::addRecent(const std::filesystem::path& map)
{
    std::erase(recentMaps, map);
    recentMaps.insert(recentMaps.begin(), map);
    recentMaps.resize((std::min)(recentMaps.size(), MOST_RECENT));
}
