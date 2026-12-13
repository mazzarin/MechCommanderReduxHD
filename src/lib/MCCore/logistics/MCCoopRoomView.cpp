#include "stdafx.h"
#include "logistics/MCCoopRoomView.h"
#include "ui/MCRmlKit.h"
#include "ui/MCRmlModel.h"

#include <algorithm>
#include <format>

namespace
{
    /// <summary>The eyebrow's co-op room: where it is, then co-op ("LAN · Co-op"; the room draws it in capitals).</summary>
    constexpr std::string_view EyebrowFormat = "{} · Co-op";
    /// <summary>The room's description kind of a paragraph of words (MCDescriptionKind's).</summary>
    constexpr std::string_view TextKind = "text";
    /// <summary>The mission's orders' scroller (room.rml's), back at its top for another mission.</summary>
    constexpr const char* OrdersId = "coop-words";
    /// <summary>The seat buttons' numbers as the document's flags (SEAT 1 to SEAT 3: MCCoopMostSeats).</summary>
    constexpr int FirstSeat = 1;
    constexpr int SecondSeat = 2;
    constexpr int ThirdSeat = 3;
    static_assert(ThirdSeat == static_cast<int>(MCCoopMostSeats), "a seat button for every seat a campaign has");
    /// <summary>What the tests read a seat's and a button's line as.</summary>
    constexpr std::string_view SeenSeatFormat = "{} | {} | {} | {}";
    constexpr std::string_view SeenButtonFormat = "{}: {}";
    constexpr std::string_view HostWord = "Host";
    constexpr std::string_view OpenWord = "Open";

    /// <summary>Whether <paramref name="seats"/> offers seat <paramref name="number"/>.</summary>
    bool Offers(const std::vector<int>& seats, int number)
    {
        return std::ranges::contains(seats, number);
    }

    /// <summary>A row's seat buttons set from the seats it's offered.</summary>
    template <typename Row> void SetButtons(Row& row, const std::vector<int>& seats)
    {
        row.To1 = Offers(seats, FirstSeat);
        row.To2 = Offers(seats, SecondSeat);
        row.To3 = Offers(seats, ThirdSeat);
    }

    /// <summary>A row's seat buttons as the numbers they seat in.</summary>
    template <typename Row> std::vector<int> ButtonsOf(const Row& row)
    {
        std::vector<int> numbers;

        for (const auto& [shown, number] :
             {std::pair{row.To1, FirstSeat}, std::pair{row.To2, SecondSeat}, std::pair{row.To3, ThirdSeat}})
        {
            if (shown)
            {
                numbers.push_back(number);
            }
        }

        return numbers;
    }
}

std::string MCCoopRoomView::Eyebrow(std::string_view place)
{
    return std::format(EyebrowFormat, place);
}

void MCCoopRoomView::Bind(MCRmlModel& model)
{
    model.Value("coop", _Shown);
    model.List("coop_seats", _Seats, std::pair{"number", &MCSeatRow::Number}, std::pair{"player", &MCSeatRow::Player},
               std::pair{"name", &MCSeatRow::Name}, std::pair{"colour", &MCSeatRow::Colour},
               std::pair{"host", &MCSeatRow::Host}, std::pair{"me", &MCSeatRow::Me},
               std::pair{"open", &MCSeatRow::Open}, std::pair{"is_new", &MCSeatRow::New},
               std::pair{"removable", &MCSeatRow::Removable}, std::pair{"facts", &MCSeatRow::Facts},
               std::pair{"to1", &MCSeatRow::To1}, std::pair{"to2", &MCSeatRow::To2}, std::pair{"to3", &MCSeatRow::To3});
    model.List("coop_waiting", _Waiting, std::pair{"player", &MCWaiterRow::Player},
               std::pair{"name", &MCWaiterRow::Name}, std::pair{"colour", &MCWaiterRow::Colour},
               std::pair{"me", &MCWaiterRow::Me}, std::pair{"removable", &MCWaiterRow::Removable},
               std::pair{"to1", &MCWaiterRow::To1}, std::pair{"to2", &MCWaiterRow::To2},
               std::pair{"to3", &MCWaiterRow::To3}, std::pair{"word1", &MCWaiterRow::Word1},
               std::pair{"word2", &MCWaiterRow::Word2}, std::pair{"word3", &MCWaiterRow::Word3});
    model.Value("coop_title", _Title);
    model.Value("coop_where", _Where);
    model.Value("coop_copy", _Copy);
    MCBindDescription(model, "coop_lines", _Lines);
    model.Value("coop_difficulty", _Difficulty);
    model.Value("coop_wait_what", _WaitWhat);
    model.Value("coop_can_change", _CanChange);

    // A seat button: its player (a card's) and the seat's number.
    model.Event("coop_seat",
                [this](const Rml::VariantList& arguments)
                {
                    constexpr size_t Arguments = 2;

                    if (arguments.size() < Arguments)
                    {
                        SDL_Log("Co-op room: a seat button pressed with %zu arguments, not a player and a seat",
                                arguments.size());
                        return;
                    }

                    PressSeat(static_cast<uint32_t>(arguments[0].Get<int>()), arguments[1].Get<int>());
                });
}

