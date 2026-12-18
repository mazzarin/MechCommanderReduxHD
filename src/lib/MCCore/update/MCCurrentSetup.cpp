#include "stdafx.h"
#include "update/MCCurrentSetup.h"
#include "update/MCHttpAddress.h"
#include "update/MCUpdateJson.h"

namespace
{
    using namespace MCCurrentSetup;

    /// <summary><c>windows.json</c>'s fields, and <c>mac.json</c>'s.</summary>
    constexpr std::string_view FormatKey = "format";
    constexpr std::string_view ReleaseKey = "release";
    constexpr std::string_view SetupKey = "setup";
    constexpr std::string_view UrlsKey = "urls";
    constexpr std::string_view SizeKey = "size";
    constexpr std::string_view Sha256Key = "sha256";
    /// <summary>The most either signed file may hold.</summary>
    constexpr uint64_t MostSignedBytes = 1 << 20;
    constexpr int WholeStatus = 200;
    /// <summary>How often a wait looks whether the player has stopped it.</summary>
    constexpr std::chrono::milliseconds PauseStep(100);

    /// <summary>An answer's body handed on piece by piece, up to a most, and why it was stopped.</summary>
    class MCBodyReply final : public MCHttpSource::MCReply
    {
    public:
        using MCSink = std::function<std::expected<void, MCFailure>(std::span<const char>)>;

        MCBodyReply(uint64_t most, const MCPace& slowest, MCSink sink)
            : _Most(most), _Slowest(slowest), _Sink(std::move(sink))
        {
        }

        const std::optional<MCFailure>& Failure() const { return _Failure; }

        bool Status(int status, std::string_view /*contentRange*/) override
        {
            _Since = std::chrono::steady_clock::now();
            return status == WholeStatus ||
                   Fail({.Problem = MCProblem::Refused, .Reason = std::format("the host answered {}", status)});
        }

        bool Body(std::span<const char> bytes) override
        {
            if (bytes.size() > _Most - _Received)
            {
                return Fail({.Problem = MCProblem::NotOurs, .Reason = std::format("it's over {} bytes", _Most)});
            }

            _Received += bytes.size();
            const auto taken = _Sink(bytes);
            return (taken || Fail(taken.error())) && KeepsUp(bytes.size());
        }

    private:
        /// <summary>Whether the file comes fast enough, <paramref name="bytes"/> more of it here.</summary>
        bool KeepsUp(uint64_t bytes)
        {
            _Lately += bytes;

            if (const auto now = std::chrono::steady_clock::now(); now - _Since >= _Slowest.Within)
            {
                if (_Lately < _Slowest.Bytes)
                {
                    return Fail({.Problem = MCProblem::Unreachable,
                                 .Reason = std::format("only {} bytes came in {}", _Lately, _Slowest.Within)});
                }

                _Since = now;
                _Lately = 0;
            }

            return true;
        }

        bool Fail(MCFailure failure)
        {
            _Failure = std::move(failure);
            return false;
        }

        uint64_t _Most;
        uint64_t _Received = 0;
        MCPace _Slowest;
        /// <summary>When the pace was last looked at, and the bytes since.</summary>
        std::chrono::steady_clock::time_point _Since;
        uint64_t _Lately = 0;
        MCSink _Sink;
        std::optional<MCFailure> _Failure;
    };

    /// <summary>Gets <paramref name="url"/>, its body to <paramref name="sink"/>, at most <paramref name="most"/> bytes.</summary>
    std::expected<void, MCFailure> Get(MCHttpSource::MCGet& get, const std::string& url, uint64_t most,
                                       const MCPace& slowest, MCBodyReply::MCSink sink)
    {
        MCBodyReply reply(most, slowest, std::move(sink));
        const auto got = get.Get(url, 0, reply);

        if (reply.Failure())
        {
            return std::unexpected(*reply.Failure());
        }

        if (!got)
        {
            return std::unexpected(
                MCFailure{.Problem = got.error().Unreachable ? MCProblem::Unreachable : MCProblem::Insecure,
                          .Reason = got.error().Reason});
        }

        return {};
    }

    /// <summary>The signed file <paramref name="name"/> at <paramref name="address"/>, whole.</summary>
    std::expected<std::string, MCFailure> Read(MCHttpSource::MCGet& get, std::string_view address,
                                               std::string_view name, const MCPace& slowest)
    {
        std::string text;
        auto got = Get(get, std::format("{}/{}", address, name), MostSignedBytes, slowest,
                       [&](std::span<const char> bytes) -> std::expected<void, MCFailure>
                       {
                           text.append(bytes.data(), bytes.size());
                           return {};
                       });

        if (!got)
        {
            return std::unexpected(std::move(got.error()));
        }

        return text;
    }

