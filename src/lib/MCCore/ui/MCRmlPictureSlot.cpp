#include "stdafx.h"
#include "ui/MCRmlPictureSlot.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlMenus.h"
#include "ui/MCRmlScreen.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>

#include <unordered_map>
#include <utility>

namespace
{
    /// <summary>
    /// The frames a picture read ahead is kept once drawn, for the draw to take what it made (its decorator's picture
    /// loads as the frame renders, after the screen's frame), then let go.
    /// </summary>
    constexpr int32_t HeldFrames = 2;
    constexpr const char* DecoratorProperty = "decorator";

    /// <summary>
    /// How many slots draw each picture now (by its source): one is let go of once none does. Never destroyed (a slot's
    /// screen may go after the program's statics). The game's thread's.
    /// </summary>
    std::unordered_map<std::string, int32_t>& Drawers()
    {
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): never destroyed, as its summary says
        static auto* const drawers = new std::unordered_map<std::string, int32_t>();
        return *drawers;
    }

    /// <summary>A slot draws <paramref name="source"/> (nothing for none).</summary>
    void Hold(const std::string& source)
    {
        if (!source.empty())
        {
            ++Drawers()[source];
        }
    }

    /// <summary>
    /// RmlUi lets go of <paramref name="source"/> and the menus know to read it ahead again (MCRmlArt::TextureReleased),
    /// the frames drawing it keeping theirs meanwhile (MCRmlRecorder).
    /// </summary>
    void Release(const std::string& source)
    {
        Rml::ReleaseTexture(source);
        MCRmlArt::TextureReleased(source);
    }

    /// <summary>
    /// A slot no longer draws <paramref name="source"/>: once none does, it's let go of (Release). With the menus stopped
    /// (RmlUi let go of everything), only counted.
    /// </summary>
    void LetGo(const std::string& source)
    {
        std::unordered_map<std::string, int32_t>& drawers = Drawers();
        const auto found = drawers.find(source);

        if (found == drawers.end() || --found->second > 0)
        {
            return;
        }

        drawers.erase(found);

        if (MCRmlMenus::Running().has_value())
        {
            Release(source);
        }
    }
}

MCRmlPictureSlot::MCRmlPictureSlot(std::string id, std::string fit) : _Id(std::move(id)), _Fit(std::move(fit))
{
}

MCRmlPictureSlot::~MCRmlPictureSlot()
{
    LetGo(_Drawn);
}

void MCRmlPictureSlot::Want(const MCRmlScreen& screen, std::string source)
{
    _Wanted = std::move(source);
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();

    // The screen's first is read ahead with its other pictures, off the game's thread, as it's prepared.
    if (!screen.Shown() || _Wanted.empty() || !menus.has_value())
    {
        _Ahead.reset();
        Draw(screen, _Wanted);
        return;
    }

    if (_Wanted == _Drawn)
    {
        return;
    }

    // Being read already, for a pick before (another of the same picture, not yet in): that read kept, drawn once made
    // (Frame). A read asked again would skip the picture being read, the old read dropped with it.
    if (_Ahead != nullptr && _Reading == _Wanted)
    {
        return;
    }

    Draw(screen, {});
    const std::array sources{_Wanted};
    _Ahead = MCRmlArt::ReadAhead(sources, menus->get().Hd(), menus->get().Files());
    _Reading = _Wanted;

    // One drawn before is made already.
    if (_Ahead->Advance())
    {
        Draw(screen, _Wanted);
        _Held = HeldFrames;
    }
}

void MCRmlPictureSlot::Frame(const MCRmlScreen& screen)
{
    if (_Ahead != nullptr && _Drawn != _Wanted && _Ahead->Advance())
    {
        Draw(screen, _Wanted);
        _Held = HeldFrames;
    }
    else if (_Ahead != nullptr && _Drawn == _Wanted && --_Held <= 0)
    {
        _Ahead.reset();
    }
}

void MCRmlPictureSlot::Drop()
{
    _Ahead.reset();
}

void MCRmlPictureSlot::LetGoOthers(const std::function<bool(std::string_view)>& which)
{
    if (!MCRmlMenus::Running().has_value())
    {
        return;
    }

    for (const std::string& source : Rml::GetTextureSourceList())
    {
        if (which(source) && !Drawers().contains(source))
        {
            Release(source);
        }
    }
}

void MCRmlPictureSlot::Draw(const MCRmlScreen& screen, const std::string& source)
{
    // Held before the one before is let go of: the same one drawn again stays.
    Hold(source);
    LetGo(std::exchange(_Drawn, source));
    const MCOptionalRef<Rml::ElementDocument> document = screen.Document();
    Rml::Element* element = document.has_value() ? document->get().GetElementById(_Id) : nullptr;

    if (element == nullptr)
    {
        return;
    }

    if (source.empty())
    {
        element->RemoveProperty(DecoratorProperty);
    }
    else
    {
        element->SetProperty(DecoratorProperty, std::format("image({} {})", source, _Fit));
    }
}
