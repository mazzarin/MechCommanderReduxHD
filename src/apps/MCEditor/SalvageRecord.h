#pragma once

#include "DaoRecordset.h"

/// <summary>
/// Port-only (Redux HD): the rows of what a building's capture gives (StructureSalvage). 1998's editor had none for them:
/// its writer alone read them.
/// </summary>
class SalvageRecord : public DaoRecordset
{
public:
    /// <summary>A closed recordset on <paramref name="pDatabase"/>, its fields zero.</summary>
    explicit SalvageRecord(DaoDatabase* pDatabase = nullptr);

    /// <summary>The StructureID column: the building's MissionStructures row.</summary>
    double m_StructureID = 0.0;
    /// <summary>The SalvageItem column: which of the building's rows it is, from 1.</summary>
    double m_SalvageItem = 0.0;
    /// <summary>The ItemID column: the part, as the game numbers them.</summary>
    double m_ItemID = 0.0;
    /// <summary>The Quantity column.</summary>
    double m_Quantity = 0.0;

    CString GetDefaultDBName() override;
    /// <summary>The table, [StructureSalvage].</summary>
    CString GetDefaultSQL() override;
    /// <summary>Binds every field to its column.</summary>
    void DoFieldExchange(DaoFieldExchange* pFX) override;
};
