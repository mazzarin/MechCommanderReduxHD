#include "stdafx.h"
#include "logistics/MCUpdateScreen.h"
#include "gui/MCScreenFlow.h"
#include "logistics/MCMenuScreens.h"
#include "logistics/MCRoomScreen.h"
#include "ui/MCRmlDialog.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlLayer.h"
#include "logistics/MCUpdateModel.h"
#include "network/MCLobbyUpdate.h"
#include "update/MCReleaseHosts.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>

namespace
{
    using MCUpdater::MCBrings;
    using MCUpdater::MCLook;
    using MCUpdater::MCStage;
    using MCUpdater::MCStatus;
    using MCUpdateWork::MCFailureKind;
    using Rml::StringUtilities::EncodeRml;

    constexpr const char* UpdateDocument = "update.rml";

    /// <summary>The document's places (ui/update.rml).</summary>
    constexpr const char* RunningId = "running";
    constexpr const char* BringsId = "brings";
    constexpr const char* ChangesId = "changes";
    constexpr const char* NoteListId = "note-list";
    constexpr const char* VersionId = "version";
    constexpr const char* SizeFactId = "size-fact";
    constexpr const char* SizeId = "size";
    constexpr const char* StatusId = "status";
    constexpr const char* MeterId = "meter";
    constexpr const char* MeterFillId = "meter-fill";
    constexpr const char* BackId = "back";
    constexpr const char* SecondId = "second";
    constexpr const char* ActId = "act";

    constexpr const char* HiddenClass = "hidden";
    /// <summary>The pseudo-class of a focus that shows its ring (MCRmlLayer: from a key on, until the mouse moves).</summary>
    constexpr const char* FocusVisible = "focus-visible";

    /// <summary>The title bar's words, and the notes' head.</summary>
    constexpr std::string_view RunningFormat = "Running {}";
    constexpr std::string_view BringsFormat = "What {} brings";
    constexpr std::string_view OneChange = "1 change";
    constexpr std::string_view ChangesFormat = "{} changes";
    constexpr std::string_view VersionFormat = "Version {}";

    /// <summary>A note's leading mark in the release's notes (CHANGELOG.md's list items).</summary>
    constexpr std::string_view NoteMark = "- ";

    /// <summary>With no update to show: the look for one the player asked for (MCUpdater::LookNow).</summary>
    constexpr std::string_view LookingText = "Looking for an update.";
    constexpr std::string_view AfterDownloadText = "Waiting for another download to finish.";
    constexpr std::string_view NextStartText = "Restart the game to look for an update.";
    constexpr std::string_view NothingText = "No newer version was found.";
    constexpr std::string_view LookFailedText = "Couldn't look for an update.";

    /// <summary>The status line's words (SPEC-menus.md's UPDATE, and its "When something goes wrong").</summary>
    constexpr std::string_view FoundText = "A newer version is out.";
    constexpr std::string_view FoundSizeFormat = "A newer version is out: {} to download.";
    /// <summary>The running release's own game files, found alone (the playtest's state; you, 25 Nov).</summary>
    constexpr std::string_view GameFilesFormat = "New game files for {} are out.";
    constexpr std::string_view GameFilesSizeFormat = "New game files for {} are out: {} to download.";
    /// <summary>A version whose program this copy can't install: the player's to download, then its page not opening.</summary>
    constexpr std::string_view ByHandText =
        "A newer version is out. This copy can't install it, so download it in your browser.";
    constexpr std::string_view PageShutFormat = "The page didn't open. Go to {}\n{}.";
    constexpr std::string_view DownloadingFormat = "Downloading: {}.";
    constexpr std::string_view StoppedFormat = "The download stopped at {}.";
    constexpr std::string_view InRestartFormat = "Version {} is in. Restart to play it.";
    constexpr std::string_view InNextStartFormat = "Version {} is in. It plays when the game starts again.";
    constexpr std::string_view FilesInRestartFormat = "New game files for {} are in. Restart to play them.";
    constexpr std::string_view FilesInNextStartFormat =
        "New game files for {} are in. They play when the game starts again.";
    constexpr std::string_view PlayersStartFormat = "Version {} installs when you start Redux HD yourself.";
    constexpr std::string_view AsItQuitsFormat = "Version {} installs as you quit.";
    constexpr std::string_view InstallingText = "Installing. The game will restart by itself.";
    constexpr std::string_view UnreachableText = "Couldn't reach the update server.";
    constexpr std::string_view NoSpaceFormat = "Not enough space: {} needed, {} free.";
    /// <summary>After it, where the room was for an HD pack no longer chosen (MCUpdater::MCStatus::HdLeftOut).</summary>
    constexpr std::string_view WithoutHdText = " Retry to update without the HD pack.";
    constexpr std::string_view DamagedText = "The download was damaged.";
    constexpr std::string_view FailedFormat = "The update failed: {}";

