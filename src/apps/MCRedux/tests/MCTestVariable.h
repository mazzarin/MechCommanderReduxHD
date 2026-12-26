#pragma once

#ifndef _WIN32

#include "MCTest.h"

#include <cstdlib>
#include <optional>
#include <string>

/// <summary>A variable of the environment, set (or taken away: no value) for as long as this lasts, then as it was.</summary>
class MCVariable
{
public:
    MCVariable(const char* name, const std::optional<std::string>& value) : _Name(name)
    {
        if (const char* const before = std::getenv(name); before != nullptr)
        {
            _Before = before;
        }

        REQUIRE(Set(value));
    }

    MCVariable(const MCVariable&) = delete;
    MCVariable& operator=(const MCVariable&) = delete;

    ~MCVariable() { CHECK(Set(_Before)); }

private:
    bool Set(const std::optional<std::string>& value) const
    {
        return (value ? setenv(_Name, value->c_str(), 1) : unsetenv(_Name)) == 0;
    }

    const char* _Name;
    std::optional<std::string> _Before;
};

#endif
