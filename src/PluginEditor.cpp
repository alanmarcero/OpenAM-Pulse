#include "PluginEditor.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace {

int mapQwertyToMidiNote(int keyCode) {
    // Classic 2-row synth QWERTY keyboard (C3 = 48 .. C5 = 72)
    switch (keyCode) {
        case 'Z': return 48; // C3
        case 'S': return 49; // C#3
        case 'X': return 50; // D3
        case 'D': return 51; // D#3
        case 'C': return 52; // E3
        case 'V': return 53; // F3
        case 'G': return 54; // F#3
        case 'B': return 55; // G3
        case 'H': return 56; // G#3
        case 'N': return 57; // A3
        case 'J': return 58; // A#3
        case 'M': return 59; // B3
        case ',': return 60; // C4
        case 'Q': return 60; // C4
        case '2': return 61; // C#4
        case 'W': return 62; // D4
        case '3': return 63; // D#4
        case 'E': return 64; // E4
        case 'R': return 65; // F4
        case '5': return 66; // F#4
        case 'T': return 67; // G4
        case '6': return 68; // G#4
        case 'Y': return 69; // A4
        case '7': return 70; // A#4
        case 'U': return 71; // B4
        case 'I': return 72; // C5
        default:  return -1;
    }
}

int computeFittedWidth(const juce::Component* comp, int logicalW, int logicalH, int preferredWidth) {
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* disp = (comp != nullptr && comp->isShowing())
        ? displays.getDisplayForRect(comp->getScreenBounds())
        : displays.getPrimaryDisplay();
    if (disp == nullptr) {
        disp = displays.getPrimaryDisplay();
    }
    if (disp != nullptr) {
        const auto area = disp->userArea;
        if (area.getWidth() > 0 && area.getHeight() > 0) {
            const double maxW = std::max(800.0, double(area.getWidth()) - 64.0);
            const double maxH = std::max(540.0, double(area.getHeight()) - 72.0);
            const double fitScale = std::min({ 1.0, maxW / double(logicalW), maxH / double(logicalH) });
            const int maxFittedW = std::clamp(int(std::lround(double(logicalW) * fitScale)), 800, logicalW);
            return std::min(preferredWidth, maxFittedW);
        }
    }
    return preferredWidth;
}

} // namespace

OpenAmPulseEditor::OpenAmPulseEditor(OpenAmPulseProcessor& proc)
    : AudioProcessorEditor(&proc), processor_(proc), panel_(proc)
{
    addAndMakeVisible(panel_);
    panel_.onEditorExpandedChanged = [this](bool expanded) {
        setEditorExpanded(expanded);
    };

    setResizable(true, true);
    const bool expanded = panel_.isEditorExpanded();
    const int logicalH = expanded ? pulseui::PulsePanel::kExpandedH : pulseui::PulsePanel::kCompactH;
    const int initW = computeFittedWidth(this, pulseui::PulsePanel::kLogicalW, logicalH, pulseui::PulsePanel::kLogicalW);
    applyAspectAndSize(expanded, initW);
    setWantsKeyboardFocus(true);
}

OpenAmPulseEditor::~OpenAmPulseEditor() {
    releaseAllQwertyNotes();
}

void OpenAmPulseEditor::applyAspectAndSize(bool expanded, int preferredWidth) {
    const int logicalW = pulseui::PulsePanel::kLogicalW;
    const int logicalH = expanded ? pulseui::PulsePanel::kExpandedH : pulseui::PulsePanel::kCompactH;
    const double ratio = double(logicalW) / double(logicalH);
    const int minW = 800;
    const int minH = int(std::lround(double(minW) / ratio));
    const int maxW = 2160;
    const int maxH = int(std::lround(double(maxW) / ratio));

    if (auto* constrainer = getConstrainer()) {
        constrainer->setFixedAspectRatio(ratio);
    }
    setResizeLimits(minW, minH, maxW, maxH);

    const int w = std::clamp(preferredWidth, minW, maxW);
    const int h = int(std::lround(double(w) / ratio));
    setSize(w, h);
}

void OpenAmPulseEditor::setEditorExpanded(bool expanded) {
    panel_.setEditorExpanded(expanded);
    const int curW = (getWidth() > 0) ? getWidth() : pulseui::PulsePanel::kLogicalW;
    const int logicalH = expanded ? pulseui::PulsePanel::kExpandedH : pulseui::PulsePanel::kCompactH;
    const int targetW = expanded
        ? computeFittedWidth(this, pulseui::PulsePanel::kLogicalW, logicalH, curW)
        : curW;
    applyAspectAndSize(expanded, targetW);
}

void OpenAmPulseEditor::resized() {
    panel_.setBounds(getLocalBounds());
}

void OpenAmPulseEditor::releaseAllQwertyNotes() {
    for (size_t note = 0; note < qwertyDown_.size(); ++note) {
        if (qwertyDown_[note]) {
            qwertyDown_[note] = false;
            processor_.uiNoteOff(int(note));
        }
    }
}

void OpenAmPulseEditor::focusLost(FocusChangeType /*cause*/) {
    releaseAllQwertyNotes();
}

bool OpenAmPulseEditor::keyPressed(const juce::KeyPress& key) {
    const int code = std::toupper(key.getKeyCode());
    const int note = mapQwertyToMidiNote(code);
    if (note >= 0 && !qwertyDown_[size_t(note)]) {
        qwertyDown_[size_t(note)] = true;
        processor_.uiNoteOn(note, 108);
        return true;
    }
    return false;
}

bool OpenAmPulseEditor::keyStateChanged(bool /*isKeyDown*/) {
    static constexpr int kKeys[] = {
        'Z','S','X','D','C','V','G','B','H','N','J','M',',',
        'Q','2','W','3','E','R','5','T','6','Y','7','U','I'
    };
    bool handled = false;
    for (int k : kKeys) {
        const int note = mapQwertyToMidiNote(k);
        if (note < 0) continue;
        const bool down = juce::KeyPress::isKeyCurrentlyDown(k);
        if (qwertyDown_[size_t(note)] && !down) {
            qwertyDown_[size_t(note)] = false;
            processor_.uiNoteOff(note);
            handled = true;
        }
    }
    return handled;
}