    /// <summary>What a meter's fill is as wide as, when the whole is known.</summary>
    constexpr double WholePercent = 100.0;

    /// <summary>The remade UPDATE made last (the flow makes it afresh at each press).</summary>
    MCGuiHandle<MCUpdateScreen> TheScreen;

    /// <summary>What's in of a download: of the whole once that's known ("3.1 GB of 7.4 GB"), else what's in.</summary>
    std::string InHand(const MCStatus& status)
    {
        return status.Expected == 0 ? MCUpdateWork::SizeText(status.Received)
                                    : std::format("{} of {}", MCUpdateWork::SizeText(status.Received),
                                                  MCUpdateWork::SizeText(status.Expected));
    }

    /// <summary>
    /// The page's address, for the player to type, in two lines broken after its owner's name: in one it runs past the
    /// column.
    /// </summary>
    std::string PageShutText()
    {
        constexpr std::string_view Address = MCReleaseHosts::DownloadPageTyped;
        constexpr size_t OwnersEnd = Address.find('/', Address.find('/') + 1) + 1;
        static_assert(OwnersEnd > 0);
        return std::format(PageShutFormat, Address.substr(0, OwnersEnd), Address.substr(OwnersEnd));
    }

    /// <summary>
    /// Port-only: the found update's line. A newer version, the player's to download when this copy can't install it; or,
    /// when it is the release <paramref name="running"/> is (a program running on an older release's game files is offered
    /// its own release's, as the main menu's bare "Update" says, MCUpdateModel's UpdateButtonText) or another version's
    /// files alone, its new game files.
    /// </summary>
    std::string FoundLine(const MCStatus& status, std::string_view running)
    {
        if (status.Brings == MCBrings::ByHand)
        {
            return std::string(ByHandText);
        }

        const std::string_view release = ReleaseOf(status.Version);
        const bool filesAlone = release == ReleaseOf(running) || FilesOfAnotherVersion(status);

        if (status.Expected == 0)
        {
            return filesAlone ? std::format(GameFilesFormat, release) : std::string(FoundText);
        }

        const std::string size = MCUpdateWork::SizeText(status.Expected);
        return filesAlone ? std::format(GameFilesSizeFormat, release, size) : std::format(FoundSizeFormat, size);
    }

    std::string ReadyText(const MCStatus& status)
    {
        const std::string release(ReleaseOf(status.Version));

        // A game picked on INTERNET to join once this is in (network/MCLobbyUpdate.h).
        if (std::string joining = MCLobbyUpdate::JoinAfterLine(); !joining.empty())
        {
            return joining;
        }

        // Port-only (stage 4): over a room, what RESTART does there (network/MCLobbyUpdate.h), as a sentence.
        if (MCLobbyUpdate::InRoom())
        {
            if (const std::string room = MCLobbyUpdate::ReadyText(); !room.empty())
            {
                return MCRmlDialogs::AsSentence(room);
            }
        }

        switch (status.GoesIn)
        {
            case MCUpdater::MCGoesIn::NextStart:
            {
                // Another version's files leave the game the version it is.
                if (FilesOfAnotherVersion(status))
                {
                    return MCUpdater::CanStartAgain() ? std::format(FilesInRestartFormat, release)
                                                      : std::format(FilesInNextStartFormat, release);
                }

                return MCUpdater::CanStartAgain() ? std::format(InRestartFormat, release)
                                                  : std::format(InNextStartFormat, release);
            }
            case MCUpdater::MCGoesIn::PlayersStart:
                return std::format(PlayersStartFormat, release);
            case MCUpdater::MCGoesIn::AsItQuits:
                break;
        }

        return std::format(AsItQuitsFormat, release);
    }

