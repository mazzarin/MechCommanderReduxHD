#pragma once

#include <string>
#include <vector>

#include "ThingsDialog.h"
#include "resource.h"

/// <summary>
/// Port-only (Redux HD): a building's salvage: the parts that a solo mission's player gets for capturing it, and how many
/// of each.
/// </summary>
class SalvageDialog : public ThingsDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_SALVAGE_DIALOG
    };

    /// <summary>The salvage <paramref name="salvage"/> of a building of <paramref name="type"/>.</summary>
    SalvageDialog(std::string type, const std::vector<MCNamedCount>& salvage, CWnd* pParent);

    /// <summary>The salvage, once OK closes the box.</summary>
    const std::vector<MCNamedCount>& salvage() const { return _edit.force().Parts; }

protected:
    BOOL OnInitDialog() override;

private:
    std::string _type;
};
