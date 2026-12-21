#include "stdafx.h"
#include "update/MCHttpSource.h"
#include "platform/MCFileSystem.h"

#include <condition_variable>
#include <mutex>
#include <numeric>
#include <random>
#include <set>

namespace
{
    constexpr int WholeStatus = 200;
    constexpr int PartStatus = 206;
    constexpr int PastEndStatus = 416;
    /// <summary>The answers that may pass: the host busy or failing (5xx), a request it timed out, too many at once.</summary>
    constexpr int FirstServerError = 500;
    constexpr int LastServerError = 599;
    constexpr int TimedOutStatus = 408;
    constexpr int TooManyStatus = 429;
    constexpr std::string_view StoppedError = "stopped";
    constexpr std::string_view ContentRangeUnit = "bytes ";
    /// <summary>Each wait to try again at least a millisecond, so the waits always add up to the ride-out.</summary>
    constexpr std::chrono::milliseconds ShortestRetryWait{1};

    /// <summary>The waits <paramref name="retries"/> says, each at least <see cref="ShortestRetryWait"/>.</summary>
    MCRetryDelay DelayOf(const MCHttpSource::MCRetries& retries)
    {
        return {.First = std::max(retries.First, ShortestRetryWait),
                .Most = std::max(retries.Longest, ShortestRetryWait),
                .Jitter = retries.Jitter};
    }

    /// <summary>The name as an address's path: '/' kept, every byte but the unreserved ones percent-encoded.</summary>
    std::string Escaped(std::string_view name)
    {
        std::string escaped;

        for (const char c : name)
        {
            const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                                    c == '-' || c == '.' || c == '_' || c == '~' || c == '/';
            escaped += unreserved ? std::string(1, c) : std::format("%{:02X}", static_cast<unsigned char>(c));
        }

        return escaped;
    }

    /// <summary>A try's failure, whether trying again may get past it, and whether the host was out of reach.</summary>
    struct MCFailure
    {
        enum class MCKind : uint8_t
        {
            /// <summary>The same again (a missing file, one not as the list has it, a write that failed).</summary>
            Lasting,
            /// <summary>A lost connection, a timeout, a busy host.</summary>
            Passing,
            Stopped,
        };

        MCKind Kind = MCKind::Lasting;
        std::string Reason;
        /// <summary>The host couldn't be reached, or the connection to it was lost (MCHttpSource::MCGetError's).</summary>
        bool Unreachable = false;
        /// <summary>Unreachable: why (MCHttpSource::MCGetError's).</summary>
        MCHttpSource::MCUnreached Why = MCHttpSource::MCUnreached::Network;
    };

    /// <summary>A transfer that failed: a failure that may pass, and the host out of reach when the transfer says.</summary>
    MCFailure TransferFailure(const MCHttpSource::MCGetError& error)
    {
        return {.Kind = MCFailure::MCKind::Passing,
                .Reason = error.Reason,
                .Unreachable = error.Unreachable,
                .Why = error.Why};
    }

    using MCKind = MCFailure::MCKind;

    /// <summary>
    /// What a source's Cancel reaches: its transfer, its waits to try again, and the sources made from it. Once
    /// cancelled, it stays so: every later fetch fails at once.
    /// </summary>
    class MCStopper
    {
    public:
        explicit MCStopper(MCHttpSource::MCGet& get) : _Get(get) {}

        void Cancel()
        {
            {
                const std::scoped_lock lock(_Lock);
                _Cancelled = true;
                _Get.Cancel();

                // Always this one's lock before a child's: a child takes none of its parent's while it holds its own. A
                // child drops itself under this lock as its source goes, so every one still here is whole.
                for (const std::weak_ptr<MCStopper>& kept : _Children)
                {
                    if (const std::shared_ptr<MCStopper> child = kept.lock())
                    {
                        child->Cancel();
                    }
                }
            }

            _Woken.notify_all();
        }

        /// <summary>A source made from this one: cancelled with it (at once, when this one is already).</summary>
        void Adopt(const std::shared_ptr<MCStopper>& child)
        {
            bool cancelled = false;

            {
                const std::scoped_lock lock(_Lock);
                _Children.push_back(child);
                cancelled = _Cancelled;
            }

            if (cancelled)
            {
                child->Cancel();
            }
        }

