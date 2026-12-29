#include "stdafx.h"
#include "CampaignDialog.h"

#include "CampaignWriteDialog.h"
#include "DialogLayout.h"
#include "DialogTheme.h"
#include "DistributionDialog.h"
#include "DreditorDoc.h"
#include "EditorIcons.h"
#include "EditorPath.h"
#include "EditorText.h"
#include "OpenCampaignDialog.h"
#include "platform/MCWindows1252.h"
#include "resource.h"

#include <algorithm>
#include <utility>

namespace
{
    constexpr SearchList::Column LINE_COLUMNS[] = {{.title = IDS_COLUMN_MISSION, .share = 5},
                                                   {.title = IDS_COLUMN_TITLE, .share = 6},
                                                   {.title = IDS_COLUMN_DROP_WEIGHT, .share = 4}};
    constexpr SearchList::Column OTHER_COLUMNS[] = {{.title = IDS_COLUMN_MISSION, .share = 1},
                                                    {.title = IDS_COLUMN_TITLE, .share = 1}};
    /// <summary>What the field over the missions to add says while it's empty.</summary>
    constexpr wchar_t SEARCH_CUE[] = L"Search";
    /// <summary>The signs (makeFindingIcons).</summary>
    constexpr int MISTAKE_SIGN = 0;
    constexpr int WARNING_SIGN = 1;

    /// <summary>The image of a line's sign.</summary>
    int iconOf(FindingTone sign)
    {
        return sign == FindingTone::Plain ? I_IMAGENONE : sign == FindingTone::Mistake ? MISTAKE_SIGN : WARNING_SIGN;
    }
}

CampaignDialog::CampaignDialog(DreditorDoc& document, const std::string& open, CWnd* pParent)
    : CDialog(IDD, pParent), _document(document), _campaign(document, open)
{
    makeFindingIcons(_signs);
}

BEGIN_MESSAGE_MAP(CampaignDialog, CDialog)
ON_EN_CHANGE(IDC_CAMPAIGN_NAME, &CampaignDialog::OnNameChanged)
ON_EN_CHANGE(IDC_CAMPAIGN_SUMMARY, &CampaignDialog::OnSummaryChanged)
ON_EN_CHANGE(IDC_CAMPAIGN_OPERATION_NAME, &CampaignDialog::OnOperationNameChanged)
ON_BN_CLICKED(IDC_CAMPAIGN_NEW, &CampaignDialog::OnNew)
ON_BN_CLICKED(IDC_CAMPAIGN_OPEN, &CampaignDialog::OnOpen)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_CAMPAIGN_LINES, &CampaignDialog::OnLinePicked)
ON_NOTIFY(NM_CLICK, IDC_CAMPAIGN_LINES, &CampaignDialog::OnLinesClicked)
ON_NOTIFY(NM_DBLCLK, IDC_CAMPAIGN_LINES, &CampaignDialog::OnLineDoubleClicked)
ON_NOTIFY(LVN_KEYDOWN, IDC_CAMPAIGN_LINES, &CampaignDialog::OnLineKey)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_CAMPAIGN_OTHERS, &CampaignDialog::OnOtherPicked)
ON_NOTIFY(NM_DBLCLK, IDC_CAMPAIGN_OTHERS, &CampaignDialog::OnOtherDoubleClicked)
ON_EN_CHANGE(IDC_CAMPAIGN_SEARCH, &CampaignDialog::OnSearchChanged)
ON_BN_CLICKED(IDC_CAMPAIGN_ADD, &CampaignDialog::OnAdd)
ON_BN_CLICKED(IDC_CAMPAIGN_REMOVE, &CampaignDialog::OnRemove)
ON_BN_CLICKED(IDC_CAMPAIGN_UP, &CampaignDialog::OnUp)
ON_BN_CLICKED(IDC_CAMPAIGN_DOWN, &CampaignDialog::OnDown)
ON_BN_CLICKED(IDC_CAMPAIGN_NEW_OPERATION, &CampaignDialog::OnNewOperation)
ON_BN_CLICKED(IDC_CAMPAIGN_OPEN_MISSION, &CampaignDialog::OnOpenMission)
ON_LBN_SELCHANGE(IDC_CAMPAIGN_FINDINGS, &CampaignDialog::OnFindingPicked)
ON_BN_CLICKED(IDC_CAMPAIGN_WRITE, &CampaignDialog::OnWrite)
END_MESSAGE_MAP()

void CampaignDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_CAMPAIGN_LINES, _lines);
    DDX_Control(pDX, IDC_CAMPAIGN_OTHERS, _otherList);
    DDX_Control(pDX, IDC_CAMPAIGN_FINDINGS, _findings);
}

BOOL CampaignDialog::OnInitDialog()
{
    CDialog::OnInitDialog();

    for (const auto& [field, most] : {std::pair{IDC_CAMPAIGN_NAME, MCCampaignLimit::Name},
                                      std::pair{IDC_CAMPAIGN_SUMMARY, MCCampaignLimit::Summary},
                                      std::pair{IDC_CAMPAIGN_OPERATION_NAME, MCCampaignLimit::Name}})
    {
        SendDlgItemMessage(field, EM_SETLIMITTEXT, most);
    }

    CWnd& search = *GetDlgItem(IDC_CAMPAIGN_SEARCH);
    search.SendMessage(EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(SEARCH_CUE));
    _lines.SetImageList(&_signs, LVSIL_SMALL);
    _lines.start(LINE_COLUMNS);
    _lines.setEmptyText(resourceText(IDS_CAMPAIGN_NO_MISSIONS));
    _otherList.start(OTHER_COLUMNS, search);
    showCampaign();
    return TRUE;
}

BOOL CampaignDialog::PreTranslateMessage(MSG* pMsg)
{
    // Enter does what a double click does, rather than saving.
    if (_lines.isEnter(*pMsg))
    {
        OnOpenMission();
        return TRUE;
    }

    if (_otherList.isEnter(*pMsg))
    {
        OnAdd();
        return TRUE;
    }

    return _otherList.takesKey(*pMsg) ? TRUE : CDialog::PreTranslateMessage(pMsg);
}

std::string CampaignDialog::typedIn(int field) const
{
    CString typed;
    GetDlgItemText(field, typed);
    return MCWindows1252::Utf8Of(static_cast<LPCTSTR>(typed));
}

void CampaignDialog::showCampaign()
{
    const bool wasShowing = std::exchange(_isShowing, true);
    const MCCampaignSource& source = _campaign.edit().source();
    SetDlgItemText(IDC_CAMPAIGN_NAME, shownText(source.Name));
    SetDlgItemText(IDC_CAMPAIGN_SUMMARY, shownText(source.Summary));
    _isShowing = wasShowing;
    showMissions();
}

void CampaignDialog::showMissions()
{
    const bool wasShowing = std::exchange(_isShowing, true);
    std::vector<SearchList::Line> lines;

    for (const CampaignEdit::Line& line : _campaign.edit().lines())
    {
        lines.push_back({.key = lines.size(),
                         .texts = _campaign.textsOf(line),
                         .icon = iconOf(_campaign.signOf(line)),
                         .indent = line.mission.has_value() ? 1 : 0});
    }

    _lines.setLines(std::move(lines));

    if (std::vector<std::string> others = _campaign.missionsToAdd(); others != _others)
    {
        // What was picked is another mission's place now.
        _otherList.pickNone();
        _others = std::move(others);
    }

    std::vector<SearchList::Line> toAdd;

    for (const std::string& mission : _others)
    {
        const CString title = _campaign.titleOf(mission);
        toAdd.push_back({.key = toAdd.size(), .texts = {shownText(mission), title}, .kind = title});
    }

    _otherList.setEmptyText(_campaign.nothingToAddText());
    _otherList.setLines(std::move(toAdd));
    _isShowing = wasShowing;
    showPicked();
}

