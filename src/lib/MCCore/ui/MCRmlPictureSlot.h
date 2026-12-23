#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>

class MCRmlScreen;

namespace MCRmlArt
{
    class MCPicturesAhead;
}

/// <summary>
/// Port-only (SPEC-menus.md: no late read): an element of a screen that draws the picked thing's picture as its
/// decorator (LOAD GAME's picked save's map, CAMPAIGNS' picked campaign's). The screen's first is set at once, so its
/// preparation reads it ahead with its other pictures (MCRmlScreen::ReadPictures); a pick's after it is read and decoded
/// on the menus' readers, its HD copy asked for from what they decode, and drawn once made if it's still wanted
/// (<see cref="Frame"/>), kept a couple of frames more for its draw to take what it made. Port-only (the Astra review's
/// a8-10): the picture it drew before let go of once it draws another (RmlUi's copy, read again if drawn again), as
/// CHOOSE MAP's previews are, unless another slot draws it still (CAMPAIGNS' picked campaign's latest save is LOAD GAME's
/// picked save's map too): RmlUi kept every picture looked at, about 4 MiB each in HD, until the data changed.
/// </summary>
class MCRmlPictureSlot
{
public:
    /// <param name="id">The element that draws it.</param>
    /// <param name="fit">How its picture fits the element, as an image decorator says it ("contain left top").</param>
    MCRmlPictureSlot(std::string id, std::string fit);
    /// <summary>The picture it draws let go of (its screen destroyed).</summary>
    ~MCRmlPictureSlot();
    MCRmlPictureSlot(const MCRmlPictureSlot&) = delete;
    MCRmlPictureSlot& operator=(const MCRmlPictureSlot&) = delete;

    /// <summary>
    /// The picture <paramref name="source"/> wanted in <paramref name="screen"/>'s element (none for an empty one): set at
    /// once while the screen is hidden, else drawn once read (the element empty meanwhile).
    /// </summary>
    void Want(const MCRmlScreen& screen, std::string source);

    /// <summary>Each frame while the screen shows: the picture wanted drawn once made, the read let go once drawn.</summary>
    void Frame(const MCRmlScreen& screen);

    /// <summary>The read under way let go (the screen hidden or destroyed).</summary>
    void Drop();

    /// <summary>
    /// Port-only (F159): every picture RmlUi keeps that <paramref name="which"/> picks by its source let go of, but those a
    /// slot draws: what a screen drew itself, once it's hidden and won't be shown as it was (a mission's map, a damage
    /// diagram). Drawn again, it's read again, ahead as the first time.
    /// </summary>
    static void LetGoOthers(const std::function<bool(std::string_view source)>& which);

    /// <summary>The picture wanted, and the one the element draws (none while the wanted one is read).</summary>
    const std::string& Wanted() const { return _Wanted; }
    const std::string& Drawn() const { return _Drawn; }

private:
    /// <summary>
    /// The element drawn from <paramref name="source"/> (nothing for an empty one), the picture drawn before let go of.
    /// </summary>
    void Draw(const MCRmlScreen& screen, const std::string& source);

    std::string _Id;
    std::string _Fit;
    std::string _Wanted;
    std::string _Drawn;
    std::shared_ptr<MCRmlArt::MCPicturesAhead> _Ahead;
    /// <summary>The picture <see cref="_Ahead"/> reads.</summary>
    std::string _Reading;
    /// <summary>The frames the read is kept once drawn.</summary>
    int32_t _Held = 0;
};
