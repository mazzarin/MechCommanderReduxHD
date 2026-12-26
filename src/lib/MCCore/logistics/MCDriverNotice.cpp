#include "stdafx.h"
#include "logistics/MCDriverNotice.h"

#include "gui/MCGuiSystem.h"
#include "gui/MCScreenChange.h"
#include "logistics/MCReportsNotice.h"
#include "main/MCPrefs.h"
#include "platform/MCDisplay.h"
#include "ui/MCRmlDialog.h"

#include <utility>

namespace
{
    std::function<bool()> Probe;

    bool CpuDraws()
    {
        const std::shared_ptr<MCDisplay> display = HasGuiSystem() ? GuiSystem().Display() : nullptr;
        return display != nullptr && display->RendererKind() == MCRendererKind::Software;
    }
}

void MCDriverNotice::SetProbe(std::function<bool()> missing)
{
    Probe = std::move(missing);
}

void MCDriverNotice::Frame()
{
    if (Probe == nullptr || GraphicsDriverNoticeSeen || !CpuDraws() || !NoticeScreenFree() || MCScreenChange::Running())
    {
        return;
    }

    const std::function<bool()> missing = std::exchange(Probe, nullptr);

    if (!missing())
    {
        return;
    }

    SDL_Log("Graphics driver: Windows has none for the graphics card; the notice shows");
    // Seen once it's answered: one that a match's start takes away shows again on the next run. It stands through a
    // change of screens until then.
    MCRmlDialogs::Show({.Eyebrow = std::string(Eyebrow),
                        .Text = std::string(Text),
                        .OnMain =
                            []
                        {
                            GraphicsDriverNoticeSeen = true;
                            SavePrefs();
                        },
                        .UntilAnswered = true});
}