void CampaignDialog::showPicked()
{
    const bool wasShowing = std::exchange(_isShowing, true);
    const CampaignEdit& edit = _campaign.edit();
    _lines.pick(edit.pickedPlace());

    // What's typed in it stays as it's typed.
    if (typedIn(IDC_CAMPAIGN_OPERATION_NAME) != edit.operationName())
    {
        SetDlgItemText(IDC_CAMPAIGN_OPERATION_NAME, shownText(edit.operationName()));
    }

    DialogLayout::enableButton(*this, IDC_CAMPAIGN_OPERATION_NAME, !edit.isBlank(), _lines);
    _isShowing = wasShowing;
    showState();
}

void CampaignDialog::showState()
{
    std::vector<FindingsList::Finding> findings;
    std::ranges::transform(_campaign.findings(), std::back_inserter(findings),
                           [](const CampaignFinding& finding)
                           {
                               return FindingsList::Finding{.tone = finding.stops ? FindingTone::Mistake
                                                                                  : FindingTone::Warning,
                                                            .text = finding.text};
                           });
    _findings.show(std::move(findings));

    const auto enable = [this](int button, bool isEnabled, CWnd& next)
    { DialogLayout::enableButton(*this, button, isEnabled, next); };
    const CampaignEdit& edit = _campaign.edit();
    CWnd& name = *GetDlgItem(IDC_CAMPAIGN_NAME);
    enable(IDC_CAMPAIGN_OPEN, !_campaign.campaigns().empty(), name);
    enable(IDC_CAMPAIGN_ADD, _otherList.picked().has_value(), _otherList);
    enable(IDC_CAMPAIGN_REMOVE, !edit.isBlank() && edit.canRemove(), _lines);
    enable(IDC_CAMPAIGN_UP, edit.canMove(CampaignEdit::Way::Up), _lines);
    enable(IDC_CAMPAIGN_DOWN, edit.canMove(CampaignEdit::Way::Down), _lines);
    enable(IDC_CAMPAIGN_NEW_OPERATION, !edit.isBlank(), _lines);
    enable(IDC_CAMPAIGN_OPEN_MISSION, _campaign.missionToOpen().has_value(), _lines);
    enable(IDC_CAMPAIGN_WRITE, _campaign.isReady(), _lines);
    enable(IDOK, _campaign.isSaveNeeded(), _lines);
}

void CampaignDialog::missionsChanged()
{
    _campaign.check();
    showMissions();
}

void CampaignDialog::OnNameChanged()
{
    if (!_isShowing)
    {
        _campaign.edit().setName(typedIn(IDC_CAMPAIGN_NAME));
        _campaign.check();
        showState();
    }
}

void CampaignDialog::OnSummaryChanged()
{
    if (!_isShowing)
    {
        _campaign.edit().setSummary(typedIn(IDC_CAMPAIGN_SUMMARY));
        _campaign.check();
        showState();
    }
}

void CampaignDialog::OnOperationNameChanged()
{
    CampaignEdit& edit = _campaign.edit();

    if (!_isShowing && !edit.isBlank())
    {
        edit.setOperationName(typedIn(IDC_CAMPAIGN_OPERATION_NAME));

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
}

void CampaignDialog::OnNew()
{
    if (_campaign.mayGo())
    {
        _campaign.startNew();
        showCampaign();
        GotoDlgCtrl(GetDlgItem(IDC_CAMPAIGN_NAME));
    }
}

void CampaignDialog::OnOpen()
{
    OpenCampaignDialog dialog(_campaign.campaigns(), _campaign.openPlace(), this);

    if (dialog.DoModal() != IDOK)
    {
        return;
    }

    // A save lists the campaigns again.
    if (const std::string name = dialog.chosen(); _campaign.mayGo() && _campaign.open(name))
    {
        showCampaign();
    }
    else
    {
        showState();
    }
}

void CampaignDialog::OnLinePicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    // One picked no more is followed by the one picked, or by a click that picks it again.
    if (const std::optional<size_t> line = _lines.picked();
        !_isShowing && SearchList::isPickChanged(pNMHDR) && line.has_value())
    {
        _campaign.edit().pick(*line);
        showPicked();
    }

    *pResult = 0;
}

void CampaignDialog::OnLinesClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    if (!_lines.picked().has_value())
    {
        showPicked();
    }

    *pResult = 0;
}