        /// <summary>A source made from this one, as it goes (and any gone already).</summary>
        void Drop(const std::shared_ptr<MCStopper>& child)
        {
            const std::scoped_lock lock(_Lock);
            std::erase_if(_Children, [&](const std::weak_ptr<MCStopper>& kept)
                          { return kept.expired() || (!kept.owner_before(child) && !child.owner_before(kept)); });
        }

        bool Cancelled()
        {
            const std::scoped_lock lock(_Lock);
            return _Cancelled;
        }

        /// <summary>Waits <paramref name="wait"/>, unless cancelled first.</summary>
        /// <returns>Whether it waited it all.</returns>
        bool Wait(std::chrono::milliseconds wait)
        {
            std::unique_lock lock(_Lock);
            return !_Woken.wait_for(lock, wait, [&] { return _Cancelled; });
        }

    private:
        std::mutex _Lock;
        std::condition_variable _Woken;
        bool _Cancelled = false;
        MCHttpSource::MCGet& _Get;
        std::vector<std::weak_ptr<MCStopper>> _Children;
    };

    /// <summary>
    /// What every reply refuses: a status that isn't the one asked for, kept as the reply's failure with whether it
    /// may pass.
    /// </summary>
    class MCCheckedReply : public MCHttpSource::MCReply
    {
    public:
        const std::optional<MCFailure>& Failure() const { return _Failure; }

    protected:
        bool Fail(std::string error, MCKind kind = MCKind::Lasting)
        {
            _Failure = MCFailure{.Kind = kind, .Reason = std::move(error)};
            return false;
        }

        bool FailStatus(int status)
        {
            const bool passing = (status >= FirstServerError && status <= LastServerError) ||
                                 status == TimedOutStatus || status == TooManyStatus;
            return Fail(std::format("the host answered {}", status), passing ? MCKind::Passing : MCKind::Lasting);
        }

    private:
        std::optional<MCFailure> _Failure;
    };

    /// <summary>A download appended to its file: from the file's size on, up to the size the list gives.</summary>
    class MCFileReply final : public MCCheckedReply
    {
    public:
        MCFileReply(std::ofstream& out, uint64_t at, uint64_t size,
                    const std::function<bool(std::span<const char>)>& received)
            : _Out(out), _At(at), _Size(size), _Received(received)
        {
        }

        uint64_t At() const { return _At; }

        bool Status(int status, std::string_view contentRange) override
        {
            if (status == PartStatus)
            {
                return MCHttpSource::RangeFirst(contentRange) == _At ||
                       Fail("the host sent another part of the file than the one asked for");
            }

            if (status == WholeStatus)
            {
                // The host ignored the range: the bytes already here are skipped.
                _Skip = _At;
                return true;
            }

            return status == PastEndStatus ? Fail("the hosted file is shorter than the list says") : FailStatus(status);
        }

        bool Body(std::span<const char> bytes) override
        {
            const size_t skipped = static_cast<size_t>(std::min<uint64_t>(_Skip, bytes.size()));
            _Skip -= skipped;
            bytes = bytes.subspan(skipped);

            if (bytes.empty())
            {
                return true;
            }

            if (bytes.size() > _Size - _At)
            {
                return Fail("the hosted file is longer than the list says");
            }

            _Out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));

            if (!_Out)
            {
                return Fail("the download can't be written");
            }

