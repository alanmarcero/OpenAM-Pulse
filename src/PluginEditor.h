#pragma once

#include "PluginProcessor.h"
#include "ui/PulsePanel.h"

class OpenAmPulseEditor : public juce::AudioProcessorEditor {
public:
    explicit OpenAmPulseEditor(OpenAmPulseProcessor& proc);
    ~OpenAmPulseEditor() override;

    void setEditorExpanded(bool expanded);

    void resized() override;
    void focusLost(FocusChangeType cause) override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

    pulseui::PulsePanel& panel() { return panel_; }

private:
    void applyAspectAndSize(bool expanded, int preferredWidth);
    void releaseAllQwertyNotes();

    OpenAmPulseProcessor& processor_;
    pulseui::PulsePanel panel_;
    std::array<bool, 128> qwertyDown_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAmPulseEditor)
};
