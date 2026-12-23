#pragma once

#include <string_view>

namespace MCTestVersion
{
    /// <summary>
    /// The version this build shows ("0.2.1 (518)": MCVersion.h's MC_VERSION_SHOWN). MCVersion.h changes with every
    /// commit, its build number the count of them, and each file that includes it compiles again: of the tests, only
    /// VersionTests.cpp does, a small one, and the rest compare with this.
    /// </summary>
    std::string_view Shown();
}
