#include "stdafx.h"
#include "logistics/MCQuestionWindow.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlLayer.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>

namespace
{
    using Rml::StringUtilities::EncodeRml;

    constexpr const char* AskDocument = "dialog_ask.rml";
    constexpr const char* HeadingId = "heading";
    constexpr const char* EyebrowId = "eyebrow";
    constexpr const char* HiddenClass = "hidden";
    constexpr const char* YesId = "yes";
    constexpr const char* NoId = "no";
}

MCQuestionWindow::MCQuestionWindow(std::string heading, std::string act, std::function<void()> yes)
    : _Heading(std::move(heading)), _Act(std::move(act)), _Yes(std::move(yes))
{
    SetDocument(AskDocument);
    Modal = true;
    Keys = {{"Enter", _Act}, {"Esc", "Cancel"}};
}

MCGuiHandle<MCQuestionWindow> MCQuestionWindow::Ask(MCRmlScreen& over, std::string heading, std::string act,
                                                    std::function<void()> yes, std::function<void()> closed,
                                                    std::string eyebrow)
{
    return Opened(over, std::move(heading), std::move(act), std::move(yes),
                  [&closed, &eyebrow](MCQuestionWindow& made)
                  {
                      made._Closed = std::move(closed);
                      made._Eyebrow = std::move(eyebrow);
                  });
}

MCGuiHandle<MCQuestionWindow> MCQuestionWindow::AskEither(MCRmlScreen& over, std::string heading, std::string act,
                                                          std::function<void()> yes, std::string refuse,
                                                          std::function<void()> no)
{
    return Opened(over, std::move(heading), std::move(act), std::move(yes),
                  [&refuse, &no](MCQuestionWindow& made)
                  {
                      made.Keys = {{"Enter", made._Act}, {"Esc", refuse}};
                      made._Refuse = std::move(refuse);
                      made._No = std::move(no);
                  });
}

MCGuiHandle<MCQuestionWindow> MCQuestionWindow::Opened(MCRmlScreen& over, std::string heading, std::string act,
                                                       std::function<void()> yes,
                                                       const std::function<void(MCQuestionWindow&)>& setUp)
{
    const MCGuiHandle<MCQuestionWindow> window = over.Layer().CreateChild<MCQuestionWindow>(
        [&setUp](MCQuestionWindow& made)
        {
            setUp(made);
            made.Back = [&made] { made.Answer(made._No); };
        },
        std::move(heading), std::move(act), std::move(yes));

    // Port-only (stage 9): no 1998 box asks it in its place.
    if (const std::expected<void, std::string> opened = window->Open(); !opened)
    {
        MCRmlFlow::Broken(std::format("the question {} can't open: {}", AskDocument, opened.error()));
    }

    return window;
}

void MCQuestionWindow::OnLoaded(Rml::ElementDocument& document)
{
    if (Rml::Element* heading = document.GetElementById(HeadingId); heading != nullptr)
    {
        heading->SetInnerRML(EncodeRml(_Heading));
    }

    if (Rml::Element* eyebrow = document.GetElementById(EyebrowId); eyebrow != nullptr)
    {
        eyebrow->SetInnerRML(EncodeRml(_Eyebrow));
        eyebrow->SetClass(HiddenClass, _Eyebrow.empty());
    }

    if (Rml::Element* yes = document.GetElementById(YesId); yes != nullptr)
    {
        yes->SetInnerRML(EncodeRml(_Act));
    }

    if (Rml::Element* no = document.GetElementById(NoId); no != nullptr && !_Refuse.empty())
    {
        no->SetInnerRML(EncodeRml(_Refuse));
    }

    OnClick(YesId, [this] { Answer(_Yes); });
    OnClick(NoId, [this] { Answer(_No); });
}

void MCQuestionWindow::OnFrame()
{
    if (Stands && !Stands())
    {
        Close();
    }
}

void MCQuestionWindow::Answer(const std::function<void()>& then)
{
    // The work outlives the window, which closes first (its screen under it shows the answer's result).
    const std::function<void()> work = then;
    const std::function<void()> closed = _Closed;
    Close();

    if (work)
    {
        work();
    }

    if (closed)
    {
        closed();
    }
}
