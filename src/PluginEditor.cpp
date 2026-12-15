#include "PluginEditor.h"

namespace {

int mapQwertyToMidiNote(int keyCode) {
    // Classic 2-row synth QWERTY keyboard (C3 = 48 .. F4 = 65)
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

} // namespace

OpenAmPulseEditor::OpenAmPulseEditor(OpenAmPulseProcessor& proc)
    : AudioProcessorEditor(&proc), processor_(proc), panel_(proc)
{
    addAndMakeVisible(panel_);
    setResizable(true, true);
    setResizeLimits(960, 540, 2160, 1260);
    getConstrainer()->setFixedAspectRatio(double(pulseui::PulsePanel::kLogicalW) /
                                          double(pulseui::PulsePanel::kLogicalH));
    setSize(pulseui::PulsePanel::kLogicalW, pulseui::PulsePanel::kLogicalH);
    setWantsKeyboardFocus(true);
}

void OpenAmPulseEditor::resized() {
    panel_.setBounds(getLocalBounds());
}

bool OpenAmPulseEditor::keyPressed(const juce::KeyPress& key) {
    int code = std::toupper(key.getKeyCode());
    int note = mapQwertyToMidiNote(code);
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
        int note = mapQwertyToMidiNote(k);
        if (note < 0) continue;
        bool down = juce::KeyPress::isKeyCurrentlyDown(k);
        if (qwertyDown_[size_t(note)] && !down) {
            qwertyDown_[size_t(note)] = false;
            processor_.uiNoteOff(note);
            handled = true;
        }
    }
    return handled;
}
