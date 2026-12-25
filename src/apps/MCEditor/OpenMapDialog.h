#pragma once

#include "MapDocument.h"
#include "MissionPreview.h"

#include <vector>

/// <summary>
/// File > Open: the maps there are to open, the map maker's own and the game's, with a search, the chosen one's picture
/// and whether to open its mission too. Delete removes one of the map maker's own with its mission.
/// </summary>
/// <remarks>
/// Port-only (Redux HD), in place of the original's two boxes: which to open, the map with its mission data or the map
/// only (0x00423d90), then its missions of one kind or its loose maps by name (0x00426ea0). Neither listed the game's.
/// </remarks>
class OpenMapDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_OPEN_MAP_DIALOG
    };

    /// <summary>Creates the box over the maps <paramref name="document"/> lists.</summary>
    explicit OpenMapDialog(MapDocument& document, CWnd* pParent = nullptr);

    /// <summary>The map to open, once OK closes the box.</summary>
    MapListing chosen;
    /// <summary>Whether to open its mission with it.</summary>
    bool withMission = true;

    /// <summary>The arrows move in the list while the search has the keys.</summary>
    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    void OnOK() override;

    /// <summary>Handles ON_EN_CHANGE(IDC_OPEN_SEARCH): lists the maps the text finds.</summary>
    afx_msg void OnSearchChanged();
    /// <summary>Shows the picked map's picture, and what can be done with it.</summary>
    afx_msg void OnMapPicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>Opens the map double-clicked.</summary>
    afx_msg void OnMapDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>The Delete key does what the button does.</summary>
    afx_msg void OnListKey(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>After asking, deletes the picked map and its mission.</summary>
    afx_msg void OnDelete();
    /// <summary>Handles ON_WM_SIZE(): the list's columns share its width.</summary>
    afx_msg void OnSize(UINT nType, int cx, int cy);

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>Lists the maps the search finds, all when it's empty, and picks the first it found.</summary>
    void showMaps();
    /// <summary>The picked map's place in <see cref="_maps"/>; none picked, the end.</summary>
    std::vector<MapListing>::iterator picked();
    /// <summary>Shows the picked map's picture, and enables what can be done with it.</summary>
    void showPicked();
    void sizeColumns();

    MapDocument& _document;
    std::vector<MapListing> _maps;
    CListCtrl _list;
    CImageList _icons;
    MissionPreview _preview;
};
