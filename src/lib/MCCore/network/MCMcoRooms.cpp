#include "stdafx.h"
#include "network/MCMcoRooms.h"

#include "network/MCInternetGame.h"
#include "network/MCNameFilter.h"
#include "platform/MCUtf8Path.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <future>
#include <random>
#include <set>
#include <thread>

static_assert(MCMcoApi::MessagesKept <= MCMcoRooms::ChatLinesKept, "a poll's lines fit the room's chat");

namespace
{
    using Json = nlohmann::json;
    using Clock = std::chrono::steady_clock;

    /// <summary>MCO's codes that end the player's sign-in (the launcher signs the player out on them).</summary>
    constexpr std::array<std::string_view, 5> SignOutCodes{
        "peer_auth_failed", "peer_token_missing", "account_session_invalid", "profile_deleted", "moderation_deleted"};
    constexpr std::string_view WrongSignInCode = "invalid_credentials";
    constexpr std::array<std::string_view, 2> AccountLimitCodes{"device_account_limit", "ip_account_limit"};
    /// <summary>HTTP's "too many requests", and the first of its server errors.</summary>
    constexpr int TooManyStatus = 429;
    /// <summary>
    /// Port-only (Redux HD): how often a guest asks our games service again for its host's battle, its host's game
    /// still starting (MCMcoSetup::OursWait).
    /// </summary>
    constexpr std::chrono::milliseconds OursLookEvery{500};
    /// <summary>How often a look at our games service, and the wait between, see a call-off or quitting.</summary>
    constexpr std::chrono::milliseconds OursStopCheckEvery{20};
    /// <summary>
    /// Port-only (Redux HD): how far MCO's wait before a guest's next host request may seem to move between polls (it
    /// says whole seconds) and still be the same wait.
    /// </summary>
    constexpr std::chrono::seconds AskAgainDrift{2};
    constexpr int ServerErrorStatus = 500;
    /// <summary>The first of MCO's refusals (4xx): its own answer to a request, not a failure to answer.</summary>
    constexpr int ClientErrorStatus = 400;
    /// <summary>HTTP's "unauthorized": MCO's word that a sign-in is no longer good.</summary>
    constexpr int UnauthorizedStatus = 401;
    constexpr int RequestTimeoutStatus = 408;
    /// <summary>How often a guest tries a match the relay or its host wasn't ready for (MCMcoSetup::MatchRetryEvery apart).</summary>
    constexpr int MatchTries = 5;
    /// <summary>What a relay or MCO says of a match whose session has gone (the launcher reports it).</summary>
    constexpr std::string_view SessionGoneText = "no longer available";
    /// <summary>With nothing to poll, the thread waits for a request this long at most.</summary>
    constexpr auto IdleWait = std::chrono::seconds(60);
    /// <summary>
    /// The longest wait a poll's refusal may ask for (MCO's retry_after) before the next: past it, the next is asked all
    /// the same (an answer that isn't MCO's can't park the room).
    /// </summary>
    constexpr auto RetryAfterMost = std::chrono::seconds(120);

    /// <summary>The kept sign-in's fields, as its text names them.</summary>
    constexpr std::string_view KeptClientId = "client_id";
    constexpr std::string_view KeptPeerToken = "peer_token";
    constexpr std::string_view KeptAccountToken = "account_token";
    constexpr std::string_view KeptUsername = "username";

    /// <summary>MCO's own chat lines, in the screens' words, by their room_event (as MCO's launcher says them).</summary>
    struct MCEventSaid
    {
        std::string_view Event;
        std::string_view Format;
    };

    constexpr std::array<MCEventSaid, 14> EventsSaid{{
        {"joined", "{} joined the room."},
        {"left", "{} left the room."},
        {"removed", "{} was removed from the room."},
        {"disconnected", "{} lost their connection."},
        {"lease_expired", "{} lost their connection."},
        {"reconnected", "{} reconnected."},
        {"host_transferred", "{} is now the host."},
        {"host_closed", "{} closed the room."},
        {"host_connection_lost", "The room closed after {} lost their connection."},
        {"name_changed", "{} renamed the room."},
        {"description_changed", "{} changed the room's description."},
        {"locked", "{} locked the room."},
        {"unlocked", "{} unlocked the room."},
        {"password_changed", "{} changed the room's password."},
    }};
    /// <summary>MCO's own lines of a match's start (event_kind), and what its line says of the second.</summary>
    constexpr std::string_view LaunchRequestedKind = "LaunchRequested";
    constexpr std::string_view LaunchRequestedFormat = "{} started the game.";
    constexpr std::string_view GameStartedKind = "GameStarted";
    constexpr std::string_view GameStartedText = "The game started.";

    /// <summary>A message that carries no text, by its kind (type), as its sender's line says it.</summary>
    struct MCKindSaid
    {
        std::string_view Kind;
        std::string_view Said;
    };

    constexpr std::array<MCKindSaid, 4> KindsSaid{{
        {"gif", "sent a GIF."},
        {"image", "sent a picture."},
        {"voice", "sent a voice message."},
        {"audio", "sent a voice message."},
    }};

    std::unique_ptr<MCMcoRooms> Current;

    /// <summary><paramref name="text"/> without its leading and trailing spaces, at most <paramref name="most"/> bytes (a whole character last).</summary>
    std::string Trimmed(std::string_view text, size_t most)
    {
        const size_t first = text.find_first_not_of(" \t\r\n");

        if (first == std::string_view::npos)
        {
            return {};
        }

        text = text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
        return std::string(MCFileSystem::WholeCharacters(text, most));
    }

    /// <summary>Whether <paramref name="text"/> says a match's session has gone (any case).</summary>
    bool SaysSessionGone(std::string_view text)
    {
        std::string lower(text);
        std::ranges::transform(lower, lower.begin(),
                               [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        return lower.contains(SessionGoneText);
    }

    /// <summary>Overwrites a password or token before it's let go.</summary>
    void Wipe(std::string& text)
    {
        std::ranges::fill(text, '\0');
        text.clear();
    }

    /// <summary>
    /// Whether <paramref name="error"/> is MCO saying the sign-in itself is no longer good (one of its sign-out codes, or
    /// HTTP 401), not a moment's trouble (unreachable, busy, its server's error).
    /// </summary>
    bool SaysSignInEnded(const MCMcoApi::MCError& error)
    {
        return std::ranges::find(SignOutCodes, error.Code) != SignOutCodes.end() || error.Status == UnauthorizedStatus;
    }

    /// <summary>A wait as whole milliseconds, for the log.</summary>
    long long MsOf(std::chrono::milliseconds wait)
    {
        return static_cast<long long>(wait.count());
    }

    /// <summary>The host among <paramref name="players"/>, else none.</summary>
    std::string HostOf(const std::vector<MCMcoApi::MCRoomPlayer>& players)
    {
        const auto host =
            std::ranges::find_if(players, [](const MCMcoApi::MCRoomPlayer& player) { return player.Host; });
        return host == players.end() ? std::string() : host->Username;
    }

    /// <summary>
    /// Port-only (Redux HD): the game's own line in the room's chat, as MCO's own lines show (no sayer), the oldest let go
    /// past MCMcoRooms::ChatLinesKept.
    /// </summary>
    void SayInRoom(MCMcoSeen& seen, std::string text)
    {
        if (!seen.Room)
        {
            return;
        }

        seen.Room->Chat.push_back(MCMcoChatLine{.Text = std::move(text)});

        if (seen.Room->Chat.size() > MCMcoRooms::ChatLinesKept)
        {
            seen.Room->Chat.erase(seen.Room->Chat.begin());
        }
    }

    /// <summary>Whether <paramref name="error"/> is MCO's own refusal (4xx), which asking again won't change; not "too busy".</summary>
    bool RefusesOutright(const MCMcoApi::MCError& error)
    {
        return !error.Unreachable && error.Status >= ClientErrorStatus && error.Status < ServerErrorStatus &&
               error.Status != TooManyStatus;
    }

    /// <summary>
    /// Port-only (Redux HD): how an internet game's host is told <paramref name="error"/>: nothing of a moment's trouble, a
    /// sign-in's end or an answer that isn't MCO's, which the game asks again after or its log alone has.
    /// </summary>
    MCMcoBothRefusal BothRefusalOf(const MCMcoApi::MCError& error)
    {
        if (error.Code == MCMcoApi::NameTakenCode)
        {
            return MCMcoBothRefusal::NameTaken;
        }

        return RefusesOutright(error) && error.Status != RequestTimeoutStatus && !SaysSignInEnded(error) &&
                       error.Code != MCMcoApi::PeerExpiredCode && error.Code != MCMcoApi::InvalidResponseCode
                   ? MCMcoBothRefusal::Refused
                   : MCMcoBothRefusal::None;
    }

    /// <summary>A host's name as the room's lines say it: printable, else <see cref="MCMcoRooms::SomeHostName"/>.</summary>
    std::string SaidHost(std::string_view name)
    {
        const std::string printable = MCMcoApi::Printable(name);
        return printable.empty() ? std::string(MCMcoRooms::SomeHostName) : printable;
    }
}

std::string MCMcoKeptText(const MCMcoKept& kept)
{
    return Json{{KeptClientId, kept.ClientId},
                {KeptPeerToken, kept.PeerToken},
                {KeptAccountToken, kept.AccountToken},
                {KeptUsername, kept.Username}}
        .dump();
}

std::optional<MCMcoKept> MCMcoKeptFrom(std::string_view text)
{
    const Json json = Json::parse(text, nullptr, false);

    if (!json.is_object())
    {
        return std::nullopt;
    }

    const auto field = [&](std::string_view name) -> std::string
    {
        const auto value = json.find(name);
        return value != json.end() && value->is_string() ? value->get<std::string>() : std::string();
    };

    MCMcoKept kept{.ClientId = field(KeptClientId),
                   .PeerToken = field(KeptPeerToken),
                   .AccountToken = field(KeptAccountToken),
                   .Username = field(KeptUsername)};

    // Only what MCO could have given: a client id, a peer token for a guest, an account token for an account.
    const bool account = MCMcoApi::IsHex(kept.AccountToken, MCMcoApi::TokenDigits);
    const bool guest = kept.AccountToken.empty() && MCMcoApi::IsHex(kept.PeerToken, MCMcoApi::TokenDigits);

    if (!MCMcoApi::IsHex(kept.ClientId, MCMcoApi::ClientIdDigits) || !(account || guest) ||
        (!kept.PeerToken.empty() && !MCMcoApi::IsHex(kept.PeerToken, MCMcoApi::TokenDigits)))
    {
        return std::nullopt;
    }

    return kept;
}

void MCMcoRooms::Setup(MCMcoSetup setup)
{
    Current.reset();

    if (setup.Get)
    {
        Current = std::make_unique<MCMcoRooms>(std::move(setup));
    }
}

void MCMcoRooms::Release()
{
    Current.reset();
}

bool MCMcoRooms::Available()
{
    return Current != nullptr;
}

MCMcoRooms& MCMcoRooms::Now()
{
    return *Current;
}

bool MCMcoRooms::InMatch()
{
    if (!Available())
    {
        return false;
    }

    // Port-only (Redux HD): an internet game's room on MCO plays its match on our links, the room's end its own.
    const std::scoped_lock lock(Current->_Lock);
    const MCMcoMatchStage stage = Current->_Seen.Match;
    const bool both = Current->_Seen.Room.has_value() && Current->_Seen.Room->Both;
    return !both && (stage == MCMcoMatchStage::HostGame || stage == MCMcoMatchStage::JoinGame ||
                     stage == MCMcoMatchStage::Playing);
}

MCMcoRooms::MCMcoRooms(MCMcoSetup setup)
    : _Setup(std::move(setup))
    , _Transfer(_Setup.Get())
    , _Service(std::make_unique<MCMcoApi::MCService>(*_Transfer, _Setup.Client))
    , _RoomPing(_Setup.RoomPing)
{
    if (!_Setup.GamePort)
    {
        _Setup.GamePort = [] { return MCMcoBridge::FreeGamePort(); };
    }

    _Thread = std::thread([this] { Run(); });
}

MCMcoRooms::~MCMcoRooms()
{
    {
        const std::scoped_lock lock(_Lock);
        _Stopping = true;
    }

    _Cancel = true;

    // Port-only (Redux HD): a relay's connection or handshake under way ends too (MCMcoSetup::Quit).
    if (_Setup.Quit != nullptr)
    {
        *_Setup.Quit = true;
    }

    // A request under way ends at once: quitting never waits on MCO (a stalled answer would hold the exit up to the
    // transfer's 30 s). Nothing is asked after: MCO drops a player whose polls stop.
    _Transfer->Cancel();
    _Wake.notify_all();

    if (_Thread.joinable())
    {
        _Thread.join();
    }

    // The bridges' threads end with them; MCO drops a player whose polls stop.
    _Guest.reset();
    _Hosted.reset();
}

void MCMcoRooms::Post(MCJob job)
{
    {
        const std::scoped_lock lock(_Lock);
        _Jobs.push_back(std::move(job));
    }

    _Wake.notify_all();
}

void MCMcoRooms::Run()
{
    std::unique_lock lock(_Lock);

    while (!_Stopping)
    {
        if (!_Jobs.empty())
        {
            MCJob job = std::move(_Jobs.front());
            _Jobs.pop_front();
            lock.unlock();
            job();
            lock.lock();
            continue;
        }

        lock.unlock();
        const Clock::time_point next = Tend();
        lock.lock();
        _Wake.wait_until(lock, next, [this] { return _Stopping || !_Jobs.empty(); });
    }
}

std::chrono::milliseconds MCMcoRooms::PollGap() const
{
    static thread_local std::minstd_rand random{std::random_device{}()};
    const auto least = _Setup.PollLeast.count();
    const auto most = std::max(_Setup.PollMost.count(), least);
    return std::chrono::milliseconds(
        std::uniform_int_distribution<std::chrono::milliseconds::rep>(least, most)(random));
}

void MCMcoRooms::GiveUpLostRoom()
{
    if (!_Seat || !_RoomFailingSince || Clock::now() < *_RoomFailingSince + _Setup.RoomLostAfter)
    {
        return;
    }

    // The next ask still waits as MCO asked (its retry_after); the room goes now (LetSeatGo would ask at once).
    const Clock::time_point next = _NextPoll;
    SDL_Log("MechCommander Online: the room's polls have failed for %lld ms; it's given up before MCO's next one",
            MsOf(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - *_RoomFailingSince)));
    LeftRoom(std::string(UnreachableText));
    _NextPoll = next;
}

Clock::time_point MCMcoRooms::Tend()
{
    const bool signedIn = !_Peer.PeerToken.empty();

    if (!signedIn || (!_Seat && !_LobbyWanted))
    {
        return Clock::now() + IdleWait;
    }

    // Port-only (Redux HD; review WIP 15, MCO 5): a lost room's waiting cards and held places go once its polls have
    // failed for MCMcoSetup::RoomLostAfter, apart from the polls, which may wait MCO's retry_after (up to 120 s).
    GiveUpLostRoom();

    if (!_Seat && !_LobbyWanted)
    {
        return Clock::now() + IdleWait;
    }

    if (Clock::now() >= _NextPoll)
    {
        _PollHeld = {};
        _PollFailed = false;

        if (_Seat)
        {
            PollRoom();
        }
        else
        {
            PollLobby();
        }

        // The launcher's cadence; Port-only (Redux HD): longer after each poll in a row MCO refused or didn't answer
        // (FailureGap), and longer still when MCO asked to wait (retry_after on a refusal: busy, too many requests).
        _PollsFailed = _PollFailed ? _PollsFailed + 1 : 0;
        _NextPoll = Clock::now() + RetryGap(_PollsFailed, _PollHeld);
    }

    return _Seat && _RoomFailingSince ? std::min(_NextPoll, *_RoomFailingSince + _Setup.RoomLostAfter) : _NextPoll;
}

std::chrono::milliseconds MCMcoRooms::RetryGap(int failed, std::chrono::seconds asked)
{
    return std::max<std::chrono::milliseconds>(FailureGap(PollGap(), failed), std::min(asked, RetryAfterMost));
}

std::chrono::milliseconds MCMcoRooms::FailureGap(std::chrono::milliseconds gap, int failed)
{
    return failed <= 1 ? gap : gap * (int64_t{1} << std::min(failed - 1, FailureDoublingsMost));
}

// The account.

void MCMcoRooms::Resume()
{
    Post([this] { DoResume(); });
}

void MCMcoRooms::DoResume(bool quiet)
{
    // Port-only (Redux HD; review WIP 15, MCO 4): a resume MCO didn't take for a while is tried again once it's due.
    if (_Resumed || !_Setup.Keys || !_Peer.PeerToken.empty() || Clock::now() < _ResumeAt)
    {
        return;
    }

    const std::optional<MCMcoKept> kept = _Setup.Keys->Load();

    if (!kept)
    {
        _Resumed = true;
        return;
    }

    _AccountKept = !kept->AccountToken.empty();

    if (kept->AccountToken.empty())
    {
        _Resumed = true;
        // A guest's profile goes on as it was (a lapsed peer token is renewed at its next request), an offensive name an
        // earlier version kept as a guest's with none.
        _Peer = {.ClientId = kept->ClientId, .PeerToken = kept->PeerToken, .Username = GuestName(kept->Username)};
        Show(
            [&](MCMcoSeen& seen)
            {
                seen.Account = MCMcoAccount::Guest;
                seen.Username = _Peer.Username;
            });
        return;
    }

    if (!quiet)
    {
        Show(
            [](MCMcoSeen& seen)
            {
                seen.Busy = true;
                seen.Doing = std::string(ResumingText);
                seen.Refusal.clear();
            });
    }

    const auto signIn = _Service->Resume(kept->AccountToken, kept->ClientId);

    if (!signIn)
    {
        // A sign-in MCO says is no longer good is forgotten. Port-only (Redux HD; review WIP 15, MCO 4): any other
        // failure (unreachable, busy, its server's error, an answer it can't have) keeps it, asked again once due.
        if (SaysSignInEnded(signIn.error()))
        {
            _Resumed = true;
            _Setup.Keys->Erase();
        }
        else
        {
            _ResumeFailed++;
            const std::chrono::milliseconds wait =
                RetryGap(_ResumeFailed, std::chrono::seconds(signIn.error().RetryAfter));
            _ResumeAt = Clock::now() + wait;
            SDL_Log("MechCommander Online: the kept sign-in wasn't resumed (%d in a row); asked again in %lld ms",
                    _ResumeFailed, MsOf(wait));
        }

        if (quiet)
        {
            SDL_Log("MechCommander Online: resuming the kept sign-in: %s", MCMcoApi::Describe(signIn.error()).c_str());
        }
        else
        {
            Refused(signIn.error());
        }

        return;
    }

    _Resumed = true;
    _ResumeFailed = 0;
    Activated(*signIn, false);
}

bool MCMcoRooms::Identified(const std::string& guestName, bool quiet)
{
    DoResume(quiet);

    // An account's sign-in kept waits for the player; with none, a guest's profile under the player's name, as INTERNET
    // plays one (also once MCO signed this game's guest out: its token refused, Forget).
    if (_Peer.PeerToken.empty() && !_AccountKept && !guestName.empty())
    {
        DoGuest(GuestName(guestName), quiet);
    }

    return !_Peer.PeerToken.empty();
}

void MCMcoRooms::SignIn(std::string email, std::string password)
{
    Post(
        [this, email = std::move(email), password = std::move(password)] mutable
        {
            Show(
                [](MCMcoSeen& seen)
                {
                    seen.Busy = true;
                    seen.Doing = std::string(SigningInText);
                    seen.Refusal.clear();
                });
            const auto signIn = _Service->Login(email, password);
            Wipe(password);

            if (!signIn)
            {
                Refused(signIn.error());
                return;
            }

            Activated(*signIn, false);
        });
}

void MCMcoRooms::Activated(const MCMcoApi::MCSignIn& signIn, bool takeOver)
{
    auto peerToken = _Service->Activate(signIn.AccountToken, takeOver);

    if (!peerToken && peerToken.error().Code == MCMcoApi::ActiveDeviceCode && !takeOver)
    {
        _Waiting = signIn;
        Show(
            [&](MCMcoSeen& seen)
            {
                seen.Busy = false;
                seen.Account = MCMcoAccount::OtherComputer;
                seen.Username = signIn.Username;
            });
        return;
    }

    if (!peerToken)
    {
        Refused(peerToken.error());
        return;
    }

    SignedIn(signIn, std::move(*peerToken));
}

void MCMcoRooms::SignedIn(const MCMcoApi::MCSignIn& signIn, std::string peerToken)
{
    // A guest's profile made an account keeps its place in the lobby: registered again as the account.
    _InLobby = false;
    _NameTaken.clear();
    _Waiting.reset();
    _Peer = {.ClientId = signIn.ClientId,
             .PeerToken = std::move(peerToken),
             .AccountToken = signIn.AccountToken,
             .Username = signIn.Username};

    if (_Setup.Keys && !_Setup.Keys->Save({.ClientId = _Peer.ClientId,
                                           .PeerToken = _Peer.PeerToken,
                                           .AccountToken = _Peer.AccountToken,
                                           .Username = _Peer.Username}))
    {
        SDL_Log(
            "MechCommander Online: the sign-in couldn't be kept in the system's store; it lasts until the game quits");
    }

    _NextPoll = Clock::now();
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Busy = false;
            seen.Account = MCMcoAccount::SignedIn;
            seen.Username = signIn.Username;
            seen.NameTaken.clear();
        });
}

