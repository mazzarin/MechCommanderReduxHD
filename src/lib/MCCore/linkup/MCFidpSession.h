#pragma once

// Original source: mcx\linkup\session.cpp.

#include "linkup/MCLinkupMessages.h"

/// <summary>
/// A session (game) as the linkup layer lists and hosts it: its DirectPlay description, with its own copies of the
/// name and password the description holds.
/// </summary>
/// <remarks>GameList reads the session's instance, player counts and name through the description.</remarks>
class MCFidpSession
{
public:
    /// <summary>
    /// An empty description for the game (thisAppGUID) with room for 6 players, as a host fills in before
    /// SessionManager::HostSession.
    /// </summary>
    explicit MCFidpSession(const _GUID& application);
    /// <summary>A session from an enumerated description (see <see cref="Initialize"/>).</summary>
    explicit MCFidpSession(const DPSESSIONDESC2& desc);
    /// <summary>A copy of <paramref name="session"/>'s description (the name and password copied again).</summary>
    MCFidpSession(const MCFidpSession& session);

    MCFidpSession& operator=(const MCFidpSession&) = delete;

    /// <summary>
    /// Copies <paramref name="desc"/>'s size, flags, ids, player counts and user words, and its name and password into
    /// the session's own strings.
    /// </summary>
    void Initialize(const DPSESSIONDESC2& desc);

    /// <summary>
    /// Port-only (Redux HD): session name <paramref name="name"/> as it's shown and found: GAME and its number for an
    /// offensive one, but never for an MCO session's (MCMcoApi::LauncherSessionKey), whose digits its launcher made and
    /// finds it by.
    /// </summary>
    static std::string CheckedName(std::string_view name);

    /// <summary>
    /// Sets the name (cut to 63 characters or at a null; "No name" when none; <see cref="CheckedName"/>) and gives the
    /// description a copy.
    /// </summary>
    void SetName(std::optional<std::string_view> sessionName);

    /// <summary>
    /// Sets the password (cut to 63 characters or at a null) and the description's password-required flag, or clears
    /// the flag when <paramref name="sessionPassword"/> is none.
    /// </summary>
    /// <remarks>
    /// Original behaviour: the description's password is set to the password kept even when it is cleared.
    /// </remarks>
    void SetPassword(std::optional<std::string_view> sessionPassword);

    /// <summary>The DirectPlay description; its name and password are copies of <see cref="Name"/> and <see cref="Password"/>.</summary>
    DPSESSIONDESC2 SessionDesc{};
    /// <summary>The session's name.</summary>
    std::string Name;
    /// <summary>The password.</summary>
    std::string Password;
};
