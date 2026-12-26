#pragma once

#include <cstdint>
#include <functional>
#include <optional>

/// <summary>
/// Port-only (Redux HD): the match of Map Features' search that the arrows mark, apart from the window that shows it.
/// Enter picks it, or the first without a mark.
/// </summary>
class MarkedMatch
{
public:
    /// <summary>Where a match's picture is in the list, in the window's own measure.</summary>
    struct Place
    {
        int32_t left = 0;
        int32_t top = 0;
    };

    using Places = std::function<Place(size_t match)>;

    std::optional<size_t> index() const { return _index; }
    /// <summary>The match Enter picks.</summary>
    size_t picked() const { return _index.value_or(0); }
    void clear() { _index.reset(); }

    /// <summary>
    /// Marks one of the <paramref name="count"/> matches: the one a row under the marked one, or over it, or the first;
    /// none over the first row.
    /// </summary>
    void moveRow(bool isDown, size_t count, const Places& placeOf);
    /// <summary>Marks the match after the marked one, or before it. Without a mark there's nothing to move.</summary>
    void moveNext(bool isForward, size_t count);

private:
    std::optional<size_t> _index;
};
