#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "MissionForceEdit.h"
#include "MissionStock.h"
#include "NumberField.h"
#include "SearchList.h"

/// <summary>
/// Port-only (Redux HD): Mission > Shop of a solo mission: which shop its player's starts with, and how many of each unit,
/// pilot and part it has for sale, with a search. A line changed says what it was.
/// </summary>
class ShopDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_SHOP_DIALOG
    };

    /// <summary>The shop <paramref name="shop"/> of a mission whose technology base's is <paramref name="base"/>.</summary>
    ShopDialog(const MCMissionShop& shop, MCShopStart base, CWnd* pParent);

    /// <summary>The shop, once OK closes the box.</summary>
    const MCMissionShop& shop() const { return _edit.shop(); }

    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    /// <summary>Closes the box; with the number field left without one, shows the number it has instead.</summary>
    void OnOK() override;

    afx_msg void OnStartChanged();
    afx_msg void OnSearchChanged();
    /// <summary>"Only changed" was ticked or not: lists the things again.</summary>
    afx_msg void OnOnlyChanged();
    afx_msg void OnThingPicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>Handles ON_COMMAND_RANGE(IDC_FOR_SALE_NONE, IDC_FOR_SALE_NUMBER).</summary>
    afx_msg void OnForSaleRange(UINT nID);
    afx_msg void OnNumberChanged();
    /// <summary>The number field without a number shows the line's again as the keys leave it.</summary>
    afx_msg void OnNumberLeft();

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>A line's columns: its name, kind, how many are for sale, and what the shop starts with when that's another.</summary>
    std::vector<CString> textsOf(size_t line) const;
    void showThings();
    /// <summary>Shows how many of the lines picked are for sale; no choice when they differ.</summary>
    void showPicked();
    /// <summary>Sells <paramref name="count"/> of each line picked.</summary>
    void sellPicked(int32_t count);
    /// <summary>What the lines picked have for sale; none when they differ, or none is picked.</summary>
    std::optional<int32_t> forSaleOfPicked() const;

    MissionStock _stock;
    ShopEdit _edit;
    SearchList _things;
    CComboBox _start;
    NumberField _number;
};