    std::string LookText(MCLook look)
    {
        switch (look)
        {
            case MCLook::None:
                break;
            case MCLook::Looking:
                return std::string(LookingText);
            case MCLook::AfterDownload:
                return std::string(AfterDownloadText);
            case MCLook::NextStart:
                return std::string(NextStartText);
            case MCLook::Nothing:
                return std::string(NothingText);
            case MCLook::Failed:
                return std::string(LookFailedText);
        }

        return {};
    }

    std::string FailedText(const MCStatus& status)
    {
        switch (status.Failure)
        {
            case MCFailureKind::Unreachable:
                return std::string(UnreachableText);
            case MCFailureKind::DiskFull:
            {
                if (status.NeededBytes != 0)
                {
                    return std::format(NoSpaceFormat, MCUpdateWork::SizeText(status.NeededBytes),
                                       MCUpdateWork::SizeText(status.FreeBytes)) +
                           std::string(status.HdLeftOut ? WithoutHdText : std::string_view());
                }

                break;
            }
            case MCFailureKind::Damaged:
                return std::string(DamagedText);
            case MCFailureKind::NewerProgram:
            case MCFailureKind::Other:
                break;
        }

        // The updater's own sentence (the log's), ended as a sentence.
        std::string text = std::format(FailedFormat, status.Error);

        if (!text.empty() && text.back() != '.')
        {
            text += '.';
        }

        return text;
    }

    void SetWords(Rml::ElementDocument& document, const char* id, const std::string& words)
    {
        if (Rml::Element* element = document.GetElementById(id); element != nullptr)
        {
            if (const std::string encoded = EncodeRml(words); element->GetInnerRML() != encoded)
            {
                element->SetInnerRML(encoded);
            }
        }
    }

    void SetShown(Rml::ElementDocument& document, const char* id, bool shown)
    {
        if (Rml::Element* element = document.GetElementById(id);
            element != nullptr && element->IsClassSet(HiddenClass) == shown)
        {
            element->SetClass(HiddenClass, !shown);
        }
    }

    /// <summary>The release notes' lines, each a change: blank lines between paragraphs left out, a list's mark taken off.</summary>
    std::vector<std::string> NoteLines(std::string_view notes)
    {
        std::vector<std::string> lines;

        for (const auto part : std::views::split(notes, '\n'))
        {
            std::string_view line(part.begin(), part.end());

            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front())) != 0)
            {
                line.remove_prefix(1);
            }

            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())) != 0)
            {
                line.remove_suffix(1);
            }

            if (line.starts_with(NoteMark))
            {
                line.remove_prefix(NoteMark.size());
            }

            if (!line.empty())
            {
                lines.emplace_back(line);
            }
        }

        return lines;
    }
}

MCUpdateScreen::MCUpdateScreen()
{
    SetDocument(UpdateDocument);
    Keys = {{"Esc", "Back"}};
}

void MCUpdateScreen::Open()
{
    // Refused while another change runs: the press goes no further.
    MCScreenFlow::Open(MCMenuScreens::Update());
}

std::string_view MCUpdateScreen::Word(MCAct act)
{
    switch (act)
    {
        case MCAct::Install:
            return "Install";
        case MCAct::Browse:
            return "Download in browser";
        case MCAct::Skip:
            return "Skip";
        case MCAct::Stop:
            return "Stop";
        case MCAct::Resume:
            return "Resume";
        case MCAct::Restart:
            return "Restart";
        case MCAct::Retry:
            return "Retry";
        case MCAct::None:
            break;
    }

    return {};
}

bool MCUpdateScreen::Shows()
{
    const std::shared_ptr<MCUpdateScreen> screen = TheScreen.Lock();
    return screen != nullptr && screen->Shown();
}

std::string MCUpdateScreen::StatusText(const MCStatus& status, std::string_view running)
{
    switch (status.Stage)
    {
        case MCStage::None:
            return LookText(MCUpdater::Look());
        case MCStage::Found:
            return FoundLine(status, running);
        case MCStage::Downloading:
            return MCUpdater::DownloadStopped() ? std::format(StoppedFormat, InHand(status))
                   : status.AfterAnother        ? std::string(AfterDownloadText)
                                                : std::format(DownloadingFormat, InHand(status));
        case MCStage::Ready:
            return ReadyText(status);
        case MCStage::Installing:
            return std::string(InstallingText);
        case MCStage::Failed:
            return FailedText(status);
    }

    return {};
}

