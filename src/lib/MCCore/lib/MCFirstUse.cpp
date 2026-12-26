#include "stdafx.h"
#include "lib/MCFirstUse.h"

#include <atomic>
#include <mutex>
#include <thread>
#include <utility>

namespace
{
    /// <summary>The guard's state: whether it counts, whose thread, the frame, and the uses noted.</summary>
    struct MCGuard
    {
        std::atomic<bool> On = false;
        std::atomic<std::thread::id> Thread;
        std::atomic<int64_t> Frame = 0;
        std::mutex Lock;
        std::vector<MCFirstUse> Uses;
        size_t Dropped = 0;
        /// <summary>The wait on files (ms) since last taken (MCFirstUses::TakeFileWait); none outside play. The counted thread's.</summary>
        std::optional<double> FileWait;
    };

    MCGuard& Guard()
    {
        static MCGuard guard;
        return guard;
    }

    /// <summary>How many uses the calling thread is noting around its current code (only the outermost counts).</summary>
    thread_local int32_t NotingDepth = 0;
    /// <summary>Whether one of them waits on files, its time already the wait's (MCFirstUses::TakeFileWait).</summary>
    thread_local bool WaitingOnFiles = false;
    /// <summary>The innermost context the calling thread is in (MCFirstUseContext), or none.</summary>
    thread_local MCFirstUseContext* InnerContext = nullptr;

    /// <summary>Whether a use of <paramref name="kind"/> waits on files, more than it works (MCFirstUses::TakeFileWait).</summary>
    bool WaitsOnFiles(MCFirstUseKind kind)
    {
        switch (kind)
        {
            case MCFirstUseKind::Open:
            case MCFirstUseKind::Read:
            case MCFirstUseKind::Wait:
            case MCFirstUseKind::Movie:
            case MCFirstUseKind::Write:
                return true;
            case MCFirstUseKind::Unpack:
            case MCFirstUseKind::Sound:
            case MCFirstUseKind::Build:
                return false;
        }

        return false;
    }
}

void MCFirstUseContext::Enter()
{
    _Outer = InnerContext;
    InnerContext = this;
}

MCFirstUseContext::~MCFirstUseContext()
{
    InnerContext = _Outer;
}

std::string MCFirstUseContext::Names()
{
    std::string names;

    for (const MCFirstUseContext* context = InnerContext; context != nullptr; context = context->_Outer)
    {
        names.insert(0, context->_Call(context->_Name) + ": ");
    }

    return names;
}

void MCFirstUses::PlayStarted()
{
    MCGuard& guard = Guard();
    guard.Thread.store(std::this_thread::get_id());
    guard.Frame.store(0);
    guard.FileWait = 0.0;
    guard.On.store(true);
}

void MCFirstUses::PlayEnded()
{
    Guard().On.store(false);
}

bool MCFirstUses::Counting()
{
    const MCGuard& guard = Guard();
    return guard.On.load(std::memory_order_relaxed) && guard.Thread.load() == std::this_thread::get_id();
}

void MCFirstUses::NextFrame()
{
    Guard().Frame.fetch_add(1, std::memory_order_relaxed);
}

void MCFirstUses::Note(MCFirstUse use)
{
    MCGuard& guard = Guard();
    use.Frame = guard.Frame.load(std::memory_order_relaxed);
    const std::scoped_lock lock(guard.Lock);

    if (guard.Uses.size() < MostKept)
    {
        guard.Uses.push_back(std::move(use));
    }
    else
    {
        ++guard.Dropped;
    }
}

std::vector<MCFirstUse> MCFirstUses::Take()
{
    MCGuard& guard = Guard();
    const std::scoped_lock lock(guard.Lock);
    guard.Dropped = 0;
    return std::exchange(guard.Uses, {});
}

size_t MCFirstUses::Dropped()
{
    MCGuard& guard = Guard();
    const std::scoped_lock lock(guard.Lock);
    return guard.Dropped;
}

std::optional<double> MCFirstUses::TakeFileWait()
{
    return std::exchange(Guard().FileWait, Counting() ? std::optional(0.0) : std::nullopt);
}

std::string_view MCFirstUses::KindName(MCFirstUseKind kind)
{
    switch (kind)
    {
        case MCFirstUseKind::Open:
            return "open";
        case MCFirstUseKind::Read:
            return "read";
        case MCFirstUseKind::Unpack:
            return "unpack";
        case MCFirstUseKind::Sound:
            return "sound";
        case MCFirstUseKind::Wait:
            return "wait";
        case MCFirstUseKind::Movie:
            return "movie";
        case MCFirstUseKind::Build:
            return "build";
        case MCFirstUseKind::Write:
            return "write";
    }

    return "unknown";
}

std::string MCFirstUses::FileName(const std::filesystem::path& path)
{
    const std::u8string name = (path.parent_path().filename() / path.filename()).generic_u8string();
    return std::string(name.begin(), name.end());
}

MCFirstUseScope::MCFirstUseScope(MCFirstUseKind kind) : Kind(kind)
{
    const bool outermost = NotingDepth++ == 0;
    const bool waits = !WaitingOnFiles && WaitsOnFiles(kind);

    if ((outermost || waits) && MCFirstUses::Counting())
    {
        _Counting = outermost;
        _Waiting = waits;
        WaitingOnFiles = WaitingOnFiles || waits;
        _Started = std::chrono::steady_clock::now();
    }
}

MCFirstUseScope::~MCFirstUseScope()
{
    --NotingDepth;

    if (!_Counting && !_Waiting)
    {
        return;
    }

    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - _Started).count();

    if (_Waiting)
    {
        WaitingOnFiles = false;

        // One that turned out to be in memory (an HD frame held packed) waited on none.
        if (MCGuard& guard = Guard(); WaitsOnFiles(Kind) && guard.FileWait.has_value())
        {
            *guard.FileWait += ms;
        }
    }

    if (_Counting)
    {
        MCFirstUses::Note({.Kind = Kind, .What = MCFirstUseContext::Names() + What, .Ms = ms, .Bytes = Bytes});
    }
}
