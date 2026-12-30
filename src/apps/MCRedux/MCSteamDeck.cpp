// Built without the precompiled header, as MCAppImage.cpp is.
#include "MCSteamDeck.h"

#include "lib/MCOptionalRef.h"
#include "platform/MCUtf8Path.h"
#include "update/MCUpdateDisk.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace
{
    using MCFileSystem::FromUtf8;
    using MCFileSystem::ToUtf8;
    using MCSteamDeck::MCChosen;
    using MCSteamDeck::MCEntry;
    using MCSteamDeck::MCPlaces;
    using MCSteamDeck::MCShortcut;

    /// <summary>The name a machine's maker gave it, and a Steam Deck's: the LCD model's, then the OLED's.</summary>
    constexpr const char* ProductFile = "/sys/devices/virtual/dmi/id/product_name";
    constexpr std::array<std::string_view, 2> DeckNames = {"Jupiter", "Galileo"};
    /// <summary>What Steam sets for the games it starts: on a Deck, and the game's number.</summary>
    constexpr const char* DeckVariable = "SteamDeck";
    constexpr const char* GameVariable = "SteamGameId";

    /// <summary>In Steam's folder: its templates, each account's layouts, and each account's shortcuts.</summary>
    constexpr std::string_view TemplatesFolder = "controller_base/templates";
    constexpr std::string_view LayoutsFolder = "steamapps/common/Steam Controller Configs";
    constexpr std::string_view AccountsFolder = "userdata";
    constexpr std::string_view AccountsOwn = "config";
    constexpr std::string_view ShortcutsName = "shortcuts.vdf";
    constexpr std::string_view ShortcutsBlock = "shortcuts";
    /// <summary>Who has signed in, by their Steam number, and the word by the one who's signed in now.</summary>
    constexpr std::string_view SignedInFile = "config/loginusers.vdf";
    constexpr std::string_view SignedInBlock = "users";
    /// <summary>How it marks who's signed in now: newer Steams (September 2026) say the second.</summary>
    constexpr std::array<std::string_view, 2> NowWords = {"MostRecent", "AutoLogin"};
    constexpr std::string_view YesWord = "1";

    /// <summary>Where the packed game keeps the layout and its picture, from the folder its programs are in.</summary>
    constexpr std::string_view PackedLayouts = "../share/MCRedux";
    constexpr std::string_view PackedPicture = "../share/icons/hicolor/256x256/apps/MCRedux.png";
    /// <summary>Where a player's programs keep theirs, in their data folder.</summary>
    constexpr std::string_view EntriesFolder = "applications";
    constexpr std::string_view PicturesFolder = "icons/hicolor/256x256/apps";

    /// <summary>ChosenName's words: its outermost block, and what an entry names a layout by.</summary>
    constexpr std::string_view ChosenBlock = "controller_config";
    constexpr std::string_view TemplateWord = "template";

    /// <summary>steamos-add-to-steam's mark that an address to add a game is this machine's own; and the address.</summary>
    constexpr const char* AddMark = "/tmp/addnonsteamgamefile";
    constexpr mode_t AddMarkMode = 0644;
    constexpr std::string_view AddFormat = "steam://addnonsteamgame/";
    constexpr const char* SteamProgram = "steam";
    constexpr std::string_view EnvProgram = "env";

    /// <summary>The starter's switch that unpacks the game to start it, mounting nothing (INSTALL-Linux.txt).</summary>
    constexpr std::string_view UnpackSwitch = "--appimage-extract-and-run";

    /// <summary>How deep a file's blocks go, at most: Steam's go three.</summary>
    constexpr int DeepestBlock = 8;

    char Small(char c)
    {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }

    bool SameWord(std::string_view one, std::string_view other)
    {
        return std::ranges::equal(one, other, {}, Small, Small);
    }

    /// <summary>A part of Steam's text form: a word (without its quotes), a block's two ends, or the text's end.</summary>
    struct MCToken
    {
        enum class MCKind : uint8_t
        {
            Word,
            Open,
            Close,
            End,
        };

        MCKind Kind = MCKind::End;
        std::string Word;
        /// <summary>Where it begins and ends in the text.</summary>
        size_t Begin = 0;
        size_t End = 0;
    };

    /// <summary>Steam's text form, a part at a time.</summary>
    class MCTokens
    {
    public:
        explicit MCTokens(std::string_view text) : _Text(text) {}

        /// <summary>The next part; none for a word with no end, or in a form not known.</summary>
        std::optional<MCToken> Next()
        {
            SkipBetween();
            MCToken token{.Begin = _At, .End = _At};

            if (_At >= _Text.size())
            {
                return token;
            }

            const char first = _Text[_At];

            if (first == '{' || first == '}')
            {
                token.Kind = first == '{' ? MCToken::MCKind::Open : MCToken::MCKind::Close;
                token.End = ++_At;
                return token;
            }

            token.Kind = MCToken::MCKind::Word;

            if (first != '"')
            {
                // A condition ([$X360]) on what's before it, which Steam's lists have none of.
                if (first == '[')
                {
                    return std::nullopt;
                }

                const size_t end = std::min(_Text.find_first_of(" \t\r\n{}\"", _At), _Text.size());
                token.Word = _Text.substr(_At, end - _At);
                token.End = _At = end;
                return token;
            }

            for (_At++; _At < _Text.size(); _At++)
            {
                if (_Text[_At] == '"')
                {
                    token.End = ++_At;
                    return token;
                }

                if (_Text[_At] == '\\')
                {
                    // Of the signs Steam writes so, the two that stand for themselves: a name with another isn't read.
                    if (++_At >= _Text.size() || !std::string_view("\\\"").contains(_Text[_At]))
                    {
                        return std::nullopt;
                    }
                }

                token.Word += _Text[_At];
            }

            return std::nullopt;
        }

    private:
        /// <summary>Past what's between two parts: spaces, line breaks and comments.</summary>
        void SkipBetween()
        {
            while (_At < _Text.size())
            {
                if (std::string_view(" \t\r\n").contains(_Text[_At]))
                {
                    _At++;
                }
                else if (_Text.substr(_At).starts_with("//"))
                {
                    _At = std::min(_Text.find('\n', _At), _Text.size());
                }
                else
                {
                    return;
                }
            }
        }

        std::string_view _Text;
        size_t _At = 0;
    };

    /// <summary>A game's entry in ChosenName: where it is, and what it names.</summary>
    struct MCGame
    {
        std::string Key;
        size_t Begin = 0;
        size_t End = 0;
        std::vector<std::pair<std::string, std::string>> Says;
        /// <summary>It holds a block of its own, or is none: nothing we know.</summary>
        bool Unknown = false;

        /// <summary>Whether it names the layout <paramref name="name"/> and nothing else.</summary>
        bool Names(std::string_view name) const
        {
            return !Unknown && Says.size() == 1 && SameWord(Says[0].first, TemplateWord) && Says[0].second == name;
        }

        /// <summary>Whether no one chose it: Steam's own for a game added by hand, or nothing at all.</summary>
        bool IsSteams() const { return !Unknown && (Says.empty() || Names(MCSteamDeck::SteamsLayoutName)); }
    };

    /// <summary>ChosenName's games, and where its block ends.</summary>
    struct MCGames
    {
        std::vector<MCGame> Games;
        size_t Close = 0;
    };

    /// <summary>Reads <paramref name="game"/>'s block, whose opening is read, to its end; false when it has none.</summary>
    bool ReadGame(MCTokens& tokens, MCGame& game)
    {
        for (int depth = 1; depth > 0;)
        {
            const std::optional<MCToken> token = tokens.Next();

            if (!token.has_value() || token->Kind == MCToken::MCKind::End)
            {
                return false;
            }

            if (token->Kind == MCToken::MCKind::Close)
            {
                depth--;
                game.End = token->End;
                continue;
            }

            if (token->Kind == MCToken::MCKind::Open)
            {
                // A block with no name.
                return false;
            }

            const std::optional<MCToken> value = tokens.Next();

            if (!value.has_value() || value->Kind == MCToken::MCKind::End || value->Kind == MCToken::MCKind::Close)
            {
                return false;
            }

            if (value->Kind == MCToken::MCKind::Open)
            {
                game.Unknown = true;

                if (++depth > DeepestBlock)
                {
                    return false;
                }
            }
            else if (depth == 1)
            {
                game.Says.emplace_back(token->Word, value->Word);
            }
        }

        return true;
    }

    /// <summary>
    /// The entries in <paramref name="text"/>'s one block, <paramref name="block"/> (ChosenName's games); none when it isn't
    /// of that form, whole.
    /// </summary>
    std::optional<MCGames> ReadGames(std::string_view text, std::string_view block = ChosenBlock)
    {
        MCTokens tokens(text);
        const std::optional<MCToken> name = tokens.Next();
        const std::optional<MCToken> open = tokens.Next();

        if (!name.has_value() || !open.has_value() || name->Kind != MCToken::MCKind::Word ||
            !SameWord(name->Word, block) || open->Kind != MCToken::MCKind::Open)
        {
            return std::nullopt;
        }

        MCGames games;

        for (;;)
        {
            const std::optional<MCToken> key = tokens.Next();

            if (!key.has_value())
            {
                return std::nullopt;
            }

            if (key->Kind == MCToken::MCKind::Close)
            {
                games.Close = key->Begin;
                break;
            }

            const std::optional<MCToken> value = tokens.Next();

            if (key->Kind != MCToken::MCKind::Word || !value.has_value())
            {
                return std::nullopt;
            }

            MCGame game{.Key = key->Word, .Begin = key->Begin, .End = value->End};

            if (value->Kind == MCToken::MCKind::Word)
            {
                game.Unknown = true;
            }
            else if (value->Kind != MCToken::MCKind::Open || !ReadGame(tokens, game))
            {
                return std::nullopt;
            }

            games.Games.push_back(std::move(game));
        }

        const std::optional<MCToken> after = tokens.Next();
        return after.has_value() && after->Kind == MCToken::MCKind::End ? std::optional(std::move(games))
                                                                        : std::nullopt;
    }

    /// <summary>Where the line <paramref name="at"/> is on begins, when only spaces are before it there; else itself.</summary>
    size_t LineBegin(std::string_view text, size_t at)
    {
        const size_t before = text.substr(0, at).find_last_not_of(" \t");
        return before == std::string_view::npos ? 0 : text[before] == '\n' ? before + 1 : at;
    }

    /// <summary>Past the end of the line <paramref name="at"/> is on, when only spaces are after it there; else itself.</summary>
    size_t LineEnd(std::string_view text, size_t at)
    {
        const size_t after = text.find_first_not_of(" \t\r", at);
        return after == std::string_view::npos ? text.size() : text[after] == '\n' ? after + 1 : at;
    }

    std::string OurEntry(std::string_view key)
    {
        return std::format("\t\"{}\"\n\t{{\n\t\t\"{}\"\t\t\"{}\"\n\t}}\n", key, TemplateWord, MCSteamDeck::LayoutName);
    }

    /// <summary>Whether <paramref name="text"/> has nothing in it: there's no file yet, or an empty one.</summary>
    bool IsBlank(std::string_view text)
    {
        return text.find_first_not_of(" \t\r\n") == std::string_view::npos;
    }

    constexpr std::string_view UnknownForm = "Steam's list of controller layouts isn't in a form Redux HD knows";
    constexpr const char* UnchangedLayouts = "Steam's list of controller layouts can't be changed";
    constexpr const char* UnreadShortcuts = "Steam's list of games added by hand can't be read";

    /// <summary>Steam's binary form, read from a file's bytes.</summary>
    class MCBinary
    {
    public:
        explicit MCBinary(std::string_view bytes) : _Bytes(bytes) {}

        /// <summary>What a field's first byte says it is.</summary>
        enum MCKind : uint8_t
        {
            Block = 0x00,
            Text = 0x01,
            Number = 0x02,
            Real = 0x03,
            Pointer = 0x04,
            Colour = 0x06,
            Long = 0x07,
            BlockEnd = 0x08,
            SignedLong = 0x0a,
        };

        bool AtEnd() const { return _At >= _Bytes.size(); }

        std::optional<uint8_t> Byte()
        {
            return AtEnd() ? std::nullopt : std::optional(static_cast<uint8_t>(_Bytes[_At++]));
        }

        /// <summary>Text to its zero, which is read too.</summary>
        std::optional<std::string> Words()
        {
            const size_t end = _Bytes.find('\0', _At);

            if (end == std::string_view::npos)
            {
                return std::nullopt;
            }

            std::string words(_Bytes.substr(_At, end - _At));
            _At = end + 1;
            return words;
        }

        /// <summary>Past <paramref name="count"/> bytes; false when there are fewer.</summary>
        bool Past(size_t count)
        {
            if (_Bytes.size() - _At < count)
            {
                return false;
            }

            _At += count;
            return true;
        }

        /// <summary>Past the value of a field of <paramref name="kind"/>; false for a kind unknown, or cut short.</summary>
        bool Skip(uint8_t kind, int depth)
        {
            switch (kind)
            {
                case Text:
                    return Words().has_value();
                case Number:
                case Real:
                case Pointer:
                case Colour:
                    return Past(NumberBytes);
                case Long:
                case SignedLong:
                    return Past(LongBytes);
                case Block:
                    return depth < DeepestBlock &&
                           Fields([&](uint8_t inner, const std::string&) { return Skip(inner, depth + 1); });
                default:
                    return false;
            }
        }

        /// <summary>Each field of a block, to its end: <paramref name="field"/> reads its value.</summary>
        template <typename Field> bool Fields(Field&& field)
        {
            for (;;)
            {
                const std::optional<uint8_t> kind = Byte();

                if (!kind.has_value())
                {
                    return false;
                }

                if (*kind == BlockEnd)
                {
                    return true;
                }

                const std::optional<std::string> name = Words();

                if (!name.has_value() || !field(*kind, *name))
                {
                    return false;
                }
            }
        }

    private:
        static constexpr size_t NumberBytes = 4;
        static constexpr size_t LongBytes = 8;

        std::string_view _Bytes;
        size_t _At = 0;
    };

    /// <summary>The program in <paramref name="command"/>, a shortcut's: what's in its quotes, or all of it.</summary>
    std::string Unquoted(std::string_view command)
    {
        if (!command.starts_with('"'))
        {
            return std::string(command);
        }

        command.remove_prefix(1);
        return std::string(command.substr(0, command.find('"')));
    }

    /// <summary>The words of <paramref name="options"/>, what a program is started with: apart by spaces, or in quotes.</summary>
    std::vector<std::string> WordsOf(std::string_view options)
    {
        std::vector<std::string> words;
        bool within = false;
        bool quoted = false;

        for (const char c : options)
        {
            if (!quoted && (c == ' ' || c == '\t'))
            {
                within = false;
                continue;
            }

            if (!std::exchange(within, true))
            {
                words.emplace_back();
            }

            if (c == '"')
            {
                quoted = !quoted;
            }
            else
            {
                words.back() += c;
            }
        }

        return words;
    }

    bool SameFile(const std::string& program, const std::filesystem::path& appImage)
    {
        const std::filesystem::path path = FromUtf8(program);
        std::error_code error;
        return path == appImage || std::filesystem::equivalent(path, appImage, error);
    }

    /// <summary>
    /// Whether <paramref name="shortcut"/> starts <paramref name="appImage"/>: as its program, or by env, which some
    /// tools that put an AppImage in the menu start it with (env NAME=value the AppImage).
    /// </summary>
    bool Starts(const MCShortcut& shortcut, const std::filesystem::path& appImage)
    {
        if (FromUtf8(shortcut.Program).filename() != EnvProgram)
        {
            return SameFile(shortcut.Program, appImage);
        }

        const std::vector<std::string> words = WordsOf(shortcut.Options);
        const auto started = std::ranges::find_if(words, [](const std::string& word)
                                                  { return word.find('=') > word.find('/') || !word.contains('='); });
        return started != words.end() && SameFile(*started, appImage);
    }

    /// <summary>An account's folders in Steam: both are named by its number.</summary>
    struct MCAccount
    {
        std::string Number;
        std::filesystem::path Layouts;
        std::filesystem::path Own;
    };

    bool IsFolder(const std::filesystem::path& path)
    {
        std::error_code error;
        return std::filesystem::is_directory(path, error);
    }

    /// <summary>The names of the folders in <paramref name="folder"/>, sorted.</summary>
    std::vector<std::filesystem::path> FoldersIn(const std::filesystem::path& folder)
    {
        std::vector<std::filesystem::path> names;
        std::error_code error;

        for (std::filesystem::directory_iterator at(folder, error), end; !error && at != end; at.increment(error))
        {
            if (IsFolder(at->path()))
            {
                names.push_back(at->path().filename());
            }
        }

        if (error)
        {
            SDL_Log("Steam Deck: %s can't be read (%s)", ToUtf8(folder).c_str(), error.message().c_str());
        }

        std::ranges::sort(names);
        return names;
    }

    /// <summary>Where the account whose folders are named <paramref name="number"/> keeps what's its own.</summary>
    MCAccount AccountOf(const MCPlaces& places, const std::filesystem::path& number)
    {
        return {.Number = ToUtf8(number),
                .Layouts = places.Steam / LayoutsFolder / number / AccountsOwn,
                .Own = places.Steam / AccountsFolder / number / AccountsOwn};
    }

    /// <summary>The accounts that keep layouts here.</summary>
    std::vector<MCAccount> Accounts(const MCPlaces& places)
    {
        std::vector<MCAccount> accounts;

        for (const std::filesystem::path& number : FoldersIn(places.Steam / LayoutsFolder))
        {
            if (MCAccount account = AccountOf(places, number); IsFolder(account.Layouts))
            {
                accounts.push_back(std::move(account));
            }
        }

        return accounts;
    }

    /// <summary>A file's text; empty when there's none. Or why it can't be read.</summary>
    std::expected<std::string, std::string> TextOf(MCUpdateDisk& disk, const std::filesystem::path& path)
    {
        const MCUpdateDisk::MCStat stat = disk.Stat(path);

        if (!stat.Error.empty())
        {
            return std::unexpected(stat.Error);
        }

        return stat.Exists ? disk.ReadText(path) : std::string();
    }

    /// <summary>
    /// The number of the account signed in to Steam now, as its folders are named: the low half of its Steam number. Empty
    /// when Steam's file doesn't say, or says it of two.
    /// </summary>
    std::string AccountNow(MCUpdateDisk& disk, const MCPlaces& places)
    {
        const std::expected<std::string, std::string> text = TextOf(disk, places.Steam / SignedInFile);
        const std::optional<MCGames> users = text ? ReadGames(*text, SignedInBlock) : std::nullopt;

        if (!users.has_value())
        {
            return {};
        }

        for (const std::string_view word : NowWords)
        {
            const auto now = [word](const MCGame& user)
            {
                return std::ranges::any_of(user.Says, [word](const auto& said)
                                           { return SameWord(said.first, word) && said.second == YesWord; });
            };

            if (std::ranges::count_if(users->Games, now) != 1)
            {
                continue;
            }

            const std::string& key = std::ranges::find_if(users->Games, now)->Key;
            uint64_t number = 0;
            const char* const end = key.data() + key.size();

            if (std::from_chars(key.data(), end, number) == std::from_chars_result{end, std::errc()})
            {
                return std::to_string(static_cast<uint32_t>(number));
            }
        }

        return {};
    }

    /// <summary>
    /// The names the game has in the shortcuts of the account whose folder is <paramref name="own"/>, none when it isn't
    /// there; or why they can't be read.
    /// </summary>
    std::expected<std::vector<std::string>, std::string> NamesInSteam(MCUpdateDisk& disk,
                                                                      const std::filesystem::path& own,
                                                                      const std::filesystem::path& appImage)
    {
        const std::filesystem::path file = own / ShortcutsName;
        const std::expected<std::string, std::string> bytes = TextOf(disk, file);
        const std::expected<std::vector<MCShortcut>, std::string> shortcuts =
            bytes ? MCSteamDeck::ReadShortcuts(*bytes) : std::unexpected(bytes.error());

        if (!shortcuts)
        {
            SDL_Log("Steam Deck: %s: %s", ToUtf8(file).c_str(), shortcuts.error().c_str());
            return std::unexpected(UnreadShortcuts);
        }

        std::vector<std::string> names;

        for (const MCShortcut& shortcut : *shortcuts)
        {
            if (Starts(shortcut, appImage))
            {
                names.push_back(shortcut.Name);
            }
        }

        return names;
    }

    /// <summary>A change to ChosenName's text, for one game's key (WithLayout, WithoutLayout).</summary>
    using MCChange = std::function<std::expected<MCChosen, std::string>(std::string_view text, std::string_view key)>;

    /// <summary>
    /// <paramref name="text"/> in place of what's in <paramref name="file"/>, the player's: the file a link there leads
    /// to, with its mode as it was; not one they've made read-only. <paramref name="ready"/> is asked last
    /// (PutBytesDurably).
    /// </summary>
    bool Replace(MCUpdateDisk& disk, const std::filesystem::path& file, std::string_view text,
                 const std::function<bool()>& ready)
    {
        std::error_code error;

        if (!std::filesystem::exists(file, error))
        {
            // An account that never had a layout has no folder for them either.
            return !error && disk.MakeFolders(file.parent_path()) && PutBytesDurably(disk, file, text, ready);
        }

        const std::filesystem::path target = std::filesystem::canonical(file, error);
        const std::filesystem::perms mode =
            error ? std::filesystem::perms::none : std::filesystem::status(target, error).permissions();

        if (error || access(target.c_str(), W_OK) != 0 || !PutBytesDurably(disk, target, text, ready))
        {
            SDL_Log("Steam Deck: %s can't be written", ToUtf8(file).c_str());
            return false;
        }

        std::filesystem::permissions(target, mode, error);

        if (error)
        {
            SDL_Log("Steam Deck: %s keeps a new file's mode (%s)", ToUtf8(target).c_str(), error.message().c_str());
        }

        return true;
    }

    /// <summary>
    /// <paramref name="change"/> made to <paramref name="account"/>'s layouts for each of <paramref name="names"/>, its
    /// first copy kept; written only when something changed.
    /// </summary>
    /// <returns>What came of each name, or what failed, for the player.</returns>
    std::expected<std::vector<MCEntry>, std::string> Change(MCUpdateDisk& disk, const MCAccount& account,
                                                            const std::vector<std::string>& names,
                                                            const MCChange& change)
    {
        const std::filesystem::path file = account.Layouts / MCSteamDeck::ChosenName;
        const std::expected<std::string, std::string> before = TextOf(disk, file);

        if (!before)
        {
            SDL_Log("Steam Deck: %s can't be read (%s)", ToUtf8(file).c_str(), before.error().c_str());
            return std::unexpected("Steam's list of controller layouts can't be read");
        }

        std::string text = *before;
        std::vector<MCEntry> entries;

        for (const std::string& name : names)
        {
            std::expected<MCChosen, std::string> changed = change(text, MCSteamDeck::ChosenKey(name));

            if (!changed)
            {
                SDL_Log("Steam Deck: %s: %s", ToUtf8(file).c_str(), changed.error().c_str());
                return std::unexpected(changed.error());
            }

            text = std::move(changed->Text);
            entries.push_back(changed->Entry);
        }

        if (text == *before)
        {
            return entries;
        }

        std::filesystem::path kept = file;
        kept += MCSteamDeck::KeptEnd;

        if (!before->empty() && !disk.Stat(kept).Exists && !PutBytesDurably(disk, kept, *before))
        {
            return std::unexpected(UnchangedLayouts);
        }

        // Steam may have written its own meanwhile, another game's layout in it: that stays, and this is for another time.
        bool meanwhile = false;
        const auto ready = [&disk, &file, &before, &meanwhile]
        {
            meanwhile = TextOf(disk, file) != before;
            return !meanwhile;
        };

        if (!Replace(disk, file, text, ready))
        {
            if (meanwhile)
            {
                SDL_Log("Steam Deck: %s was changed by another program just now", ToUtf8(file).c_str());
            }

            return std::unexpected(meanwhile ? "Steam is changing its list of controller layouts" : UnchangedLayouts);
        }

        SDL_Log("Steam Deck: %s changed", ToUtf8(file).c_str());
        return entries;
    }

    /// <summary><paramref name="names"/> with the name the game is added under, which is there once.</summary>
    std::vector<std::string> WithGameName(std::vector<std::string> names)
    {
        if (!std::ranges::contains(names, MCSteamDeck::GameName))
        {
            names.emplace_back(MCSteamDeck::GameName);
        }

        return names;
    }

    /// <summary>A desktop entry's value: its backslashes doubled (freedesktop.org's Desktop Entry Specification).</summary>
    std::string EntryValue(std::string_view text)
    {
        std::string value;

        for (const char c : text)
        {
            value += c == '\\' ? std::string("\\\\") : std::string(1, c);
        }

        return value;
    }

    /// <summary>A program's path as a desktop entry's Exec has it: in quotes, what a shell would read escaped.</summary>
    std::string EntryProgram(std::string_view path)
    {
        std::string quoted = "\"";

        for (const char c : path)
        {
            if (std::string_view("\"`$\\").contains(c))
            {
                quoted += '\\';
            }

            quoted += c == '%' ? std::string("%%") : std::string(1, c);
        }

        return EntryValue(quoted + '"');
    }

    /// <summary>The game's desktop entry and its picture put where the player's programs keep theirs, and Steam asked.</summary>
    std::expected<void, std::string> Add(MCUpdateDisk& disk, const MCPlaces& places, const MCSteamDeck::MCAskSteam& ask)
    {
        std::filesystem::path picture = places.Data / PicturesFolder / MCSteamDeck::PictureName;
        const std::expected<std::string, std::string> packed = disk.ReadText(places.Picture);

        // Steam shows the game without one too.
        if (!packed || !disk.MakeFolders(picture.parent_path()) || !PutBytesDurably(disk, picture, *packed))
        {
            SDL_Log("Steam Deck: the game has no picture in Steam (%s)",
                    packed ? ToUtf8(picture).c_str() : packed.error().c_str());
            picture.clear();
        }

        const std::string text = MCSteamDeck::DesktopEntry(places.AppImage, picture);
        const std::filesystem::path entry = places.Data / EntriesFolder / MCSteamDeck::EntryName;

        if (text.empty() || !disk.MakeFolders(entry.parent_path()) || !PutBytesDurably(disk, entry, text))
        {
            return std::unexpected("the game's entry for Steam can't be written");
        }

        return ask(MCSteamDeck::AddAddress(entry));
    }

    /// <summary>The home folder's path of <paramref name="name"/>, a variable; empty when it's not set.</summary>
    std::filesystem::path FolderVariable(const char* name)
    {
        const char* const value = std::getenv(name);
        return value != nullptr ? FromUtf8(value) : std::filesystem::path();
    }

    /// <summary>Whether Steam started this game: it's given its number there.</summary>
    bool StartedBySteam()
    {
        const char* const number = std::getenv(GameVariable);
        return number != nullptr && *number != '\0' && std::string_view(number) != "0";
    }
}