    /// <summary>The setup the two files at <paramref name="address"/> name, checked.</summary>
    std::expected<MCSetup, MCFailure> Find(MCHttpSource::MCGet& get, std::string_view address, const MCFrom& from)
    {
        const auto keyList = Read(get, address, KeyListName, from.Slowest);

        if (!keyList)
        {
            return std::unexpected(keyList.error());
        }

        const auto setup = Read(get, address, ListOf(from.System).Name, from.Slowest);

        if (!setup)
        {
            return std::unexpected(setup.error());
        }

        auto checked = Check(*keyList, *setup, from.RootKeys, from.LowestKeyListIssue, from.System);

        if (!checked)
        {
            return std::unexpected(MCFailure{.Problem = MCProblem::NotOurs, .Reason = std::move(checked.error())});
        }

        return std::move(*checked);
    }

    /// <summary>
    /// Downloads <paramref name="setup"/> from <paramref name="url"/> into <paramref name="place"/>, holds it there and
    /// checks what's held: its size and hash, read back through the hold.
    /// </summary>
    std::expected<void, MCFailure> Download(MCHttpSource::MCGet& get, MCPlace& place, const MCSetup& setup,
                                            const std::string& url, const MCPace& slowest, const MCTold& told)
    {
        if (auto started = place.Start(); !started)
        {
            return started;
        }

        uint64_t done = 0;
        auto got = Get(get, url, setup.Size, slowest,
                       [&](std::span<const char> bytes) -> std::expected<void, MCFailure>
                       {
                           if (auto written = place.Write(bytes); !written)
                           {
                               return written;
                           }

                           done += bytes.size();

                           if (!told({.Done = done, .Total = setup.Size}))
                           {
                               return std::unexpected(MCFailure{.Problem = MCProblem::Stopped});
                           }

                           return {};
                       });

        if (!got)
        {
            return got;
        }

        // The answer ended early without the transfer saying so: a connection lost midway.
        if (done < setup.Size)
        {
            return std::unexpected(
                MCFailure{.Problem = MCProblem::Unreachable,
                          .Reason = std::format("the download stopped at {} of {} bytes", done, setup.Size)});
        }

        const auto held = place.Hold();

        if (!held)
        {
            return std::unexpected(held.error());
        }

        if (held->Size != setup.Size || held->Sha256 != setup.Sha256)
        {
            return std::unexpected(MCFailure{
                .Problem = MCProblem::NotOurs,
                .Reason = std::format("the setup is {} bytes, SHA-256 {}, not the {} bytes, {}, it's to be", held->Size,
                                      MCSha256::Hex(held->Sha256), setup.Size, MCSha256::Hex(setup.Sha256))});
        }

        return {};
    }

    /// <summary>Whether another address can't get past <paramref name="problem"/>: the player's stop, or this computer's.</summary>
    bool Ends(MCProblem problem)
    {
        return problem > MCProblem::NotOurs;
    }

    /// <summary>A round of the addresses that gave no setup: what went wrong, and when the first thing did.</summary>
    struct MCRoundFailure
    {
        MCFailure Failure;
        std::chrono::steady_clock::time_point Since;
    };

    /// <summary>Goes round <paramref name="from"/>'s addresses once, until the setup one of them names is held and checked.</summary>
    std::expected<MCSetup, MCRoundFailure> GoRound(MCHttpSource::MCGet& get, MCPlace& place, const MCFrom& from,
                                                   const MCTold& told)
    {
        MCFailure furthest{.Problem = MCProblem::Unreachable, .Reason = "no address to look at"};
        std::optional<std::chrono::steady_clock::time_point> since;
        const auto given = [&]
        { return std::unexpected(MCRoundFailure{furthest, since.value_or(std::chrono::steady_clock::now())}); };
        std::vector<MCSetup> tried;

        // Keeps the failure that says the most; true when no other address can get past it.
        const auto failed = [&](const MCFailure& failure)
        {
            since = since.value_or(std::chrono::steady_clock::now());
            const bool stopped = !told({});

            if (stopped || failure.Problem >= furthest.Problem)
            {
                furthest = stopped ? MCFailure{.Problem = MCProblem::Stopped} : failure;
            }

            return Ends(furthest.Problem);
        };

        for (const std::string& address : from.Addresses)
        {
            const auto setup = Find(get, address, from);

            if (!setup)
            {
                if (failed(setup.error()))
                {
                    return given();
                }

                continue;
            }

            // The same setup at the next address too: its own addresses have all failed already.
            if (std::ranges::contains(tried, *setup))
            {
                continue;
            }

            tried.push_back(*setup);

            for (const std::string& url : setup->Urls)
            {
                // One of a kind a later setup may use and this installer can't fetch is passed over.
                const auto done = MCHttpSource::Fetchable(url)
                                      ? Download(get, place, *setup, url, from.Slowest, told)
                                      : std::unexpected(MCFailure{.Problem = MCProblem::Refused,
                                                                  .Reason = std::format("{} isn't https", url)});

                if (done)
                {
                    return *setup;
                }

                if (failed(done.error()))
                {
                    return given();
                }
            }
        }

        return given();
    }