            _At += bytes.size();
            return _Received(bytes) || Fail(std::string(StoppedError), MCKind::Stopped);
        }

    private:
        std::ofstream& _Out;
        uint64_t _At;
        uint64_t _Size;
        uint64_t _Skip = 0;
        const std::function<bool(std::span<const char>)>& _Received;
    };

    /// <summary>A small file read whole, up to a most.</summary>
    class MCTextReply final : public MCCheckedReply
    {
    public:
        explicit MCTextReply(size_t most) : _Most(most) {}

        std::string& Text() { return _Text; }

        bool Status(int status, std::string_view) override { return status == WholeStatus || FailStatus(status); }

        bool Body(std::span<const char> bytes) override
        {
            if (bytes.size() > _Most - _Text.size())
            {
                return Fail(std::format("it's bigger than {} bytes", _Most));
            }

            _Text.append(bytes.data(), bytes.size());
            return true;
        }

    private:
        size_t _Most;
        std::string _Text;
    };

    /// <summary>What a try brought, whether or not it succeeded.</summary>
    struct MCBrought
    {
        /// <summary>Bytes of the file kept from the host (a download's, resumed from; a read's that succeeded).</summary>
        bool Kept = false;
        /// <summary>Bytes further into the file than any try before, kept or not (a read cut off past the last).</summary>
        bool Further = false;
    };

    /// <summary>
    /// The hosts a file may come from (a source's HostAt, ours 0), in the order they're tried, and where a
    /// try stands among them: which host is next, which are out for the file (a failure that won't pass), and the round
    /// under way (every host still in tried once), after which the source waits to try again.
    /// </summary>
    class MCRound
    {
    public:
        explicit MCRound(std::vector<size_t> order)
            : _Order(std::move(order)), _Out(_Order.size()), _Tried(_Order.size())
        {
        }

        size_t Host() const { return _Order[_Next]; }

        /// <summary>Whether the file has another host to go to.</summary>
        bool Several() const { return _Order.size() > 1; }

        /// <summary>Whether a host is out for the file: it answered, so the hosts aren't all out of reach.</summary>
        bool AnyOut() const { return std::ranges::contains(_Out, true); }

        /// <summary>The host tried failed: out for the file when the failure won't pass.</summary>
        /// <returns>Whether any host is left in.</returns>
        bool Failed(bool lasting)
        {
            _Tried[_Next] = true;
            _Out[_Next] = _Out[_Next] || lasting;
            return std::ranges::contains(_Out, false);
        }

        /// <summary>On to the next host still in.</summary>
        /// <returns>Whether that ends the round: every host still in has been tried since it began.</returns>
        bool Next()
        {
            do
            {
                _Next = (_Next + 1) % _Order.size();
            } while (_Out[_Next]);

            for (size_t at = 0; at < _Order.size(); ++at)
            {
                if (!_Out[at] && !_Tried[at])
                {
                    return false;
                }
            }

            std::ranges::fill(_Tried, false);
            return true;
        }

    private:
        std::vector<size_t> _Order;
        std::vector<bool> _Out;
        std::vector<bool> _Tried;
        size_t _Next = 0;
    };

    class MCSource final : public MCContentStage::MCSource
    {
    public:
        MCSource(std::vector<std::string> hosts, std::string releaseFallback, MCHttpSource::MCGetMaker makeGet,
                 std::unique_ptr<MCHttpSource::MCGet> get, std::shared_ptr<MCStopper> parent,
                 MCHttpSource::MCRetries retries, MCHttpSource::MCPick pick, MCUpdateWork::MCRetryWatch watch = {})
            : _Hosts(std::move(hosts))
            , _ReleaseFallback(std::move(releaseFallback))
            , _MakeGet(std::move(makeGet))
            , _Get(std::move(get))
            , _Stopper(std::make_shared<MCStopper>(*_Get))
            , _Parent(std::move(parent))
            , _Retries(retries)
            , _Delay(DelayOf(retries))
            , _Pick(std::move(pick))
            , _Watch(std::move(watch))
        {
            if (_Parent != nullptr)
            {
                _Parent->Adopt(_Stopper);
            }
        }

        ~MCSource() override
        {
            if (_Parent != nullptr)
            {
                _Parent->Drop(_Stopper);
            }
        }

        MCSource(const MCSource&) = delete;
        MCSource& operator=(const MCSource&) = delete;

        std::expected<void, std::string> Fetch(std::string_view name, const std::filesystem::path& to, uint64_t size,
                                               const std::function<bool(std::span<const char>)>& received) override
        {
            // A download from its first byte: no host's bytes are in it yet.
            if (std::error_code error;
                !std::filesystem::exists(to, error) || std::filesystem::file_size(to, error) == 0)
            {
                _Sent.erase(std::string(name));
            }

            return Tried(name, Order(name), [&](const std::string& host, MCBrought& brought)
                         { return FetchOnce(host, name, to, size, received, brought); });
        }

        std::expected<std::string, std::string> Read(std::string_view name, size_t most) override
        {
            std::string text;
            // The most any try has read: a slow line's read cut off past it puts off giving up.
            size_t furthest = 0;
            _Sent.erase(std::string(name));
            const auto read = Tried(name, Order(name),
                                    [&](const std::string& host, MCBrought& brought) -> std::expected<void, MCFailure>
                                    {
                                        size_t arrived = 0;
                                        auto got = ReadOnce(host, name, most, arrived);
                                        brought.Further = arrived > furthest;
                                        furthest = std::max(furthest, arrived);

                                        if (!got)
                                        {
                                            return std::unexpected(std::move(got.error()));
                                        }

                                        brought.Kept = true;
                                        text = std::move(*got);
                                        return {};
                                    });

            if (!read)
            {
                return std::unexpected(std::format("{}: {}", name, read.error()));
            }

            return text;
        }

        std::expected<MCSignedFiles, std::string> ReadSigned(std::string_view keyList, std::string_view releases,
                                                             size_t most) override
        {
            MCSignedFiles files;
            std::string_view reading = keyList;
            std::vector<size_t> hosts = {0};

            if (!_ReleaseFallback.empty())
            {
                hosts.push_back(_Hosts.size());
            }

            const auto read = Tried(keyList, std::move(hosts),
                                    [&](const std::string& host, MCBrought& brought) -> std::expected<void, MCFailure>
                                    {
                                        for (const std::string_view name : {keyList, releases})
                                        {
                                            reading = name;
                                            size_t arrived = 0;
                                            auto got = ReadOnce(host, name, most, arrived);

                                            if (!got)
                                            {
                                                return std::unexpected(std::move(got.error()));
                                            }

                                            (name == keyList ? files.KeyList : files.Releases) = std::move(*got);
                                        }

                                        brought = {.Kept = true, .Further = true};
                                        return {};
                                    });

            if (!read)
            {
                return std::unexpected(std::format("{}: {}", reading, read.error()));
            }

            return files;
        }

        void Cancel() override { _Stopper->Cancel(); }

        std::unique_ptr<MCContentStage::MCSource> Another() override
        {
            std::unique_ptr<MCHttpSource::MCGet> get = _MakeGet ? _MakeGet() : nullptr;

            if (get == nullptr)
            {
                return nullptr;
            }

            return std::make_unique<MCSource>(_Hosts, _ReleaseFallback, _MakeGet, std::move(get), _Stopper, _Retries,
                                              _Pick, _Watch);
        }

        bool HostUnreachable() const override { return _Unreachable; }
        MCHttpSource::MCUnreached Unreached() const override { return _Why; }

        void WatchRetries(MCUpdateWork::MCRetryWatch watch) override { _Watch = std::move(watch); }

        void UseMirrors(std::span<const std::string> mirrors) override
        {
            std::vector<std::string> hosts = {_Hosts.front()};

            for (const std::string& mirror : mirrors)
            {
                auto address = MCHttpSource::FolderAddress(mirror);

                if (!address)
                {
                    SDL_Log("Updates: the mirror is left out: %s", address.error().c_str());
                }
                else if (!std::ranges::contains(hosts, *address))
                {
                    hosts.push_back(std::move(*address));
                }
            }

            if (hosts != _Hosts)
            {
                SDL_Log("Updates: the content comes from %zu hosts", hosts.size());
                _Hosts = std::move(hosts);
            }
        }

        bool PassOver(std::string_view name) override
        {
            const std::string key(name);
            const auto sent = _Sent.find(key);

            // No host here sent its bytes (they were there before, or it has none): no host to pass over for it.
            if (sent == _Sent.end() || sent->second.empty())
            {
                _Sent.erase(key);
                return false;
            }

            std::set<std::string, std::less<>> passed = _PassedOver[key];
            passed.merge(sent->second);
            _Sent.erase(key);

            if (std::ranges::all_of(HostsFor(name), [&](size_t host) { return passed.contains(HostAt(host)); }))
            {
                _PassedOver.erase(key);
                return false;
            }

            _PassedOver[key] = std::move(passed);
            return true;
        }

    private:
        static std::string Url(const std::string& host, std::string_view name)
        {
            return std::format("{}/{}", host, Escaped(name));
        }

        /// <summary>A host by its place: ours 0, the mirrors, then the fallback past them.</summary>
        const std::string& HostAt(size_t host) const { return host < _Hosts.size() ? _Hosts[host] : _ReleaseFallback; }

        /// <summary>
        /// The hosts <paramref name="name"/> may come from: ours and every mirror for a mirrored file; ours alone for any
        /// other (the key list and release.json from the fallback too, together: <see cref="ReadSigned"/>).
        /// </summary>
        std::vector<size_t> HostsFor(std::string_view name) const
        {
            if (!MCHttpSource::Mirrored(name))
            {
                return {0};
            }

            std::vector<size_t> hosts(_Hosts.size());
            std::ranges::iota(hosts, size_t{0});
            return hosts;
        }

        /// <summary>The hosted file <paramref name="name"/> whole from <paramref name="host"/>, in one try.</summary>
        /// <summary>
        /// One try at reading <paramref name="name"/> whole from <paramref name="host"/>; <paramref name="arrived"/>
        /// the bytes that came, whether or not it succeeded.
        /// </summary>
        std::expected<std::string, MCFailure> ReadOnce(const std::string& host, std::string_view name, size_t most,
                                                       size_t& arrived)
        {
            MCTextReply reply(most);
            const auto got = _Get->Get(Url(host, name), 0, reply);
            arrived = reply.Text().size();

            if (reply.Failure())
            {
                return std::unexpected(*reply.Failure());
            }

            if (!got)
            {
                return std::unexpected(TransferFailure(got.error()));
            }

            return std::move(reply.Text());
        }

        /// <summary>
        /// The hosts <paramref name="name"/> is tried from, in order: those it may come from, less those passed over for
        /// it; a mirrored file's from one picked (at random without a pick) round to the one before it.
        /// </summary>
        std::vector<size_t> Order(std::string_view name)
        {
            std::vector<size_t> hosts = HostsFor(name);

            if (const auto passed = _PassedOver.find(name); passed != _PassedOver.end())
            {
                std::erase_if(hosts, [&](size_t host) { return passed->second.contains(HostAt(host)); });

                // Every host passed over (the mirrors changed since): all of them again.
                if (hosts.empty())
                {
                    _PassedOver.erase(passed);
                    hosts = HostsFor(name);
                }
            }

            if (hosts.size() > 1)
            {
                const size_t first = _Pick ? _Pick(hosts.size()) % hosts.size()
                                           : std::uniform_int_distribution<size_t>(0, hosts.size() - 1)(_Random);
                std::ranges::rotate(hosts, hosts.begin() + static_cast<std::ptrdiff_t>(first));
            }

            return hosts;
        }

        /// <summary>Tells the watch, if any, whether a file is being tried again.</summary>
        void Tell(bool retrying) const
        {
            if (_Watch)
            {
                _Watch(retrying);
            }
        }

        /// <summary>
        /// Runs <paramref name="attempt"/> (given the host to try, of <paramref name="hosts"/> in their order, and what
        /// it brought) until it succeeds. A failure moves on to the next host; one that won't pass leaves that host out
        /// for the file, which fails once every host is out. Once every host still in has failed (a round), it waits
        /// longer each time before the next round; it gives up at the end of a round once the ride-out has gone by since
        /// the file's first try or the end of the last try that brought bytes further, the tries' own time counted (the
        /// wait before the last round cut short at it). Giving up, it keeps whether the hosts were out of reach
        /// (HostUnreachable: every try of the last round, and none out for answering) and why (Unreached: the cause the
        /// round's tries agree on, else no answer); succeeding, it clears it. The
        /// watch is told each failure tried again, and the end of the tries once it succeeds or gives up.
        /// </summary>
        template <typename MCAttempt>
        std::expected<void, std::string> Tried(std::string_view name, std::vector<size_t> hosts,
                                               const MCAttempt& attempt)
        {
            using MCClock = std::chrono::steady_clock;
            MCRound round(std::move(hosts));
            size_t failed = 0;
            MCClock::time_point givesUp = MCClock::now() + _Retries.RideOut;
            bool roundUnreachable = true;
            std::optional<MCHttpSource::MCUnreached> roundWhy;
            bool told = false;
            const auto ended = [&](std::expected<void, std::string> result)
            {
                if (told)
                {
                    Tell(false);
                }

                return result;
            };

            for (;;)
            {
                if (_Stopper->Cancelled())
                {
                    return ended(std::unexpected(std::string(StoppedError)));
                }

                const std::string& host = HostAt(round.Host());
                MCBrought brought;
                const std::expected<void, MCFailure> done = attempt(host, brought);

                if (brought.Kept)
                {
                    _Sent[std::string(name)].insert(host);
                }

                if (done)
                {
                    _Unreachable = false;
                    return ended({});
                }

                if (done.error().Kind == MCKind::Stopped || _Stopper->Cancelled())
                {
                    return ended(std::unexpected(std::string(StoppedError)));
                }

                if (brought.Kept || brought.Further)
                {
                    failed = 0;
                    givesUp = MCClock::now() + _Retries.RideOut;
                }

                const bool lasting = done.error().Kind == MCKind::Lasting;
                roundUnreachable = roundUnreachable && !lasting && done.error().Unreachable;

                if (done.error().Unreachable)
                {
                    roundWhy = !roundWhy || *roundWhy == done.error().Why ? done.error().Why
                                                                          : MCHttpSource::MCUnreached::Network;
                }

                if (round.Several())
                {
                    SDL_Log("Updates: %.*s from %s: %s", static_cast<int>(name.size()), name.data(), host.c_str(),
                            done.error().Reason.c_str());
                }

                if (!round.Failed(lasting))
                {
                    _Unreachable = false;
                    return ended(std::unexpected(done.error().Reason));
                }

                // On to the next host at once.
                if (!round.Next())
                {
                    Tell(true);
                    told = true;
                    continue;
                }

                const MCClock::time_point now = MCClock::now();

                if (now >= givesUp)
                {
                    _Why = roundWhy.value_or(MCHttpSource::MCUnreached::Network);
                    _Unreachable = roundUnreachable && !round.AnyOut();
                    SDL_Log("Updates: %.*s: %s; given up, %zu tries since its last bytes",
                            static_cast<int>(name.size()), name.data(), done.error().Reason.c_str(), failed + 1);
                    return ended(std::unexpected(done.error().Reason));
                }

                // Cut short at the ride-out, so the last round starts once it's gone by.
                const std::chrono::milliseconds wait = std::max(
                    std::min(_Delay.Wait(static_cast<int32_t>(std::min<size_t>(failed++, MCRetryDelay::MostDoublings))),
                             std::chrono::ceil<std::chrono::milliseconds>(givesUp - now)),
                    ShortestRetryWait);
                roundUnreachable = true;
                roundWhy.reset();
                SDL_Log("Updates: %.*s: %s; tried again in %lld ms", static_cast<int>(name.size()), name.data(),
                        done.error().Reason.c_str(), static_cast<long long>(wait.count()));
                Tell(true);
                told = true;

                if (!_Stopper->Wait(wait))
                {
                    return ended(std::unexpected(std::string(StoppedError)));
                }
            }
        }

        /// <summary>One try at a download from <paramref name="host"/>, from the bytes already in its file on.</summary>
        std::expected<void, MCFailure> FetchOnce(const std::string& host, std::string_view name,
                                                 const std::filesystem::path& to, uint64_t size,
                                                 const std::function<bool(std::span<const char>)>& received,
                                                 MCBrought& brought)
        {
            std::error_code error;
            const uint64_t at = std::filesystem::exists(to, error) ? std::filesystem::file_size(to, error) : 0;

            if (error)
            {
                return std::unexpected(MCFailure{
                    MCKind::Lasting, std::format("{} can't be read ({})", MCFileSystem::ToUtf8(to), error.message())});
            }

            if (at >= size)
            {
                return {};
            }

            std::ofstream out(to, std::ios::binary | std::ios::app);

            if (!out)
            {
                return std::unexpected(
                    MCFailure{MCKind::Lasting, std::format("{} can't be written", MCFileSystem::ToUtf8(to))});
            }

            MCFileReply reply(out, at, size, received);
            const auto got = _Get->Get(Url(host, name), at, reply);
            out.close();
            brought.Kept = reply.At() > at;
            brought.Further = brought.Kept;

            if (reply.Failure())
            {
                return std::unexpected(*reply.Failure());
            }

            if (!got)
            {
                return std::unexpected(TransferFailure(got.error()));
            }

            if (!out)
            {
                return std::unexpected(
                    MCFailure{MCKind::Lasting, std::format("{} can't be written", MCFileSystem::ToUtf8(to))});
            }

            // The answer ended early without the transfer saying so: as a lost connection, the rest is asked for.
            if (reply.At() < size)
            {
                return std::unexpected(
                    MCFailure{.Kind = MCKind::Passing, .Reason = "the download stopped short", .Unreachable = true});
            }

            return {};
        }

        /// <summary>The hosts: ours first, then the mirrors (UseMirrors).</summary>
        std::vector<std::string> _Hosts;
        /// <summary>The other host holding the key list and release.json (none: empty).</summary>
        std::string _ReleaseFallback;
        MCHttpSource::MCGetMaker _MakeGet;
        std::unique_ptr<MCHttpSource::MCGet> _Get;
        std::shared_ptr<MCStopper> _Stopper;
        /// <summary>The source this one was made from (none: made by Make), whose Cancel reaches this one.</summary>
        std::shared_ptr<MCStopper> _Parent;
        /// <summary>The waits before each round again, and how long they ride out (MCHttpSource::RetryWaits).</summary>
        MCHttpSource::MCRetries _Retries;
        MCRetryDelay _Delay;
        /// <summary>Picks the host each file starts from (none: _Random).</summary>
        MCHttpSource::MCPick _Pick;
        std::mt19937 _Random{std::random_device{}()};
        /// <summary>Each file's hosts whose bytes are in its copy here, and those passed over for it (PassOver).</summary>
        std::map<std::string, std::set<std::string, std::less<>>, std::less<>> _Sent;
        std::map<std::string, std::set<std::string, std::less<>>, std::less<>> _PassedOver;
        /// <summary>Whether the last fetch or read given up on failed with the hosts out of reach.</summary>
        std::atomic<bool> _Unreachable = false;
        /// <summary>Why, when _Unreachable.</summary>
        std::atomic<MCHttpSource::MCUnreached> _Why = MCHttpSource::MCUnreached::Network;
        /// <summary>Told how the tries again stand (none: nothing is); the sources made from this one have it too.</summary>
        MCUpdateWork::MCRetryWatch _Watch;
    };
}

