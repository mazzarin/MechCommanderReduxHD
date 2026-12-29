#pragma once

#if !defined(_WIN32)
#include <sys/resource.h>

/// <summary>
/// While it lives, this process's soft limit of <paramref name="resource"/> (<c>RLIMIT_FSIZE</c>, <c>RLIMIT_NOFILE</c>)
/// is <paramref name="most"/>, its hard limit as it was. For an isolated test only (the limit is the whole process's);
/// the Mac and Linux only (Windows has no such limits).
/// </summary>
class MCProcessLimit
{
public:
    MCProcessLimit(int resource, rlim_t most) : _Resource(resource)
    {
        _Set = getrlimit(_Resource, &_Was) == 0;

        if (_Set)
        {
            const rlimit limited{.rlim_cur = most, .rlim_max = _Was.rlim_max};
            _Set = setrlimit(_Resource, &limited) == 0;
        }
    }

    MCProcessLimit(const MCProcessLimit&) = delete;
    MCProcessLimit& operator=(const MCProcessLimit&) = delete;

    ~MCProcessLimit()
    {
        if (_Set)
        {
            setrlimit(_Resource, &_Was);
        }
    }

    /// <summary>Whether the limit is in force (the test checks it, so it never passes without one).</summary>
    bool Set() const { return _Set; }

private:
    int _Resource = 0;
    rlimit _Was{};
    bool _Set = false;
};
#endif
