#include "stdafx.h"
#include "QuietSave.h"
#include "DialogTheme.h"
#include "resource.h"

namespace
{
    /// <summary>The saves that say nothing alive.</summary>
    int32_t quietSaves = 0;
}

void SayOfSave(const CString& text)
{
    if (quietSaves > 0)
    {
        return;
    }

    CString caption;
    caption.LoadString(IDS_MCEDITOR);
    showMessageBox(text, caption, MB_OK);
}

QuietSave::QuietSave()
{
    quietSaves++;
}

QuietSave::~QuietSave()
{
    quietSaves--;
}