template <typename T> void MCCoopRoomView::Keep(MCRmlModel& model, const char* name, T& value, T now)
{
    if (value == now)
    {
        return;
    }

    value = std::move(now);
    model.Changed(name);
}

void MCCoopRoomView::Show(MCRmlModel& model, MCOptionalRef<Rml::ElementDocument> document)
{
    _Model.Read();
    Keep(model, "coop", _Shown, _Model.Shown());
    _Hosting = _Model.Hosting();

    std::vector<MCSeatRow> seats;

    for (const MCCoopRoomSeat& seat : _Model.Seats())
    {
        MCSeatRow row{.Number = seat.Number,
                      .Player = static_cast<int>(seat.Player),
                      .Name = seat.Name,
                      .Colour = seat.Colour,
                      .Host = seat.Host,
                      .Me = seat.Me,
                      .Open = seat.Open,
                      .New = seat.New,
                      .Removable = _Hosting && !seat.Open && !seat.Me,
                      .Facts = seat.Facts};
        SetButtons(row, seat.Moves);
        seats.push_back(std::move(row));
    }

    Keep(model, "coop_seats", _Seats, std::move(seats));
    std::vector<MCWaiterRow> waiting;

    for (const MCCoopRoomWaiter& waiter : _Model.Waiting())
    {
        MCWaiterRow row{.Player = static_cast<int>(waiter.Player),
                        .Name = waiter.Name,
                        .Colour = waiter.Colour,
                        .Me = waiter.Me,
                        .Removable = _Hosting && !waiter.Me,
                        .Word1 = _Model.SeatLabel(waiter.Player, FirstSeat),
                        .Word2 = _Model.SeatLabel(waiter.Player, SecondSeat),
                        .Word3 = _Model.SeatLabel(waiter.Player, ThirdSeat)};
        SetButtons(row, waiter.Seats);
        waiting.push_back(std::move(row));
    }

    Keep(model, "coop_waiting", _Waiting, std::move(waiting));
    const MCCoopRoomMission& mission = _Model.Mission();
    Keep(model, "coop_title", _Title, mission.Title);
    Keep(model, "coop_where", _Where, mission.Where);
    Keep(model, "coop_copy", _Copy, mission.Copy);
    std::vector<MCDescriptionLine> lines;

    for (const std::string& paragraph : mission.Orders)
    {
        lines.push_back(MCDescriptionLine{.Text = paragraph, .Kind = std::string(TextKind)});
    }

    if (lines != _Lines)
    {
        MCDescriptionToTop(document, OrdersId);
    }

    Keep(model, "coop_lines", _Lines, std::move(lines));
    Keep(model, "coop_difficulty", _Difficulty, _Model.Difficulty());

    // The host's DIFFICULTY switch on the difficulty the seats last told: its own press's, or Preferences'.
    if (Rml::Element* box = document.has_value() ? document->get().GetElementById(DifficultyId) : nullptr;
        box != nullptr && MCRmlKit::Choice(*box) != _Model.DifficultyChoice())
    {
        MCRmlKit::SetChoice(*box, _Model.DifficultyChoice());
    }

    Keep(model, "coop_wait_what", _WaitWhat, _Model.WaitWhat());
    // Port-only (the workspace's SPEC-coop.md, "Hosting"): the host's CHANGE, opening CHOOSE CAMPAIGN.
    Keep(model, "coop_can_change", _CanChange, _Shown && _Model.CanChange());
}

bool MCCoopRoomView::PressSeat(uint32_t player, int number)
{
    if (std::optional<MCRmlDialog::MCSay> question = _Model.ReplaceQuestion(player, number); question.has_value())
    {
        MCRmlDialogs::Show(std::move(*question));
        return true;
    }

    return _Model.Seat(player, number);
}

MCCoopRoomView::MCSeen MCCoopRoomView::Seen() const
{
    MCSeen seen{.Shown = _Shown,
                .Title = _Title,
                .Where = _Where,
                .Copy = _Copy,
                .Difficulty = _Difficulty,
                .WaitWhat = _Hosting ? std::string() : _WaitWhat,
                .CanBegin = _Model.CanBegin(),
                .CanChange = _CanChange};

    for (const MCSeatRow& seat : _Seats)
    {
        seen.Seats.push_back(std::format(SeenSeatFormat, seat.Number, seat.Name,
                                         seat.Open   ? OpenWord
                                         : seat.Host ? HostWord
                                                     : std::string_view(),
                                         seat.Facts));

        for (const int number : ButtonsOf(seat))
        {
            seen.Buttons.push_back(
                std::format(SeenButtonFormat, seat.Name, _Model.SeatLabel(static_cast<uint32_t>(seat.Player), number)));
        }
    }

    for (const MCWaiterRow& waiter : _Waiting)
    {
        seen.Waiting.push_back(waiter.Name);

        for (const int number : ButtonsOf(waiter))
        {
            const std::string& word = number == FirstSeat    ? waiter.Word1
                                      : number == SecondSeat ? waiter.Word2
                                                             : waiter.Word3;
            seen.Buttons.push_back(std::format(SeenButtonFormat, waiter.Name, word));
        }
    }

    for (const MCDescriptionLine& line : _Lines)
    {
        seen.Orders.push_back(line.Text);
    }

    return seen;
}