void MCUpdateScreen::OnLoaded(Rml::ElementDocument& document)
{
    TheScreen = std::static_pointer_cast<MCUpdateScreen>(shared_from_this());
    SetWords(document, RunningId, std::format(RunningFormat, ReleaseOf(MCUpdater::RunningVersion())));
    OnClick(BackId,
            [this]
            {
                if (Back)
                {
                    Back();
                }
            });
    OnClick(SecondId, [this] { Press(_Second); });
    OnClick(ActId, [this] { Press(_Main); });
    Refresh();
}

void MCUpdateScreen::OnShow()
{
    // The game to join once it's in, set by INTERNET or LAN as it opened UPDATE (after the screen was made): said now.
    Refresh();
}

void MCUpdateScreen::OnDestroy()
{
    TheScreen.reset();
}

MCOptionalRef<Rml::Element> MCUpdateScreen::FirstFocus(Rml::ElementDocument& document)
{
    // The one thing to do about the update, else BACK.
    Rml::Element* act = document.GetElementById(ActId);

    if (act != nullptr && !act->IsClassSet(HiddenClass))
    {
        return MCOptionalRef<Rml::Element>(*act);
    }

    Rml::Element* back = document.GetElementById(BackId);
    return back != nullptr ? MCOptionalRef<Rml::Element>(*back) : std::nullopt;
}

void MCUpdateScreen::OnFrame()
{
    // Port-only (Redux HD): redone only when what it shows has changed, not every frame (its meter's width lays the
    // document out again).
    if (_Seen == SeenNow())
    {
        return;
    }

    Refresh();
}

auto MCUpdateScreen::SeenNow() -> MCSeen
{
    return MCSeen{.Revision = MCUpdater::Revision(),
                  .Stopped = MCUpdater::DownloadStopped(),
                  .CanStop = MCUpdater::CanStopDownload(),
                  .Restart = UpdateRestartOffered(),
                  .Room = MCLobbyUpdate::ReadyText(),
                  .JoinAfter = MCLobbyUpdate::JoinAfterLine()};
}

