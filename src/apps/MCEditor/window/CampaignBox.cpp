#include "stdafx.h"
#include "window/CampaignBox.h"
#include "EditorText.h"
#include "resource.h"
#include "window/WindowNumbers.h"

#include <format>
#include <utility>

namespace
{
    // The elements of the boxes and what they're for; those pressed or typed in have acts of the same names.
    constexpr char CAMPAIGNS[] = "campaigns";
    constexpr char STEP[] = "step";
    constexpr char PART[] = "part";
    constexpr char CANCEL[] = "cancel";
    constexpr char NAME[] = "campaign-name";
    constexpr char SUMMARY[] = "campaign-summary";
    constexpr char NEW[] = "campaign-new";
    constexpr char OPEN[] = "campaign-open";
    constexpr char LINES[] = "campaign-lines";
    constexpr char OTHERS[] = "campaign-others";
    constexpr char SEARCH[] = "campaign-search";
    constexpr char ADD[] = "campaign-add";
    constexpr char REMOVE[] = "campaign-remove";
    constexpr char UP[] = "campaign-up";
    constexpr char DOWN[] = "campaign-down";
    constexpr char NEW_OPERATION[] = "campaign-new-operation";
    constexpr char OPEN_MISSION[] = "campaign-open-mission";
    constexpr char OPERATION_NAME[] = "campaign-operation-name";
    constexpr char FINDINGS[] = "campaign-findings";
    constexpr char WRITE[] = "campaign-write";
    constexpr char SAVE[] = "ok";

    constexpr PickList::Column CAMPAIGN_COLUMNS[] = {{.share = 1}};
    constexpr PickList::Column LINE_COLUMNS[] = {{.title = IDS_COLUMN_MISSION, .share = 5},
                                                 {.title = IDS_COLUMN_TITLE, .share = 6},
                                                 {.title = IDS_COLUMN_DROP_WEIGHT, .share = 4}};
    constexpr PickList::Column OTHER_COLUMNS[] = {{.title = IDS_COLUMN_MISSION, .share = 1},
                                                  {.title = IDS_COLUMN_TITLE, .share = 1}};
    constexpr double WHOLE = 100.0;

    bool isChangeOf(const UiAct& act, std::string_view field)
    {
        return act.kind == Rml::EventId::Change && act.name == field;
    }
}

CampaignListBox::CampaignListBox(std::vector<CampaignDocument::Listing> campaigns, std::optional<size_t> picked)
    : _campaigns(std::move(campaigns)), _picked(picked)
{
}

void CampaignListBox::fill()
{
    _list.attach(find(CAMPAIGNS), CAMPAIGN_COLUMNS);
    std::vector<PickList::Line> lines;

    for (const CampaignDocument::Listing& campaign : _campaigns)
    {
        lines.push_back({.key = lines.size(), .texts = {campaign.shown}});
    }

    _list.setLines(std::move(lines));
    _list.pick(_picked.value_or(0));
    _list.takeKeys();
}

void CampaignListBox::act(const UiAct& act)
{
    if (_list.isDoubleClick(act))
    {
        accept();
        return;
    }

    _list.act(act);
}

void CampaignListBox::accept()
{
    if (_list.picked().has_value())
    {
        end(true);
    }
}

CampaignWriteBox::CampaignWriteBox(std::string name, std::vector<std::string> toBuild, MapPackAsked asked,
                                   std::filesystem::path to)
    : _write(std::move(name), std::move(toBuild), std::move(asked), std::move(to))
{
}

void CampaignWriteBox::fill()
{
    // The box before keeps the clicks while it has the keys. Not to Cancel, which a second Enter there would press.
    giveKeysTo(*find(CANCEL).GetOwnerDocument());
    update();
}

void CampaignWriteBox::cancel()
{
    _write.cancel();
    enable(CANCEL, false);
}

