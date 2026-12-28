#pragma once

#include "NewMapModel.h"
#include "window/WindowBox.h"

// Port-only (Redux HD): the boxes of the editor's start and of File > New on the systems without MFC, as
// ChooseEditorDialog, MissionEditorDialog and NewMapDialog are Windows'; and About.

/// <summary>A box of buttons, one of which ends it.</summary>
class ButtonsBox : public WindowBox
{
public:
    void opened(Rml::ElementDocument& document) override;
    void act(const UiAct& act) override;

protected:
    /// <summary>What the button pressed stands for, in the document's words; empty before one is.</summary>
    const std::string& pressed() const { return _pressed; }

private:
    std::string _pressed;
};

/// <summary>Which editor to start: the match maps', the solo missions' or the campaigns'.</summary>
class ChooseEditorBox final : public ButtonsBox
{
public:
    const char* file() const override { return "choose.rml"; }
    void opened(Rml::ElementDocument& document) override;
    std::optional<WindowUi::Picture> picture(std::string_view name) const override;
    /// <summary>Whether it's the match maps', once accepted.</summary>
    bool isMatch() const;
    /// <summary>Whether it's the campaigns', once accepted.</summary>
    bool isCampaign() const;
};

/// <summary>A new mission or one there is, at the start.</summary>
class ChooseMissionBox final : public ButtonsBox
{
public:
    explicit ChooseMissionBox(bool isMatch) : _isMatch(isMatch) {}

    const char* file() const override { return "mission.rml"; }
    void opened(Rml::ElementDocument& document) override;
    /// <summary>Whether it's a new one, once accepted.</summary>
    bool isNew() const;

private:
    bool _isMatch;
};

/// <summary>A new map's settings.</summary>
class NewMapBox final : public WindowBox
{
public:
    const char* file() const override { return "new.rml"; }
    void opened(Rml::ElementDocument& document) override;
    void act(const UiAct& act) override;
    /// <summary>What was asked for, once accepted.</summary>
    const NewMapModel& model() const { return _model; }

private:
    void show();
    /// <summary>Marks choice <paramref name="chosen"/> of the group <paramref name="group"/>.</summary>
    void showChoice(const char* group, int32_t count, int32_t chosen);
    Rml::Element& find(const std::string& id) const { return *_shown->GetElementById(id); }

    NewMapModel _model;
    Rml::ElementDocument* _shown = nullptr;
};

/// <summary>Help > About.</summary>
class AboutBox final : public WindowBox
{
public:
    const char* file() const override { return "about.rml"; }
    void opened(Rml::ElementDocument& document) override;
    void act([[maybe_unused]] const UiAct& act) override {}
};