void MCMcoRooms::TakeOver(bool here)
{
    Post(
        [this, here]
        {
            if (!_Waiting)
            {
                return;
            }

            if (!here)
            {
                _Waiting.reset();
                Show(
                    [](MCMcoSeen& seen)
                    {
                        seen.Account = MCMcoAccount::SignedOut;
                        seen.Username.clear();
                    });
                return;
            }

            Show(
                [](MCMcoSeen& seen)
                {
                    seen.Busy = true;
                    seen.Doing = std::string(SigningInText);
                    seen.Refusal.clear();
                });
            const MCMcoApi::MCSignIn signIn = *_Waiting;
            Activated(signIn, true);
        });
}

void MCMcoRooms::CreateAccount(std::string name, std::string email, std::string password)
{
    Post(
        [this, name = std::move(name), email = std::move(email), password = std::move(password)] mutable
        {
            const auto username = MCMcoApi::PlayerName(name);

            if (!username)
            {
                Wipe(password);
                Refused(username.error());
                return;
            }

            Show(
                [](MCMcoSeen& seen)
                {
                    seen.Busy = true;
                    seen.Doing = std::string(CreatingText);
                    seen.Refusal.clear();
                });
            const auto can = _Service->CanCreate();

            if (!can || !*can)
            {
                Wipe(password);
                can ? Refused(std::string(ThreeAccountsText)) : Refused(can.error());
                return;
            }

            // A guest's profile becomes the account (its client id and peer token sent with it).
            const MCMcoApi::MCPeer guest = _Peer.AccountToken.empty() ? _Peer : MCMcoApi::MCPeer{};
            const auto signIn = _Service->Create(guest, *username, email, password);
            Wipe(password);

            if (!signIn)
            {
                Refused(signIn.error());
                return;
            }

            Activated(*signIn, false);
        });
}

void MCMcoRooms::PlayAsGuest(std::string name)
{
    Post([this, name = std::move(name)] { DoGuest(name); });
}

bool MCMcoRooms::DoGuest(const std::string& name, bool quiet)
{
    const auto username = MCMcoApi::PlayerName(name);

    if (!username)
    {
        if (quiet)
        {
            SDL_Log("MechCommander Online: no guest's profile as %s: %s", name.c_str(), username.error().c_str());
        }
        else
        {
            Refused(username.error());
        }

        return false;
    }

    if (!quiet)
    {
        Show(
            [](MCMcoSeen& seen)
            {
                seen.Busy = true;
                seen.Doing = std::string(SigningInText);
                seen.Refusal.clear();
            });
    }

    MCMcoApi::MCPeer guest{.ClientId = MCMcoApi::NewClientId(), .Username = *username};

    // The guest's first registration (in the lobby) gives its peer token.
    const auto registered = _Service->Register(guest);
    HearName(registered, guest.Username);

    if (!registered)
    {
        if (quiet)
        {
            SDL_Log("MechCommander Online: no guest's profile as %s: %s", username->c_str(),
                    MCMcoApi::Describe(registered.error()).c_str());
        }
        else
        {
            Refused(registered.error());
        }

        return false;
    }

    _Peer = std::move(guest);
    _InLobby = true;

    KeepGuest();

    _NextPoll = Clock::now();
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Busy = quiet && seen.Busy;
            seen.Account = MCMcoAccount::Guest;
            seen.Username = _Peer.Username;
        });
    return true;
}

void MCMcoRooms::SecureProfile(std::string email, std::string password)
{
    Post(
        [this, email = std::move(email), password = std::move(password)] mutable
        {
            if (_Peer.PeerToken.empty() || !_Peer.AccountToken.empty())
            {
                Wipe(password);
                return;
            }

            Show(
                [](MCMcoSeen& seen)
                {
                    seen.Busy = true;
                    seen.Doing = std::string(CreatingText);
                    seen.Refusal.clear();
                });
            const auto signIn = _Service->Secure(_Peer, email, password);
            Wipe(password);

            if (!signIn)
            {
                Refused(signIn.error());
                return;
            }

            Activated(*signIn, false);
        });
}

void MCMcoRooms::SignOut()
{
    Post([this] { DoSignOut(); });
}

void MCMcoRooms::DoSignOut()
{
    if (_Seat)
    {
        DoLeave();
    }

    if (_InLobby)
    {
        if (const auto out = _Service->Unregister(_Peer); !out)
        {
            SDL_Log("MechCommander Online: leaving the lobby at the sign-out: %s",
                    MCMcoApi::Describe(out.error()).c_str());
        }
    }

    if (!_Peer.AccountToken.empty())
    {
        if (const auto out = _Service->Logout(_Peer.AccountToken); !out)
        {
            SDL_Log("MechCommander Online: signing out: %s", MCMcoApi::Describe(out.error()).c_str());
        }
    }

    Forget();
}

void MCMcoRooms::Forget()
{
    if (_Setup.Keys)
    {
        _Setup.Keys->Erase();
    }

    // Port-only (Redux HD): the room goes as leaving lets it go (LetSeatGo), MCO not asked: a match, its bridges, a
    // quiet seat, the internet game's room and a takeover waiting go with the sign-in, so the next room starts clean.
    StopBridges();
    MatchGone();

    if (_Taking)
    {
        Wipe(_Taking->Both.Password);
        _Taking.reset();
    }

    LetSeatGo();
    Wipe(_Peer.PeerToken);
    Wipe(_Peer.AccountToken);
    _Peer = {};
    _InLobby = false;
    _NameTaken.clear();
    _Stock.clear();
    _StockAt = {};
    _StockFailed = 0;
    Show(
        [](MCMcoSeen& seen)
        {
            const uint64_t revision = seen.Revision;
            const uint64_t lobbyRevision = seen.LobbyRevision;
            const std::string refusal = seen.Refusal;
            // A quiet seat's room stays named, so its game tells its host the seat has gone (MCMcoSeats).
            const std::string seatRoom = seen.SeatRoom;
            seen = {};
            seen.Revision = revision;
            seen.LobbyRevision = lobbyRevision + 1;
            seen.Refusal = refusal;
            seen.SeatRoom = seatRoom;
        });
}

bool MCMcoRooms::SignsOut(const MCMcoApi::MCError& error)
{
    if (std::ranges::find(SignOutCodes, error.Code) == SignOutCodes.end())
    {
        return false;
    }

    SDL_Log("MechCommander Online signed the player out: %s", MCMcoApi::Describe(error).c_str());
    Forget();
    const std::string why = RefusalText(error);
    Show([&](MCMcoSeen& seen) { seen.Refusal = why; });
    return true;
}

// The lobby.

void MCMcoRooms::OpenLobby(std::string guestName)
{
    // Port-only (Redux HD): another name asked with: the last one's refusal is no longer this one's.
    Show([](MCMcoSeen& seen) { seen.NameTaken.clear(); });
    Post(
        [this, guestName = std::move(guestName)]
        {
            _NameTaken.clear();
            _LobbyWanted = true;
            _NextPoll = Clock::now();

            // INTERNET signs no one in: a player with no sign-in kept plays as a guest under its name (the one step
            // hosting and seating take too), and a guest takes the name.
            if (Identified(guestName, false) && !guestName.empty())
            {
                Rename(guestName);
            }
        });
}

