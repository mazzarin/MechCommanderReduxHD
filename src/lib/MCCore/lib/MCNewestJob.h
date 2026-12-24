#pragma once

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

/// <summary>
/// Port-only (Redux HD): work done on a thread of its own, one job at a time, of which only the newest matters: a job
/// still waiting is dropped for a newer one (a file's next snapshot, which holds all the last one did). For the disk's
/// work, which a frame never waits on: its flushes, a Windows scanner holding the file.
/// </summary>
/// <remarks>
/// Threads: any may ask. The jobs run on this object's thread, begun with the first; its end runs what still waits.
/// A job never throws (there is no one to catch it).
/// </remarks>
template <typename Result> class MCNewestJob
{
public:
    MCNewestJob() = default;
    ~MCNewestJob() = default;
    MCNewestJob(const MCNewestJob&) = delete;
    MCNewestJob& operator=(const MCNewestJob&) = delete;

    /// <summary>
    /// <paramref name="job"/> to be run once the one under way (if any) is done; one still waiting is dropped for it.
    /// </summary>
    /// <returns>The job's number (<see cref="Ended"/>), from 1.</returns>
    uint64_t Ask(std::function<Result()> job)
    {
        const std::scoped_lock lock(_Lock);
        const uint64_t number = ++_Asked;
        _Next = MCJob{.Number = number, .Run = std::move(job)};

        if (!_Thread.joinable())
        {
            _Thread = std::jthread([this](const std::stop_token& stop) { Run(stop); });
        }

        _Asks.notify_one();
        return number;
    }

    /// <summary>
    /// What job <paramref name="number"/> gave, once it has ended (or a newer one, run in its place, has: the newest
    /// ended's result). None while it waits or runs.
    /// </summary>
    std::optional<Result> Ended(uint64_t number)
    {
        const std::scoped_lock lock(_Lock);
        return number > _EndedThrough ? std::nullopt : _Last;
    }

    /// <summary>Waits until every job asked has ended.</summary>
    void Finish()
    {
        std::unique_lock lock(_Lock);
        _Idle.wait(lock, [this] { return !_Next.has_value() && !_Running; });
    }

private:
    struct MCJob
    {
        uint64_t Number = 0;
        std::function<Result()> Run;
    };

    /// <summary>The thread: each job in turn; asked to stop, what waits is run first.</summary>
    void Run(const std::stop_token& stop)
    {
        std::unique_lock lock(_Lock);

        while (_Asks.wait(lock, stop, [this] { return _Next.has_value(); }))
        {
            const MCJob job = *std::exchange(_Next, std::nullopt);
            _Running = true;
            lock.unlock();
            Result result = job.Run();
            lock.lock();
            _Running = false;
            _EndedThrough = job.Number;
            _Last = std::move(result);
            _Idle.notify_all();
        }
    }

    std::mutex _Lock;
    /// <summary>Told when a job is asked for (and when the thread is asked to stop).</summary>
    std::condition_variable_any _Asks;
    /// <summary>Told when a job ends.</summary>
    std::condition_variable _Idle;
    std::optional<MCJob> _Next;
    bool _Running = false;
    uint64_t _Asked = 0;
    /// <summary>The newest job ended (those before it too), and what it gave.</summary>
    uint64_t _EndedThrough = 0;
    std::optional<Result> _Last;
    /// <summary>Last, so it stops (running what waits) before the rest goes.</summary>
    std::jthread _Thread;
};