bool MCSteamDeck::IsDeckName(std::string_view product)
{
    return std::ranges::contains(DeckNames, product.substr(0, product.find_last_not_of(" \t\r\n") + 1));
}

bool MCSteamDeck::IsDeck()
{
    if (const char* const deck = std::getenv(DeckVariable); deck != nullptr && std::string_view(deck) == "1")
    {
        return true;
    }

    std::ifstream file(ProductFile);
    std::string product;
    return std::getline(file, product) && IsDeckName(product);
}

std::string MCSteamDeck::ChosenKey(std::string_view name)
{
    std::string key;

    for (const char c : name)
    {
        if (!std::string_view("/\\?%*:|\"<>.").contains(c))
        {
            key += Small(c);
        }
    }

    return key;
}

auto MCSteamDeck::WithLayout(std::string_view text, std::string_view key, bool overSteams)
    -> std::expected<MCChosen, std::string>
{
    if (IsBlank(text))
    {
        return MCChosen{.Text = std::format("\"{}\"\n{{\n{}}}\n", ChosenBlock, OurEntry(key))};
    }

    const std::optional<MCGames> games = ReadGames(text);

    if (!games.has_value())
    {
        return std::unexpected(std::string(UnknownForm));
    }

    const auto named = [key](const MCGame& game) { return SameWord(game.Key, key); };
    const auto found = std::ranges::find_if(games->Games, named);
    std::string changed(text);

    // The game twice: which one Steam goes by isn't known.
    if (std::ranges::count_if(games->Games, named) > 1)
    {
        return std::unexpected(std::string(UnknownForm));
    }

    if (found == games->Games.end())
    {
        const size_t at = LineBegin(text, games->Close);
        const bool ownLine = at == 0 || text[at - 1] == '\n';
        changed.insert(at, (ownLine ? "" : "\n") + OurEntry(key));
        return MCChosen{.Text = std::move(changed)};
    }

    if (found->Names(LayoutName))
    {
        return MCChosen{.Text = std::move(changed)};
    }

    if (!found->IsSteams() || !overSteams)
    {
        return MCChosen{.Text = std::move(changed), .Entry = MCEntry::PlayersOwn};
    }

    const size_t begin = LineBegin(text, found->Begin);
    changed.replace(begin, LineEnd(text, found->End) - begin, OurEntry(key));
    return MCChosen{.Text = std::move(changed)};
}

