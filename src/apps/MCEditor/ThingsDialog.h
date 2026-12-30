#pragma once

#include <span>
#include <vector>

#include "CountField.h"
#include "MissionForceEdit.h"
#include "MissionStock.h"
#include "SearchList.h"

/// <summary>
/// Port-only (Redux HD): a box of things to give a solo mission's player: those given and how many of each, and all there
/// are to add, with a search. Its template has the lists IDC_FORCE_LIST and IDC_THING_LIST, the fields IDC_THING_SEARCH and
/// IDC_THING_NUMBER, and the buttons IDC_THING_ADD and IDC_FORCE_REMOVE.
/// </summary>
class ThingsDialog : public CDialog
{
public:
    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    /// <summary>What there is to add, of what the game has.</summary>
    using ThingsOf = std::vector<ForceThing> (*)(MissionStock& stock);

    /// <summary>
    /// The things of <paramref name="edit"/> in the template <paramref name="dialogId"/>. The columns are the first of name,
    /// number and equipment, of <paramref name="given"/>, and of name and kind, of <paramref name="offered"/>.
    /// </summary>
    ThingsDialog(UINT dialogId, ForceEdit edit, ThingsOf thingsOf, std::span<const SearchList::Column> given,
                 std::span<const SearchList::Column> offered, CWnd* pParent);

    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    /// <summary>Closes the box; with the number field left without one, shows the number it has instead.</summary>
    void OnOK() override;

    afx_msg void OnSearchChanged();
    afx_msg void OnThingPicked(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnThingDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnLinePicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>The Delete key removes the line.</summary>
    afx_msg void OnLineKey(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnAdd();
    afx_msg void OnRemove();
    afx_msg void OnNumberChanged();
    /// <summary>The number field without a number shows the line's again as the keys leave it.</summary>
    afx_msg void OnNumberLeft();

    DECLARE_MESSAGE_MAP()

    /// <summary>Lists what is given.</summary>
    void showGiven();
    /// <summary>Another number or line is given: says what it comes to.</summary>
    virtual void showCount() {}
    /// <summary>Shows the picked line's number, and enables what can be done with it.</summary>
    virtual void showLine();

    MissionStock _stock;
    ForceEdit _edit;
    SearchList _lines;

private:
    std::vector<ForceThing> _things;
    std::span<const SearchList::Column> _givenColumns;
    std::span<const SearchList::Column> _offeredColumns;
    SearchList _thingList;
    CountField _number;
};
