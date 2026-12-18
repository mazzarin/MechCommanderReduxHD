#include "stdafx.h"
#include "../../MCInstaller/MCSetupPlace.h"
#ifdef __APPLE__
#include "../../MCInstaller/MCSetupPlaceMac.h"

#include <sys/xattr.h>
#endif
#include "../MCHttpGet.h"
#include "MCContentFixture.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "MCTestHost.h"
#include "update/MCCurrentSetup.h"
#include "update/MCUpdateJson.h"

#include <iostream>
#include <numeric>
#include <thread>

// The shared installer (SPEC-install-and-updates.md's The shared installer): what every one already out relies on, and
// that nothing it hasn't checked ever runs.

namespace
{
    using namespace MCCurrentSetup;
    using namespace MCTestHosts;
    using MCContentFixture::KeyList;
    using MCContentFixture::KeyPair;

    constexpr std::string_view TestGroup = "mc_installer";
    constexpr size_t SetupBytes = 200'000;
    constexpr uint64_t CurrentRelease = 18;
    constexpr int Busy = 503;
    constexpr int Always = 1000;
    /// <summary>The fake transfer's pieces: a setup comes in many.</summary>
    constexpr size_t PieceBytes = 4096;
    constexpr const char* First = "https://one.example/installer/v1";
    constexpr const char* Second = "https://two.example/latest";
    constexpr const char* SetupUrl = "https://two.example/v18/MechCommander-Redux-HD-0.8.7-2800-setup.exe";
    constexpr const char* OtherSetupUrl = "https://one.example/windows/MechCommander-Redux-HD-0.8.7-2800-setup.exe";

    const MCTold GoOn = [](const MCProgress&) { return true; };

    /// <summary>A transfer of files in memory by their whole addresses: whatever isn't here can't be reached.</summary>
    class MCMemoryGet final : public MCHttpSource::MCGet
    {
    public:
        struct MCAnswer
        {
            std::string Body;
            int Status = 200;
            /// <summary>The connection is lost after this many bytes (none: the body comes whole).</summary>
            std::optional<size_t> LostAfter;
            /// <summary>The wait before each piece.</summary>
            std::chrono::milliseconds Wait{};
            /// <summary>No secure connection is made: there's no answer at all.</summary>
            bool Insecure = false;
        };

        std::expected<void, MCHttpSource::MCGetError> Get(const std::string& url, uint64_t /*from*/,
                                                          MCHttpSource::MCReply& reply) override
        {
            Asked.push_back(url);
            const auto found = Files.find(url);

            if (found == Files.end())
            {
                return std::unexpected(MCHttpSource::MCGetError{.Unreachable = true, .Reason = "no such host"});
            }

            const MCAnswer& answer = found->second;

            if (answer.Insecure)
            {
                return std::unexpected(MCHttpSource::MCGetError{.Unreachable = false, .Reason = "error 12175"});
            }

            if (!reply.Status(answer.Status, {}))
            {
                return {};
            }

            const std::string_view body =
                std::string_view(answer.Body).substr(0, answer.LostAfter.value_or(std::string::npos));

            for (size_t at = 0; at < body.size(); at += PieceBytes)
            {
                std::this_thread::sleep_for(answer.Wait);

                if (!reply.Body(body.substr(at, PieceBytes)))
                {
                    return {};
                }
            }

            if (answer.LostAfter)
            {
                return std::unexpected(MCHttpSource::MCGetError{.Unreachable = true, .Reason = "connection reset"});
            }

            return {};
        }

        size_t Times(std::string_view url) const { return static_cast<size_t>(std::ranges::count(Asked, url)); }

        std::map<std::string, MCAnswer> Files;
        std::vector<std::string> Asked;
    };

    /// <summary>A download kept in memory, and what it ran: only what's held and was checked there, as the real one.</summary>
    class MCMemoryPlace final : public MCPlace
    {
    public:
        std::expected<void, MCFailure> Start() override
        {
            Held = false;
            Bytes.clear();
            ++Started;
            return {};
        }

        std::expected<void, MCFailure> Write(std::span<const char> bytes) override
        {
            REQUIRE(!Held);

            if (WriteFails)
            {
                return std::unexpected(*WriteFails);
            }

            Bytes.append(bytes.data(), bytes.size());
            return {};
        }

        std::expected<MCHeld, MCFailure> Hold() override
        {
            if (BeforeHeld)
            {
                BeforeHeld(Bytes);
            }

            Held = true;
            return MCHeld{.Size = Bytes.size(), .Sha256 = MCSha256::Of(Bytes)};
        }

        void Run(const MCChecked& checked)
        {
            REQUIRE(Held);
            REQUIRE(checked.In(*this));
            Ran.push_back(Bytes);
        }

        std::string Bytes;
        bool Held = false;
        int Started = 0;
        std::optional<MCFailure> WriteFails;
        /// <summary>Another program's chance at the file, between its last byte and the hold.</summary>
        std::function<void(std::string&)> BeforeHeld;
        std::vector<std::string> Ran;
    };

    /// <summary>Two hosts with the current release as the release script lays it out, and an installer that trusts its root.</summary>
    struct MCShared
    {
        MCShared()
        {
            for (const std::string_view address : {First, Second})
            {
                Put(address, KeyListName, KeyList(Root, 1, {Release.Public}));
                Put(address, SetupName, Windows());
            }

            Get.Files[SetupUrl] = {Setup};
            Get.Files[OtherSetupUrl] = {Setup};
        }

        void Put(std::string_view address, std::string_view name, std::string text)
        {
            Get.Files[std::format("{}/{}", address, name)] = {std::move(text)};
        }

        /// <summary>windows.json naming the setup, signed by the release key, changed first by <paramref name="change"/>.</summary>
        std::string Windows(const std::function<void(MCSetup&)>& change = {}) const
        {
            MCSetup setup{.Format = 1,
                          .Release = CurrentRelease,
                          .Urls = {SetupUrl, OtherSetupUrl},
                          .Size = Setup.size(),
                          .Sha256 = MCSha256::Of(Setup)};

            if (change)
            {
                change(setup);
            }

            return Release.Envelope(SetupType, SetupPayload(setup));
        }

        /// <summary>windows.json changed at both addresses.</summary>
        void PutWindows(const std::string& text)
        {
            Put(First, SetupName, text);
            Put(Second, SetupName, text);
        }

        /// <summary>The installer's run: what it fetched and checked runs, and nothing else can.</summary>
        std::expected<void, MCFailure> Install(const MCTold& told = GoOn)
        {
            const auto checked = Fetch(Get, Place, From, told);

            if (!checked)
            {
                return std::unexpected(checked.error());
            }

            Place.Run(*checked);
            return {};
        }

        /// <summary>The problem it stops at, nothing having run.</summary>
        MCProblem Refused(const MCTold& told = GoOn)
        {
            const auto done = Install(told);
            CHECK(!done.has_value());
            CHECK(Place.Ran.empty());
            return done ? MCProblem::Stopped : done.error().Problem;
        }