void CampaignWriteBox::update()
{
    _write.update();

    if (_write.isDone())
    {
        end(_write.isWritten());
        return;
    }

    say(STEP, _write.stepText());
    find(PART).SetProperty("width", std::format("{:.0f}%", _write.part() * WHOLE));
}

CampaignBox::CampaignBox(WindowDocument& document, const std::string& open, BoxRunner run,
                         DistributionBox::AskFile askFile, std::filesystem::path folder)
    : _document(document)
    , _run(std::move(run))
    , _askFile(std::move(askFile))
    , _folder(std::move(folder))
    , _campaign(document, open)
{
}

void CampaignBox::fill()
{
    _lines.attach(find(LINES), LINE_COLUMNS);
    _lines.setEmptyText(resourceText(IDS_CAMPAIGN_NO_MISSIONS));
    _otherList.attach(find(OTHERS), OTHER_COLUMNS, true);
    showCampaign();
    takeKeys(NAME);
}

void CampaignBox::showCampaign()
{
    const MCCampaignSource& source = _campaign.edit().source();
    put(NAME, shownText(source.Name), MCCampaignLimit::Name);
    put(SUMMARY, shownText(source.Summary), MCCampaignLimit::Summary);
    showMissions();
}

void CampaignBox::showMissions()
{
    std::vector<PickList::Line> lines;

    for (const CampaignEdit::Line& line : _campaign.edit().lines())
    {
        lines.push_back({.key = lines.size(),
                         .texts = _campaign.textsOf(line),
                         .sign = _campaign.signOf(line),
                         .isHeading = !line.mission.has_value()});
    }

    _lines.setLines(std::move(lines));
    _lines.pick(_campaign.edit().pickedPlace());

    if (std::vector<std::string> others = _campaign.missionsToAdd(); others != _others)
    {
        // What was picked is another mission's place now.
        _otherList.pickNone();
        _others = std::move(others);
    }

    std::vector<PickList::Line> toAdd;

    for (const std::string& mission : _others)
    {
        const CString title = _campaign.titleOf(mission);
        toAdd.push_back({.key = toAdd.size(), .texts = {shownText(mission), title}, .kind = title});
    }

    _otherList.setEmptyText(_campaign.nothingToAddText());
    _otherList.setLines(std::move(toAdd));
    showPicked();
}

void CampaignBox::showPicked()
{
    const CampaignEdit& edit = _campaign.edit();
    put(OPERATION_NAME, shownText(edit.operationName()), MCCampaignLimit::Name);

    // A field that can't be typed in would keep the keys.
    if (edit.isBlank() && hasKeys(OPERATION_NAME))
    {
        _lines.takeKeys();
    }

    allow(OPERATION_NAME, !edit.isBlank());
    showState();
}

void CampaignBox::showState()
{
    std::string findings;

    for (size_t i = 0; i < _campaign.findings().size(); i++)
    {
        const CampaignFinding& finding = _campaign.findings()[i];
        findings +=
            std::format("<div class=\"finding\" act=\"{}\" value=\"{}\">{}<div>{}</div></div>", FINDINGS, i,
                        signRml(finding.stops ? FindingTone::Mistake : FindingTone::Warning), uiText(finding.text));
    }

    // The same ones stay where they're scrolled to, and the picked one picked.
    if (findings != _shownFindings)
    {
        find(FINDINGS).SetInnerRML(findings);
        _shownFindings = std::move(findings);
        _finding.reset();
    }

    const CampaignEdit& edit = _campaign.edit();
    enable(OPEN, !_campaign.campaigns().empty());
    enable(ADD, _otherList.picked().has_value());
    enable(REMOVE, !edit.isBlank() && edit.canRemove());
    enable(UP, edit.canMove(CampaignEdit::Way::Up));
    enable(DOWN, edit.canMove(CampaignEdit::Way::Down));
    enable(NEW_OPERATION, !edit.isBlank());
    enable(OPEN_MISSION, _campaign.missionToOpen().has_value());
    enable(WRITE, _campaign.isReady());
    enable(SAVE, _campaign.isSaveNeeded());
}

