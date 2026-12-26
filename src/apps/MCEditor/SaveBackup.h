#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class MCUpdateLock;

// Port-only (Redux HD): a save or a delete of a map is whole or not made at all. The files it touches are copied first,
// to a folder of the map's in Teditor\Saving, which goes once it's whole. One that stops part way has them put back from
// there; so has one that was cut short, as by a crash or a power cut, when the editor or the map command next starts,
// opens a map or saves that one. A map's folder is its turn's: only the program that has it writes the map.

/// <summary>
/// The turn to write a map, or to read it whole, had while it lives, however the program ends. Null where no lock can be
/// made, in a folder this account can't write: the save says so.
/// </summary>
using MapTurn = std::shared_ptr<MCUpdateLock>;

/// <summary>
/// How long the editor's window waits for the map command that writes the map it is to save, open or delete, before it
/// says that the command does.
/// </summary>
inline constexpr std::chrono::seconds WINDOW_TURN_WAIT{3};

/// <summary>
/// Takes the turn of the map <paramref name="name"/>, waiting up to <paramref name="wait"/> for a program that has it.
/// The turn this program has already is had twice.
/// </summary>
/// <returns>None when another program still has it.</returns>
std::optional<MapTurn> takeMapTurn(const CString& name, std::chrono::milliseconds wait);

/// <summary>The files of a map as they were before a save or a delete, whose turn is had while this lives.</summary>
class SaveBackup
{
public:
    /// <summary>Of the map <paramref name="name"/>; nothing is kept yet.</summary>
    explicit SaveBackup(const CString& name);

    /// <summary>
    /// Keeps <paramref name="files"/> as they are, a copy of each that is there. Those in the game's folder can be put back
    /// after the program ends.
    /// </summary>
    /// <returns>The file that couldn't be copied: nothing is kept then, and nothing is to be written.</returns>
    std::optional<CString> take(const std::vector<CString>& files);
    /// <summary>
    /// Notes the mission's text that is about to be written: another that is there later is somebody else's, and stays.
    /// </summary>
    /// <returns>Whether it was noted.</returns>
    bool noteText(const std::string& text);
    /// <summary>
    /// Puts back those that aren't as they were, with the times they had; one that wasn't there goes. One that can't be put
    /// back is said, and tried again as one cut short is.
    /// </summary>
    /// <returns>Whether all of them are as they were.</returns>
    bool putBack();
    /// <summary>
    /// Every file is as the save or delete leaves it, and stays so if the program ends from here on, though
    /// <see cref="putBack"/> can still put them back. For before the rows are committed: a list there after that would have
    /// the files put back under the new rows.
    /// </summary>
    /// <returns>The list, when it stays: the files are to be put back then.</returns>
    std::optional<CString> settle();
    /// <summary>The copies go, but not while their list stays: files would go for them, not come back.</summary>
    /// <returns>Whether the list is gone.</returns>
    bool drop();

    /// <summary>Whether there is a list that can't be read: what is to be put back isn't known.</summary>
    bool isListUnread() const;
    /// <summary>Takes up what a program that was cut short kept.</summary>
    /// <returns>The map's name; none when it hadn't kept all of it, and so had written nothing.</returns>
    std::optional<std::string> takeUp();

private:
    struct Kept
    {
        CString file;
        /// <summary>Its copy; empty for a file that wasn't there.</summary>
        CString copy;
    };

    bool putBack(const Kept& kept) const;
    /// <summary>Writes the list of what is kept.</summary>
    /// <returns>Whether it was written.</returns>
    bool writeList() const;

    std::string _name;
    CString _folder;
    std::vector<Kept> _files;
};

/// <summary>
/// Puts the files of the map <paramref name="name"/>, whose turn the caller has, back as they were before a save or a
/// delete that was cut short, and says so.
/// </summary>
/// <returns>False when one of them can't be put back, which is said: the map can't be written until it is.</returns>
bool putBackCutShort(const CString& name);
/// <summary><see cref="putBackCutShort"/> for every map, but those that another program is writing now.</summary>
void putBackAllCutShort();
