#include "stdafx.h"
#include "SalvageRecord.h"

SalvageRecord::SalvageRecord(DaoDatabase* pDatabase) : DaoRecordset(pDatabase)
{
    m_nFields = 4;
    m_nDefaultType = dbOpenDynaset;
}

CString SalvageRecord::GetDefaultDBName()
{
    // The editor gives every recordset its database.
    return {};
}

CString SalvageRecord::GetDefaultSQL()
{
    return _T("[StructureSalvage]");
}

void SalvageRecord::DoFieldExchange(DaoFieldExchange* pFX)
{
    pFX->SetFieldType(DaoFieldExchange::outputColumn);
    DFX_Double(pFX, _T("[StructureID]"), m_StructureID);
    DFX_Double(pFX, _T("[SalvageItem]"), m_SalvageItem);
    DFX_Double(pFX, _T("[ItemID]"), m_ItemID);
    DFX_Double(pFX, _T("[Quantity]"), m_Quantity);
}
