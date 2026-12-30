#pragma once

#include "PluginProcessor.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/PatchBrowserComponent.h"
#include "suite/SuiteToolbar.h"
#include "ui/PulsePanel.h"
#include <memory>

class OpenAmPulseEditor : public juce::AudioProcessorEditor,
                          public juce::FileDragAndDropTarget,
                          private juce::Timer {
public:
    static constexpr int kToolbarH = 28;
    static constexpr int kHoverH   = 20;

    explicit OpenAmPulseEditor(OpenAmPulseProcessor& proc);
    ~OpenAmPulseEditor() override;

    void setEditorExpanded(bool expanded);

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void focusLost(FocusChangeType cause) override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { dragHover_ = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dragHover_ = false; repaint(); }
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    pulseui::PulsePanel& panel() { return panel_; }
    void setBrowserOverlayVisible(bool show);
    void setSettingsOverlayVisible(bool show);

private:
    void timerCallback() override;
    void applyAspectAndSize(bool expanded, int preferredWidth);
    void releaseAllQwertyNotes();
    void applyUiPreferences(const suite::ExtendedSettings& s);
    void togglePatchBrowserOverlay();
    void toggleExtendedSettingsOverlay();

    OpenAmPulseProcessor& processor_;
    pulseui::PulsePanel panel_;
    std::unique_ptr<suite::SuiteToolbar> suiteToolbar_;
    suite::HoverInfoBar hoverBar_;
    std::unique_ptr<suite::PatchBrowserComponent> patchBrowser_;
    std::unique_ptr<suite::ExtendedSettingsDialog> settingsDialog_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    juce::TooltipWindow tooltipWindow_{ this, 550 };
    suite::UiTheme uiTheme_ = suite::UiTheme::Original;
    bool qwertyEnabled_ = false;
    bool showHoverBar_ = true;
    bool wasLearning_ = false;
    bool dragHover_ = false;
    std::array<bool, 128> qwertyDown_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAmPulseEditor)
};