void MCUpdateScreen::Refresh()
{
    const MCOptionalRef<Rml::ElementDocument> shown = Document();

    if (!shown.has_value())
    {
        return;
    }

    _Seen = SeenNow();

    Rml::ElementDocument& document = shown->get();
    const MCStatus& status = MCUpdater::Status();
    const std::string release(ReleaseOf(status.Version));
    SetWords(document, VersionId, release.empty() ? std::string() : std::format(VersionFormat, release));
    // An update that waits from an earlier start has no notes kept: no head over nothing.
    SetWords(document, BringsId,
             release.empty() || status.Notes.empty() ? std::string() : std::format(BringsFormat, release));
    ShowNotes(status);

    // The download's size while it's to come or coming.
    const bool sized =
        status.Expected != 0 &&
        (status.Stage == MCStage::Found || status.Stage == MCStage::Downloading || status.Stage == MCStage::Failed);
    SetShown(document, SizeFactId, sized);
    SetWords(document, SizeId, sized ? MCUpdateWork::SizeText(status.Expected) : std::string());

    // The page's address, for the player to type, until the version shown goes.
    const bool byHand = status.Stage == MCStage::Found && status.Brings == MCBrings::ByHand;
    _PageShut = _PageShut && byHand;

    if (std::string words = _PageShut ? PageShutText() : StatusText(status, MCUpdater::RunningVersion());
        words != _Status)
    {
        _Status = std::move(words);
        SetWords(document, StatusId, _Status);
    }

    // The meter while it downloads, in place of nothing once it's stopped (its line says where).
    const bool metered = status.Stage == MCStage::Downloading && !MCUpdater::DownloadStopped() && status.Expected != 0;
    SetShown(document, MeterId, metered);

    if (Rml::Element* fill = document.GetElementById(MeterFillId); fill != nullptr && metered)
    {
        const double percent = std::min(WholePercent, WholePercent * static_cast<double>(status.Received) /
                                                          static_cast<double>(status.Expected));
        fill->SetProperty(Rml::PropertyId::Width, Rml::Property(static_cast<float>(percent), Rml::Unit::PERCENT));
    }

    // The one thing to do about it, at the right; a second beside it.
    MCAct main = MCAct::None;
    MCAct second = MCAct::None;

    switch (status.Stage)
    {
        case MCStage::Found:
        {
            main = byHand ? MCAct::Browse : MCAct::Install;
            second = status.Required ? MCAct::None : MCAct::Skip;
            break;
        }
        case MCStage::Downloading:
        {
            if (MCUpdater::DownloadStopped())
            {
                main = MCAct::Resume;
            }
            else if (MCUpdater::CanStopDownload())
            {
                second = MCAct::Stop;
            }

            break;
        }
        case MCStage::Ready:
            main = UpdateRestartOffered() ? MCAct::Restart : MCAct::None;
            break;
        case MCStage::Failed:
            main = status.Retry ? MCAct::Retry : MCAct::None;
            break;
        case MCStage::None:
            main = MCUpdater::Look() == MCLook::Failed ? MCAct::Retry : MCAct::None;
            break;
        case MCStage::Installing:
            break;
    }

    if (main == _Main && second == _Second)
    {
        return;
    }

    const bool appears = _Main == MCAct::None;
    _Main = main;
    _Second = second;
    SetWords(document, ActId, std::string(Word(main)));
    SetWords(document, SecondId, std::string(Word(second)));
    SetShown(document, ActId, main != MCAct::None);
    SetShown(document, SecondId, second != MCAct::None);
    Keys.clear();

    if (main != MCAct::None)
    {
        Keys.push_back({"Enter", std::string(Word(main))});
    }

    Keys.push_back({"Esc", "Back"});
    ShowKeys();

    // The keys' focus, on BACK while there was nothing to do, goes to what there is now: Enter does what its hint says.
    if (Rml::Element* act = document.GetElementById(ActId); act != nullptr && appears && main != MCAct::None && Shown())
    {
        const Rml::Element* focused = Layer().Context().GetFocusElement();
        act->Focus(focused != nullptr && focused->IsPseudoClassSet(FocusVisible));
    }
}

void MCUpdateScreen::ShowNotes(const MCStatus& status)
{
    if (status.Notes == _Notes)
    {
        return;
    }

    _Notes = status.Notes;
    const std::vector<std::string> lines = NoteLines(_Notes);
    std::string rml;

    for (const std::string& line : lines)
    {
        rml += std::format(R"(<div class="note"><div class="dot"></div><div class="grow">{}</div></div>)",
                           EncodeRml(line));
    }

    const MCOptionalRef<Rml::ElementDocument> document = Document();

    if (!document.has_value())
    {
        return;
    }

    if (Rml::Element* list = document->get().GetElementById(NoteListId); list != nullptr)
    {
        list->SetInnerRML(rml);
    }

    SetWords(document->get(), ChangesId,
             lines.empty()       ? std::string()
             : lines.size() == 1 ? std::string(OneChange)
                                 : std::format(ChangesFormat, lines.size()));
}

void MCUpdateScreen::Press(MCAct act)
{
    switch (act)
    {
        case MCAct::Install:
            MCUpdater::Answer(MCUpdater::MCAnswer::Install);
            break;
        case MCAct::Browse:
            _PageShut = !OpenDownloadPage();
            break;
        case MCAct::Retry:
        {
            if (MCUpdater::Waiting())
            {
                MCUpdater::Answer(MCUpdater::MCAnswer::Install);
            }
            else
            {
                MCUpdater::LookNow();
            }

            break;
        }
        case MCAct::Skip:
        {
            // This version isn't offered again: nothing is left to show.
            MCUpdater::Answer(MCUpdater::MCAnswer::Skip);

            if (Back)
            {
                Back();
            }

            return;
        }
        case MCAct::Stop:
            MCUpdater::StopDownload();
            break;
        case MCAct::Resume:
            MCUpdater::ResumeDownload();
            break;
        case MCAct::Restart:
            RestartForUpdate();
            break;
        case MCAct::None:
            return;
    }

    Refresh();
}