void CampaignDialog::OnLineDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;

    // Under the lines there is none to open.
    if (reinterpret_cast<const NMITEMACTIVATE*>(pNMHDR)->iItem >= 0)
    {
        OnOpenMission();
    }
}

void CampaignDialog::OnLineKey(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (reinterpret_cast<const NMLVKEYDOWN*>(pNMHDR)->wVKey == VK_DELETE)
    {
        OnRemove();
    }

    *pResult = 0;
}

void CampaignDialog::OnOtherPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (!_isShowing && SearchList::isPickChanged(pNMHDR))
    {
        showState();
    }

    *pResult = 0;
}

void CampaignDialog::OnOtherDoubleClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    OnAdd();
}

void CampaignDialog::OnSearchChanged()
{
    const bool wasShowing = std::exchange(_isShowing, true);
    _otherList.search();
    _isShowing = wasShowing;
    showState();
}

void CampaignDialog::OnAdd()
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

void CampaignDialog::OnRemove()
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
    }
}

void CampaignDialog::move(CampaignEdit::Way way)
{
    if (_campaign.edit().canMove(way))
    {
        _campaign.edit().move(way);
        missionsChanged();
    }
}

void CampaignDialog::OnUp()
{
    move(CampaignEdit::Way::Up);
}

void CampaignDialog::OnDown()
{
    move(CampaignEdit::Way::Down);
}

void CampaignDialog::OnNewOperation()
{
    _campaign.edit().addOperation();
    missionsChanged();
    GotoDlgCtrl(GetDlgItem(IDC_CAMPAIGN_OPERATION_NAME));
}

void CampaignDialog::OnOpenMission()
{
    const std::optional<MapListing> mission = _campaign.missionToOpen();

    if (!mission.has_value() || !_campaign.mayGo())
    {
        return;
    }

    // The one that's open stays as it is, with its changes.
    const bool isOpen = _campaign.isPickedOpen();

    if (!isOpen && !_document.SaveModified())
    {
        // The campaign may be saved by now.
        showState();
        return;
    }

    _toOpen = isOpen ? std::nullopt : mission;
    EndDialog(IDOK);
}

void CampaignDialog::OnFindingPicked()
{
    const auto picked = static_cast<size_t>(_findings.GetCurSel());

    if (picked >= _campaign.findings().size())
    {
        return;
    }

    if (const std::optional<size_t> place = _campaign.placeOf(_campaign.findings()[picked]); place.has_value())
    {
        _campaign.edit().pick(*place);
        showPicked();
    }
}

void CampaignDialog::OnOK()
{
    if (_campaign.isSaveNeeded() && _campaign.save())
    {
        showState();
    }
}

void CampaignDialog::OnCancel()
{
    if (_campaign.mayGo())
    {
        CDialog::OnCancel();
    }
}

void CampaignDialog::OnWrite()
{
    const bool isPrepared = _campaign.prepareToWrite(
        [this]
        {
            if (!_document.SaveModified())
            {
                return false;
            }

            // The save's pictures may still be being drawn.
            const CWaitCursor wait;
            _document.finishHdPictures();
            _document.tellHdPictures();
            return true;
        });

    if (isPrepared)
    {
        const std::string& name = _campaign.name();
        const std::optional<CString> written = askDistributionFile(
            *this, name.c_str(), false,
            [&](const CString& path, const MapPackAsked& asked) -> std::expected<void, CString>
            {
                // Before the missions are built, which takes a while.
                if (const auto why = whyNotAsked(MCMapPackage::MCKind::Campaign, name.c_str(), asked); why.has_value())
                {
                    return std::unexpected(shownText(*why));
                }

                CampaignWriteDialog writing(name, _campaign.missionsToBuild(), asked, filePath(path), this);
                return writing.DoModal() == IDOK ? std::expected<void, CString>() : std::unexpected(writing.why());
            });

        if (written.has_value())
        {
            showMessageBox(campaignWrittenText(filePath(*written)), resourceText(IDS_MCEDITOR),
                           MB_OK | MB_ICONINFORMATION);
        }

        // Some are built now, whatever came of it.
        _campaign.readMissions();
    }

    showMissions();
}
