#pragma once

#include <cstdint>
#include <optional>

/// <summary>
/// Port-only (Redux HD): a dialog box's field for how many there are of what's picked in its list, 1 to a most. What is
/// typed counts as it's typed.
/// </summary>
class NumberField : public CEdit
{
public:
    /// <summary>
    /// Shows <paramref name="number"/>, which may be <paramref name="most"/>; empty and not to be typed in for none.
    /// </summary>
    void show(std::optional<int32_t> number, int32_t most);
    /// <summary>
    /// The number typed, once the field says it changed: the most in place of more. None when it's empty or 0, or the
    /// program changed it.
    /// </summary>
    std::optional<int32_t> typed();
    /// <summary>
    /// Whether it's empty or 0, where a number is to be: what its box closes with is the number before.
    /// </summary>
    bool lacksNumber() const;

private:
    int32_t _most = 1;
    /// <summary>Whether the program is changing it.</summary>
    bool _isShowing = false;
};