void MCMcoRooms::KeepGuest()
{
    if (_Setup.Keys &&
        !_Setup.Keys->Save({.ClientId = _Peer.ClientId, .PeerToken = _Peer.PeerToken, .Username = _Peer.Username}))
    {
        SDL_Log("MechCommander Online: the guest's profile (%s) couldn't be kept; it lasts until the game quits",
                _Peer.Username.c_str());
    }
}

std::string MCMcoRooms::GuestName(const std::string& name)
{
    const auto username = MCMcoApi::PlayerName(name);
    return username ? *username : std::string(GuestNameNone);
}

void MCMcoRooms::Rename(const std::string& name)
{
    const std::string username = GuestName(name);

    bool guest = false;

    {
        const std::scoped_lock lock(_Lock);
        guest = _Seen.Account == MCMcoAccount::Guest;
    }

    if (!guest || username == _Peer.Username)
    {
        return;
    }

    // MCO takes a guest's name as each request names it (register_peer, join_room).
    SDL_Log("MechCommander Online: the guest's name is now %s", username.c_str());
    _Peer.Username = username;

    KeepGuest();

    Show([&](MCMcoSeen& seen) { seen.Username = _Peer.Username; });
}

void MCMcoRooms::CloseLobby()
{
    Post(
        [this]
        {
            _LobbyWanted = false;
            LeaveLobby();
        });
}

void MCMcoRooms::LeaveLobby()
{
    // A room the player is in (a match under way) stays: only the lobby's list is let go.
    if (_Seat || !_InLobby)
    {
        return;
    }

    if (const auto out = _Service->Unregister(_Peer); !out)
    {
        SDL_Log("MechCommander Online: leaving the lobby: %s", MCMcoApi::Describe(out.error()).c_str());
    }

    _InLobby = false;
    Show(
        [](MCMcoSeen& seen)
        {
            seen.Listed = false;
            seen.Rooms.clear();
            seen.LobbyRevision++;
        });
}

void MCMcoRooms::HoldPolls(const MCMcoApi::MCError& error)
{
    _PollHeld = std::chrono::seconds(error.RetryAfter);
    _PollFailed = true;
}

bool MCMcoRooms::Registered()
{
    if (!_InLobby)
    {
        const auto registered = _Service->Register(_Peer);
        HearName(registered, _Peer.Username);

        if (!registered)
        {
            HoldPolls(registered.error());

            if (!SignsOut(registered.error()))
            {
                const std::string why = RefusalText(registered.error());
                Show([&](MCMcoSeen& seen) { seen.LobbyTrouble = why; });
            }

            return false;
        }

        _InLobby = true;
    }

    // Port-only (Redux HD): a copy with an HD build hosts on it, so the stock build only filters the lobby's stock rooms:
    // asked while the lobby is wanted, never in hosting's way.
    if (_LobbyWanted || _Setup.HdBuild.empty())
    {
        AskStock(false);
    }

    return true;
}

void MCMcoRooms::AskStock(bool now)
{
    // Port-only (Redux HD; review WIP 15, MCO 5): an answer that failed or named no build is asked again at its own
    // retry time, never at each lobby poll (about 3,600 more an hour while INTERNET is open). A press (the WIP 16
    // review) asks at once, once: HOST GAME was refused without asking while the background asks waited.
    // Port-only (Redux HD): a build said is asked again after StockRefresh (one MCO changes heard without a restart); a
    // failure then keeps the build known.
    if (!now && Clock::now() < _StockAt)
    {
        return;
    }

    const auto stock = _Service->StockBuild(_Peer);

    if (stock && *stock)
    {
        _Stock = **stock;
        _StockFailed = 0;
        _StockAt = Clock::now() + _Setup.StockRefresh;
        return;
    }

    _StockFailed++;
    const std::chrono::milliseconds wait =
        RetryGap(_StockFailed, std::chrono::seconds(stock ? 0 : stock.error().RetryAfter));
    _StockAt = Clock::now() + wait;
    SDL_Log("MechCommander Online: the build its Redux rooms play: %s; asked again in %lld ms",
            stock ? "it names none" : MCMcoApi::Describe(stock.error()).c_str(), MsOf(wait));
}

bool MCMcoRooms::HostKnown()
{
    // Port-only (Redux HD): a copy with an HD build hosts on it, whatever MCO says of its stock build.
    if (!_Setup.HdBuild.empty())
    {
        return true;
    }

    AskStock(true);
    return !_Stock.empty();
}

std::pair<std::string_view, std::string> MCMcoRooms::HostedAs() const
{
    return _Setup.HdBuild.empty() ? std::pair<std::string_view, std::string>(MCMcoApi::ReduxEngine, _Stock)
                                  : std::pair<std::string_view, std::string>(MCMcoApi::ReduxHdEngine, _Setup.HdBuild);
}

MCMcoApi::MCResult<std::optional<MCMcoApi::MCRoom>> MCMcoRooms::ListedRoom(const std::string& roomId)
{
    {
        const std::scoped_lock lock(_Lock);
        const auto listed = std::ranges::find(_Seen.Rooms, roomId, &MCMcoApi::MCRoom::RoomId);

        if (_Seen.Listed && listed != _Seen.Rooms.end())
        {
            return *listed;
        }
    }

    const auto lobby = _Service->Lobby(_Peer, [&](const MCMcoApi::MCRoom& room) { return room.RoomId == roomId; });

    if (!lobby)
    {
        return std::unexpected(lobby.error());
    }

    return lobby->Rooms.empty() ? std::nullopt : std::optional(lobby->Rooms.front());
}

void MCMcoRooms::PollLobby()
{
    // Port-only (Redux HD): MCO won't change its mind on a name another player has: not asked again under it until the
    // lobby is opened again or another is typed (OpenLobby).
    if (!_InLobby && !_NameTaken.empty() && _NameTaken == _Peer.Username)
    {
        return;
    }

    if (!Registered())
    {
        return;
    }

    // MCO's Redux rooms on its stock build. Port-only (Redux HD; review WIP 15, MCO 6): kept as the answer is read, so
    // the cap on its rooms (MCMcoApi::RoomsKept) counts only these. Port-only (Redux HD): MCO's client's HD rooms too,
    // whatever their build: Redux HD's games settle versions as they join.
    auto lobby = _Service->Lobby(_Peer,
                                 [this](const MCMcoApi::MCRoom& room)
                                 {
                                     return room.Engine == MCMcoApi::ReduxHdEngine ||
                                            (room.Engine == MCMcoApi::ReduxEngine &&
                                             (_Stock.empty() || room.EngineBuild == _Stock));
                                 });

    if (!lobby)
    {
        HoldPolls(lobby.error());

        if (!SignsOut(lobby.error()))
        {
            const std::string why = RefusalText(lobby.error());
            Show([&](MCMcoSeen& seen) { seen.LobbyTrouble = why; });
        }

        return;
    }

    std::vector<MCMcoApi::MCRoom> rooms = std::move(lobby->Rooms);

    // Port-only (Redux HD): the lobby as it was is nothing new for the screens (INTERNET's list isn't made again).
    {
        const std::scoped_lock lock(_Lock);

        if (_Seen.Listed && _Seen.Rooms == rooms && _Seen.Online == lobby->Players && _Seen.LobbyTrouble.empty())
        {
            return;
        }
    }

    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Listed = true;
            seen.Rooms = std::move(rooms);
            seen.Online = lobby->Players;
            seen.LobbyTrouble.clear();
            seen.LobbyRevision++;
        });
}

// The room.

bool MCMcoRooms::Prepared(bool quiet)
{
    if (_Content.empty() && _Setup.Content)
    {
        const auto content = _Setup.Content();

        if (!content)
        {
            SDL_Log("MechCommander Online: the game data's fingerprint: %s", content.error().c_str());

            if (!quiet)
            {
                Refused(std::string(NoMatchText));
            }

            return false;
        }

        _Content = *content;
    }

    return Registered();
}

void MCMcoRooms::Join(std::string roomId, std::string password, std::string guestName)
{
    // Busy from the ask (each way the join ends says so), the last refusal gone: a screen waits on it at once.
    ++_JoinsAsked;
    Show(
        [&](MCMcoSeen& seen)
        {
            const auto listed =
                std::ranges::find_if(seen.Rooms, [&](const MCMcoApi::MCRoom& each) { return each.RoomId == roomId; });
            const std::string shown =
                listed != seen.Rooms.end() ? MCMcoApi::RoomShown(listed->Name) : std::string(SomeRoom);
            seen.Busy = true;
            seen.Doing = std::vformat(JoiningFormat, std::make_format_args(shown));
            seen.Refusal.clear();
            seen.Left.clear();
        });
    Post(
        [this, roomId = std::move(roomId), password = std::move(password), guestName = std::move(guestName)] mutable
        {
            --_JoinsAsked;

            if (!guestName.empty())
            {
                Rename(guestName);
            }

            DoJoin(roomId, std::move(password));
        });
}

void MCMcoRooms::EndJoinUnsaid()
{
    Show([this](MCMcoSeen& seen) { seen.Busy = _JoinsAsked > 0; });
}

void MCMcoRooms::DoJoin(const std::string& roomId, std::string password)
{
    std::optional<MCMcoApi::MCRoom> room;

    {
        const std::scoped_lock lock(_Lock);
        const auto listed =
            std::ranges::find_if(_Seen.Rooms, [&](const MCMcoApi::MCRoom& each) { return each.RoomId == roomId; });

        if (listed != _Seen.Rooms.end())
        {
            room = *listed;
        }
    }

    // Port-only (Redux HD): or called off (CANCEL, the service turning this game away) before MCO was asked.
    if (_Seat || CalledOff())
    {
        Wipe(password);
        EndJoinUnsaid();
        return;
    }

    if (!room)
    {
        Wipe(password);
        Refused(std::string(GoneText));
        return;
    }

    // The game's data read, the player in the lobby (Prepared says why not when its data can't be read).
    const bool prepared = Prepared();

    // Port-only (Redux HD): called off while MCO's lobby answered.
    if (CalledOff())
    {
        Wipe(password);
        EndJoinUnsaid();
        return;
    }

    if (!prepared)
    {
        Wipe(password);

        if (!_Content.empty())
        {
            Refused(std::string(UnreachableText));
        }

        return;
    }

    const std::string shown = MCMcoApi::RoomShown(room->Name);

    // As MCO's launcher holds a room to the player's data (a room naming none is joined, its match held to it).
    if (!room->EngineContent.empty() && !MCMcoApi::SameId(room->EngineContent, _Content))
    {
        Wipe(password);
        Refused(std::string(OtherDataText));
        return;
    }

    if (room->InGame || room->AdmissionClosed)
    {
        Wipe(password);
        Refused(std::vformat(StartedFormat, std::make_format_args(shown)));
        return;
    }

    if (room->MaxPlayers > 0 && room->Players >= room->MaxPlayers)
    {
        Wipe(password);
        Refused(std::vformat(FullFormat, std::make_format_args(shown)));
        return;
    }

    auto seat = _Service->JoinRoom(_Peer, *room, password, _Content, true);
    Wipe(password);

    if (!seat && SignsOut(seat.error()))
    {
        return;
    }

    // Port-only (Redux HD): called off while MCO answered: its seat goes back, and no room shows for a moment.
    if (CalledOff())
    {
        if (seat)
        {
            _InLobby = GiveBack(*seat);
        }

        EndJoinUnsaid();
        return;
    }

    if (!seat)
    {
        Refused(seat.error());
        return;
    }

    TakeSeat(std::move(*seat));
    // The room's chat from its start, as MCO's launcher's room reads it: the first poll brings its latest lines.
    _Seat->LastMessageId = 0;
    _InLobby = false;
    _NextPoll = Clock::now();
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Busy = false;
            seen.Room = MCMcoRoomSeen{.RoomId = room->RoomId,
                                      .Name = room->Name,
                                      .MaxPlayers = room->MaxPlayers,
                                      .Host = room->Host,
                                      .Locked = room->Locked};
        });
}

void MCMcoRooms::Host(std::string name, int32_t maxPlayers, std::string password)
{
    Post([this, name = std::move(name), maxPlayers, password = std::move(password)] mutable
         { DoHost(name, maxPlayers, std::move(password)); });
}

void MCMcoRooms::DoHost(const std::string& name, int32_t maxPlayers, std::string password)
{
    if (_Seat || !Prepared())
    {
        Wipe(password);
        return;
    }

    if (!HostKnown())
    {
        Wipe(password);
        Refused(std::string(NoBuildText));
        return;
    }

    const int32_t players = MCMcoApi::MatchCapacity(maxPlayers);
    Show(
        [](MCMcoSeen& seen)
        {
            seen.Busy = true;
            seen.Doing = std::string(HostingText);
            seen.Refusal.clear();
            seen.Left.clear();
        });
    const auto [engine, build] = HostedAs();
    auto seat = _Service->HostRoom(_Peer, name, players, password, build, _Content, engine);
    Wipe(password);

    if (!seat)
    {
        if (!SignsOut(seat.error()))
        {
            Refused(seat.error());
        }

        return;
    }

    TakeSeat(std::move(*seat));
    _InLobby = false;
    _NextPoll = Clock::now();
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Busy = false;
            seen.Room = MCMcoRoomSeen{
                .RoomId = _Seat->RoomId,
                .Name = name,
                .Hosting = true,
                .Players = {{.ClientId = _Peer.ClientId, .Username = _Peer.Username, .Ready = true, .Host = true}},
                .MaxPlayers = players,
                .Host = _Peer.Username};
        });
}

// Port-only (Redux HD; SPEC-mco-hosting.md): an internet game on MCO too, said only in the log.

void MCMcoRooms::HostBoth(MCMcoBoth both)
{
    Post([this, asked = AsksBoth(), both = std::move(both)] mutable { DoHostBoth(std::move(both), asked); });
}

uint64_t MCMcoRooms::AsksBoth()
{
    const uint64_t asked = ++_BothsAsked;
    Show([](MCMcoSeen& seen) { seen.BothRefusal = MCMcoBothRefusal::None; });
    return asked;
}