    /// <summary>Waits <paramref name="time"/>, asking as it does whether to go on.</summary>
    /// <returns>False when told to stop.</returns>
    bool Pause(std::chrono::milliseconds time, const MCTold& told)
    {
        const auto until = std::chrono::steady_clock::now() + time;

        while (told({}))
        {
            const auto left = until - std::chrono::steady_clock::now();

            if (left <= std::chrono::steady_clock::duration::zero())
            {
                return true;
            }

            std::this_thread::sleep_for(std::min<std::chrono::steady_clock::duration>(left, PauseStep));
        }

        return false;
    }
}

std::expected<MCSetup, std::string> MCCurrentSetup::ReadSetup(std::string_view payload, MCSystem system)
{
    using namespace MCUpdateJson;
    return MCUpdateJson::Read(ListOf(system).Name,
                              [&]
                              {
                                  const MCJson json = Object(payload);
                                  const MCJson& entry = Child(json, SetupKey);
                                  MCSetup setup{.Format = Format(json),
                                                .Release = Count(json, ReleaseKey),
                                                .Urls = Strings(entry, UrlsKey),
                                                .Size = Count(entry, SizeKey),
                                                .Sha256 = Digest(entry, Sha256Key)};

                                  if (setup.Urls.empty() || setup.Urls.size() > MaxUrls)
                                  {
                                      Fail("gives {} addresses for the setup (1 to {})", setup.Urls.size(), MaxUrls);
                                  }

                                  if (setup.Size == 0)
                                  {
                                      Fail("the setup's size is 0");
                                  }

                                  return setup;
                              });
}

std::string MCCurrentSetup::SetupPayload(const MCSetup& setup)
{
    return MCUpdateJson::MCJson{
        {FormatKey, setup.Format},
        {ReleaseKey, setup.Release},
        {SetupKey, {{UrlsKey, setup.Urls}, {SizeKey, setup.Size}, {Sha256Key, MCSha256::Hex(setup.Sha256)}}}}
        .dump(2);
}

std::expected<MCSetup, std::string> MCCurrentSetup::Check(std::string_view keyList, std::string_view setup,
                                                          std::span<const MCSignedFile::MCPublicKey> rootKeys,
                                                          uint64_t lowestKeyListIssue, MCSystem system)
{
    const MCList list = ListOf(system);
    const auto keyPayload = MCSignedFile::Open(keyList, MCSignedFile::KeyListType, rootKeys);

    if (!keyPayload)
    {
        return std::unexpected("the key list: " + keyPayload.error());
    }

    const auto keys = MCReleaseFile::ReadKeyList(*keyPayload);

    if (!keys)
    {
        return std::unexpected(keys.error());
    }

    if (keys->Issue < lowestKeyListIssue)
    {
        return std::unexpected(std::format("the key list is issue {}, below the lowest this installer takes, {}",
                                           keys->Issue, lowestKeyListIssue));
    }

    const auto setupPayload = MCSignedFile::Open(setup, list.Type, keys->ReleaseKeys);

    if (!setupPayload)
    {
        return std::unexpected(std::format("{}: {}", list.Name, setupPayload.error()));
    }

    auto read = ReadSetup(*setupPayload, system);

    if (read && read->Release < keys->LowestRelease)
    {
        return std::unexpected(std::format("{}'s release {} is below the key list's lowest, {}", list.Name,
                                           read->Release, keys->LowestRelease));
    }

    return read;
}

MCFrom MCCurrentSetup::BuiltIn(MCSystem system)
{
    MCFrom from{.System = system,
                .Addresses = {std::format("{}/{}", MCReleaseHosts::Downloads, WorkerFolder),
                              std::string(MCReleaseHosts::LatestRelease)},
                .LowestKeyListIssue = MCReleaseHosts::LowestKeyListIssue,
                .Waits = {std::chrono::seconds(2), std::chrono::seconds(5), std::chrono::seconds(10)}};

    for (const std::string_view text : MCReleaseHosts::RootKeys)
    {
        if (const std::optional<MCSignedFile::MCPublicKey> key = MCSignedFile::KeyFromBase64(text))
        {
            from.RootKeys.push_back(*key);
        }
    }

    return from;
}

