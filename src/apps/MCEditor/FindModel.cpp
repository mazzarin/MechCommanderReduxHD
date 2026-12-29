#include "stdafx.h"
#include "FindModel.h"
#include "MapDocument.h"
#include "MapView.h"

void FindModel::open(MapView& view, MapDocument& document)
{
    _place = Place{view, document};
}

void FindModel::close()
{
    _place.reset();
    _find = MapFind();
}

void FindModel::look(CString typed)
{
    typed.Trim();
    const std::optional<FoundPiece> before = _find.shown() != nullptr ? std::optional(*_find.shown()) : std::nullopt;
    _find.setText(typed);
    update();

    // Typing on doesn't move the map while the piece it shows still matches.
    if (const FoundPiece* found = _find.shown(); found == nullptr || !before.has_value() || !found->isSame(*before))
    {
        showFound();
    }
}

void FindModel::step(int32_t delta)
{
    update();
    _find.step(delta);
    showFound();
}

bool FindModel::update()
{
    if (!_place.has_value())
    {
        return false;
    }

    MapDocument& document = _place->document;
    return document.map != nullptr && _find.update(*document.map, document.mapState(), _place->view.get().viewPlace());
}

void FindModel::drawMarks(const POINT& origin, HDC dc, const SIZE& size, int32_t zoom) const
{
    if (_place.has_value() && _place->document.get().map != nullptr)
    {
        _find.drawMarks(*_place->document.get().map, origin, dc, size, zoom);
    }
}

void FindModel::addMarks(DrawnState& state) const
{
    if (_place.has_value() && _place->document.get().map != nullptr)
    {
        _find.addMarks(*_place->document.get().map, state);
    }
}

void FindModel::showFound() const
{
    const FoundPiece* found = _find.shown();

    if (found == nullptr || !_place.has_value() || _place->document.get().map == nullptr)
    {
        return;
    }

    MapView& view = _place->view;

    if (const std::optional<POINT> middle =
            MapFind::middleOf(*_place->document.get().map, *found, view.viewPlace().zoom);
        middle.has_value())
    {
        view.centreOn(*middle);
    }
}