        KeyPair Root{1};
        KeyPair Release{2};
        KeyPair Stranger{3};
        std::string Setup = MCTestHosts::Bytes(SetupBytes);
        MCMemoryGet Get;
        MCMemoryPlace Place;
        MCFrom From{.Addresses = {First, Second}, .RootKeys = {Root.Public}};
    };

    std::string Replaced(std::string text, std::string_view from, std::string_view to)
    {
        const size_t at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    }
}

TEST_CASE("installer: what every installer already out relies on hasn't changed")
{
    // An installer shared once is used for years: a name, an address, a key or a format changed here strands it.
    const MCFrom from = BuiltIn(MCSystem::Windows);
    CHECK(from.System == MCSystem::Windows);
    REQUIRE_EQ(from.Addresses.size(), size_t{2});
    CHECK_EQ(from.Addresses[0], std::string("https://mechcommander-redux-downloads.mazzarin.workers.dev/installer/v1"));
    CHECK_EQ(from.Addresses[1],
             std::string("https://github.com/mazzarin/MechCommanderReduxHD/releases/latest/download"));
    REQUIRE_EQ(from.RootKeys.size(), size_t{1});
    CHECK_EQ(MCUpdateJson::ToBase64(from.RootKeys[0]), std::string("XRHmDBox9rew2PKwZEWSV7OygkHBplwIC4Ugl1Dvll0="));
    // The key list in force since release 1: an installer takes none older than the one it was built with.
    CHECK(from.LowestKeyListIssue >= 1);
    // A few seconds without a connection never reach the player, and the waits for it are all used.
    CHECK(!from.Waits.empty());
    CHECK(std::accumulate(from.Waits.begin(), from.Waits.end(), std::chrono::milliseconds(0)) < from.MostWaiting);
    CHECK_EQ(std::string(KeyListName), std::string("keys.json"));
    CHECK_EQ(std::string(SetupName), std::string("windows.json"));
    CHECK_EQ(std::string(SetupType), std::string("application/vnd.mechcommander-redux.windows+json"));
    CHECK_EQ(std::string(MCSignedFile::KeyListType), std::string("application/vnd.mechcommander-redux.keys+json"));
    CHECK_EQ(std::string(MCReleaseHosts::DownloadPage),
             std::string("https://github.com/mazzarin/MechCommanderReduxHD/releases/latest"));

    // The Mac's: the same addresses, keys and waits, its own file.
    const MCFrom mac = BuiltIn(MCSystem::Mac);
    CHECK(mac.System == MCSystem::Mac);
    CHECK(mac.Addresses == from.Addresses);
    CHECK(mac.RootKeys == from.RootKeys);
    CHECK_EQ(mac.LowestKeyListIssue, from.LowestKeyListIssue);
    CHECK(mac.Waits == from.Waits);
    CHECK_EQ(std::string(MacSetupName), std::string("mac.json"));
    CHECK_EQ(std::string(MacSetupType), std::string("application/vnd.mechcommander-redux.mac+json"));
    CHECK_EQ(std::string(ListOf(MCSystem::Mac).Name), std::string(MacSetupName));
    CHECK_EQ(std::string(ListOf(MCSystem::Windows).Type), std::string(SetupType));
}

TEST_CASE("installer: the Mac's reads mac.json alone, and nothing signed for Windows passes for it")
{
    MCShared shared;
    shared.From.System = MCSystem::Mac;
    // Windows' file alone, at both addresses: nothing for the Mac (the fake transfer can't reach what isn't there).
    CHECK(shared.Refused() == MCProblem::Unreachable);

    // Windows' file under the Mac's name, and the Mac's type over Windows' name: neither passes.
    shared.Put(First, MacSetupName, shared.Windows());
    shared.Put(Second, MacSetupName, shared.Windows());
    CHECK(shared.Refused() == MCProblem::NotOurs);

    MCSetup named{.Format = 1,
                  .Release = CurrentRelease,
                  .Urls = {SetupUrl},
                  .Size = shared.Setup.size(),
                  .Sha256 = MCSha256::Of(shared.Setup)};
    const std::string signedForMac = shared.Release.Envelope(MacSetupType, SetupPayload(named));
    shared.Put(First, MacSetupName, signedForMac);
    shared.Put(Second, MacSetupName, signedForMac);
    REQUIRE(shared.Install().has_value());
    REQUIRE_EQ(shared.Place.Ran.size(), size_t{1});
    CHECK(shared.Place.Ran[0] == shared.Setup);
    CHECK(std::ranges::none_of(shared.Get.Asked, [](const std::string& url) { return url.ends_with("windows.json"); }));

    // A Windows installer, given only the Mac's file, takes nothing.
    MCShared windows;
    windows.PutWindows(signedForMac);
    CHECK(windows.Refused() == MCProblem::NotOurs);
}