void MCMcoRooms::SayBothRefused(uint64_t asked)
{
    Show(
        [&](MCMcoSeen& seen)
        {
            if (asked == _BothsAsked)
            {
                seen.BothRefusal = _Refusal;
            }
        });
}

void MCMcoRooms::HearName(MCOptionalRef<const MCMcoApi::MCError> refused, const std::string& name)
{
    _Refusal = refused ? BothRefusalOf(*refused) : MCMcoBothRefusal::None;
    _NameTaken = _Refusal == MCMcoBothRefusal::NameTaken ? name : std::string();
    Show([&](MCMcoSeen& seen) { seen.NameTaken = _NameTaken; });
}

void MCMcoRooms::DoHostBoth(MCMcoBoth both, uint64_t asked)
{
    // Port-only (Redux HD; SPEC-mco-hosting.md's "Getting it back"): the room MCO made this guest's seat the host of is
    // the internet game's, as it is.
    if (_Seat && _Seat->Host && _Reclaiming && !_Both)
    {
        TieReclaimed(std::move(both));
        return;
    }

    // Port-only (Redux HD): the player on MCO as the lobby has it (Identified), whether or not INTERNET opened MCO's
    // lobby (its rooms switched off): the kept sign-in resumed, never written over, else a guest under the host's name.
    // MCO signed this game's guest out while the game lives on: a new guest, so the host's tries to host again
    // (MCMcoSeats::RehostEvery) can come back on MCO rather than each giving up at once.
    _Refusal = MCMcoBothRefusal::None;

    if (!_Seat)
    {
        Identified(both.GuestName, true);

        // The room shows its host by the name typed on INTERNET, not the one kept or the lobby opened with: taken before
        // anything is asked, as MCO may refuse the kept one (Registered).
        if (!both.GuestName.empty())
        {
            Rename(both.GuestName);
        }
    }

    if (_Seat || _Peer.PeerToken.empty() || !Prepared(true) || !HostKnown())
    {
        SDL_Log("MechCommander Online: the internet game isn't hosted there: %s",
                _Seat                                      ? "this game is in a room already"
                : _Peer.PeerToken.empty()                  ? "this game has no player there"
                : _Stock.empty() && _Setup.HdBuild.empty() ? "it names no build for its Redux rooms"
                                                           : "it can't be reached, or the game's data can't be read");

        SayBothRefused(asked);
        Wipe(both.Password);
        return;
    }

    const int32_t players = MCMcoApi::MatchCapacity(both.MaxPlayers);
    const auto [engine, build] = HostedAs();
    auto seat = _Service->HostRoom(_Peer, both.Name, players, both.Password, build, _Content, engine);
    HearName(seat, _Peer.Username);
    // A private internet game's room is locked (its password the game's code): kept should the room be taken back.
    const bool locked = !both.Password.empty();
    Wipe(both.Password);

    if (!seat)
    {
        if (!SignsOut(seat.error()))
        {
            SDL_Log("MechCommander Online: hosting the internet game's room: %s",
                    MCMcoApi::Describe(seat.error()).c_str());
            SayBothRefused(asked);
        }

        return;
    }

    SDL_Log("MechCommander Online: the internet game is hosted there too, as \"%s\"", both.Name.c_str());
    TakeSeat(std::move(*seat));
    _InLobby = false;
    _NextPoll = Clock::now();
    _DescribedMax = players;
    const std::string name = both.Name;
    _Both = std::move(both);
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.ClientId = _Peer.ClientId;
            seen.BothUnreachable = false;
            seen.HandedOn.reset();
            seen.Room = MCMcoRoomSeen{
                .RoomId = _Seat->RoomId,
                .Name = name,
                .Hosting = true,
                .Players = {{.ClientId = _Peer.ClientId, .Username = _Peer.Username, .Ready = true, .Host = true}},
                .MaxPlayers = players,
                .Host = _Peer.Username,
                .Both = true,
                .Locked = locked};
        });
}

void MCMcoRooms::TieReclaimed(MCMcoBoth both)
{
    _Reclaiming = false;

    // A private internet game's guests sit in its room by its code: the room's password made that (4.0.6.9's Edit
    // Room), as a room the game hosted has it; a public game's room keeps none.
    const bool locked = !both.Password.empty();
    bool passwordDue = false;
    std::chrono::seconds retryAfter{};

    if (locked)
    {
        if (const auto updated = _Service->UpdateRoom(_Peer, *_Seat, both.Name, _Described,
                                                      MCMcoApi::MatchCapacity(both.MaxPlayers), both.Password);
            !updated)
        {
            // Signed out: the seat is gone with the player's MCO.
            if (SignsOut(updated.error()))
            {
                Wipe(both.Password);
                return;
            }

            SDL_Log("MechCommander Online: room %s's password as the internet game's code: %s; asked again with its "
                    "description",
                    _Seat->RoomId.c_str(), MCMcoApi::Describe(updated.error()).c_str());
            passwordDue = true;
            retryAfter = std::chrono::seconds(updated.error().RetryAfter);
        }
    }

    // A password an earlier take-back left due is this one's or none.
    Wipe(_PasswordDue);

    if (passwordDue)
    {
        _PasswordDue = both.Password;
    }

    Wipe(both.Password);
    SDL_Log("MechCommander Online: room %s, which MCO made this game the host of, is the internet game's room now, as "
            "\"%s\"",
            _Seat->RoomId.c_str(), both.Name.c_str());
    // Described afresh, for the internet game's players: the room's description and seats were its old host's (a
    // password still due goes with the first, once MCO's retry time has come).
    _Described.clear();
    _DescribedMax = 0;
    _HeldDescription.reset();
    _DescribeFailed = 0;
    _DescribeAt = {};

    if (passwordDue)
    {
        _HeldDescription.emplace(std::string(), both.MaxPlayers);
        _DescribeFailed = 1;
        _DescribeAt = Clock::now() + RetryGap(_DescribeFailed, retryAfter);
    }

    _Both = std::move(both);
    _NextPoll = Clock::now();
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Reclaim.reset();
            seen.ClientId = _Peer.ClientId;
            seen.BothUnreachable = false;
            seen.HandedOn.reset();

            if (seen.Room)
            {
                seen.Room->Hosting = true;
                seen.Room->Both = true;
                seen.Room->Host = _Peer.Username;
                seen.Room->Locked = locked;
                seen.Room->PasswordDue = passwordDue;
            }
        });
}

void MCMcoRooms::Describe(std::string description, int32_t maxPlayers)
{
    Post([this, description = std::move(description), maxPlayers] { DoDescribe(description, maxPlayers); });
}

void MCMcoRooms::DoDescribe(const std::string& description, int32_t maxPlayers)
{
    const int32_t players = MCMcoApi::MatchCapacity(maxPlayers);

    if (!_Seat || !_Seat->Host || !_Both ||
        (description == _Described && players == _DescribedMax && _PasswordDue.empty()))
    {
        _HeldDescription.reset();
        return;
    }

    // MCO edits no room while its match is on: told when the match ends (EndMatch). Port-only (Redux HD): nor before
    // the time a failed one was to be asked again (its retry time kept, the newest description the one asked).
    if (_Match || Clock::now() < _DescribeAt)
    {
        _HeldDescription.emplace(description, maxPlayers);
        return;
    }

    _HeldDescription.reset();

    const std::optional<std::string_view> password =
        _PasswordDue.empty() ? std::nullopt : std::optional<std::string_view>(_PasswordDue);

    if (const auto updated = _Service->UpdateRoom(_Peer, *_Seat, _Both->Name, description, players, password); !updated)
    {
        // MCO busy or not answering: asked again at a poll MCO answers once its retry time has come (MCO's retry_after,
        // or longer after each failure: FailureGap), so its room never takes more players than the game has room for
        // (MCMcoSeats asks each change once). A refusal of its own stands.
        const MCMcoApi::MCError& error = updated.error();
        // A password still due is asked again whatever the failure but MCO's refusal of it (the room's guests wait on
        // it: PasswordDue); refused, its guests are told the room as it is.
        const bool refused = RefusesOutright(error);
        const bool again = error.Unreachable || error.Status == 0 || error.Status == TooManyStatus ||
                           error.Status >= ServerErrorStatus || (!_PasswordDue.empty() && !refused);

        if (refused && !_PasswordDue.empty())
        {
            SDL_Log("MechCommander Online: MCO refused room %s's password: its guests told the room without it",
                    _Seat->RoomId.c_str());
            Wipe(_PasswordDue);
            Show(
                [](MCMcoSeen& seen)
                {
                    if (seen.Room)
                    {
                        seen.Room->PasswordDue = false;
                    }
                });
        }

        SDL_Log("MechCommander Online: describing the internet game's room: %s%s", MCMcoApi::Describe(error).c_str(),
                again ? "; asked again once it's due" : "");

        if (again)
        {
            _HeldDescription.emplace(description, maxPlayers);
            _DescribeFailed++;
            _DescribeAt = Clock::now() + RetryGap(_DescribeFailed, std::chrono::seconds(error.RetryAfter));
        }

        return;
    }

    _DescribeFailed = 0;
    _Described = description;
    _DescribedMax = players;
    Wipe(_PasswordDue);
    Show(
        [&](MCMcoSeen& seen)
        {
            if (seen.Room)
            {
                seen.Room->MaxPlayers = players;
                seen.Room->PasswordDue = false;
            }
        });
}

void MCMcoRooms::Kick(std::string clientId)
{
    Post([this, clientId = std::move(clientId)] { DoKick(clientId); });
}

void MCMcoRooms::DoKick(const std::string& clientId)
{
    if (!_Seat || !_Seat->Host || !_Both)
    {
        SDL_Log("MechCommander Online: removing %s: this game doesn't host the internet game's room", clientId.c_str());
        return;
    }

    // Port-only (Redux HD): never the host's own seat, whoever names it (a guest's word of its seat).
    if (MCMcoApi::SameId(clientId, _Peer.ClientId))
    {
        SDL_Log("MechCommander Online: removing %s: it's this game's own seat; the host stays", clientId.c_str());
        return;
    }

    if (const auto kicked = _Service->KickPeer(_Peer, clientId); !kicked)
    {
        SDL_Log("MechCommander Online: removing %s from the internet game's room: %s", clientId.c_str(),
                MCMcoApi::Describe(kicked.error()).c_str());
    }
}

void MCMcoRooms::HandOnBoth(std::string clientId)
{
    Post([this, clientId = std::move(clientId)] { DoHandOnBoth(clientId); });
}

void MCMcoRooms::DoHandOnBoth(const std::string& clientId)
{
    if (!_Seat || !_Seat->Host || !_Both)
    {
        DoLeaveBoth();
        return;
    }

    // The host's match first: its MCO players' links end with this game (their games close, as MCO's do when the host
    // goes), and the room's next host starts its own.
    EndMatch(MCMatchEnd::Interrupted);

    if (const auto handed = _Service->TransferHost(_Peer, clientId); handed)
    {
        SDL_Log("MechCommander Online: the internet game's room handed on to %s", clientId.c_str());
        _Seat->Host = false;
    }
    else
    {
        SDL_Log("MechCommander Online: handing the internet game's room on to %s: %s; it closes as this game leaves",
                clientId.c_str(), MCMcoApi::Describe(handed.error()).c_str());
    }

    DoLeave();
}

void MCMcoRooms::TakeBoth(MCMcoBoth both)
{
    Post([this, asked = AsksBoth(), both = std::move(both)] mutable { DoTakeBoth(std::move(both), asked); });
}

void MCMcoRooms::DoTakeBoth(MCMcoBoth both, uint64_t asked)
{
    if (!_Seat || !_Silent)
    {
        DoHostBoth(std::move(both), asked);
        return;
    }

    SDL_Log("MechCommander Online: the internet game rolled over to this game; waiting for its room to be handed on");
    _Taking = MCTaking{.Both = std::move(both), .Until = Clock::now() + _Setup.HandOnWait, .Asked = asked};
    _NextPoll = Clock::now();
}

void MCMcoRooms::RetieBoth(uint16_t gamePort, MCMcoBridge::MCCarry carry)
{
    Post(
        [this, gamePort, carry = std::move(carry)] mutable
        {
            if (!_Both.has_value() || !_Seat)
            {
                SDL_Log("MechCommander Online: no internet game's room to tie to the room hosted again");
                return;
            }

            SDL_Log("MechCommander Online: the internet game's room is the rematch's, on port %u", gamePort);
            _Both->GamePort = gamePort;
            _Both->Carry = std::move(carry);
        });
}

void MCMcoRooms::TakeOverRoom(const MCMcoApi::MCRoomState& state)
{
    const bool hosting = std::ranges::any_of(state.Players, [&](const MCMcoApi::MCRoomPlayer& player)
                                             { return player.Host && player.ClientId == _Peer.ClientId; });

    if (!hosting)
    {
        if (Clock::now() >= _Taking->Until)
        {
            SDL_Log("MechCommander Online: the internet game's room wasn't handed on in time; hosting a new one");
            DoLeave();
            HostTaken();
        }

        return;
    }

    MCMcoBoth both = std::move(_Taking->Both);
    _Taking.reset();
    // A private game's room (its password the game's code, which the rollover keeps): locked still.
    const bool locked = !both.Password.empty();
    Wipe(both.Password);
    SDL_Log("MechCommander Online: the internet game's room was handed on to this game, as \"%s\"", both.Name.c_str());
    const int32_t players = MCMcoApi::MatchCapacity(both.MaxPlayers);
    const std::string name = state.Name.empty() ? both.Name : state.Name;
    _Seat->Host = true;
    _Silent = false;
    _SilentMatch.clear();
    // Described afresh: the old host's description and seats are its own.
    _Described.clear();
    _DescribedMax = 0;
    _Both = std::move(both);
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Seated = false;
            seen.ClientId = _Peer.ClientId;
            seen.BothUnreachable = false;
            seen.HandedOn.reset();
            seen.Room = MCMcoRoomSeen{.RoomId = _Seat->RoomId,
                                      .Name = name,
                                      .Hosting = true,
                                      .Players = state.Players,
                                      .MaxPlayers = players,
                                      .Host = _Peer.Username,
                                      .Both = true,
                                      .Locked = locked};
        });
}