void CampaignBox::missionsChanged()
{
    _campaign.check();
    showMissions();
}

void CampaignBox::pickFinding(size_t place)
{
    if (place >= _campaign.findings().size())
    {
        return;
    }

    Rml::Element& list = find(FINDINGS);
    _finding = place;

    for (size_t i = 0; i < _campaign.findings().size(); i++)
    {
        list.GetChild(static_cast<int>(i))->SetClass("on", i == place);
    }

    list.GetChild(static_cast<int>(place))->ScrollIntoView(Rml::ScrollAlignment::Nearest);

    if (const std::optional<size_t> line = _campaign.placeOf(_campaign.findings()[place]); line.has_value())
    {
        _campaign.edit().pick(*line);
        _lines.pick(*line);
        showPicked();
    }
}

void CampaignBox::act(const UiAct& act)
{
    CampaignEdit& edit = _campaign.edit();

    if (isChangeOf(act, NAME))
    {
        edit.setName(act.typed);
        _campaign.check();
        showState();
    }
    else if (isChangeOf(act, SUMMARY))
    {
        edit.setSummary(act.typed);
        _campaign.check();
        showState();
    }
    else if (isChangeOf(act, OPERATION_NAME) && !edit.isBlank())
    {
        edit.setOperationName(act.typed);

        // One operation without missions, and now without a name, isn't listed.
        if (edit.isBlank())
        {
            missionsChanged();
            return;
        }

        const size_t heading = edit.headingPlace();
        _lines.setTexts(heading, _campaign.textsOf(edit.lines()[heading]));
        _campaign.check();
        showState();
    }
    else if (isChangeOf(act, SEARCH))
    {
        _otherList.search(act.typed);
        showState();
    }
    else if (isClickOn(act, NEW))
    {
        startNew();
    }
    else if (isClickOn(act, OPEN))
    {
        open();
    }
    else if (_otherList.isDoubleClick(act) || isClickOn(act, ADD))
    {
        add();
    }
    else if (isClickOn(act, REMOVE))
    {
        remove();
    }
    else if (isClickOn(act, UP) || isClickOn(act, DOWN))
    {
        edit.move(act.name == UP ? CampaignEdit::Way::Up : CampaignEdit::Way::Down);
        missionsChanged();
    }
    else if (isClickOn(act, NEW_OPERATION))
    {
        edit.addOperation();
        missionsChanged();
        takeKeys(OPERATION_NAME);
    }
    else if (_lines.isDoubleClick(act) || isClickOn(act, OPEN_MISSION))
    {
        openMission();
    }
    else if (isClickOn(act, WRITE))
    {
        write();
    }
    else if (isClickOn(act, FINDINGS))
    {
        // The press gave them to the finding.
        takeKeys(FINDINGS);
        pickFinding(wholeNumberOf<size_t>(act.value).value_or(_campaign.findings().size()));
    }
    else if (_lines.act(act))
    {
        edit.pick(_lines.picked().value_or(edit.pickedPlace()));
        showPicked();
    }
    else if (_otherList.act(act))
    {
        showState();
    }
}

bool CampaignBox::key(SDL_Keycode key)
{
    if (_lines.hasKeys())
    {
        if (isDeleteKey(key))
        {
            remove();
            return true;
        }

        if (!_lines.key(key))
        {
            return false;
        }

        _campaign.edit().pick(_lines.picked().value_or(_campaign.edit().pickedPlace()));
        showPicked();
        return true;
    }

    if (hasKeys(FINDINGS))
    {
        const std::optional<size_t> finding = pickedByKey(key, _finding, _campaign.findings().size());

        if (finding.has_value())
        {
            pickFinding(*finding);
        }

        return finding.has_value();
    }

    if ((!_otherList.hasKeys() && !hasKeys(SEARCH)) || !_otherList.key(key))
    {
        return false;
    }

    showState();
    return true;
}