auto MCSteamDeck::WithoutLayout(std::string_view text, std::string_view key) -> std::expected<MCChosen, std::string>
{
    if (IsBlank(text))
    {
        return MCChosen{.Text = std::string(text)};
    }

    const std::optional<MCGames> games = ReadGames(text);

    if (!games.has_value())
    {
        return std::unexpected(std::string(UnknownForm));
    }

    std::string changed(text);

    for (const MCGame& game : games->Games | std::views::reverse)
    {
        if (SameWord(game.Key, key) && game.Names(LayoutName))
        {
            const size_t begin = LineBegin(text, game.Begin);
            changed.erase(begin, LineEnd(text, game.End) - begin);
        }
    }

    return MCChosen{.Text = std::move(changed)};
}

auto MCSteamDeck::ReadShortcuts(std::string_view bytes) -> std::expected<std::vector<MCShortcut>, std::string>
{
    std::vector<MCShortcut> shortcuts;

    if (bytes.empty())
    {
        return shortcuts;
    }

    MCBinary binary(bytes);

    const auto readShortcut = [&binary, &shortcuts](uint8_t kind, const std::string&)
    {
        if (kind != MCBinary::Block)
        {
            return binary.Skip(kind, 1);
        }

        MCShortcut& shortcut = shortcuts.emplace_back();
        return binary.Fields(
            [&binary, &shortcut](uint8_t field, const std::string& name)
            {
                for (const auto& [word, into] : {std::pair{std::string_view("AppName"), &MCShortcut::Name},
                                                 std::pair{std::string_view("Exe"), &MCShortcut::Program},
                                                 std::pair{std::string_view("LaunchOptions"), &MCShortcut::Options}})
                {
                    if (field == MCBinary::Text && SameWord(name, word))
                    {
                        std::optional<std::string> words = binary.Words();
                        shortcut.*into = words.value_or(std::string());
                        return words.has_value();
                    }
                }

                return binary.Skip(field, 1);
            });
    };

    // The file is one block, "shortcuts", with a block for each.
    const bool whole = binary.Byte() == MCBinary::Block &&
                       SameWord(binary.Words().value_or(std::string()), ShortcutsBlock) && binary.Fields(readShortcut);

    // The file itself ends as a block does, which not every program that writes one adds.
    if (!whole || (!binary.AtEnd() && (binary.Byte() != MCBinary::BlockEnd || !binary.AtEnd())))
    {
        return std::unexpected("Steam's list of games added by hand isn't in a form Redux HD knows");
    }

    for (MCShortcut& shortcut : shortcuts)
    {
        shortcut.Program = Unquoted(shortcut.Program);
    }

    return shortcuts;
}