void MCMcoRooms::AnswerHost(std::string requestId, bool accept)
{
    Post([this, requestId = std::move(requestId), accept] { DoAnswerHost(requestId, accept); });
}

void MCMcoRooms::DoAnswerHost(const std::string& requestId, bool accept)
{
    if (!_Seat || !_Seat->Host || !_Both || _Seat->RoomId.empty())
    {
        SDL_Log("MechCommander Online: answering host request %s: this game doesn't host the internet game's room",
                requestId.c_str());
        return;
    }

    // MCO's seats back to the game's own count while this game may still edit the room: they're its new host's after
    // (a password still due goes with them). Asked, they're undone should the hand-on fail, whatever MCO answered (an
    // answer lost, it may have taken them): back to the seats the game asked for last, one held for a retry's first.
    bool seatsWidened = false;
    const std::pair<std::string, int32_t> askedLast = _HeldDescription.value_or(std::pair(_Described, _DescribedMax));

    if (accept && !_Match)
    {
        seatsWidened = true;
        const int32_t widened = MCMcoApi::MatchCapacity(_Both->MaxPlayers);
        const std::optional<std::string_view> password =
            _PasswordDue.empty() ? std::nullopt : std::optional<std::string_view>(_PasswordDue);

        if (const auto updated = _Service->UpdateRoom(_Peer, *_Seat, _Both->Name, _Described, widened, password);
            !updated)
        {
            SDL_Log("MechCommander Online: the internet game's room's seats before its hand-on: %s",
                    MCMcoApi::Describe(updated.error()).c_str());
        }
        else
        {
            Wipe(_PasswordDue);
            Show(
                [&](MCMcoSeen& seen)
                {
                    if (seen.Room)
                    {
                        seen.Room->MaxPlayers = widened;
                        seen.Room->PasswordDue = false;
                    }
                });
        }
    }

    if (const auto answered = _Service->RespondRoomHost(_Peer, _Seat->RoomId, requestId, accept); answered)
    {
        SDL_Log("MechCommander Online: host request %s %s", requestId.c_str(), accept ? "accepted" : "rejected");
    }
    else
    {
        if (!SignsOut(answered.error()))
        {
            SDL_Log("MechCommander Online: answering host request %s: %s", requestId.c_str(),
                    MCMcoApi::Describe(answered.error()).c_str());
        }

        // Still the host (the request gone, MCO unreachable): MCO's seats back to what the game said it has room for
        // (none said, they were never narrowed), as a description is: asked again while MCO doesn't take it.
        if (seatsWidened && askedLast.second > 0 && _Seat && _Seat->Host && _Both)
        {
            // What MCO has now unknown (the widening's answer may be lost): sent whatever it took last.
            _DescribedMax = 0;
            SDL_Log("MechCommander Online: MCO didn't take the hand-on: the room's seats back to %d", askedLast.second);
            DoDescribe(askedLast.first, askedLast.second);
        }
    }

    Show([](MCMcoSeen& seen) { seen.HostAsk.reset(); });
    _NextPoll = Clock::now();
}

std::optional<MCMcoHostAsk> MCMcoRooms::HostAsk() const
{
    const std::scoped_lock lock(_Lock);
    return _Seen.HostAsk;
}

void MCMcoRooms::ClearHandedOn()
{
    Show([](MCMcoSeen& seen) { seen.HandedOn.reset(); });
}

void MCMcoRooms::KeepSeat(std::string roomId, int32_t maxPlayers, std::string host)
{
    Post([this, roomId = std::move(roomId), maxPlayers, host = std::move(host)]
         { DoKeepSeat(roomId, maxPlayers, host); });
}

void MCMcoRooms::DoKeepSeat(const std::string& roomId, int32_t maxPlayers, const std::string& host)
{
    if (!_Silent || !_Seat || !MCMcoApi::SameId(_Seat->RoomId, roomId))
    {
        SDL_Log("MechCommander Online: keeping the seat in room %s: this game has no quiet seat there", roomId.c_str());
        return;
    }

    SDL_Log("MechCommander Online: the internet game's room was handed to %s; this game's quiet seat in it is kept",
            host.c_str());

    if (_Taking)
    {
        Wipe(_Taking->Both.Password);
        _Taking.reset();
    }

    _Silent = false;
    _SilentMatch.clear();
    // The room's chat from its start, as a joined seat reads it: the first poll brings its latest lines.
    _Seat->LastMessageId = 0;
    _NextPoll = Clock::now();
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Seated = false;
            seen.Room = MCMcoRoomSeen{.RoomId = _Seat->RoomId,
                                      .Name = _Seat->Room,
                                      .MaxPlayers = MCMcoApi::MatchCapacity(maxPlayers),
                                      .Host = host,
                                      .Locked = _SatLocked};
        });
}

void MCMcoRooms::FollowHost(const MCMcoApi::MCRoomState& state)
{
    const auto named =
        std::ranges::find_if(state.Players, [](const MCMcoApi::MCRoomPlayer& player) { return player.Host; });

    // A poll naming no host, or a host row naming no client (none, or not an id), changes nothing: MCO names one while
    // the room lives.
    if (named == state.Players.end() || !MCMcoApi::IsHex(named->ClientId, MCMcoApi::ClientIdDigits))
    {
        return;
    }

    const bool ours = MCMcoApi::SameId(named->ClientId, _Peer.ClientId);

    if (_Seat->Host && !ours)
    {
        HandedAway(named->Username);
    }
    else if (!_Seat->Host && ours)
    {
        SDL_Log("MechCommander Online: MCO made this game the host of room %s%s", _Seat->RoomId.c_str(),
                _Both ? "" : "; INTERNET hosts it as an internet game too");
        _Seat->Host = true;
        _OwnAskPending = false;
        // Port-only (Redux HD; SPEC-mco-hosting.md's "Getting it back"): a guest's seat made host (its REQUEST HOST
        // accepted, or MCO's moderators) takes the room as an internet game: INTERNET hosts one, which HostBoth ties to it.
        _Reclaiming = !_Both;
        Show(
            [&](MCMcoSeen& seen)
            {
                seen.HostAsked = false;
                seen.AskAgainAt.reset();

                if (!seen.Room)
                {
                    return;
                }

                seen.Room->Hosting = true;

                if (_Reclaiming)
                {
                    seen.Reclaim = MCMcoReclaim{.RoomId = _Seat->RoomId,
                                                .Name = seen.Room->Name,
                                                .MaxPlayers = seen.Room->MaxPlayers,
                                                .Locked = seen.Room->Locked};
                }
            });
    }
}

void MCMcoRooms::RequestHost()
{
    // Shown asked at once, so REQUEST HOST asks once; the model's answer puts it right.
    Show([](MCMcoSeen& seen) { seen.HostAsked = true; });
    Post([this] { DoRequestHost(); });
}

void MCMcoRooms::DoRequestHost()
{
    std::string hostId;
    std::string hostName;
    bool waiting = false;

    {
        const std::scoped_lock lock(_Lock);

        if (_Seen.Room)
        {
            const auto host = std::ranges::find_if(_Seen.Room->Players,
                                                   [](const MCMcoApi::MCRoomPlayer& player) { return player.Host; });

            if (host != _Seen.Room->Players.end())
            {
                hostId = host->ClientId;
                hostName = host->Username;
            }
        }

        waiting = _OwnAskPending || (_Seen.AskAgainAt.has_value() && Clock::now() < *_Seen.AskAgainAt);
    }

    if (!_Seat || _Seat->Host || _Silent || _Match || _Seat->RoomId.empty() || hostId.empty() || waiting ||
        MCMcoApi::SameId(hostId, _Peer.ClientId))
    {
        Show([&](MCMcoSeen& seen) { seen.HostAsked = _OwnAskPending; });
        SDL_Log("MechCommander Online: REQUEST HOST not asked: %s", !_Seat || _Silent || _Seat->RoomId.empty()
                                                                        ? "this game is no room's guest"
                                                                    : _Seat->Host ? "this game hosts the room"
                                                                    : _Match      ? "the room's match is on"
                                                                    : waiting     ? "one is waiting, or MCO's wait runs"
                                                                                  : "the room names no other host");
        return;
    }

    const auto asked = _Service->RequestRoomHost(_Peer, _Seat->RoomId, hostId);

    if (!asked)
    {
        Show([](MCMcoSeen& seen) { seen.HostAsked = false; });

        if (!SignsOut(asked.error()))
        {
            SDL_Log("MechCommander Online: REQUEST HOST in room %s: %s", _Seat->RoomId.c_str(),
                    MCMcoApi::Describe(asked.error()).c_str());
            Refused(asked.error());
        }

        return;
    }

    _OwnAskPending = true;

    SDL_Log("MechCommander Online: asked %s for room %s (pending for %lld s)", hostName.c_str(), _Seat->RoomId.c_str(),
            static_cast<long long>(asked->count()));
    std::string line = std::format(AskedHostFormat, SaidHost(hostName));
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.HostAsked = true;
            SayInRoom(seen, std::move(line));
        });
    _NextPoll = Clock::now();
}

void MCMcoRooms::FollowOwnAsk(const std::optional<MCMcoApi::MCHostRequest>& request)
{
    const bool own = request.has_value() && !request->Incoming;
    const bool pending = own && request->Status == MCMcoApi::HostRequestPending;
    _OwnAskPending = pending;
    const std::optional<Clock::time_point> again = own && request->CooldownIn > std::chrono::seconds::zero()
                                                       ? std::optional(Clock::now() + request->CooldownIn)
                                                       : std::nullopt;
    std::string rejected;

    if (own && request->Status == MCMcoApi::HostRequestRejected && !request->RejectionId.empty() &&
        request->RejectionId != _RejectionSaid)
    {
        _RejectionSaid = request->RejectionId;
        rejected = std::format(RejectedHostFormat,
                               SaidHost(request->RejectedBy.empty() ? request->HostName : request->RejectedBy));
        SDL_Log("MechCommander Online: the host request in room %s was rejected; asked again in %lld s at the soonest",
                _Seat->RoomId.c_str(), static_cast<long long>(request->CooldownIn.count()));
    }

    Show(
        [&](MCMcoSeen& seen)
        {
            seen.HostAsked = pending;

            // MCO's wait in whole seconds, read again each poll: the time it ends kept unless it moved (a new wait), so
            // REQUEST HOST's count runs smoothly.
            if (!again.has_value() || !seen.AskAgainAt.has_value() ||
                std::chrono::abs(*again - *seen.AskAgainAt) > AskAgainDrift)
            {
                seen.AskAgainAt = again;
            }

            if (!rejected.empty())
            {
                SayInRoom(seen, std::move(rejected));
            }
        });
}

void MCMcoRooms::HandedAway(const std::string& host)
{
    const bool both = _Both.has_value();
    SDL_Log("MechCommander Online: MCO names %s the host of room %s; this game's seat is a guest's now%s", host.c_str(),
            _Seat->RoomId.c_str(), both ? ", the internet game's room no longer its own" : "");
    // The match closed while the seat is still the host's (MCO's players' links end with it).
    EndMatch(MCMatchEnd::Interrupted);
    _Seat->Host = false;
    _Reclaiming = false;

    if (_Both)
    {
        Wipe(_Both->Password);
        _Both.reset();
    }

    _Described.clear();
    _DescribedMax = 0;
    _HeldDescription.reset();
    _DescribeFailed = 0;
    _DescribeAt = {};
    Wipe(_PasswordDue);
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.HostAsk.reset();
            seen.Reclaim.reset();
            seen.BothUnreachable = false;

            if (seen.Room)
            {
                seen.Room->Hosting = false;
                seen.Room->Both = false;
                seen.Room->Host = host;
            }

            if (both)
            {
                seen.HandedOn = MCMcoHandedOn{.RoomId = _Seat->RoomId, .Host = host};
            }
        });
}

void MCMcoRooms::HostTaken()
{
    if (!_Taking)
    {
        return;
    }

    MCMcoBoth both = std::move(_Taking->Both);
    const uint64_t asked = _Taking->Asked;
    _Taking.reset();
    DoHostBoth(std::move(both), asked);
}

void MCMcoRooms::Sit(std::string roomId, std::string name, int32_t maxPlayers, std::string password,
                     std::string guestName)
{
    Post(
        [this, roomId = std::move(roomId), name = std::move(name), maxPlayers, password = std::move(password),
         guestName = std::move(guestName)] mutable
        {
            // Port-only (Redux HD): the player on MCO as hosting has it (Identified), whether or not INTERNET opened
            // MCO's lobby: the kept sign-in resumed, else a guest under the player's name.
            if (!_Seat && Identified(guestName, true) && !guestName.empty())
            {
                Rename(guestName);
            }

            DoSit(roomId, name, maxPlayers, std::move(password));
        });
}