void CampaignBox::enter()
{
    // Enter does what a double click would in a list, rather than saving.
    if (_otherList.hasKeys() || hasKeys(SEARCH))
    {
        add();
    }
    else if (_lines.hasKeys())
    {
        openMission();
    }
    else
    {
        accept();
    }
}

void CampaignBox::update()
{
    _lines.update();
    _otherList.update();
}

void CampaignBox::accept()
{
    if (_campaign.isSaveNeeded() && _campaign.save())
    {
        showState();
    }
}

void CampaignBox::cancel()
{
    if (_campaign.mayGo())
    {
        end(false);
    }
}

void CampaignBox::startNew()
{
    if (_campaign.mayGo())
    {
        _campaign.startNew();
        showCampaign();
        takeKeys(NAME);
    }
}

void CampaignBox::open()
{
    CampaignListBox box(_campaign.campaigns(), _campaign.openPlace());

    if (!_run(box))
    {
        return;
    }

    // A save lists the campaigns again.
    if (const std::string name = box.chosen(); _campaign.mayGo() && _campaign.open(name))
    {
        showCampaign();
    }
    else
    {
        showState();
    }
}

void CampaignBox::add()
{
    std::vector<std::string> missions;

    for (const size_t place : _otherList.allPicked())
    {
        missions.push_back(_others[place]);
    }

    if (!missions.empty())
    {
        _campaign.edit().add(missions);
        missionsChanged();
    }
}

void CampaignBox::remove()
{
    CampaignEdit& edit = _campaign.edit();

    if (edit.isBlank() || !edit.canRemove())
    {
        return;
    }

    const std::optional<std::string> mission = edit.missionAt(edit.picked());
    edit.remove();
    missionsChanged();

    // Shows where it went, and Add would bring it back.
    if (const auto there = std::ranges::find(_others, mission.value_or(std::string())); there != _others.end())
    {
        _otherList.pick(static_cast<size_t>(there - _others.begin()));
        showState();
    }
}

void CampaignBox::openMission()
{
    const std::optional<MapListing> mission = _campaign.missionToOpen();

    if (!mission.has_value() || !_campaign.mayGo())
    {
        return;
    }

    // The one that's open stays as it is, with its changes.
    const bool isOpen = _campaign.isPickedOpen();

    if (!isOpen && !_document.mayGo())
    {
        // The campaign may be saved by now.
        showState();
        return;
    }

    _toOpen = isOpen ? std::nullopt : mission;
    end(true);
}

void CampaignBox::write()
{
    const bool isPrepared = _campaign.prepareToWrite(
        [this]
        {
            if (!_document.mayGo())
            {
                return false;
            }

            // The save's pictures may still be being drawn.
            _document.finishPictures();
            return true;
        });
    showMissions();

    if (!isPrepared)
    {
        return;
    }

    const CString name = _campaign.name().c_str();
    DistributionBox box(
        name, _folder, _askFile,
        [this, &name](const std::filesystem::path& file, const MapPackAsked& asked) -> std::expected<void, CString>
        {
            // Before the missions are built, which takes a while.
            if (const auto why = whyNotAsked(MCMapPackage::MCKind::Campaign, name, asked); why.has_value())
            {
                return std::unexpected(shownText(*why));
            }

            CampaignWriteBox writing(_campaign.name(), _campaign.missionsToBuild(), asked, file);
            return _run(writing) ? std::expected<void, CString>() : std::unexpected(writing.why());
        },
        false);
    const bool isWritten = _run(box);
    // Some are built now, whatever came of it.
    _campaign.readMissions();
    showMissions();

    if (isWritten)
    {
        _folder = box.written().parent_path();
        showMessageBox(campaignWrittenText(box.written()), resourceText(IDS_MCEDITOR), MB_OK | MB_ICONINFORMATION);
    }
}