TEST_CASE("installer: windows.json is read as first written, with whatever is added to it; what it can't be is refused")
{
    const std::string sha256(64, 'a');
    const std::string first = std::format(
        R"({{"format": 1, "release": 18, "setup": {{"urls": ["https://a.example/s.exe"], "size": 25376812, "sha256": "{}"}}}})",
        sha256);
    const auto read = ReadSetup(first);
    REQUIRE(read.has_value());
    CHECK_EQ(read->Release, uint64_t{18});
    CHECK_EQ(read->Size, uint64_t{25376812});
    CHECK_EQ(read->Urls, std::vector<std::string>{"https://a.example/s.exe"});
    CHECK_EQ(MCSha256::Hex(read->Sha256), sha256);
    CHECK(ReadSetup(SetupPayload(*read)) == *read);

    const std::string added = Replaced(Replaced(first, R"("size")", R"("arguments": ["/NEW"], "size")"),
                                       R"("format": 1)", R"("format": 2, "arm64": {"urls": []})");
    const auto later = ReadSetup(added);
    REQUIRE(later.has_value());
    CHECK(later->Urls == read->Urls);

    const std::string seventeen = [&]
    {
        std::string urls = R"("https://a.example/s.exe")";

        for (size_t url = 1; url <= MaxUrls; ++url)
        {
            urls += R"(, "https://a.example/s.exe")";
        }

        return Replaced(first, R"("https://a.example/s.exe")", urls);
    }();

    for (const std::string& wrong :
         {std::string("hello"), std::string("[]"), Replaced(first, R"("format": 1, )", ""),
          Replaced(first, R"("format": 1)", R"("format": 0)"),
          Replaced(first, R"("release": 18)", R"("release": "18")"),
          Replaced(first, R"(["https://a.example/s.exe"])", "[]"),
          Replaced(first, R"(["https://a.example/s.exe"])", "[7]"), Replaced(first, "25376812", "0"),
          Replaced(first, "25376812", "-1"), Replaced(first, "25376812", "1.5"),
          Replaced(first, sha256, sha256.substr(1)), Replaced(first, sha256, std::string(64, 'g')), seventeen})
    {
        CHECK(!ReadSetup(wrong).has_value());
    }
}

TEST_CASE("installer: the current setup is downloaded, checked and run once; its progress goes up to its size")
{
    MCShared shared;
    std::vector<uint64_t> done;
    const auto installed = shared.Install(
        [&](const MCProgress& progress)
        {
            CHECK_EQ(progress.Total, uint64_t{SetupBytes});
            done.push_back(progress.Done);
            return true;
        });
    CHECK(installed.has_value());
    REQUIRE_EQ(shared.Place.Ran.size(), size_t{1});
    CHECK(shared.Place.Ran[0] == shared.Setup);
    CHECK(std::ranges::is_sorted(done));
    REQUIRE(!done.empty());
    CHECK_EQ(done.back(), uint64_t{SetupBytes});
    // The first address answered: the second wasn't asked for its files.
    CHECK_EQ(shared.Get.Times(std::format("{}/{}", Second, KeyListName)), size_t{0});
}

TEST_CASE("installer: an address or a download that fails passes to the next, each kind of failure")
{
    const auto installs = [](const std::function<void(MCShared&)>& breakIt)
    {
        MCShared shared;
        breakIt(shared);
        const auto done = shared.Install();
        CHECK(done.has_value());
        REQUIRE_EQ(shared.Place.Ran.size(), size_t{1});
        CHECK(shared.Place.Ran[0] == shared.Setup);
    };

    const std::string firstKeys = std::format("{}/{}", First, KeyListName);
    const std::string firstWindows = std::format("{}/{}", First, SetupName);

    // The first address: out of reach, without a file, answering with something else, or with a file too long.
    installs([&](MCShared& shared) { shared.Get.Files.erase(firstKeys); });
    installs([&](MCShared& shared) { shared.Get.Files.erase(firstWindows); });
    installs([&](MCShared& shared) { shared.Get.Files[firstKeys] = {"", 404}; });
    installs([&](MCShared& shared) { shared.Get.Files[firstWindows] = {"", Busy}; });
    installs([&](MCShared& shared) { shared.Get.Files[firstKeys] = {"<html>Sign in to the Wi-Fi</html>"}; });
    installs([&](MCShared& shared) { shared.Get.Files[firstWindows] = {std::string(2 << 20, '{')}; });
    installs([&](MCShared& shared) { shared.Get.Files[firstWindows] = {shared.Stranger.Envelope(SetupType, "{}")}; });

    // The setup's first address: out of reach, gone, cut off, other bytes, too many.
    installs([](MCShared& shared) { shared.Get.Files.erase(SetupUrl); });
    installs([](MCShared& shared) { shared.Get.Files[SetupUrl] = {"", 404}; });
    installs([](MCShared& shared) { shared.Get.Files[SetupUrl].LostAfter = SetupBytes / 2; });
    installs([](MCShared& shared) { shared.Get.Files[SetupUrl].Body.resize(SetupBytes / 2); });
    installs([](MCShared& shared) { shared.Get.Files[SetupUrl].Body[SetupBytes / 2] ^= 1; });
    installs([](MCShared& shared) { shared.Get.Files[SetupUrl].Body += "more"; });

    // An address this installer can't fetch from (one a later release gives) is passed over, never asked.
    MCShared later;
    later.PutWindows(later.Windows([](MCSetup& setup)
                                   { setup.Urls = {"http://one.example/s.exe", "magnet:?xt=urn:btih:0", SetupUrl}; }));
    CHECK(later.Install().has_value());
    CHECK_EQ(later.Get.Times("http://one.example/s.exe"), size_t{0});
    CHECK_EQ(later.Get.Times("magnet:?xt=urn:btih:0"), size_t{0});
}

TEST_CASE("installer: a download that only trickles in passes to the next address")
{
    MCShared shared;
    // Its pieces take twice as long as it has for most of them; the other address's come at once.
    constexpr std::chrono::milliseconds Within(250);
    shared.From.Slowest = {.Bytes = SetupBytes * 3 / 4, .Within = Within};
    shared.Get.Files[SetupUrl].Wait = 2 * Within / (SetupBytes / PieceBytes);
    CHECK(shared.Install().has_value());
    CHECK_EQ(shared.Get.Times(SetupUrl), size_t{1});
    CHECK_EQ(shared.Get.Times(OtherSetupUrl), size_t{1});
    REQUIRE_EQ(shared.Place.Ran.size(), size_t{1});
    CHECK(shared.Place.Ran[0] == shared.Setup);

    // So is a signed file's; with every address like it, the host is told as out of reach.
    MCShared all;
    all.From.Slowest = {.Bytes = SetupBytes, .Within = std::chrono::milliseconds(1)};

    for (auto& [url, answer] : all.Get.Files)
    {
        answer.Wait = 2 * all.From.Slowest.Within;
    }

    CHECK(all.Refused() == MCProblem::Unreachable);
    CHECK_EQ(all.Get.Times(SetupUrl), size_t{0});
}

TEST_CASE("installer: a connection lost for a moment is waited for; what a wait can't mend isn't")
{
    const std::string firstKeys = std::format("{}/{}", First, KeyListName);
    const std::string secondKeys = std::format("{}/{}", Second, KeyListName);
    const std::vector waits(2, std::chrono::milliseconds(1));

    // Nothing answers until both addresses have failed twice: the third time round it's all back.
    MCShared shared;
    shared.From.Waits = waits;
    const auto all = std::exchange(shared.Get.Files, {});
    CHECK(shared
              .Install(
                  [&](const MCProgress&)
                  {
                      if (shared.Get.Times(secondKeys) == 2)
                      {
                          shared.Get.Files = all;
                      }

                      return true;
                  })
              .has_value());
    REQUIRE_EQ(shared.Place.Ran.size(), size_t{1});
    CHECK(shared.Place.Ran[0] == shared.Setup);
    CHECK_EQ(shared.Get.Times(firstKeys), size_t{3});

    // Never back: told once every wait is over.
    MCShared gone;
    gone.From.Waits = waits;
    gone.Get.Files.clear();
    CHECK(gone.Refused() == MCProblem::Unreachable);
    CHECK_EQ(gone.Get.Times(secondKeys), waits.size() + 1);

    // Stopped in a wait, however long: at once.
    MCShared stopped;
    stopped.From.Waits = {std::chrono::hours(1)};
    stopped.From.MostWaiting = 2 * stopped.From.Waits[0];
    stopped.Get.Files.clear();
    CHECK(stopped.Refused([&, asked = 0](const MCProgress&) mutable
                          { return stopped.Get.Times(secondKeys) == 0 || ++asked < 3; }) == MCProblem::Stopped);
    CHECK_EQ(stopped.Get.Times(firstKeys), size_t{1});

    // Another setup than the one named stays another: it isn't downloaded over and over.
    MCShared other;
    other.From.Waits = waits;
    other.Get.Files[SetupUrl].Body[0] ^= 1;
    other.Get.Files[OtherSetupUrl].Body[0] ^= 1;
    CHECK(other.Refused() == MCProblem::NotOurs);
    CHECK_EQ(other.Get.Times(SetupUrl), size_t{1});

    // Nor is a network that takes its time to fail gone round again: the second address alone has had the wait.
    MCShared slow;
    slow.From.Waits = waits;
    slow.From.Slowest = {.Bytes = SetupBytes, .Within = std::chrono::milliseconds(1)};
    slow.From.MostWaiting = std::chrono::milliseconds(1);

    for (auto& [url, answer] : slow.Get.Files)
    {
        answer.Wait = 2 * slow.From.MostWaiting;
    }

    CHECK(slow.Refused() == MCProblem::Unreachable);
    CHECK_EQ(slow.Get.Times(firstKeys), size_t{1});

    // The time is from the first failure of all, and a round that would start past it isn't waited for.
    MCShared used;
    used.From.Waits.assign(2, std::chrono::seconds(1));
    used.From.MostWaiting = std::chrono::milliseconds(1500);
    used.Get.Files.clear();
    CHECK(used.Refused() == MCProblem::Unreachable);
    CHECK_EQ(used.Get.Times(firstKeys), size_t{2});

    // Of all the rounds' failures the furthest is told, as of one round's.
    MCShared told;
    told.From.Waits = waits;

    for (auto& [url, answer] : told.Get.Files)
    {
        answer.Insecure = true;
    }

    CHECK(told.Refused(
              [&](const MCProgress&)
              {
                  if (told.Get.Times(secondKeys) == 1)
                  {
                      told.Get.Files.clear();
                  }

                  return true;
              }) == MCProblem::Insecure);
    CHECK_EQ(told.Get.Times(secondKeys), waits.size() + 1);
}

TEST_CASE("installer: no secure connection is told apart from no connection")
{
    MCShared shared;

    for (auto& [url, answer] : shared.Get.Files)
    {
        answer.Insecure = true;
    }

    CHECK(shared.Refused() == MCProblem::Insecure);
    // One address only out of reach: the line that helps more is shown, whichever came first.
    shared.Get.Files.erase(std::format("{}/{}", Second, KeyListName));
    CHECK(shared.Refused() == MCProblem::Insecure);
}

TEST_CASE("installer: nothing unchecked runs: a wrong key, type, release, size or hash, at every address")
{
    const auto refused = [](const std::function<void(MCShared&)>& breakIt)
    {
        MCShared shared;
        breakIt(shared);
        return shared.Refused();
    };

    const auto keys = [](MCShared& shared, const std::string& text)
    {
        shared.Put(First, KeyListName, text);
        shared.Put(Second, KeyListName, text);
    };

    // The key list: another root's, the release key's own, a release file passed off as one, a changed byte.
    CHECK(refused([&](MCShared& shared) { keys(shared, KeyList(shared.Stranger, 1, {shared.Release.Public})); }) ==
          MCProblem::NotOurs);
    CHECK(refused([&](MCShared& shared) { keys(shared, KeyList(shared.Release, 1, {shared.Release.Public})); }) ==
          MCProblem::NotOurs);
    CHECK(refused(
              [&](MCShared& shared)
              {
                  keys(shared,
                       shared.Root.Envelope(MCSignedFile::ReleaseType,
                                            MCReleaseFile::KeyListPayload(
                                                {.Format = 1, .Issue = 1, .ReleaseKeys = {shared.Release.Public}})));
              }) == MCProblem::NotOurs);
    // A key the list no longer names.
    CHECK(refused([&](MCShared& shared) { keys(shared, KeyList(shared.Root, 2, {shared.Stranger.Public})); }) ==
          MCProblem::NotOurs);
    // A release below the list's lowest; at it, it's taken.
    CHECK(refused([&](MCShared& shared)
                  { keys(shared, KeyList(shared.Root, 2, {shared.Release.Public}, CurrentRelease + 1)); }) ==
          MCProblem::NotOurs);
    MCShared lowest;
    keys(lowest, KeyList(lowest.Root, 2, {lowest.Release.Public}, CurrentRelease));
    CHECK(lowest.Install().has_value());

    // A list older than the installer's floor, which would bring back a key or a release taken out since; one at it.
    CHECK(refused([](MCShared& shared) { shared.From.LowestKeyListIssue = 2; }) == MCProblem::NotOurs);
    lowest.From.LowestKeyListIssue = 2;
    CHECK(lowest.Install().has_value());

    // windows.json: another key's, the root's, unsigned, or of another type (release.json's, signed by the right key).
    CHECK(refused(
              [](MCShared& shared)
              {
                  const std::string payload = SetupPayload({.Format = 1,
                                                            .Release = CurrentRelease,
                                                            .Urls = {SetupUrl},
                                                            .Size = SetupBytes,
                                                            .Sha256 = MCSha256::Of(shared.Setup)});
                  shared.Put(First, SetupName, shared.Stranger.Envelope(SetupType, payload));
                  shared.Put(Second, SetupName, shared.Root.Envelope(SetupType, payload));
              }) == MCProblem::NotOurs);
    CHECK(refused(
              [](MCShared& shared)
              {
                  const std::string payload = SetupPayload({.Format = 1,
                                                            .Release = CurrentRelease,
                                                            .Urls = {SetupUrl},
                                                            .Size = SetupBytes,
                                                            .Sha256 = MCSha256::Of(shared.Setup)});
                  const std::string typed = shared.Release.Envelope(MCSignedFile::ReleaseType, payload);
                  shared.Put(First, SetupName, typed);
                  // Relabelled, the signature no longer holds: the type is signed too.
                  shared.Put(Second, SetupName, Replaced(typed, MCSignedFile::ReleaseType, SetupType));
              }) == MCProblem::NotOurs);

    // The setup, everywhere: another of the same size, one longer or shorter than signed, or not the hash signed.
    const auto setups = [](MCShared& shared, const std::string& bytes)
    {
        shared.Get.Files[SetupUrl] = {bytes};
        shared.Get.Files[OtherSetupUrl] = {bytes};
    };

    CHECK(refused(
              [&](MCShared& shared)
              {
                  std::string other = shared.Setup;
                  other.back() ^= 1;
                  setups(shared, other);
              }) == MCProblem::NotOurs);
    CHECK(refused([&](MCShared& shared) { setups(shared, shared.Setup + '\0'); }) == MCProblem::NotOurs);
    CHECK(refused([&](MCShared& shared) { setups(shared, shared.Setup.substr(1)); }) == MCProblem::Unreachable);
    CHECK(refused([](MCShared& shared) { shared.PutWindows(shared.Windows([](MCSetup& setup) { --setup.Size; })); }) ==
          MCProblem::NotOurs);
    CHECK(refused([](MCShared& shared)
                  { shared.PutWindows(shared.Windows([](MCSetup& setup) { setup.Sha256[0] ^= 1; })); }) ==
          MCProblem::NotOurs);

    // Changed on the disk after its last byte, before it was held: what's held is what's checked.
    CHECK(refused([](MCShared& shared) { shared.Place.BeforeHeld = [](std::string& bytes) { bytes[0] ^= 1; }; }) ==
          MCProblem::NotOurs);

    // No keys at all: nothing is trusted.
    CHECK(refused([](MCShared& shared) { shared.From.RootKeys.clear(); }) == MCProblem::NotOurs);
}

TEST_CASE(
    "installer: of several failures the one that says the most is told; this computer's own end it; a stop stops it")
{
    // Both out of reach; then one that answers, and one whose files aren't ours.
    MCShared shared;
    shared.Get.Files.clear();
    CHECK(shared.Refused() == MCProblem::Unreachable);
    shared.Put(First, KeyListName, "not ours");
    shared.Put(First, SetupName, "nor this");
    CHECK(shared.Refused() == MCProblem::NotOurs);
    shared.Get.Files[std::format("{}/{}", First, KeyListName)] = {"", 404};
    CHECK(shared.Refused() == MCProblem::Refused);

    // The setup nowhere: each of its addresses asked once, though both hosts name it.
    MCShared gone;
    gone.Get.Files[SetupUrl] = {"", 404};
    gone.Get.Files[OtherSetupUrl] = {"", 404};
    CHECK(gone.Refused() == MCProblem::Refused);
    CHECK_EQ(gone.Get.Times(SetupUrl), size_t{1});
    CHECK_EQ(gone.Get.Times(OtherSetupUrl), size_t{1});

    // A full disk is full from every address: no other is asked.
    MCShared full;
    full.Place.WriteFails = MCFailure{.Problem = MCProblem::NoRoom, .Reason = "error 112"};
    CHECK(full.Refused() == MCProblem::NoRoom);
    CHECK_EQ(full.Get.Times(OtherSetupUrl), size_t{0});

    // Stopped midway, and stopped where an address fails: nothing more is asked.
    MCShared stopped;
    CHECK(stopped.Refused([](const MCProgress& progress) { return progress.Done < SetupBytes / 2; }) ==
          MCProblem::Stopped);
    CHECK_EQ(stopped.Get.Times(OtherSetupUrl), size_t{0});
    MCShared before;
    before.Get.Files.clear();
    CHECK(before.Refused([](const MCProgress&) { return false; }) == MCProblem::Stopped);
    CHECK_EQ(before.Get.Asked.size(), size_t{1});
}

TEST_CASE("installer: each failure says what to do, on a line of its own")
{
    const auto line = [](MCProblem problem, MCSystem system = MCSystem::Windows)
    { return Line({.Problem = problem, .Reason = "error 5"}, system); };
    CHECK_EQ(line(MCProblem::Unreachable),
             std::string("Can't reach the download server.\nCheck your internet connection,\nthen try again."));
    CHECK_EQ(line(MCProblem::Refused), std::string("The download isn't available right now.\nTry again later."));
    CHECK_EQ(line(MCProblem::NotOurs), std::string("The download was damaged.\nTry again."));
    CHECK_EQ(line(MCProblem::Insecure),
             std::string("Can't connect securely.\nCheck this PC's date and time,\nthen try again."));
    CHECK_EQ(line(MCProblem::NoRoom), std::string("There isn't enough disk space.\nFree some up, then try again."));
    CHECK_EQ(line(MCProblem::NotSaved), std::string("The download couldn't be saved (error 5).\nTry again."));
    CHECK_EQ(line(MCProblem::Blocked), std::string("Windows blocked the installer (error 5)."));
    CHECK_EQ(line(MCProblem::NotStarted), std::string("The installer didn't start (error 5)."));
    CHECK_EQ(line(MCProblem::Stopped), std::string());

    // The Mac's names its own system; the rest are the same words.
    CHECK_EQ(line(MCProblem::Insecure, MCSystem::Mac),
             std::string("Can't connect securely.\nCheck this Mac's date and time,\nthen try again."));
    CHECK_EQ(line(MCProblem::Blocked, MCSystem::Mac), std::string("macOS blocked the installer (error 5)."));

    for (const MCProblem problem : {MCProblem::Unreachable, MCProblem::Refused, MCProblem::NotOurs, MCProblem::NoRoom,
                                    MCProblem::NotSaved, MCProblem::NotStarted, MCProblem::Stopped})
    {
        CHECK_EQ(line(problem, MCSystem::Mac), line(problem));
    }
}

TEST_CASE(
    "installer: its window is up at least ShownAtLeast: the bar paced to it, the handover held, a cancel ends that")
{
    using namespace std::chrono_literals;
    constexpr uint64_t Total = 1000;
    constexpr auto Half = ShownAtLeast / 2;
    constexpr auto Held = 200ms;
    constexpr auto CancelAfter = 50ms;
    constexpr auto Soon = 1s;

    CHECK_EQ(Paced(Total, Total, 0s), 0);
    CHECK_EQ(Paced(Total, Total, Half), Total / 2);
    // A download behind the pace shows as it is.
    CHECK_EQ(Paced(Total / 4, Total, Half), Total / 4);
    CHECK_EQ(Paced(Total, Total, ShownAtLeast), Total);
    CHECK_EQ(Paced(Total + 1, Total, 1h), Total);
    CHECK_EQ(Paced(0, 0, 0s), 0);

    const auto start = std::chrono::steady_clock::now();
    HoldUntil(start + Held, [] { return true; });
    CHECK(std::chrono::steady_clock::now() - start >= Held);

    std::atomic<bool> going = true;
    std::thread canceller(
        [&going, CancelAfter]
        {
            std::this_thread::sleep_for(CancelAfter);
            going = false;
        });
    const auto cancelled = std::chrono::steady_clock::now();
    HoldUntil(cancelled + 1h, [&going] { return going.load(); });
    canceller.join();
    CHECK(std::chrono::steady_clock::now() - cancelled < Soon);

    // A time long past, a silent install's, holds nothing.
    const auto silent = std::chrono::steady_clock::now();
    HoldUntil(std::chrono::steady_clock::time_point{} + ShownAtLeast, [] { return true; });
    CHECK(std::chrono::steady_clock::now() - silent < Held);
}

TEST_CASE("installer: its command line goes to the setup as it is, options it doesn't know with it")
{
    const auto arguments = [](std::wstring_view line) { return std::wstring(Arguments(line)); };
    CHECK(arguments(L"\"C:\\My Files\\Setup.exe\" /VERYSILENT /DIR=\"D:\\a b\"  /NEWOPTION=\"x \\\"y\\\"\" ") ==
          L" /VERYSILENT /DIR=\"D:\\a b\"  /NEWOPTION=\"x \\\"y\\\"\" ");
    CHECK(arguments(L"C:\\Setup.exe\t/LOG") == L"\t/LOG");
    CHECK(arguments(L"C:\\\"My Files\"\\Setup.exe /LOG") == L" /LOG");
    CHECK(arguments(L"Setup.exe") == L"");
    CHECK(arguments(L"\"Setup.exe\"") == L"");
    CHECK(arguments(L"\"Setup.exe") == L"");
    CHECK(arguments(L"") == L"");
}

TEST_CASE("installer: a silent install is told by its options alone, wherever they are and however they're written")
{
    for (const std::wstring_view silent :
         {L" /VERYSILENT", L" /silent", L" /SUPPRESSMSGBOXES /VerySilent /NORESTART", L" \"/SILENT\"",
          L" /DIR=\"C:\\My Games\\Redux\" /SILENT", L"\t/SP-\t/SILENT\t/HD=NO", L" \"/SILENT"})
    {
        CHECK(Silent(silent));
    }

    for (const std::wstring_view asked : {L"", L" ", L" /SP- /HD=NO", L" /SILENTLY", L" /NOTSILENT", L" SILENT",
                                          L" /SILENT=1", L" /DIR=\"C:\\My /SILENT games\"", L" /LOG=/SILENT"})
    {
        CHECK(!Silent(asked));
    }
}

TEST_CASE("installer: over this platform's transfer: a dead first host, GitHub's redirects, a cut-off and a stop")
{
    const KeyPair root(1);
    const KeyPair release(2);
    const std::string setup = Bytes(SetupBytes);
    MCTestHost assets({{"setup.exe", setup}});
    MCSetup named{.Format = 1,
                  .Release = CurrentRelease,
                  .Urls = {assets.Address() + "setup.exe"},
                  .Size = setup.size(),
                  .Sha256 = MCSha256::Of(setup)};
    const std::string keyList = KeyList(root, 1, {release.Public});
    MCTestHost tagged({{"keys.json", keyList}, {"windows.json", release.Envelope(SetupType, SetupPayload(named))}});
    MCTestHost latest({});

    for (const std::string_view name : {KeyListName, SetupName})
    {
        latest.Redirect(std::string(name), tagged.Address() + std::string(name));
    }

    const auto folder = [](const MCTestHost& host)
    {
        std::string address = host.Address();
        address.pop_back();
        return address;
    };

    const std::string dead = std::format("http://127.0.0.1:{}/installer/v1", ClosedPort());
    const MCFrom from{.Addresses = {dead, folder(latest)}, .RootKeys = {root.Public}};
    const std::unique_ptr<MCHttpSource::MCGet> get = MCMakeHttpGet();
    REQUIRE(get != nullptr);

    MCMemoryPlace place;
    const auto checked = Fetch(*get, place, from, GoOn);
    REQUIRE(checked.has_value());
    place.Run(*checked);
    CHECK(place.Ran.back() == setup);
    CHECK_EQ(checked->Setup().Release, CurrentRelease);

    // Cut off, it's asked for again whole at the next address given.
    named.Urls = {tagged.Address() + "gone.exe", assets.Address() + "setup.exe", assets.Address() + "setup.exe"};
    MCTestHost cut({{"keys.json", keyList}, {"windows.json", release.Envelope(SetupType, SetupPayload(named))}});
    assets.CutAfter(SetupBytes / 2);
    MCMemoryPlace again;
    const auto second = Fetch(*get, again, {.Addresses = {folder(cut)}, .RootKeys = {root.Public}},
                              [&, passed = uint64_t{0}](const MCProgress& progress) mutable
                              {
                                  if (progress.Done > passed)
                                  {
                                      assets.Passed(progress.Done - passed);
                                  }

                                  passed = progress.Done;
                                  return true;
                              });
    CHECK(second.has_value());
    CHECK(again.Bytes == setup);
    CHECK_EQ(again.Started, 3);

    // Busy everywhere, then out of reach.
    tagged.FailNext(Busy, Always);
    MCMemoryPlace none;
    CHECK(Fetch(*get, none, from, GoOn).error_or(MCFailure{}).Problem == MCProblem::Refused);
    const MCFrom nowhere{.Addresses = {dead}, .RootKeys = {root.Public}};
    const auto unreachable = Fetch(*get, none, nowhere, GoOn);
    REQUIRE(!unreachable.has_value());
    CHECK(unreachable.error().Problem == MCProblem::Unreachable);

    // Cancelled from another thread once the setup has come half way and stalled: it ends at once. The download itself
    // is always told to go on, so only the cancelled transfer can end it.
    assets.StallAfter(SetupBytes / 2);
    std::thread canceller;
    auto start = std::chrono::steady_clock::now();
    std::atomic<bool> stop = false;
    const auto stopped = Fetch(*get, none, {.Addresses = {folder(cut)}, .RootKeys = {root.Public}},
                               [&](const MCProgress& progress)
                               {
                                   if (progress.Done == SetupBytes / 2)
                                   {
                                       start = std::chrono::steady_clock::now();
                                       canceller = std::thread(
                                           [&]
                                           {
                                               stop = true;
                                               get->Cancel();
                                           });
                                   }

                                   return progress.Done > 0 || !stop;
                               });
    REQUIRE(canceller.joinable());
    canceller.join();
    CHECK_EQ(none.Bytes.size(), SetupBytes / 2);
    REQUIRE(!stopped.has_value());
    CHECK(stopped.error().Problem == MCProblem::Stopped);
    CHECK(std::chrono::steady_clock::now() - start < RequestTime);
    CHECK(none.Ran.empty());
}

#ifdef _WIN32

namespace
{
    /// <summary>What's there at <paramref name="path"/>, whole (empty when it can't be read).</summary>
    std::string FileText(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }
}

TEST_CASE("installer: on Windows the setup runs held, its command line untouched and its exit code returned, and goes")
{
    // Windows' own command prompt stands in for a setup: it runs what its command line says, and can say what that was.
    const char* const prompt = std::getenv("ComSpec");
    REQUIRE(prompt != nullptr);
    MCShared shared;
    shared.Setup = FileText(prompt);
    REQUIRE(!shared.Setup.empty());
    shared.PutWindows(shared.Windows());
    shared.Get.Files[SetupUrl] = {shared.Setup};
    const MCScratchFolder scratch(TestGroup, "runs");
    const std::filesystem::path said = scratch.Path() / "said.txt";
    std::filesystem::path file;

    {
        MCSetupPlace place;
        const auto checked = Fetch(shared.Get, place, shared.From, GoOn);
        REQUIRE(checked.has_value());
        file = place.File();
        CHECK(FileText(file) == shared.Setup);

        // Held: nothing can write it, move or delete it, nor move its folder away from around it.
        std::error_code error;
        CHECK(!std::ofstream(file, std::ios::binary | std::ios::app).is_open());
        std::filesystem::rename(file, scratch.Path() / "moved.exe", error);
        CHECK(error);
        CHECK(!std::filesystem::remove(file, error));
        std::filesystem::rename(file.parent_path(), scratch.Path() / "moved", error);
        CHECK(error);
        CHECK(FileText(file) == shared.Setup);

        constexpr uint32_t Code = 1223;
        const std::wstring arguments = std::format(
            L" /d /v:on /c echo !CMDCMDLINE!>\"{}\" & exit {} & rem /NEWOPTION=\"a  b\" /x", said.native(), Code);
        const auto setup = place.Run(*checked, arguments);
        REQUIRE(setup.has_value());
        CHECK_EQ(setup->Wait().value_or(0), Code);
        // Its window is waited for no longer than it runs.
        const auto ended = std::chrono::steady_clock::now();
        setup->WaitForWindow(std::chrono::minutes(1));
        CHECK(std::chrono::steady_clock::now() - ended < std::chrono::seconds(30));
        std::string expected = std::format("\"{}\"", file.string());

        for (const wchar_t c : arguments)
        {
            expected += static_cast<char>(c);
        }

        CHECK_EQ(FileText(said).substr(0, expected.size()), expected);
    }

    CHECK(!std::filesystem::exists(file));
    CHECK(!std::filesystem::exists(file.parent_path()));
}

TEST_CASE("installer: on Windows what an earlier run cut off left goes a day later, and nothing else does")
{
    const std::filesystem::path temp = std::filesystem::temp_directory_path();
    const auto left = [&](const wchar_t* name, std::chrono::hours ago, const wchar_t* holding)
    {
        const std::filesystem::path folder = temp / name;
        std::filesystem::create_directories(folder);
        std::ofstream(folder / holding) << "half a setup";
        std::filesystem::last_write_time(folder, std::filesystem::file_time_type::clock::now() - ago);
        return folder;
    };

    constexpr const wchar_t* Setup = L"MechCommander-Redux-HD-Setup.exe";
    constexpr std::chrono::hours Old(25);
    constexpr std::chrono::hours New(23);
    const auto old = left(L"MechCommander Redux HD setup test-old", Old, Setup);
    const auto running = left(L"MechCommander Redux HD setup test-running", Old, Setup);
    const auto recent = left(L"MechCommander Redux HD setup test-recent", New, Setup);
    const auto holding = left(L"MechCommander Redux HD setup test-holding", Old, L"something else.txt");
    const auto another = left(L"MechCommander Redux test-another", Old, Setup);

    {
        // A run still going holds its setup open, others only reading it.
        const std::unique_ptr<FILE, int (*)(FILE*)> held(_wfsopen((running / Setup).c_str(), L"rb", _SH_DENYWR),
                                                         &std::fclose);
        REQUIRE(held != nullptr);
        MCSetupPlace::ClearOld();
    }

    CHECK(!std::filesystem::exists(old));
    CHECK(std::filesystem::exists(running / Setup));
    CHECK(std::filesystem::exists(recent / Setup));
    CHECK(std::filesystem::exists(holding / L"something else.txt"));
    CHECK(std::filesystem::exists(another / Setup));

    for (const std::filesystem::path& folder : {running, recent, holding, another})
    {
        std::filesystem::remove_all(folder);
    }
}

TEST_CASE("installer: on Windows a download a scanner has to itself for a moment is waited for, then held")
{
    const MCScratchFolder scratch(TestGroup, "scanned");
    const std::filesystem::path file = scratch.Path() / "setup.exe";
    MCContentFixture::Write(file, "a setup");
    std::unique_ptr<FILE, int (*)(FILE*)> scanner(_wfsopen(file.c_str(), L"rb", _SH_DENYRW), &std::fclose);
    REQUIRE(scanner != nullptr);
    std::thread leaving(
        [&]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            scanner.reset();
        });
    const auto held = MCSetupPlace::OpenHeld(file);
    leaving.join();
    CHECK(held.has_value());
    CHECK(!std::ofstream(file, std::ios::binary | std::ios::app).is_open());
    CHECK_EQ(FileText(file), std::string("a setup"));

    // What waiting can't mend isn't waited for.
    const auto asked = std::chrono::steady_clock::now();
    CHECK(!MCSetupPlace::OpenHeld(scratch.Path() / "gone.exe").has_value());
    CHECK(std::chrono::steady_clock::now() - asked < std::chrono::seconds(2));
}

TEST_CASE("installer: on Windows a download that fails its check is deleted, and what no program is doesn't start")
{
    MCShared shared;
    shared.Get.Files[SetupUrl].Body[0] ^= 1;
    shared.Get.Files[OtherSetupUrl].Body[0] ^= 1;
    std::filesystem::path file;

    {
        MCSetupPlace place;
        const auto refused = Fetch(shared.Get, place, shared.From, GoOn);
        REQUIRE(!refused.has_value());
        CHECK(refused.error().Problem == MCProblem::NotOurs);
        file = place.File();
        CHECK(std::filesystem::exists(file));
    }

    CHECK(!std::filesystem::exists(file.parent_path()));

    // The bytes released, but not a program's: Windows won't start it, and it's told so.
    MCShared bytes;
    MCSetupPlace place;
    const auto checked = Fetch(bytes.Get, place, bytes.From, GoOn);
    REQUIRE(checked.has_value());
    const auto started = place.Run(*checked, L"");
    REQUIRE(!started.has_value());
    CHECK(started.error().Problem == MCProblem::NotStarted);

    // Another place's check doesn't let this one run.
    MCSetupPlace other;
    CHECK(!other.Run(*checked, L"").has_value());
}

#endif

#ifdef __APPLE__

namespace
{
    /// <summary>The Mac's mark on a download, as Safari writes it.</summary>
    constexpr const char* QuarantineMark = "com.apple.quarantine";
    constexpr std::string_view QuarantineValue = "0083;676a1c00;Safari;";

    bool Marked(const std::filesystem::path& file)
    {
        return getxattr(file.c_str(), QuarantineMark, nullptr, 0, 0, XATTR_NOFOLLOW) >= 0;
    }

    std::filesystem::perms Permissions(const std::filesystem::path& path)
    {
        return std::filesystem::status(path).permissions() & std::filesystem::perms::all;
    }
}

TEST_CASE("installer: on the Mac the package is held read-only in a folder of the player's, unmarked, and goes")
{
    const MCScratchFolder temp(TestGroup, "mac-place");
    MCShared shared;
    shared.From.System = MCSystem::Mac;
    MCSetup named{.Format = 1,
                  .Release = CurrentRelease,
                  .Urls = {SetupUrl},
                  .Size = shared.Setup.size(),
                  .Sha256 = MCSha256::Of(shared.Setup)};
    const std::string macFile = shared.Release.Envelope(MacSetupType, SetupPayload(named));
    shared.Put(First, MacSetupName, macFile);
    shared.Put(Second, MacSetupName, macFile);

    std::filesystem::path file;
    {
        MCSetupPlaceMac place(temp.Path());
        REQUIRE(place.Start().has_value());
        file = place.File();
        REQUIRE(!file.empty());
        CHECK(file.parent_path().parent_path() == temp.Path());
        CHECK(file.parent_path().filename().string().starts_with(MCSetupPlaceMac::FolderPrefix));
        // The folder is the player's alone.
        CHECK(Permissions(file.parent_path()) == std::filesystem::perms::owner_all);

        // macOS marks what's downloaded where the app downloading it is marked: Installer would ask again.
        REQUIRE_EQ(setxattr(file.c_str(), QuarantineMark, QuarantineValue.data(), QuarantineValue.size(), 0, 0), 0);
        REQUIRE(Marked(file));

        // Fetched for real: Start makes a new folder, the last one going.
        const auto checked = Fetch(shared.Get, place, shared.From, GoOn);
        REQUIRE(checked.has_value());
        CHECK(!std::filesystem::exists(file.parent_path()));
        file = place.File();
        const auto ready = place.Ready(*checked);
        REQUIRE(ready.has_value());
        CHECK(*ready == file);
        CHECK(MCContentFixture::Read(file) == shared.Setup);
        CHECK(Permissions(file) == std::filesystem::perms::owner_read);
        CHECK(!Marked(file));

        // Another place's check doesn't make this one ready, nor this one's another.
        MCSetupPlaceMac other(temp.Path());
        CHECK(!other.Ready(*checked).has_value());
    }

    // It goes with the place, read-only or not.
    CHECK(!std::filesystem::exists(file.parent_path()));

    // A mark put on before the hold is gone after it; one that fails its check goes with its folder.
    MCSetupPlaceMac place(temp.Path());
    REQUIRE(place.Start().has_value());
    REQUIRE_EQ(setxattr(place.File().c_str(), QuarantineMark, QuarantineValue.data(), QuarantineValue.size(), 0, 0), 0);
    REQUIRE(place.Write(std::span<const char>(shared.Setup.data(), shared.Setup.size())).has_value());
    const auto held = place.Hold();
    REQUIRE(held.has_value());
    CHECK_EQ(held->Size, uint64_t{shared.Setup.size()});
    CHECK(held->Sha256 == MCSha256::Of(shared.Setup));
    CHECK(!Marked(place.File()));
    CHECK(!place.Write(std::span<const char>(shared.Setup.data(), 1)).has_value());
    place.Clear();
    CHECK(std::filesystem::is_empty(temp.Path()));

    // Only the package goes: anything else put in its folder stays, and the folder with it.
    REQUIRE(place.Start().has_value());
    const std::filesystem::path package = place.File();
    MCContentFixture::Write(package.parent_path() / "notes.txt", "the player's");
    place.Clear();
    CHECK(!std::filesystem::exists(package));
    CHECK(std::filesystem::exists(package.parent_path() / "notes.txt"));
}

TEST_CASE("installer: on the Mac what an earlier run left goes a day later, and nothing else does")
{
    const MCScratchFolder temp(TestGroup, "mac-old");
    const auto left = [&](const std::string& name, std::chrono::hours ago, const std::string& file)
    {
        const std::filesystem::path folder = temp.Path() / name;
        std::filesystem::create_directories(folder);
        std::ofstream(folder / file) << "half a package";
        std::filesystem::last_write_time(folder, std::filesystem::file_time_type::clock::now() - ago);
        return folder;
    };

    constexpr std::chrono::hours Old(25);
    constexpr std::chrono::hours New(23);
    const std::string prefix(MCSetupPlaceMac::FolderPrefix);
    const std::string package = "MechCommander Redux HD.pkg";
    const auto old = left(prefix + "a1B2c3", Old, package);
    const auto recent = left(prefix + "d4E5f6", New, package);
    const auto another = left("MechCommander Redux test-another", Old, package);
    // Named almost as it names them, or holding something it never writes: not its own.
    const auto longer = left(prefix + "a1B2c3d", Old, package);
    const auto holding = left(prefix + "g7H8i9", Old, "notes.txt");
    MCSetupPlaceMac::ClearOld(temp.Path());
    CHECK(!std::filesystem::exists(old));
    CHECK(std::filesystem::exists(recent));
    CHECK(std::filesystem::exists(another));
    CHECK(std::filesystem::exists(longer));
    CHECK(std::filesystem::exists(holding));

    // One kept fresh by the run still waiting for Installer stays, however old it was.
    MCSetupPlaceMac waiting(temp.Path());
    REQUIRE(waiting.Start());
    const std::filesystem::path used = waiting.File().parent_path();
    std::filesystem::last_write_time(used, std::filesystem::file_time_type::clock::now() - Old);
    waiting.KeepFresh();
    MCSetupPlaceMac::ClearOld(temp.Path());
    CHECK(std::filesystem::exists(used));
    std::filesystem::last_write_time(used, std::filesystem::file_time_type::clock::now() - Old);
    MCSetupPlaceMac::ClearOld(temp.Path());
    CHECK(!std::filesystem::exists(used));

    // No temp folder of the player's: nothing downloaded, nothing cleared.
    MCSetupPlaceMac nowhere{std::filesystem::path()};
    CHECK(!nowhere.Start());
    MCSetupPlaceMac::ClearOld(std::filesystem::path());

    // The player's own temp folder is macOS's per-user one, which only they can open.
    const std::filesystem::path own = MCSetupPlaceMac::Temp();
    CHECK(std::filesystem::is_directory(own));
    CHECK((Permissions(own) & (std::filesystem::perms::group_all | std::filesystem::perms::others_all)) ==
          std::filesystem::perms::none);
}

#endif

/// <summary>
/// Tool: <c>--installer-from &lt;address[,address]&gt; --root-key &lt;base64&gt; [--installer-for mac]
/// [--installer-to &lt;file&gt;]</c> does what the shared installer (Windows', or the Mac's) does up to running the setup,
/// from hosts the release script laid out (tools/release's tests), and prints the line its window would say, or the
/// release it would run, keeping that setup at the file.
/// </summary>
TEST_CASE_ISOLATED("tool: --installer-from fetches the current setup as the shared installer does")
{
    const std::optional<std::string_view> addresses = MCTest::Option("installer-from");

    if (!addresses.has_value())
    {
        return;
    }

    const std::optional<std::string_view> rootOption = MCTest::Option("root-key");
    REQUIRE(rootOption.has_value());
    const std::optional<MCSignedFile::MCPublicKey> root = MCSignedFile::KeyFromBase64(*rootOption);
    REQUIRE(root.has_value());
    const std::optional<std::string_view> system = MCTest::Option("installer-for");
    REQUIRE((!system.has_value() || *system == "mac" || *system == "windows"));
    MCFrom from{.System = system == "mac" ? MCSystem::Mac : MCSystem::Windows, .RootKeys = {*root}};

    for (const auto part : std::views::split(*addresses, ','))
    {
        from.Addresses.emplace_back(part.begin(), part.end());
    }

    const std::unique_ptr<MCHttpSource::MCGet> get = MCMakeHttpGet();
    REQUIRE(get != nullptr);
    MCMemoryPlace place;
    const auto checked = Fetch(*get, place, from, GoOn);

    if (!checked)
    {
        std::cout << std::format("  installer: {} [{}]\n", Line(checked.error(), from.System), checked.error().Reason);
        return;
    }

    const MCSetup& setup = checked->Setup();
    std::cout << std::format("  installer: would run release {}'s setup, {} bytes, SHA-256 {}\n", setup.Release,
                             setup.Size, MCSha256::Hex(setup.Sha256));

    if (const std::optional<std::string_view> to = MCTest::Option("installer-to"))
    {
        MCContentFixture::Write(MCFileSystem::FromUtf8(*to), place.Bytes);
    }
}