void MCMcoRooms::DoSit(const std::string& roomId, const std::string& name, int32_t maxPlayers, std::string password)
{
    // Port-only (Redux HD; SPEC-mco-hosting.md's "Getting it back"): a guest already in its host's room, an ordinary
    // seat there (the room was MCO's till the internet game took it), sits quietly in place, READY.
    if (_Seat && !_Silent && !_Seat->Host && MCMcoApi::SameId(_Seat->RoomId, roomId))
    {
        _SatLocked = !password.empty();
        Wipe(password);
        SDL_Log("MechCommander Online: this game's seat in room %s is a quiet one now, the internet game's",
                roomId.c_str());

        if (!_Seat->Ready)
        {
            if (const auto ready = _Service->SetReady(_Peer, *_Seat, true); !ready && !SignsOut(ready.error()))
            {
                SDL_Log("MechCommander Online: READY in room %s: %s", roomId.c_str(),
                        MCMcoApi::Describe(ready.error()).c_str());
            }
        }

        _Silent = true;
        _SilentMatch.clear();
        _RejectionSaid.clear();
        _OwnAskPending = false;
        _NextPoll = Clock::now();
        Show(
            [&](MCMcoSeen& seen)
            {
                seen.Room.reset();
                seen.Seated = true;
                seen.ClientId = _Peer.ClientId;
                seen.SeatRoom = roomId;
                seen.HostAsked = false;
                seen.AskAgainAt.reset();
            });
        return;
    }

    if (_Seat || _Peer.PeerToken.empty() || !Prepared(true))
    {
        SDL_Log("MechCommander Online: no seat in the host's room: %s",
                _Seat ? "this game is in a room already" : "this game can't take one there now");
        Wipe(password);
        Show([&](MCMcoSeen& seen) { seen.SeatRoom = roomId; });
        return;
    }

    // Port-only (Redux HD): the host's room as MCO lists it (an HD room on its host's build), never guessed: one not
    // listed, or MCO's list not had, gets no seat, as one MCO refuses.
    auto listed = ListedRoom(roomId);

    if (!listed || !*listed)
    {
        if (listed || !SignsOut(listed.error()))
        {
            SDL_Log("MechCommander Online: no seat in the host's room: %s",
                    listed ? "MCO doesn't list it" : MCMcoApi::Describe(listed.error()).c_str());
        }

        Wipe(password);
        Show([&](MCMcoSeen& seen) { seen.SeatRoom = roomId; });
        return;
    }

    MCMcoApi::MCRoom room = std::move(**listed);
    room.RoomId = roomId;
    room.Name = name;
    room.MaxPlayers = MCMcoApi::MatchCapacity(maxPlayers);
    auto seat = _Service->JoinRoom(_Peer, room, password, _Content, true);
    _SatLocked = !password.empty();
    Wipe(password);

    if (!seat)
    {
        if (!SignsOut(seat.error()))
        {
            SDL_Log("MechCommander Online: no seat in the host's room: %s", MCMcoApi::Describe(seat.error()).c_str());
        }

        Show([&](MCMcoSeen& seen) { seen.SeatRoom = roomId; });
        return;
    }

    TakeSeat(std::move(*seat));
    _Silent = true;
    _InLobby = false;
    _NextPoll = Clock::now();
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Seated = true;
            seen.ClientId = _Peer.ClientId;
            seen.SeatRoom = roomId;
        });
}

void MCMcoRooms::Unsit()
{
    Post(
        [this]
        {
            if (_Taking)
            {
                Wipe(_Taking->Both.Password);
                _Taking.reset();
            }

            if (_Silent)
            {
                DoLeave();
            }
        });
}

void MCMcoRooms::TakeSeat(MCMcoApi::MCSeat seat)
{
    _Seat = std::move(seat);
    ++_Seats;
    Show([&](MCMcoSeen& seen) { seen.Seats = _Seats; });
}

void MCMcoRooms::LetSeatGo()
{
    _Seat.reset();
    _RoomPing.Clear();
    _Unsaid.clear();
    _Both.reset();
    _Described.clear();
    _DescribedMax = 0;
    _HeldDescription.reset();
    _DescribeFailed = 0;
    _DescribeAt = {};
    _Silent = false;
    _SilentMatch.clear();
    _RoomFailingSince.reset();
    _MatchTries = 0;
    _MatchTriesFor.clear();
    _Reclaiming = false;
    _RejectionSaid.clear();
    _OwnAskPending = false;
    _SatLocked = false;
    Wipe(_PasswordDue);
    _NextPoll = Clock::now();
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Room.reset();
            seen.Match = MCMcoMatchStage::None;
            seen.Seated = false;
            seen.HostAsk.reset();
            seen.HostAsked = false;
            seen.AskAgainAt.reset();
            seen.Reclaim.reset();
        });
}

void MCMcoRooms::Leave()
{
    // A join, or a look for the match on our games service, under way stops: the leave waits behind it on the model's
    // thread.
    ++_LeavesAsked;
    Post(
        [this]
        {
            DoLeave();

            // Port-only (Redux HD): out of the room is into MCO's lobby, which INTERNET may have left meanwhile (closed,
            // MCO's rooms switched off, or the service turning this game away).
            if (!_LobbyWanted)
            {
                LeaveLobby();
            }

            --_LeavesAsked;
        });
}

void MCMcoRooms::LeaveBoth()
{
    Post([this] { DoLeaveBoth(); });
}

void MCMcoRooms::DoLeaveBoth()
{
    // A quiet seat being taken over is the internet game's room too.
    const bool taking = _Taking.has_value();

    if (taking)
    {
        Wipe(_Taking->Both.Password);
        _Taking.reset();
    }

    if (_Both.has_value() || (taking && _Silent))
    {
        DoLeave();
    }
}

void MCMcoRooms::DoLeave()
{
    if (!_Seat)
    {
        return;
    }

    EndMatch(MCMatchEnd::Interrupted);
    _InLobby = GiveBack(*_Seat);
    LetSeatGo();
}

bool MCMcoRooms::GiveBack(const MCMcoApi::MCSeat& seat)
{
    // Leaving is registering back in the lobby.
    if (const auto left = _Service->LeaveRoom(_Peer, seat); !left)
    {
        SDL_Log("MechCommander Online: leaving the room: %s", MCMcoApi::Describe(left.error()).c_str());
        return false;
    }

    return true;
}

void MCMcoRooms::LetSeatGoAtQuit()
{
    // After the jobs asked before it (a LEAVE's leaving, a host's handing on): the seat may be gone by then.
    const auto done = std::make_shared<std::promise<void>>();
    const std::future<void> finished = done->get_future();
    Post(
        [this, done]
        {
            DoLetSeatGoAtQuit();
            done->set_value();
        });

    if (finished.wait_for(QuitSeatWait) != std::future_status::ready)
    {
        SDL_Log("MechCommander Online: the room's seat wasn't let go within %lld ms of quitting; MCO drops it as its "
                "polls stop",
                MsOf(QuitSeatWait));
    }
}

void MCMcoRooms::DoLetSeatGoAtQuit()
{
    if (!_Seat)
    {
        return;
    }

    // Out of MCO's lobby with the seat (unregister_peer); the account isn't signed out, to be resumed at the next start.
    if (const auto out = _Service->Unregister(_Peer, *_Seat); !out)
    {
        SDL_Log("MechCommander Online: letting go of the seat in room %s at the quit: %s", _Seat->RoomId.c_str(),
                MCMcoApi::Describe(out.error()).c_str());
        return;
    }

    _InLobby = false;
    LetSeatGo();
}

void MCMcoRooms::ClearLeft()
{
    Show([](MCMcoSeen& seen) { seen.Left.clear(); });
}

void MCMcoRooms::Say(std::string text)
{
    text = Trimmed(text, SayMost);

    if (text.empty())
    {
        return;
    }

    // Shown at once, as MCO's launcher shows it; MCO's copy takes its place (TakeMessages).
    std::string requestId = MCMcoApi::NewClientId();
    bool inRoom = false;
    uint64_t seats = 0;
    Show(
        [&](MCMcoSeen& seen)
        {
            if (!seen.Room)
            {
                return;
            }

            inRoom = true;
            seats = seen.Seats;
            seen.Room->Chat.push_back(MCMcoChatLine{
                .Name = MCMcoApi::Printable(seen.Username), .Text = MCMcoApi::Printable(text), .RequestId = requestId});

            if (seen.Room->Chat.size() > ChatLinesKept)
            {
                seen.Room->Chat.erase(seen.Room->Chat.begin());
            }
        });

    if (inRoom)
    {
        // Port-only (Redux HD): from the seat it was said in, not one taken since.
        Post(
            [this, seats, text = std::move(text), requestId = std::move(requestId)]
            {
                if (_Seats == seats)
                {
                    DoSay(text, requestId);
                }
            });
    }
}

void MCMcoRooms::SayBoth(std::string text)
{
    text = Trimmed(text, SayMost);

    if (text.empty())
    {
        return;
    }

    // Port-only (Redux HD; SPEC-mco-hosting.md's "The chat"): from the seat it was said in, not one taken since (a seat
    // being left and the next asked for, a line said meanwhile).
    uint64_t seats = 0;
    {
        const std::scoped_lock lock(_Lock);
        seats = _Seen.Seats;
    }

    Post(
        [this, seats, text = std::move(text)]
        {
            if (_Seat && _Seats == seats && (_Both || _Silent))
            {
                DoSay(text, MCMcoApi::NewClientId());
            }
        });
}

void MCMcoRooms::DoSay(const std::string& text, const std::string& requestId)
{
    if (!_Seat)
    {
        return;
    }

    const auto sent = _Service->SendMessage(_Peer, text, requestId, *_Seat);

    if (sent)
    {
        // Port-only (Redux HD): MCO's id for the line at once, as its launcher takes it, so a taking back that comes
        // before MCO's copy (MCO sends none of a line taken back) finds it.
        if (*sent > 0)
        {
            Show(
                [&](MCMcoSeen& seen)
                {
                    if (!seen.Room)
                    {
                        return;
                    }

                    const auto own = std::ranges::find_if(seen.Room->Chat, [&](const MCMcoChatLine& line)
                                                          { return line.Id == 0 && line.RequestId == requestId; });

                    if (own != seen.Room->Chat.end())
                    {
                        own->Id = *sent;
                    }

                    std::erase_if(seen.Room->Chat, [&](const MCMcoChatLine& line)
                                  { return line.Id == *sent && _Unsaid.contains(line.Id); });
                });
        }

        // MCO's copy, with its id, at once.
        _NextPoll = Clock::now();
        return;
    }

    if (SignsOut(sent.error()))
    {
        return;
    }

    SDL_Log("MechCommander Online: the room's chat line (%zu bytes) wasn't sent: %s", text.size(),
            MCMcoApi::Describe(sent.error()).c_str());

    // Unsent: the line gives way to why (MCO's own sentence, when it said one).
    const std::string why = RefusalText(sent.error());
    const std::string said = why == UnreachableText ? std::string(NotSentText) : why;
    Show(
        [&](MCMcoSeen& seen)
        {
            if (!seen.Room)
            {
                return;
            }

            const auto own = std::ranges::find_if(seen.Room->Chat, [&](const MCMcoChatLine& line)
                                                  { return line.Id == 0 && line.RequestId == requestId; });

            if (own != seen.Room->Chat.end())
            {
                *own = MCMcoChatLine{.Text = said};
            }
        });
}

void MCMcoRooms::TakeMessages(const std::vector<MCMcoApi::MCRoomMessage>& messages, const std::vector<int64_t>& removed)
{
    // Port-only (Redux HD), as MCO's launcher 4.0.6.9: lines MCO took back stay out, a copy coming with or after it too;
    // those this answer takes back, whatever the kept ones' cap drops.
    _Unsaid.insert(removed.begin(), removed.end());

    while (_Unsaid.size() > RemovedKept)
    {
        _Unsaid.erase(_Unsaid.begin());
    }

    const std::set<int64_t> takenNow(removed.begin(), removed.end());
    const auto taken = [&](int64_t id) { return _Unsaid.contains(id) || takenNow.contains(id); };

    // Port-only (Redux HD): the lines made first, outside the lock (each through Printable), so the game's thread never
    // waits on them; a poll gives MCMcoApi::MessagesKept at most (MessagesFrom). The player's own lines taken back
    // before MCO's id for them came: their places go by their request ids.
    std::vector<MCMcoChatLine> lines;
    std::set<std::string> takenOwn;

    for (const MCMcoApi::MCRoomMessage& message : messages)
    {
        std::optional<MCMcoChatLine> line = ChatLineOf(message);

        if (!line)
        {
            continue;
        }

        if (taken(line->Id))
        {
            if (!line->RequestId.empty())
            {
                takenOwn.insert(line->RequestId);
            }

            continue;
        }

        lines.push_back(std::move(*line));
    }

    if (lines.empty() && removed.empty() && takenOwn.empty())
    {
        return;
    }

    Show(
        [&](MCMcoSeen& seen)
        {
            if (!seen.Room)
            {
                return;
            }

            std::vector<MCMcoChatLine>& chat = seen.Room->Chat;
            std::erase_if(chat,
                          [&](const MCMcoChatLine& line)
                          {
                              return line.Id > 0 ? taken(line.Id)
                                                 : !line.RequestId.empty() && takenOwn.contains(line.RequestId);
                          });
            std::set<int64_t> had;

            for (const MCMcoChatLine& line : chat)
            {
                had.insert(line.Id);
            }

            for (MCMcoChatLine& line : lines)
            {
                // The player's own line, shown as it was said (with MCO's id once send_message answered): MCO's copy
                // takes its place.
                const auto own =
                    line.RequestId.empty()
                        ? chat.end()
                        : std::ranges::find_if(
                              chat, [&](const MCMcoChatLine& said)
                              { return said.RequestId == line.RequestId && (said.Id == 0 || said.Id == line.Id); });

                if (own != chat.end())
                {
                    had.insert(line.Id);
                    *own = std::move(line);
                }
                else if (had.insert(line.Id).second)
                {
                    chat.push_back(std::move(line));
                }
            }

            if (chat.size() > ChatLinesKept)
            {
                chat.erase(chat.begin(), chat.begin() + static_cast<std::ptrdiff_t>(chat.size() - ChatLinesKept));
            }
        });
}

std::optional<MCMcoChatLine> MCMcoRooms::ChatLineOf(const MCMcoApi::MCRoomMessage& message)
{
    MCMcoChatLine line{.Id = message.Id, .RequestId = message.RequestId, .SenderId = message.SenderId};

    if (message.System)
    {
        const std::string player = MCMcoApi::Printable(message.EventPlayer);
        line.Event = message.Event;
        line.About = player;
        const auto said = std::ranges::find(EventsSaid, std::string_view(message.Event), &MCEventSaid::Event);

        if (!player.empty() && said != EventsSaid.end())
        {
            line.Text = std::vformat(said->Format, std::make_format_args(player));
        }
        else if (!player.empty() && message.EventKind == LaunchRequestedKind)
        {
            line.Text = std::format(LaunchRequestedFormat, player);
        }
        else if (message.EventKind == GameStartedKind)
        {
            line.Text = std::string(GameStartedText);
        }
        else
        {
            // Port-only (Redux HD): a sentence of MCO's own can have a name in it: a slur in it starred out.
            line.Text = MCMcoApi::Printable(MCNameFilter::Starred(message.Text));
        }

        return line.Text.empty() ? std::nullopt : std::optional<MCMcoChatLine>(std::move(line));
    }

    line.Name = MCMcoApi::Printable(message.Username);
    line.Text = MCMcoApi::Printable(message.Text);

    // A picture, a GIF or a voice message: what it was, said as the sender's.
    if (line.Text.empty())
    {
        const auto kind = std::ranges::find(KindsSaid, std::string_view(message.Kind), &MCKindSaid::Kind);

        if (kind == KindsSaid.end() || line.Name.empty())
        {
            return std::nullopt;
        }

        line.Text = std::format("{} {}", line.Name, kind->Said);
        line.Name.clear();
    }

    return line;
}