std::vector<std::chrono::milliseconds> MCHttpSource::RetryWaits(const MCRetries& retries)
{
    std::vector<std::chrono::milliseconds> waits;
    std::chrono::milliseconds waited{0};
    const MCRetryDelay delay = DelayOf(retries);

    for (int32_t tries = 0; waited < retries.RideOut; tries = std::min(tries + 1, MCRetryDelay::MostDoublings))
    {
        // As a source waits: none past the ride-out.
        const std::chrono::milliseconds wait =
            std::max(std::min(delay.Longest(tries), retries.RideOut - waited), ShortestRetryWait);
        waits.push_back(wait);
        waited += wait;
    }

    return waits;
}

std::optional<uint64_t> MCHttpSource::RangeFirst(std::string_view contentRange)
{
    if (!contentRange.starts_with(ContentRangeUnit))
    {
        return std::nullopt;
    }

    const std::string_view rest = contentRange.substr(ContentRangeUnit.size());
    uint64_t first = 0;
    const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), first);

    if (error != std::errc() || end == rest.data() || end == rest.data() + rest.size() || *end != '-')
    {
        return std::nullopt;
    }

    return first;
}

bool MCHttpSource::Mirrored(std::string_view name)
{
    return std::ranges::any_of(MirroredFolders, [&](std::string_view folder) { return name.starts_with(folder); });
}