auto MCSteamDeck::Places(const std::filesystem::path& appImage, const std::filesystem::path& program)
    -> std::expected<MCPlaces, std::string>
{
    const std::filesystem::path home = FolderVariable("HOME");
    std::filesystem::path data = FolderVariable("XDG_DATA_HOME");

    if (home.empty())
    {
        return std::unexpected("there's no home folder");
    }

    if (!data.is_absolute())
    {
        data = home / ".local/share";
    }

    MCPlaces places{.Data = data,
                    .AppImage = appImage,
                    .Layout = (program.parent_path() / PackedLayouts / LayoutName).lexically_normal(),
                    .Picture = (program.parent_path() / PackedPicture).lexically_normal(),
                    .StartedBySteam = StartedBySteam()};

    for (const std::filesystem::path& steam : {data / "Steam", home / ".local/share/Steam", home / ".steam/steam"})
    {
        if (IsFolder(steam / TemplatesFolder) && IsFolder(steam / AccountsFolder))
        {
            places.Steam = steam;
            break;
        }
    }

    if (places.Steam.empty())
    {
        return std::unexpected("Steam's folder isn't found");
    }

    if (std::error_code error; !std::filesystem::is_regular_file(places.Layout, error))
    {
        return std::unexpected("this copy has no layout packed");
    }

    return places;
}

