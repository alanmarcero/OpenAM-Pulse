// Headless host verification + high-resolution PNG screenshot renderer for OpenAM-Pulse.
// Boots the real Waldorf Pulse Dual-68HC11E1 firmware, plays a resonant analog bass note
// so the mitered 7-segment LED display, Matrix LEDs, live Oscilloscope, 24 dB/oct Moog Ladder
// curve, Modulation Bars, Stereo Meters, and Keybed are all authentically illuminated by live silicon!
#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <cstdio>
#include <memory>

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::String outPath = (argc > 1) ? juce::String(argv[1]) : "docs/screenshots/preview.png";

    OpenAmPulseProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);

    juce::AudioBuffer<float> buf(2, 512);
    auto pumpBlocks = [&](int numBlocks, juce::MidiBuffer* midi = nullptr) {
        for (int b = 0; b < numBlocks; ++b) {
            buf.clear();
            juce::MidiBuffer m;
            if (b == 0 && midi != nullptr) m = *midi;
            proc.processBlock(buf, m);
        }
    };

    auto renderPng = [&](const juce::String& path) -> bool {
        float peak = buf.getMagnitude(0, 512);
        auto snap = proc.getUiSnapshot();
        std::printf("Snapshot [%s]: Disp='%s' Prog=%u Row=%u Shift=%d Cut=%.0fHz Q=%.2f Peak=%.4f\n",
                    path.toRawUTF8(), snap.hw.displayText.c_str(),
                    snap.hw.program, snap.hw.activeRow, snap.hw.shiftPage2,
                    snap.cutoffHz, snap.resonanceK, peak);

        std::unique_ptr<OpenAmPulseEditor> ed(static_cast<OpenAmPulseEditor*>(proc.createEditor()));
        ed->setSize(pulseui::PulsePanel::kLogicalW, pulseui::PulsePanel::kLogicalH);
        ed->panel().refreshSnapshot();

        juce::Image img(juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        {
            juce::Graphics g(img);
            ed->paintEntireComponent(g, false);
        }

        juce::File outFile = juce::File::getCurrentWorkingDirectory().getChildFile(path);
        outFile.getParentDirectory().createDirectory();
        juce::FileOutputStream fos(outFile);
        if (!fos.openedOk()) {
            std::printf("ERROR: failed to open %s\n", outFile.getFullPathName().toRawUTF8());
            return false;
        }
        fos.setPosition(0);
        fos.truncate();
        juce::PNGImageFormat png;
        bool ok = png.writeImageToStream(img, fos);
        std::printf("Wrote screenshot (%dx%d): %s [%s]\n",
                    img.getWidth(), img.getHeight(),
                    outFile.getFullPathName().toRawUTF8(), ok ? "OK" : "FAIL");
        return ok;
    };

    // Select Factory Patch P41 (index 40), set Filter/Amp Row 5 active, sculpt a juicy resonant analog bass,
    // and trigger A2 (MIDI 45) right into the sweet-spot sustain so the oscilloscope, ladder curve,
    // ENV1/ENV2 bars, MIDI/GATE LEDs, and stereo meters are all vividly alive!
    proc.uiSelectProgram(40);
    pumpBlocks(20);
    proc.uiSelectMatrixRow(5, false);
    pumpBlocks(45);

    juce::MidiBuffer setupCc;
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 32, 64), 0);  // OSC 1 Semi = 0
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 34, 64), 0);  // OSC 1 = Saw
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 36, 52), 0);  // OSC 2 = -12 st sub
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 38, 0),  0);  // OSC 2 = Pulse
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 45, 118),0);  // OSC 1 Level
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 46, 96), 0);  // OSC 2 Level
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 47, 82), 0);  // OSC 3 Level
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 50, 78), 0);  // Cutoff ~1.1 kHz
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 56, 108),0);  // Juicy Moog Resonance (~3.5)
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 52, 86), 0);  // Env1 -> Cutoff Amt
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 18, 0),  0);  // Env2 Attack = 0
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 20, 122),0);  // Env2 Sustain = 122
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 57, 122),0);  // Volume = 122
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 10, 52), 0);  // Slight stereo pan spread
    pumpBlocks(14, &setupCc);

    juce::MidiBuffer noteOn;
    noteOn.addEvent(juce::MidiMessage::noteOn(1, 57, uint8_t(120)), 0); // A3 (220 Hz -> 2.4 crisp cycles in scope!)
    pumpBlocks(12, &noteOn);
    bool ok1 = renderPng(outPath);

    // Release A3 cleanly before switching to Pulse+ v2.01
    juce::MidiBuffer noteOff1;
    noteOff1.addEvent(juce::MidiMessage::noteOff(1, 57), 0);
    pumpBlocks(8, &noteOff1);

    // Secondary screenshot: Pulse+ v2.01 in Shift Page 2 (Oscillator PWM / Detune + Hard Sync!)
    proc.uiSwitchFirmware(true);
    pumpBlocks(16);
    proc.uiSelectProgram(43); // P44 Sync Scream
    pumpBlocks(20);
    proc.uiSelectMatrixRow(0, true); // Row 0 Oscillators, Page 2 (Shift!)
    pumpBlocks(55);
    juce::MidiBuffer setup2;
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 41, 127), 0); // Hard Sync ON!
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 34, 0),   0); // OSC1 Pulse
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 35, 92),  0); // OSC1 PW
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 45, 115), 0); // OSC1 Level
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 46, 120), 0); // OSC2 Level
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 50, 88),  0); // Open filter to show sync harmonics!
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 56, 98),  0); // Crisp resonance
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 18, 0),   0); // Fast attack
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 20, 122), 0); // Full sustain
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 57, 122), 0); // Full volume
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 10, 78),  0); // Slight right pan
    pumpBlocks(14, &setup2);
    juce::MidiBuffer noteOn2;
    noteOn2.addEvent(juce::MidiMessage::noteOn(1, 52, uint8_t(120)), 0); // E3
    pumpBlocks(12, &noteOn2);
    bool ok2 = renderPng("docs/screenshots/pulse_plus_shift.png");

    return (ok1 && ok2) ? 0 : 1;
}