std::expected<std::string, std::string> MCHttpSource::FolderAddress(std::string_view address)
{
    if (!SchemeAndHost(address) || address.find_first_of("?#") != std::string_view::npos)
    {
        return std::unexpected(std::format("\"{}\" isn't the address of a folder", address));
    }

    if (!Fetchable(address))
    {
        return std::unexpected(std::format("\"{}\" isn't an https address", address));
    }

    while (address.ends_with('/'))
    {
        address.remove_suffix(1);
    }

    return std::string(address);
}

std::expected<std::unique_ptr<MCContentStage::MCSource>, std::string> MCHttpSource::Make(
    std::string_view address, MCGetMaker makeGet, const MCRetries& retries, MCPick pick,
    std::string_view releaseFallback)
{
    auto folder = FolderAddress(address);

    if (!folder)
    {
        return std::unexpected(std::move(folder.error()));
    }

    auto fallback = releaseFallback.empty() ? std::string() : FolderAddress(releaseFallback);

    if (!fallback)
    {
        return std::unexpected(std::move(fallback.error()));
    }

    std::unique_ptr<MCGet> get = makeGet ? makeGet() : nullptr;

    if (get == nullptr)
    {
        return std::unexpected("this build has no transfer");
    }

    return std::make_unique<MCSource>(std::vector{std::move(*folder)}, std::move(*fallback), std::move(makeGet),
                                      std::move(get), nullptr, retries, std::move(pick));
}