void MCMcoRooms::LeftRoom(std::string why)
{
    // Port-only (Redux HD): a guest's quiet seat, or the internet game's room, goes without a word on the screens.
    if (_Silent || _Both)
    {
        SDL_Log("MechCommander Online: out of the internet game's room: %s", why.c_str());

        // Said before the room goes, so the host's game reads why with the room gone (MCMcoSeats: its waiting cards go).
        if (_Both)
        {
            Show([&](MCMcoSeen& seen) { seen.BothUnreachable = why == UnreachableText; });
        }

        EndMatch(MCMatchEnd::Interrupted);
        _InLobby = false;
        LetSeatGo();
        // A room being taken over gone (its host crashed: MCO closed it): the game's own, new.
        HostTaken();
        return;
    }

    // Said before the match's link ends: the game asks why as it notices that it has (MCRoomEnd::SessionLost).
    Show([&](MCMcoSeen& seen) { seen.Left = std::move(why); });
    EndMatch(MCMatchEnd::Interrupted);
    _InLobby = false;
    LetSeatGo();
}

void MCMcoRooms::PollRoom()
{
    // Port-only (Redux HD; review #20): the internet game's match ends as its bridge stops (MCO's relay dropped the
    // host): the room waits again and LET IN is said to have failed, never stuck in a match no one can reach.
    if (_Both && _Seat && _Seat->Host && _Match && _Hosted && !_Hosted->Running())
    {
        SDL_Log("MechCommander Online: the internet game's relay link ended (%s); its match %s is over",
                _Hosted->Ended().c_str(), _Match->SessionHex.c_str());
        EndMatch(MCMatchEnd::Interrupted);
        Refused(std::string(LetInFailedText));
    }

    // A quiet seat's game is in its room's match on our links: it's reported running, so MCO keeps the seat.
    const bool running = _Silent ? !_SilentMatch.empty()
                                 : _Match.has_value() && _GameIn &&
                                       ((_Guest && _Guest->Running()) || _Ours || (_Hosted && _Hosted->Running()));
    const std::string session = _Silent ? _SilentMatch : _Match ? _Match->SessionHex : std::string();
    // Port-only (Redux HD): the match's ping, told once with the game in it (told again after a poll that failed).
    const bool pinging = !_Silent && running && _Ping.has_value();
    // Port-only (Redux HD): an HD room's own ping, told while its player waits: a match has its own.
    // A quiet seat's player is in the host's game, not in MCO's room.
    const bool waits = session.empty() && !_Silent;
    _RoomPing.Collect(Clock::now());
    const auto state = _Service->RoomPoll(_Peer, *_Seat, session, running, pinging ? _Ping : std::nullopt,
                                          waits && !_Battle ? _RoomPing.Due(Clock::now()) : std::nullopt);

    if (state && pinging)
    {
        _Ping.reset();
    }

    std::string host;

    {
        const std::scoped_lock lock(_Lock);
        host = _Seen.Room ? _Seen.Room->Host : std::string();
    }

    if (!state)
    {
        if (SignsOut(state.error()))
        {
            return;
        }

        HoldPolls(state.error());
        SDL_Log("MechCommander Online: the room's poll: %s", MCMcoApi::Describe(state.error()).c_str());

        // MCO unreachable or busy for a moment isn't the room gone: it's asked again. Port-only (Redux HD): given up
        // once its polls have failed for a time, however far apart (MCO's retry_after, the gaps growing).
        const Clock::time_point now = Clock::now();

        if (!_RoomFailingSince)
        {
            _RoomFailingSince = now;
        }

        if (now - *_RoomFailingSince >= _Setup.RoomLostAfter)
        {
            LeftRoom(std::string(UnreachableText));
        }

        return;
    }

    _RoomFailingSince.reset();

    // Port-only (Redux HD), as MCO's launcher 4.0.6.9: a stale removal's answer is set aside whole.
    if (state->Stale)
    {
        SDL_Log("MechCommander Online: a removal from the room while MCO still names it as this game's, set aside");
        return;
    }

    if (state->Gone)
    {
        LeftRoom(LeftText(state->GoneWhy, host, _Match.has_value(), state->GoneBy));
        return;
    }

    if (_Setup.Dial)
    {
        const std::optional<MCMcoApi::MCRoomPingOffer>& asked = state->RoomPing;
        _RoomPing.Follow(
            _Silent ? std::nullopt : asked, !waits || _Battle || state->Start.has_value(),
            [dial = _Setup.Dial, asked]() -> std::optional<MCMcoApi::MCMilliseconds>
            {
                const auto probed = MCMcoBridge::Probe(
                    dial(MCMcoApi::MCMatch{.RelayHost = asked->Scope.Host, .RelayPort = asked->Scope.Port}));
                return probed ? std::optional(probed->RoundTrip) : std::nullopt;
            },
            Clock::now());
    }

    // Port-only (Redux HD): the internet game's room's description MCO didn't take, asked again now it answers.
    DescribeHeld();

    // A quiet seat shows nothing and plays no match: its room's lines reach the game through its host.
    if (_Silent)
    {
        _SilentMatch = state->Start ? state->Start->SessionHex : std::string();

        // Port-only (Redux HD): the internet game rolled over to this game, which waits to be handed the room.
        if (_Taking)
        {
            TakeOverRoom(*state);
        }

        return;
    }

    // Port-only (Redux HD; SPEC-mco-hosting.md's "Following MCO's host"): the seat is the host MCO names, both ways,
    // between matches: a move mid-battle (MCO's moderators) is followed once it's over, its players' links kept.
    if (!_Match)
    {
        FollowHost(*state);
    }

    // Port-only (Redux HD; SPEC-mco-hosting.md's "Getting it back"): a guest's own REQUEST HOST, as MCO has it.
    if (!_Seat->Host)
    {
        FollowOwnAsk(state->HostRequest);
    }

    // Port-only (Redux HD; SPEC-mco-hosting.md's "When an MCO player asks to host"): a request for the internet game's
    // room, asked of its host while MCO names it pending.
    std::optional<MCMcoHostAsk> ask;

    if (const auto& request = state->HostRequest; _Both && _Seat->Host && request && request->Incoming &&
                                                  request->Status == MCMcoApi::HostRequestPending &&
                                                  MCMcoApi::IsHex(request->Id, MCMcoApi::ClientIdDigits))
    {
        ask = MCMcoHostAsk{.Id = request->Id, .Name = request->Name};
    }

    // The players first: a line's sayer, or the player MCO's own line is about, is in the room by the time it shows.
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.HostAsk = std::move(ask);

            if (!seen.Room)
            {
                return;
            }

            seen.Room->Players = state->Players;

            if (!_Seat->RoomId.empty())
            {
                seen.Room->RoomId = _Seat->RoomId;
            }

            if (!state->Name.empty())
            {
                seen.Room->Name = state->Name;
            }

            if (const std::string named = HostOf(state->Players); !named.empty())
            {
                seen.Room->Host = named;
            }
        });
    TakeMessages(state->Messages, state->Removed);

    // A guest plays the host's match once (its start signal stays while the match runs), trying again a few times
    // when the relay or the host wasn't ready for it; its last try failed, that's said (the host's next START is tried
    // afresh). Port-only (Redux HD; review WIP 15, MCO 3): the tries are that match's, so a new START (another session)
    // starts its own, at once.
    if (!_Seat->Host && state->Start && !_Match && state->Start->SessionHex != _MatchTriesFor)
    {
        _MatchTriesFor = state->Start->SessionHex;
        _MatchTries = 0;
    }

    if (!_Seat->Host && state->Start && !_Match && state->Start->SessionHex != _Played &&
        (_MatchTries == 0 || Clock::now() - _MatchTried >= _Setup.MatchRetryEvery))
    {
        _MatchTried = Clock::now();
        PlayAsGuest(*state->Start);

        if (_Match || ++_MatchTries >= MatchTries)
        {
            if (!_Match && _Played != state->Start->SessionHex)
            {
                SDL_Log("MechCommander Online: match %s couldn't be joined in %d tries",
                        state->Start->SessionHex.c_str(), MatchTries);
                Refused(std::string(NoMatchText));
            }

            _Played = _Match ? std::string() : state->Start->SessionHex;
            _MatchTries = 0;
        }
    }
}

void MCMcoRooms::Start()
{
    Post([this] { DoStart(); });
}

void MCMcoRooms::DoStart()
{
    std::optional<MCMcoRoomSeen> room;

    {
        const std::scoped_lock lock(_Lock);
        room = _Seen.Room;
    }

    if (!_Seat || !_Seat->Host || _Match || !room || !Startable(*room))
    {
        return;
    }

    Show(
        [](MCMcoSeen& seen)
        {
            seen.Match = MCMcoMatchStage::Starting;
            seen.Refusal.clear();
        });
    const auto match = _Service->CreateSession(_Peer, _Seat->Build, _Content, _Seat->Engine);

    if (!match)
    {
        Show([](MCMcoSeen& seen) { seen.Match = MCMcoMatchStage::None; });
        Refused(match.error());
        return;
    }

    HostMatch(*match);
}

void MCMcoRooms::StartBoth(bool battle)
{
    // LET IN asks afresh: its last failure goes at once, so the room no longer says it (MCMcoSeats::LetInFailed).
    if (!battle)
    {
        Show([](MCMcoSeen& seen) { seen.Refusal.clear(); });
    }

    Post([this, battle] { DoStartBoth(battle); });
}

void MCMcoRooms::DoStartBoth(bool battle)
{
    if (!_Both || !_Seat || !_Seat->Host || _Match)
    {
        return;
    }

    std::optional<MCMcoRoomSeen> room;

    {
        const std::scoped_lock lock(_Lock);
        room = _Seen.Room;
    }

    // MCO's Start wants two players at least in its room, every one READY (its launcher's rule).
    if (!room || !Startable(*room))
    {
        if (battle)
        {
            OffForBattle("it has fewer than two players there, or one not READY");
        }
        else
        {
            Refused(std::string(LetInFailedText));
        }

        return;
    }

    Show(
        [](MCMcoSeen& seen)
        {
            seen.Match = MCMcoMatchStage::Starting;
            seen.Refusal.clear();
        });
    const auto match = _Service->CreateSession(_Peer, _Seat->Build, _Content, _Seat->Engine);

    if (!match)
    {
        Show([](MCMcoSeen& seen) { seen.Match = MCMcoMatchStage::None; });
        SDL_Log("MechCommander Online refused the internet game's START: %s",
                MCMcoApi::Describe(match.error()).c_str());

        if (battle)
        {
            OffForBattle("MCO refused its START");
        }
        else
        {
            Refused(std::string(LetInFailedText));
        }

        return;
    }

    HostMatch(*match);

    if (battle && !_Match)
    {
        OffForBattle("its relay couldn't be reached");
    }
}

void MCMcoRooms::BothMatchOver()
{
    Post(
        [this]
        {
            if (_Both && _Match)
            {
                // Port-only (Redux HD): one whose relay link ended before the battle did was cut short for MCO's
                // players, whatever the poll hasn't seen yet.
                EndMatch(_Hosted && !_Hosted->Running() ? MCMatchEnd::Interrupted : MCMatchEnd::Played);
            }
        });
}

void MCMcoRooms::CallOffBoth(bool failed)
{
    Post(
        [this, failed]
        {
            if (_Both && _Match && _Seat && _Seat->Host)
            {
                SDL_Log("MechCommander Online: no player let in joined the internet game%s; match %s called off",
                        failed ? "" : " (all left MCO's room)", _Match->SessionHex.c_str());
                EndMatch(MCMatchEnd::CalledOff);

                if (failed)
                {
                    Refused(std::string(LetInFailedText));
                }
            }
        });
}

void MCMcoRooms::OffForBattle(std::string_view why)
{
    SDL_Log("MechCommander Online: the internet game's battle is off MCO: %.*s", static_cast<int>(why.size()),
            why.data());
    Show([](MCMcoSeen& seen) { seen.Refusal.clear(); });
    DoLeave();
}

// The match.

void MCMcoRooms::HostMatch(const MCMcoApi::MCMatch& match)
{
    // Port-only (Redux HD): the internet game's room is already hosted, on its own port in its own network.
    const bool both = _Both.has_value();
    const auto callOff = [&](std::string why)
    {
        if (const auto closed = _Service->CloseSession(_Peer, match.SessionHex); !closed)
        {
            SDL_Log("MechCommander Online: calling the match off: %s", MCMcoApi::Describe(closed.error()).c_str());
        }

        _Hosted.reset();
        _Match.reset();
        _Ping.reset();
        SDL_Log("MechCommander Online: the match couldn't start: %s", why.c_str());
        Show(
            [&](MCMcoSeen& seen)
            {
                seen.Match = MCMcoMatchStage::None;
                seen.GamePort = 0;
                seen.SessionName.clear();
                seen.Refusal = std::string(both ? LetInFailedText : NoMatchText);
            });
    };

    const MCMcoBridge::MCDial dial = _Setup.Dial(match);
    const auto probed = MCMcoBridge::Probe(dial);

    if (!probed)
    {
        callOff(std::format("the relay's epoch: {}", probed.error()));
        return;
    }

    const uint16_t port = both ? _Both->GamePort : _Setup.GamePort();

    if (port == 0)
    {
        callOff("no free port for the game");
        return;
    }

    _Cancel = false;
    _Match = match;
    _Ping = match.LatencyWanted ? std::optional(probed->RoundTrip) : std::nullopt;

    if (!both)
    {
        Show(
            [&](MCMcoSeen& seen)
            {
                seen.Match = MCMcoMatchStage::HostGame;
                seen.GamePort = port;
                seen.SessionName = MCMcoApi::MatchSession(match.SessionHex);
                seen.Capacity = MCMcoApi::MatchCapacity(match.Capacity);
                seen.MatchName = MCMcoApi::MatchName(_Peer.Username);
            });
    }
    else
    {
        // Port-only (Redux HD): MCO's players join the internet game under the match's name, as MCO's relay helper
        // wants (MCMcoSeats::JoinName); its own players keep the game's.
        Show([&](MCMcoSeen& seen) { seen.SessionName = MCMcoApi::MatchSession(match.SessionHex); });
    }

    // The game hosts on the port (the screens do it): its answer to the session query is awaited, as the launcher's.
    if (!both && !MCMcoBridge::WaitForHostGame(port, _Setup.HostGameMs, _Cancel))
    {
        callOff(_Cancel ? "the game couldn't host it" : "the game didn't answer on its port");
        return;
    }

    const auto ticket = _Service->Ticket(_Peer, match, probed->Epoch, true);

    if (!ticket)
    {
        callOff(MCMcoApi::Describe(ticket.error()));
        return;
    }

    const auto note = [](std::string_view said)
    { SDL_Log("MechCommander Online's relay: %.*s", static_cast<int>(said.size()), said.data()); };
    auto hosted = both ? MCMcoBridge::MCHost::Start(dial, ticket->Ticket, port, _Both->Carry, note)
                       : MCMcoBridge::MCHost::Start(dial, ticket->Ticket, port, note);

    if (!hosted)
    {
        callOff(hosted.error());
        return;
    }

    _Hosted = std::move(*hosted);

    // A match MCO wasn't told of can't be joined: it's called off, as the launcher calls it off.
    if (const auto published = _Service->PublishReady(_Peer, match.SessionHex); !published)
    {
        callOff(MCMcoApi::Describe(published.error()));
        return;
    }

    _GameIn = true;
    SDL_Log("MechCommander Online: match %s started, hosted from this game%s", match.SessionHex.c_str(),
            both ? " (the internet game's)" : "");
    Show([](MCMcoSeen& seen) { seen.Match = MCMcoMatchStage::Playing; });
}