std::string MCCurrentSetup::Line(const MCFailure& failure, MCSystem system)
{
    const bool mac = system == MCSystem::Mac;

    switch (failure.Problem)
    {
        case MCProblem::Unreachable:
            return "Can't reach the download server.\nCheck your internet connection,\nthen try again.";
        case MCProblem::Insecure:
            return std::format("Can't connect securely.\nCheck this {}'s date and time,\nthen try again.",
                               mac ? "Mac" : "PC");
        case MCProblem::Refused:
            return "The download isn't available right now.\nTry again later.";
        case MCProblem::NotOurs:
            return "The download was damaged.\nTry again.";
        case MCProblem::NoRoom:
            return "There isn't enough disk space.\nFree some up, then try again.";
        case MCProblem::NotSaved:
            return std::format("The download couldn't be saved ({}).\nTry again.", failure.Reason);
        case MCProblem::Blocked:
            return std::format("{} blocked the installer ({}).", mac ? "macOS" : "Windows", failure.Reason);
        case MCProblem::NotStarted:
            return std::format("The installer didn't start ({}).", failure.Reason);
        case MCProblem::Stopped:
            break;
    }

    return {};
}

std::expected<MCChecked, MCFailure> MCCurrentSetup::Fetch(MCHttpSource::MCGet& get, MCPlace& place, const MCFrom& from,
                                                          const MCTold& told)
{
    std::optional<std::chrono::steady_clock::time_point> firstFailed;
    std::optional<MCFailure> furthest;

    for (auto wait = from.Waits.begin();; ++wait)
    {
        const auto setup = GoRound(get, place, from, told);

        if (setup)
        {
            return MCChecked(place, *setup);
        }

        const auto& [failure, since] = setup.error();
        firstFailed = firstFailed.value_or(since);
        // A connection lost for a moment fails every address at once, and is back as soon.
        const bool passes = failure.Problem < MCProblem::NotOurs;

        if (!furthest || failure.Problem >= furthest->Problem)
        {
            furthest = failure;
        }

        if (!passes || wait == from.Waits.end() ||
            std::chrono::steady_clock::now() + *wait - *firstFailed >= from.MostWaiting)
        {
            return std::unexpected(*furthest);
        }

        if (!Pause(*wait, told))
        {
            return std::unexpected(MCFailure{.Problem = MCProblem::Stopped});
        }
    }
}

std::wstring_view MCCurrentSetup::Arguments(std::wstring_view commandLine)
{
    bool quoted = false;
    size_t at = 0;

    // The program's name ends at the first space outside quotes; a quote in it is only ever a quote.
    while (at < commandLine.size() && (quoted || (commandLine[at] != L' ' && commandLine[at] != L'\t')))
    {
        quoted = quoted != (commandLine[at] == L'"');
        at++;
    }

    return commandLine.substr(at);
}

bool MCCurrentSetup::Silent(std::wstring_view arguments)
{
    constexpr std::array<std::wstring_view, 2> Options = {L"/SILENT", L"/VERYSILENT"};
    std::wstring word;
    bool quoted = false;

    // Words end at a space outside quotes, so one in a folder's name (/DIR="C:\My /silent games") isn't an option.
    for (const wchar_t letter : arguments)
    {
        if (letter == L'"')
        {
            quoted = !quoted;
        }
        else if (quoted || letter > L' ')
        {
            word += letter >= L'a' && letter <= L'z' ? static_cast<wchar_t>(letter - L'a' + L'A') : letter;
        }
        else if (std::ranges::contains(Options, word))
        {
            return true;
        }
        else
        {
            word.clear();
        }
    }

    // The last one, its closing quote there or not.
    return std::ranges::contains(Options, word);
}

uint64_t MCCurrentSetup::Paced(uint64_t done, uint64_t total, std::chrono::steady_clock::duration shown)
{
    const uint64_t most = std::min(done, total);
    const std::chrono::duration<double> least = ShownAtLeast;

    if (shown >= least)
    {
        return most;
    }

    const double part = std::max(0.0, std::chrono::duration<double>(shown) / least);
    return std::min(most, static_cast<uint64_t>(static_cast<double>(total) * part));
}

void MCCurrentSetup::HoldUntil(std::chrono::steady_clock::time_point until, const std::function<bool()>& going)
{
    while (going() && std::chrono::steady_clock::now() < until)
    {
        std::this_thread::sleep_for(
            std::min<std::chrono::steady_clock::duration>(PauseStep, until - std::chrono::steady_clock::now()));
    }
}
