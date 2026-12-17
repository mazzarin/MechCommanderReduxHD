#include "stdafx.h"
#include "platform/MCServices.h"
#include "main/MCGameContext.h"
#include "platform/MCSocket.h"

#include <cerrno>
#include <system_error>

namespace
{
    /// <summary>Days from 1601-01-01 (the FILETIME epoch) to 1970-01-01.</summary>
    constexpr int64_t FileTimeEpochDays = 134774;
    /// <summary>FILETIME ticks (100 ns) in a day.</summary>
    constexpr int64_t TicksPerDay = 864000000000ll;

    /// <summary>A time since the Unix epoch as FILETIME ticks.</summary>
    template <typename Duration> uint64_t ToFileTime(Duration sinceUnix)
    {
        using namespace std::chrono;
        const auto ticks = duration_cast<duration<int64_t, std::ratio<1, 10000000>>>(sinceUnix);
        return static_cast<uint64_t>(ticks.count() + FileTimeEpochDays * TicksPerDay);
    }

    /// <summary>The CRT generator's state; per thread and starting at 1, as the CRT's.</summary>
    thread_local uint32_t RandSeed = 1;

    /// <summary>What <c>std::tm</c> counts its years and months from.</summary>
    constexpr int TmYearBase = 1900;
    constexpr int TmMonthBase = 1;

    /// <summary>Whether a failure to read the local time was logged: once, as the campaign screen asks every second.</summary>
    std::atomic<bool> LocalTimeFailureLogged = false;

    /// <summary>
    /// The C library's local time of <paramref name="t"/> into <paramref name="local"/>: 0, or the error it failed with.
    /// </summary>
    int ReadLocalTime(std::time_t t, std::tm& local)
    {
#ifdef _WIN32
        return localtime_s(&local, &t);
#else
        return localtime_r(&t, &local) != nullptr ? 0 : errno;
#endif
    }
}

uint32_t MCSystemClock::Milliseconds()
{
    return static_cast<uint32_t>(SDL_GetTicks());
}

int64_t MCSystemClock::PerformanceCounter()
{
    return static_cast<int64_t>(SDL_GetPerformanceCounter());
}

int64_t MCSystemClock::PerformanceFrequency()
{
    return static_cast<int64_t>(SDL_GetPerformanceFrequency());
}

uint64_t MCSystemClock::UtcFileTime()
{
    return ToFileTime(std::chrono::system_clock::now().time_since_epoch());
}

uint64_t MCSystemClock::LocalFileTime()
{
    // Port fix: std::chrono::current_zone() threw on Windows when ICU had no name for the machine's time zone (MSVC's
    // STL then looks up "Etc/Unknown"), and nothing caught it: opening the campaign screen, whose bar shows the time,
    // crashed the game. Every platform now takes the offset from the C library's local time, which knows every zone
    // the machine can be set to. Its wall time, read as UTC, less the UTC second it came from is the offset; added to
    // "now", it keeps the clock's fraction of a second.
    using namespace std::chrono;
    const auto now = system_clock::now();
    const sys_seconds second = floor<seconds>(now);
    const std::time_t t = system_clock::to_time_t(second);
    std::tm local{};
    const int error = ReadLocalTime(t, local);
    const year_month_day date{year{local.tm_year + TmYearBase},
                              month{static_cast<unsigned>(local.tm_mon + TmMonthBase)},
                              day{static_cast<unsigned>(local.tm_mday)}};

    if (error != 0 || !date.ok())
    {
        if (!LocalTimeFailureLogged.exchange(true))
        {
            SDL_Log("MCSystemClock: the C library couldn't give the local time of %lld (%s); the clock shows UTC",
                    static_cast<long long>(t),
                    error != 0 ? std::generic_category().message(error).c_str() : "its date isn't one");
        }

        return ToFileTime(now.time_since_epoch());
    }

    const sys_seconds wall = sys_days{date} + hours{local.tm_hour} + minutes{local.tm_min} + seconds{local.tm_sec};
    return ToFileTime(now.time_since_epoch() + (wall - second));
}

int32_t MCCrtRandom::Next()
{
    RandSeed = Step(RandSeed);
    return Value(RandSeed);
}

void MCCrtRandom::Seed(uint32_t seed)
{
    RandSeed = seed;
}

uint32_t MCCrtRandom::State() const
{
    return RandSeed;
}

int32_t MCOwnRandom::Next()
{
    _State = MCCrtRandom::Step(_State);
    return MCCrtRandom::Value(_State);
}

namespace MCSocket
{
    namespace
    {
        MCNetTransport& Net()
        {
            return MCGameContext::Current().Net();
        }
    }

    bool Startup()
    {
        return Net().Startup();
    }

    std::optional<uint32_t> Resolve(std::string_view host)
    {
        return Net().Resolve(host);
    }

    Handle ListenTcp(uint16_t port)
    {
        return Net().ListenTcp(port);
    }

    Handle AcceptTcp(Handle listener, Address& from)
    {
        return Net().AcceptTcp(listener, from);
    }

    Handle ConnectTcp(const Address& to, int timeoutMs)
    {
        return Net().ConnectTcp(to, timeoutMs);
    }

    Handle BeginConnectTcp(const Address& to)
    {
        return Net().BeginConnectTcp(to);
    }

    Connection ConnectedTcp(Handle socket)
    {
        return Net().ConnectedTcp(socket);
    }

    void KeepAlive(Handle socket)
    {
        Net().KeepAlive(socket);
    }

    int Send(Handle socket, std::span<const uint8_t> data)
    {
        return Net().Send(socket, data);
    }

    int Receive(Handle socket, std::span<uint8_t> data)
    {
        return Net().Receive(socket, data);
    }

    Handle OpenUdp(uint16_t port)
    {
        return Net().OpenUdp(port);
    }

    bool SendTo(Handle socket, const Address& to, std::span<const uint8_t> data)
    {
        return Net().SendTo(socket, to, data);
    }

    int ReceiveFrom(Handle socket, std::span<uint8_t> data, Address& from)
    {
        return Net().ReceiveFrom(socket, data, from);
    }

    uint16_t LocalPort(Handle socket)
    {
        return Net().LocalPort(socket);
    }

    void Close(Handle socket)
    {
        Net().Close(socket);
    }

    bool EndSending(Handle socket)
    {
        return Net().EndSending(socket);
    }
}