std::string MCSteamDeck::DesktopEntry(const std::filesystem::path& appImage, const std::filesystem::path& picture)
{
    const std::string program = ToUtf8(appImage);
    const std::string shown = ToUtf8(picture);

    if ((program + shown).find_first_of("\r\n") != std::string::npos)
    {
        return {};
    }

    return std::format("[Desktop Entry]\nType=Application\nName={}\nExec={} {}\nPath={}\n{}Terminal=false\n"
                       "NoDisplay=true\n",
                       GameName, EntryProgram(program), UnpackSwitch, EntryValue(ToUtf8(appImage.parent_path())),
                       shown.empty() ? std::string() : std::format("Icon={}\n", EntryValue(shown)));
}

std::string MCSteamDeck::AddAddress(const std::filesystem::path& entry)
{
    std::string address(AddFormat);

    for (const char c : ToUtf8(entry))
    {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                           std::string_view("-._~").contains(c);
        address += plain ? std::string(1, c) : std::format("%{:02X}", static_cast<unsigned char>(c));
    }

    return address;
}

std::expected<void, std::string> MCSteamDeck::AskSteam(const std::string& address)
{
    // Never waited for, whatever another program has put there.
    const int mark = open(AddMark, O_WRONLY | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, AddMarkMode);

    if (mark < 0)
    {
        SDL_Log("Steam Deck: %s can't be made (%s)", AddMark, std::strerror(errno));
        return std::unexpected("Steam can't be asked to add the game");
    }

    close(mark);
    const std::array<const char*, 3> words = {SteamProgram, address.c_str(), nullptr};
    const SDL_PropertiesID settings = SDL_CreateProperties();
    // Told, Steam's program hands the address to the Steam that runs and ends; with none running, it becomes it. Either way
    // the game waits for nothing.
    SDL_SetPointerProperty(settings, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(words.data()));
    SDL_SetBooleanProperty(settings, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process* const process = SDL_CreateProcessWithProperties(settings);
    SDL_DestroyProperties(settings);

    if (process == nullptr)
    {
        SDL_Log("Steam Deck: %s can't be started (%s)", SteamProgram, SDL_GetError());
        return std::unexpected("Steam can't be asked to add the game");
    }

    SDL_DestroyProcess(process);
    SDL_Log("Steam Deck: Steam is asked to add the game: %s", address.c_str());
    return {};
}

std::optional<bool> MCSteamDeck::InSteam(MCUpdateDisk& disk, const MCPlaces& places)
{
    if (places.StartedBySteam)
    {
        return true;
    }

    // Steam adds a game for who's signed in: another's shortcut doesn't give them one.
    const std::string now = AccountNow(disk, places);
    bool unread = false;

    for (const std::filesystem::path& number :
         now.empty() ? FoldersIn(places.Steam / AccountsFolder) : std::vector{FromUtf8(now)})
    {
        const auto names = NamesInSteam(disk, places.Steam / AccountsFolder / number / AccountsOwn, places.AppImage);

        if (names && !names->empty())
        {
            return true;
        }

        unread = unread || !names;
    }

    return unread ? std::nullopt : std::optional(false);
}

auto MCSteamDeck::SetUp(MCUpdateDisk& disk, const MCPlaces& places, bool overSteams, const MCAskSteam& ask)
    -> std::expected<MCSet, std::string>
{
    const std::expected<std::string, std::string> layout = disk.ReadText(places.Layout);

    if (!layout)
    {
        SDL_Log("Steam Deck: %s can't be read (%s)", ToUtf8(places.Layout).c_str(), layout.error().c_str());
        return std::unexpected("the game's layout can't be read");
    }

    // What's told is of the account signed in now, where Steam says which. New here, it may have no layouts yet.
    const std::string now = AccountNow(disk, places);
    std::vector<MCAccount> accounts = Accounts(places);

    if (!now.empty() && !std::ranges::contains(accounts, now, &MCAccount::Number))
    {
        accounts.push_back(AccountOf(places, FromUtf8(now)));
    }

    if (accounts.empty())
    {
        return std::unexpected("no one has signed in to Steam here");
    }

    const std::filesystem::path ours = places.Steam / TemplatesFolder / LayoutName;

    // First, so no account is given a layout that isn't there.
    if (TextOf(disk, ours) != *layout && !PutBytesDurably(disk, ours, *layout))
    {
        return std::unexpected("Steam's folder can't be written to");
    }

    std::string failed;
    bool given = false;
    bool own = false;

    for (const MCAccount& account : accounts)
    {
        // The game's own name is the one it's added under: the game's only where Steam has it under no other.
        std::vector<std::string> names =
            NamesInSteam(disk, account.Own, places.AppImage).value_or(std::vector<std::string>());

        if (names.empty())
        {
            names.emplace_back(GameName);
        }

        const std::expected<std::vector<MCEntry>, std::string> entries =
            Change(disk, account, names, [overSteams](std::string_view text, std::string_view key)
                   { return WithLayout(text, key, overSteams); });

        if (!now.empty() && account.Number != now)
        {
            continue;
        }

        if (!entries)
        {
            failed = entries.error();
            continue;
        }

        given = given || std::ranges::contains(*entries, MCEntry::Done);
        own = own || std::ranges::contains(*entries, MCEntry::PlayersOwn);
    }

    // One account's own layout says nothing of another whose list couldn't be changed.
    if (!given && (!own || !failed.empty()))
    {
        return std::unexpected(failed);
    }

    MCSet set{.PlayersOwn = !given};

    if (const std::optional<bool> there = ask ? InSteam(disk, places) : true; !there.has_value())
    {
        // Added again, it could be there twice: the player looks.
        set.NotAdded = true;
    }
    else if (!*there)
    {
        const std::expected<void, std::string> added = Add(disk, places, ask);
        set.Added = added.has_value();
        set.NotAdded = !added.has_value();

        // The layout is in, for the player who adds the game.
        if (!added)
        {
            SDL_Log("Steam Deck: Steam isn't asked to add the game: %s", added.error().c_str());
        }
    }

    SDL_Log("Steam Deck: %s%s", set.PlayersOwn ? "the player's own layout stays" : "the game has its layout",
            set.Added ? ", and Steam is to add the game" : "");
    return set;
}

std::expected<void, std::string> MCSteamDeck::TakeOut(MCUpdateDisk& disk, const MCPlaces& places)
{
    std::string failed;

    for (const MCAccount& account : Accounts(places))
    {
        // Its names in Steam not known, the account's layouts stay whole: half out, the switch would be wrong either way.
        const auto entries = NamesInSteam(disk, account.Own, places.AppImage)
                                 .and_then([&disk, &account](const std::vector<std::string>& names)
                                           { return Change(disk, account, WithGameName(names), WithoutLayout); });

        if (!entries)
        {
            failed = entries.error();
        }
    }

    if (!failed.empty())
    {
        return std::unexpected(failed);
    }

    // The layout's file stays, as one a player may choose: an entry of theirs that names it always has it.
    SDL_Log("Steam Deck: the game no longer has its layout in Steam");
    return {};
}

MCSteamDeckSetup::MCSystem MCSteamDeck::MakeSystem(MCPlaces places, MCAskSteam ask)
{
    using MCSteamDeckSetup::MCDone;
    // Said to be added only where it's known not to be there.
    const bool inSteam = InSteam(*MakeDisk(), places).value_or(true);
    return {.InSteam = inSteam,
            .Turn = [places, ask = std::move(ask), asked = false](bool on) mutable -> std::expected<MCDone, std::string>
            {
                const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();

                if (!on)
                {
                    return TakeOut(*disk, places).transform([] { return MCDone::Set; });
                }

                // Once a run: Steam may not have written yet that it has the game.
                const std::expected<MCSet, std::string> set = SetUp(*disk, places, true, asked ? nullptr : ask);

                if (!set)
                {
                    return std::unexpected(set.error());
                }

                asked = asked || set->Added;
                return set->NotAdded ? MCDone::NotAdded : set->PlayersOwn ? MCDone::PlayersOwn : MCDone::Set;
            },
            .Renew =
                [places](bool justOn)
            {
                const std::expected<MCSet, std::string> set = SetUp(*MakeDisk(), places, justOn, nullptr);

                if (!set)
                {
                    SDL_Log("Steam Deck: the controls stay as they are: %s", set.error().c_str());
                }

                return set.has_value() && places.StartedBySteam;
            }};
}
