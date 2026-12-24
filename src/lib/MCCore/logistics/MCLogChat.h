#pragma once

/// <summary>
/// The multiplayer game's chat (<see cref="MCMultiPlayer::Chat"/>): the history, from the room through its planning and
/// battle and back, until another room is joined or hosted (MCGameJoin::Begin). Each screen that shows it has its own
/// view of it (MCChatView's, CLASSIC's MCClassicMatch and MCGuiChatWindow), at its own size and in its own letters. Its
/// lines, a player's or the game's, are made here alone.
/// </summary>
/// <remarks>
/// Original source: <c>logistics\logscrn.cpp</c> (<c>LogChatWindow</c>) and <c>gui\atextbox.cpp</c>
/// (<c>aChatWindow</c>), each of which kept its own lines.
/// </remarks>
enum class MCChatKind : uint8_t;

class MCLogChat
{
public:
    /// <summary>
    /// A line of the history. Port-only (Redux HD): what its sender's game marked it (network/MCMultiPlayerMessages.h's
    /// MCChatKind); none for a line from an earlier build or 1998's, or one the game added itself.
    /// </summary>
    struct HistoryLine
    {
        std::string Text;
        std::optional<MCChatKind> Kind;
        /// <summary>
        /// Port-only (Redux HD): a player's line's sayer as the session names them (UTF-8: any letter the name boxes
        /// take), kept apart from <see cref="Text"/>'s 1998 bytes, where the name is only as the chat's bytes can hold
        /// it; an MCO room's line's sayer (<see cref="AddMcoLine"/>); none for a line added whole (<see cref="AddLine"/>),
        /// whose name is in its bytes.
        /// </summary>
        std::optional<std::string> Sender;
        /// <summary>
        /// Port-only (hotfix 0.8.1): a line said in MechCommander Online's room, "name: text" in <see cref="Text"/>
        /// with no colour codes, its sayer in <see cref="Sender"/> (<see cref="AddMcoLine"/>).
        /// </summary>
        bool FromMco = false;
        /// <summary>
        /// Port-only (Redux HD): the line's own number, of every chat's lines, higher with each: what <see cref="TakeBack"/>
        /// takes, and what a view that keeps its lines knows them by (MCGuiChatWindow::Read).
        /// </summary>
        uint64_t Id = 0;
    };

    /// <summary>The most characters a chat line takes (a game rule: the chat message's size).</summary>
    static constexpr int32_t MaxLength = 0xff;

    /// <summary>
    /// Port-only (hotfix 0.8.1): the most lines the history keeps, the oldest dropped past it: an evening's talk. 1998's
    /// kept what its pane's picture held; the remade chat scrolls back through these. Measured: each line kept is laid
    /// out again with every new one (RmlUi lays out the whole screen), a frame's 11 to 13 ms with a new line at 250
    /// lines on an M4 Pro, 16 at 500, 21 at 1000; a chat shown afresh lays out all of them (25 ms at 250, 174 at 1000).
    /// </summary>
    static constexpr size_t MostLines = 250;

    /// <summary>What a colour follows in a line, as a digit: the text formatter's code (MCSmuti).</summary>
    static constexpr std::string_view ColourCode = "%fc";
    /// <summary>The colour of each player number's name in the chat's lines (1998's).</summary>
    static constexpr std::array<int32_t, 6> PlayerColours = {1, 3, 4, 2, 6, 5};
    /// <summary>
    /// OB-271 (fixed): the name's colour of a sayer the room hasn't numbered yet: none of the players', so each chat shows
    /// the name as no player's, in <see cref="GreyColour"/> (its own letters are black, as CLASSIC's boxes are).
    /// </summary>
    static constexpr int32_t UnnumberedColour = 0;
    static constexpr int32_t GreyColour = 5;
    /// <summary>The colour of a line's text: to everyone, and to the sender's team.</summary>
    static constexpr int32_t ToAllColour = 6;
    static constexpr int32_t ToTeamColour = 4;

