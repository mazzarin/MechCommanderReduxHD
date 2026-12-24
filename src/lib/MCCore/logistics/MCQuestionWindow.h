#pragma once

#include "ui/MCRmlScreen.h"

/// <summary>
/// Port-only (SPEC-menus.md, "Dialogs"; stage 6): a question over a remade screen (<c>ui/dialog_ask.rml</c>), modal:
/// its heading the question ("Remove the HD pack?", "Exit multiplayer?"), CANCEL and its act ("Remove"), the act
/// the focus's, so that Enter answers as in every other dialog (the user's, 12 Dec: "you cant press enter to confirm").
/// CANCEL, Escape and the act each close it; the act's work runs as it closes.
/// </summary>
class MCQuestionWindow final : public MCRmlScreen
{
public:
    MCQuestionWindow(std::string heading, std::string act, std::function<void()> yes);

    /// <summary>
    /// Opens the question over the top of <paramref name="over"/>'s layer, <paramref name="eyebrow"/> over it (the
    /// game's name, or none); <paramref name="closed"/> runs after either answer (the screen under it shows the setting
    /// as it is then). The window, for the screen that asked to close it when it goes first (it lives on the layer).
    /// Port-only (stage 9): where its document can't be read, the game stops (MCRmlFlow::Broken).
    /// </summary>
    static MCGuiHandle<MCQuestionWindow> Ask(MCRmlScreen& over, std::string heading, std::string act,
                                             std::function<void()> yes, std::function<void()> closed,
                                             std::string eyebrow = {});
    /// <summary>
    /// Port-only (Redux HD; SPEC-mco-hosting.md's "When an MCO player asks to host"): a question with two answers, its
    /// CANCEL named <paramref name="refuse"/> ("Decline"), which, like Escape, runs <paramref name="no"/>. Closed by its
    /// screen (MCRmlScreen::Close), it runs neither.
    /// </summary>
    static MCGuiHandle<MCQuestionWindow> AskEither(MCRmlScreen& over, std::string heading, std::string act,
                                                   std::function<void()> yes, std::string refuse,
                                                   std::function<void()> no);

    /// <summary>
    /// Port-only (Redux HD): whether there's still something to ask, looked at each frame: once it isn't, the window goes,
    /// unanswered (REMOVE's player gone, or the load begun). None: it stays until it's answered.
    /// </summary>
    std::function<bool()> Stands;

    void OnFrame() override;

protected:
    void OnLoaded(Rml::ElementDocument& document) override;

private:
    /// <summary>
    /// The question opened over <paramref name="over"/>, <paramref name="setUp"/> giving it its other parts first; Back
    /// runs its refusal.
    /// </summary>
    static MCGuiHandle<MCQuestionWindow> Opened(MCRmlScreen& over, std::string heading, std::string act,
                                                std::function<void()> yes,
                                                const std::function<void(MCQuestionWindow&)>& setUp);
    /// <summary>Closes the window, then runs <paramref name="then"/> and the closed's.</summary>
    void Answer(const std::function<void()>& then);

    std::string _Heading;
    std::string _Eyebrow;
    std::string _Act;
    std::function<void()> _Yes;
    std::function<void()> _Closed;
    /// <summary>Port-only (Redux HD): CANCEL's own name and work (<see cref="AskEither"/>); none: "Cancel", nothing.</summary>
    std::string _Refuse;
    std::function<void()> _No;
};
