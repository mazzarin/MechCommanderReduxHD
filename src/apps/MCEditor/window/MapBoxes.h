#pragma once

#include "MapDocument.h"
#include "Thumbnail.h"
#include "window/ScrollArea.h"
#include "window/WindowBox.h"

// Port-only (Redux HD): the Open and Save boxes of the editor on the systems without MFC, as OpenMapDialog and SaveDialog
// are Windows'.

/// <summary>File > Open: every map there is, found by what's typed.</summary>
class OpenBox final : public WindowBox
{
public:
    /// <summary>Lists the maps of <paramref name="document"/>, which outlives the box.</summary>
    explicit OpenBox(MapDocument& document);

    const char* file() const override { return "open.rml"; }
    void opened(Rml::ElementDocument& document) override;
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override;
    void accept() override;
    void update() override { _list.update(); }
    std::optional<WindowUi::Picture> picture(std::string_view name) const override;

    /// <summary>The map chosen, once accepted, and whether with its mission.</summary>
    const MapListing& chosen() const { return _maps[*_picked]; }
    bool withMission() const;

private:
    void search(const std::string& typed);
    void pick(const std::optional<size_t>& map);
    ScrollThing lineOf(size_t line) const;
    void deletePicked();
    Rml::Element& find(const char* id) const { return *_shown->GetElementById(id); }

    MapDocument& _document;
    std::vector<MapListing> _maps;
    std::string _typed;
    /// <summary>The maps found, by their place in <see cref="_maps"/>, and the one picked.</summary>
    std::vector<size_t> _found;
    std::optional<size_t> _picked;
    bool _opensMission = true;
    Thumbnail _picture;
    int32_t _pictures = 0;
    Rml::ElementDocument* _shown = nullptr;
    ScrollArea _list;
};

/// <summary>File > Save As, and Save of a map without a name: the map maker's maps and the name.</summary>
class SaveBox final : public WindowBox
{
public:
    explicit SaveBox(MapDocument& document) : _document(document) {}

    const char* file() const override { return "save.rml"; }
    void opened(Rml::ElementDocument& document) override;
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override;
    void accept() override;
    void update() override { _list.update(); }

    /// <summary>The path to save as, once accepted.</summary>
    const CString& path() const { return _path; }

private:
    void listMaps();
    void pick(size_t line);
    void deletePicked();

    MapDocument& _document;
    std::vector<std::string> _names;
    std::optional<size_t> _picked;
    std::string _typed;
    CString _path;
    Rml::ElementDocument* _shown = nullptr;
    ScrollArea _list;
};
