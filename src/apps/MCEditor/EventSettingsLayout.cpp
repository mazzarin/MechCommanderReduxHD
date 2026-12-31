#include "stdafx.h"
#include "EventSettingsLayout.h"

#include <algorithm>
#include <utility>

namespace
{
    using namespace DialogLayout;
    using namespace EventSettings;

    constexpr int ROW_HEIGHT = TEXT_HEIGHT + CLOSE_GAP + FIELD_HEIGHT;

    constexpr int columnLeft(int column)
    {
        return column * COLUMN_STEP;
    }
}

CString EventSettings::numberText(const std::optional<int32_t>& number, int32_t least)
{
    return number.has_value() && *number >= (std::min)(least, 0) ? std::to_string(*number).c_str() : "";
}

std::vector<EventSetting> EventSettings::shapesOf(std::vector<EventSetting> settings)
{
    for (EventSetting& setting : settings)
    {
        setting.value.reset();
        // A field that takes less than none is another than one of digits alone.
        setting.least = (std::max)((std::min)(setting.least, 0), -1);
        setting.most = 0;
        setting.text.clear();
        setting.col.reset();
        setting.row.reset();
        std::ranges::for_each(setting.names, [](EventName& name) { name.isTicked = false; });
    }

    return settings;
}

EventSettings::Layout EventSettings::layoutOf(
    const std::vector<EventSetting>& settings,
    const std::function<bool(const std::vector<std::string>& choices, int width)>& hasRoom)
{
    std::vector<EventSettingPlace> places(settings.size());
    int top = 0;
    int column = 0;
    std::optional<size_t> last;
    // A caption has the room up to the next one's.
    const auto endRow = [&]
    {
        if (last.has_value())
        {
            places[*last].captionWidth = widthOf(COLUMNS) - places[*last].left;
            top += ROW_HEIGHT + APART_GAP;
        }

        column = 0;
        last.reset();
    };

    const auto put = [&](size_t index, int columns, int field)
    {
        const int left = columnLeft(column);

        if (last.has_value())
        {
            places[*last].captionWidth = left - APART_GAP - places[*last].left;
        }

        places[index] = {.left = left, .top = top, .captionWidth = 0, .width = field, .button = std::nullopt};
        column += columns;
        last = index;
    };

    const auto columnsOf = [&hasRoom](const std::vector<std::string>& choices)
    {
        int columns = 1;

        while (columns < WIDE_COLUMNS && !hasRoom(choices, widthOf(columns)))
        {
            columns++;
        }

        return columns;
    };

    for (size_t i = 0; i < settings.size(); i++)
    {
        const EventSetting& setting = settings[i];
        const bool isAlone = settings.size() == 1;

        if (isList(setting))
        {
            continue;
        }

        switch (setting.id)
        {
            case EventSettingId::Place:
            {
                // Its cell, where it has one, comes between it and the button.
                const bool hasCell = i + 1 < settings.size() && settings[i + 1].id == EventSettingId::PlaceCell;
                const int columns = hasCell ? WIDE_COLUMNS - 1 : WIDE_COLUMNS;
                endRow();
                put(i, columns, widthOf(columns));

                if (hasCell)
                {
                    i++;
                    put(i, 1, CELL_WIDTH);
                }

                places[hasCell ? i - 1 : i].button = columnLeft(WIDE_COLUMNS);
                endRow();
                break;
            }
            case EventSettingId::MarkerCell:
            {
                endRow();
                put(i, 1, CELL_WIDTH);
                places[i].button = columnLeft(1);
                endRow();
                break;
            }
            case EventSettingId::Salvage:
            {
                endRow();
                put(i, WIDE_COLUMNS, widthOf(WIDE_COLUMNS));
                places[i].button = columnLeft(WIDE_COLUMNS);
                endRow();
                break;
            }
            case EventSettingId::Line:
            {
                const int columns = isAlone ? COLUMNS : WIDE_COLUMNS;
                put(i, columns, widthOf(columns));
                break;
            }
            default:
            {
                const bool isLong = setting.id == EventSettingId::Objective || setting.id == EventSettingId::Event;
                // A switch, counter or timer has room for its name beside what it is.
                const int columns = isLong                                     ? WIDE_COLUMNS
                                    : setting.id == EventSettingId::Kept       ? NAME_COLUMNS
                                    : setting.kind == EventSettingKind::Choice ? columnsOf(setting.choices)
                                                                               : 1;
                // How many of them there are stays beside its number.
                const int needed = setting.id == EventSettingId::HowMany ? columns + 1 : columns;

                if (column + needed > COLUMNS)
                {
                    endRow();
                }

                put(i, columns, widthOf(columns));
                break;
            }
        }
    }

    endRow();

    // The lists come last, however many short settings there are.
    for (size_t i = 0; i < settings.size(); i++)
    {
        if (isList(settings[i]))
        {
            places[i] = {.left = 0,
                         .top = top,
                         .captionWidth = widthOf(WIDE_COLUMNS),
                         .width = widthOf(WIDE_COLUMNS),
                         .button = columnLeft(WIDE_COLUMNS)};
            top += TEXT_HEIGHT + CLOSE_GAP + LIST_HEIGHT + APART_GAP;
        }
    }

    return {.places = std::move(places), .height = (std::max)(top - APART_GAP, 0)};
}