void MCMcoRooms::PlayAsGuest(const MCMcoApi::MCMatch& match)
{
    // As MCO's launcher holds a match to the player's data before starting its game.
    if (!MCMcoApi::SameId(match.EngineContent, _Content))
    {
        _Played = match.SessionHex;
        Refused(std::string(OtherDataText));
        return;
    }

    Show(
        [](MCMcoSeen& seen)
        {
            seen.Match = MCMcoMatchStage::Starting;
            seen.Refusal.clear();
        });

    // Port-only (Redux HD; SPEC-mco-hosting.md's "Our network in an MCO host's battles"): a Redux HD host's battle on
    // our games service too is joined over our links.
    if (std::optional<MCServiceMcoGame> ours = OurGame(match))
    {
        // Left as it was found: not joined (the leave comes next).
        if (CalledOff())
        {
            return;
        }

        _Match = match;
        _Ours = true;
        _GameIn = false;
        _Cancel = false;
        SDL_Log("MechCommander Online: the match %s is game %s on our games service (port %u): joined over our links",
                match.SessionHex.c_str(), ours->Code.c_str(), static_cast<unsigned>(ours->Port));
        Show(
            [&](MCMcoSeen& seen)
            {
                seen.Match = MCMcoMatchStage::JoinGame;
                seen.GamePort = ours->Port;
                seen.GameCode = std::move(ours->Code);
                seen.Capacity = MCMcoApi::MatchCapacity(match.Capacity);
                seen.MatchName = MCMcoApi::MatchName(_Peer.Username);
            });
        return;
    }

    // Left while looking: no relay joined (the leave comes next).
    if (CalledOff())
    {
        return;
    }

    JoinOverRelay(match);
}

bool MCMcoRooms::StoppingNow() const
{
    const std::scoped_lock lock(_Lock);
    return _Stopping;
}

std::optional<MCServiceMcoGame> MCMcoRooms::OurGame(const MCMcoApi::MCMatch& match)
{
    const std::optional<std::string> key = MCMcoApi::SessionKeyOf(match.SessionHex);

    if (!key || !_Seat || _Seat->Engine != MCMcoApi::ReduxHdEngine || _OursTried == match.SessionHex ||
        !MCInternetGame::Available())
    {
        return std::nullopt;
    }

    _OursTried = match.SessionHex;
    // A match called off before (GameFailed) doesn't cut this one's look short.
    _Cancel = false;
    const Clock::time_point until = Clock::now() + _Setup.OursWait;
    const std::function<bool()> stopped = [this] { return _Cancel || CalledOff() || StoppingNow(); };

    // The host's game may still be starting: asked again until the wait is up.
    for (;;)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now());

        if (left <= std::chrono::milliseconds::zero() || stopped())
        {
            SDL_Log("MechCommander Online: the match %s isn't on our games service: joined over MCO's relay",
                    match.SessionHex.c_str());
            return std::nullopt;
        }

        if (std::optional<MCServiceMcoGame> ours = MCInternetGame::McoGame(*key, left, stopped))
        {
            return ours;
        }

        // The next look, its wait cut short by a call-off or quitting, never past the wait.
        const Clock::time_point next = std::min(until, Clock::now() + OursLookEvery);

        while (Clock::now() < next && !stopped())
        {
            std::this_thread::sleep_for(std::min<Clock::duration>(OursStopCheckEvery, next - Clock::now()));
        }
    }
}

void MCMcoRooms::JoinOverRelay(const MCMcoApi::MCMatch& match)
{
    const auto failed = [&](std::string why)
    {
        SDL_Log("MechCommander Online: joining the match: %s", why.c_str());

        if (SaysSessionGone(why))
        {
            if (const auto reported = _Service->ReportSessionMissing(_Peer, match.SessionHex); !reported)
            {
                SDL_Log("MechCommander Online: telling MCO the match's session had gone: %s",
                        MCMcoApi::Describe(reported.error()).c_str());
            }
        }

        // Port-only (Redux HD): a match that was to be joined over our links is let go, for the poll to try it again.
        if (_Ours)
        {
            MatchGone();
            return;
        }

        Show([](MCMcoSeen& seen) { seen.Match = MCMcoMatchStage::None; });
    };

    const MCMcoBridge::MCDial dial = _Setup.Dial(match);
    const auto probed = MCMcoBridge::Probe(dial);

    if (!probed)
    {
        failed(std::format("the relay's epoch: {}", probed.error()));
        return;
    }

    const auto ticket = _Service->Ticket(_Peer, match, probed->Epoch, false);

    if (!ticket)
    {
        failed(ticket.error().Message);
        return;
    }

    auto guest = MCMcoBridge::MCGuest::Start(
        dial, ticket->Ticket, [](std::string_view note)
        { SDL_Log("MechCommander Online's relay: %.*s", static_cast<int>(note.size()), note.data()); });

    if (!guest)
    {
        failed(guest.error());
        return;
    }

    _Guest = std::move(*guest);
    _Match = match;
    _Ours = false;
    _Ping = match.LatencyWanted ? std::optional(probed->RoundTrip) : std::nullopt;
    _GameIn = false;
    _Cancel = false;
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Match = MCMcoMatchStage::JoinGame;
            seen.GamePort = _Guest->Port();
            seen.GameCode.clear();
            seen.Capacity = MCMcoApi::MatchCapacity(match.Capacity);
            seen.MatchName = MCMcoApi::MatchName(_Peer.Username);
        });
}

void MCMcoRooms::GameFailed()
{
    _Cancel = true;
    Post(
        [this]
        {
            if (_Match && _Seat && !_Seat->Host)
            {
                _Played = _Match->SessionHex;
            }

            EndMatch(MCMatchEnd::CalledOff);
            Refused(std::string(NoMatchText));
        });
}

void MCMcoRooms::OverRelay()
{
    Post(
        [this]
        {
            if (!_Match || !_Ours || !_Seat || _Seat->Host)
            {
                return;
            }

            SDL_Log("MechCommander Online: the match %s couldn't be joined over our links in time: over MCO's relay",
                    _Match->SessionHex.c_str());
            Show(
                [](MCMcoSeen& seen)
                {
                    seen.Match = MCMcoMatchStage::Starting;
                    seen.GameCode.clear();
                });
            const MCMcoApi::MCMatch match = *_Match;
            JoinOverRelay(match);
        });
}

void MCMcoRooms::GameInMatch()
{
    Post(
        [this]
        {
            if (!_Match)
            {
                return;
            }

            _GameIn = true;
            Show([](MCMcoSeen& seen) { seen.Match = MCMcoMatchStage::Playing; });
        });
}

void MCMcoRooms::GameEnded()
{
    Post(
        [this]
        {
            if (_Match && _Seat && !_Seat->Host)
            {
                _Played = _Match->SessionHex;
            }

            EndMatch(_GameIn ? MCMatchEnd::Played : MCMatchEnd::CalledOff);
        });
}

void MCMcoRooms::StopBridges()
{
    if (_Guest)
    {
        _Guest->Stop();
        _Guest.reset();
    }

    if (_Hosted)
    {
        _Hosted->Stop();
        _Hosted.reset();
    }
}

void MCMcoRooms::MatchGone()
{
    _Match.reset();
    _Ping.reset();
    _GameIn = false;
    _Ours = false;
    Show(
        [](MCMcoSeen& seen)
        {
            seen.Match = MCMcoMatchStage::None;
            seen.GamePort = 0;
            seen.GameCode.clear();
            seen.SessionName.clear();
        });
}

void MCMcoRooms::EndMatch(MCMatchEnd how)
{
    StopBridges();

    // The host's match closed: one its game came back from with the room's engine, one called off without. Port-only
    // (Redux HD), as MCO's launcher 4.0.6.9: one cut short says so, with the room's engine, for MCO's match history.
    if (_Match && _Seat && _Seat->Host)
    {
        // Port-only (Redux HD): the room's identity, as the seat played it (not MCO's echo, which may lack it).
        const auto closed = how == MCMatchEnd::CalledOff
                                ? _Service->CloseSession(_Peer, _Match->SessionHex)
                                : _Service->CloseSession(_Peer, _Match->SessionHex, _Seat->Build, _Content,
                                                         _Seat->Engine, how == MCMatchEnd::Interrupted);

        if (!closed)
        {
            SDL_Log("MechCommander Online: closing the match: %s", MCMcoApi::Describe(closed.error()).c_str());
        }
        else
        {
            SDL_Log("MechCommander Online: match %s closed%s", _Match->SessionHex.c_str(),
                    how == MCMatchEnd::Played      ? " after its battle"
                    : how == MCMatchEnd::CalledOff ? ", called off"
                                                   : ", cut short");
        }
    }

    MatchGone();

    // What the room came to be during the match, told now MCO takes it.
    DescribeHeld();
}

void MCMcoRooms::DescribeHeld()
{
    if (_HeldDescription && _Both && _Seat && _Seat->Host && !_Match && Clock::now() >= _DescribeAt)
    {
        const std::pair<std::string, int32_t> held = std::move(*_HeldDescription);
        _HeldDescription.reset();
        DoDescribe(held.first, held.second);
    }
}

// What the screens read.

MCMcoSeen MCMcoRooms::Seen() const
{
    const std::scoped_lock lock(_Lock);
    return _Seen;
}

uint64_t MCMcoRooms::Revision() const
{
    const std::scoped_lock lock(_Lock);
    return _Seen.Revision;
}

uint64_t MCMcoRooms::LobbyRevision() const
{
    const std::scoped_lock lock(_Lock);
    return _Seen.LobbyRevision;
}

std::vector<MCMcoApi::MCRoom> MCMcoRooms::ListedRooms() const
{
    const std::scoped_lock lock(_Lock);
    return _Seen.Listed ? _Seen.Rooms : std::vector<MCMcoApi::MCRoom>();
}

std::string MCMcoRooms::Refusal() const
{
    const std::scoped_lock lock(_Lock);
    return _Seen.Refusal;
}

std::string MCMcoRooms::SessionName() const
{
    const std::scoped_lock lock(_Lock);
    return _Seen.SessionName;
}

void MCMcoRooms::Refused(const MCMcoApi::MCError& error)
{
    SDL_Log("MechCommander Online refused: %s", MCMcoApi::Describe(error).c_str());
    Refused(RefusalText(error));
}

void MCMcoRooms::Refused(std::string text)
{
    Show(
        [&](MCMcoSeen& seen)
        {
            seen.Busy = false;
            seen.Doing.clear();
            seen.Refusal = std::move(text);

            if (seen.Account == MCMcoAccount::OtherComputer)
            {
                seen.Account = MCMcoAccount::SignedOut;
            }
        });
}

bool MCMcoRooms::Startable(const MCMcoRoomSeen& room)
{
    return static_cast<int32_t>(room.Players.size()) >= MCMcoApi::MatchFewest &&
           std::ranges::all_of(room.Players,
                               [](const MCMcoApi::MCRoomPlayer& player) { return player.Ready || player.Host; });
}

std::string MCMcoRooms::RefusalText(const MCMcoApi::MCError& error)
{
    if (error.Unreachable || error.Status >= ServerErrorStatus)
    {
        return std::string(UnreachableText);
    }

    if (error.Code == MCMcoApi::InvalidResponseCode)
    {
        return std::string(ChangedText);
    }

    if (error.Code == MCMcoApi::NameTakenCode)
    {
        return std::string(NameTakenText);
    }

    if (error.Code == WrongSignInCode)
    {
        return std::string(WrongSignInText);
    }

    if (std::ranges::find(AccountLimitCodes, error.Code) != AccountLimitCodes.end())
    {
        return std::string(ThreeAccountsText);
    }

    if (error.Status == TooManyStatus)
    {
        return std::string(TooManyText);
    }

    const std::string text = MCMcoApi::Printable(error.Message);
    return text.empty() ? std::string(UnreachableText) : text;
}

std::string MCMcoRooms::LeftText(std::string_view why, std::string_view host, bool inMatch, std::string_view by)
{
    const std::string named = host.empty() ? std::string("The host") : MCMcoApi::Printable(host);

    if (why == "host_connection_lost" || why == "closed" || why == "host_closed")
    {
        return inMatch ? std::format(MatchEndedFormat, named) : std::format(RoomClosedFormat, named);
    }

    if (why == "kicked")
    {
        const std::string remover = MCMcoApi::Printable(by);
        return std::format(RemovedFormat, remover.empty() ? named : remover);
    }

    if (why == "moderator_closed")
    {
        return "A moderator closed the room.";
    }

    return "You're no longer in the room.";
}
