#pragma once

#include <cstdint>
#include <expected>
#include <optional>

// Port-only (Redux HD): a number typed in a box, and what MFC says of one that can't be (its DDX_Text and DDV_MinMaxInt),
// for the boxes of every system.

/// <summary>The whole number <paramref name="typed"/> is, blanks round it aside; none for anything else.</summary>
std::optional<int32_t> checkedNumber(CString typed);
/// <summary>
/// The same from <paramref name="least"/> to <paramref name="most"/>; what to say when it isn't one or is out of them.
/// </summary>
std::expected<int32_t, CString> checkedNumber(const CString& typed, int32_t least, int32_t most);
