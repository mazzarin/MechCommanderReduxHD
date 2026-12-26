#include "stdafx.h"
#include "MissionPreview.h"
#include "EditorTheme.h"

#include <limits>

BEGIN_MESSAGE_MAP(MissionPreview, CStatic)
ON_WM_PAINT()
END_MESSAGE_MAP()

void MissionPreview::OnPaint()
{
    CPaintDC dc(this);
    CRect client;
    GetClientRect(&client);
    const BufferedPaint paint(dc.GetSafeHdc(), client);
    fillRect(paint.dc(), client, EditorTheme::get().colors().field);
    _picture.draw(paint.dc(), client, (std::numeric_limits<float>::max)(), true);
}
