#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "MapPack.h"

// Port-only (Redux HD): a campaign's distribution file written while the editor goes on. Each mission is built, and the
// campaign packed, by the map command (MapCommand.h) in a program of its own, the editor's again: a build opens the
// mission, and the tiles, the objects and the steps to undo are the program's one map's, which the map maker may have open.

class MCGameCopy;

/// <summary>Has the Campaign box run the map command by <paramref name="program"/>: the editor's own.</summary>
void setCampaignCommand(const std::filesystem::path& program);

/// <summary>A campaign's distribution file on its way.</summary>
class CampaignWrite
{
public:
    /// <summary>
    /// Starts on that of campaign <paramref name="name"/>, as its file is: the missions <paramref name="toBuild"/> are built
    /// first, in order, and the package goes to <paramref name="to"/> and says what's <paramref name="asked"/>.
    /// </summary>
    CampaignWrite(std::string name, std::vector<std::string> toBuild, MapPackAsked asked, std::filesystem::path to);
    /// <summary>Waits for the step it's on, which is never left half done.</summary>
    ~CampaignWrite();
    CampaignWrite(const CampaignWrite&) = delete;
    CampaignWrite& operator=(const CampaignWrite&) = delete;

    /// <summary>Goes on to the next step once the one it's on is done: to be called again and again.</summary>
    void update();
    /// <summary>Has it stop after the step it's on.</summary>
    void cancel() { _isCancelled = true; }
    bool isCancelled() const { return _isCancelled; }
    bool isDone() const { return _isDone; }
    /// <summary>What it's doing: "Building river, 2 of 3".</summary>
    CString stepText() const;
    /// <summary>How far it is, from 0 to 1.</summary>
    double part() const;

    /// <summary>Once done: whether the file is written.</summary>
    bool isWritten() const { return _isWritten; }
    /// <summary>Why not, unless it was cancelled: sentences.</summary>
    const CString& why() const { return _why; }

private:
    /// <summary>Whether it's at the package, its last step.</summary>
    bool isPacking() const { return _step == _toBuild.size(); }
    void start();
    void finishStep();
    void end(const std::string& why);

    std::string _name;
    std::vector<std::string> _toBuild;
    MapPackAsked _asked;
    std::filesystem::path _to;
    /// <summary>What the command says goes to this file, gone at the end.</summary>
    std::filesystem::path _report;
    std::unique_ptr<MCGameCopy> _command;
    size_t _step = 0;
    bool _isCancelled = false;
    bool _isDone = false;
    bool _isWritten = false;
    CString _why;
};