    /// <summary>
    /// The line of a chat message from the network: whether it's to everyone at +8 of <paramref name="message"/>, the
    /// text at +9. Port-only (Redux HD): its kind, when its sender's game said it after the text's NUL (MCChatKindOf).
    /// </summary>
    static HistoryLine NetworkLine(uint32_t fromPlayerId, std::span<const uint8_t> message);

    /// <summary>
    /// The line "<c>name: text</c>" in the sender's colour and <paramref name="textColour"/>, marked
    /// <paramref name="kind"/> (none: unmarked). Port fix (Redux HD): the text as a player can type it, whatever their game
    /// sent: at most <see cref="MaxLength"/> characters, no control characters, no formatter's codes (a '%' is itself).
    /// </summary>
    static HistoryLine PlayerLine(uint32_t fromPlayerId, std::string_view text, int32_t textColour,
                                  std::optional<MCChatKind> kind = std::nullopt);

    /// <summary>Adds the message's line (<see cref="NetworkLine"/>) to the history.</summary>
    void HandleNetworkMessage(uint32_t fromPlayerId, std::span<const uint8_t> message);

    /// <summary>Adds the player's line (<see cref="PlayerLine"/>) to the history, the older ones above it.</summary>
    void ProcessChatString(uint32_t fromPlayerId, std::string_view text, int32_t textColour,
                           std::optional<MCChatKind> kind = std::nullopt);

    /// <summary>
    /// Port: adds <paramref name="line"/> (text with <c>SMUTI</c> codes) to the bottom of the history, after the older
    /// lines, marked <paramref name="kind"/>.
    /// </summary>
    void AddLine(std::string_view line, std::optional<MCChatKind> kind = std::nullopt);

    /// <summary>
    /// Port-only (hotfix 0.8.1): adds a line of MechCommander Online's room (the chat's bytes, as its waiting players'
    /// lines come: "name: text"; network/MCMcoSeats.h), its sayer kept apart so the remade chat shows the name as a
    /// player's ("Player" for one those bytes have nothing of); a line with no ": " (MCO's own: who joined, who left) is
    /// the game's, as AddLine's.
    /// </summary>
    void AddMcoLine(std::string_view line);

    /// <summary>
    /// Port-only (Redux HD): takes a line of the game's own (<see cref="HistoryLine::Id"/>) out of the history, another to say
    /// how things stand in its place; nothing for one gone already.
    /// </summary>
    void TakeBack(uint64_t line);

    /// <summary>Clears the history: another room, its lines and its players its own.</summary>
    void Clear();

    /// <summary>A match of the room's starts, its teams set (<see cref="Match"/>), its chat to all.</summary>
    void StartMatch();

    /// <summary>
    /// Port: the history, oldest first (the original kept it as the pixels of the pane's picture), at most
    /// <see cref="MostLines"/>.
    /// </summary>
    std::vector<HistoryLine> Lines;
    /// <summary>
    /// Port: which state of the chat this is, higher with each line, each line taken back, each clear and each chat made,
    /// and never one another chat has had: what a view compares to know there's something new to read.
    /// </summary>
    uint64_t Version = NextVersion();
    /// <summary>
    /// Port-only (the WIP 15 review): which match of which room the chat is at, higher with each match started and each
    /// clear: a line typed and not sent was for that one's players, and the screens' boxes empty as it changes
    /// (MCChatView::NewMatch).
    /// </summary>
    uint64_t Match = Version;
    /// <summary>
    /// Port-only (Redux HD): whether a line typed in the match's chat goes to the team (TEAM), or to all, as every match
    /// starts, in both styles: one for its planning and its battle. (The room's switch is its screen's own.)
    /// </summary>
    bool ToTeam = false;

private:
    /// <summary>The next <see cref="Version"/>, one count for every chat.</summary>
    static uint64_t NextVersion();

    /// <summary><paramref name="line"/> at the bottom of the history, the oldest past <see cref="MostLines"/> dropped.</summary>
    void Append(HistoryLine line);
};
