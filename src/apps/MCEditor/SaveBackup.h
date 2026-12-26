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
/// The turn to write a map, had while it lives, however the program ends. Null where no lock can be made, in a folder this
/// account can't write: the save says so.
/// </summary>
using MapTurn = std::shared_ptr<MCUpdateLock>;

/// <summary>
/// How long the editor's window waits for the map command to write the same map, before it says that the command does.
/// </summary>
inline constexpr std::chrono::seconds WINDOW_TURN_WAIT{3};

/// <summary>
/// Takes the turn to write the map <paramref name="name"/>, waiting up to <paramref name="wait"/> for a program that has it.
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
    /// <summary>The save or delete is whole: the copies go.</summary>
    void drop();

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
