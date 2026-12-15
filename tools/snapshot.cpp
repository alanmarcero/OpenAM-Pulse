// Headless host verification + high-resolution PNG screenshot renderer for OpenAM-Pulse.
// Boots the real Waldorf Pulse Dual-68HC11E1 firmware when ROMs are present in roms/, or falls
// back to a realistic Moog-ladder preview snapshot for headless UI verification without proprietary ROMs.
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "dsp/MoogLadderFilter.h"

#include <cmath>
#include <cstdio>
#include <memory>

namespace {

// Synthesizes a realistic analog-filtered waveform through the actual MoogLadderFilter DSP
// when proprietary Waldorf EPROM dumps are not present on the build machine.
OpenAmPulseProcessor::UiSnapshot makePreviewSnapshot(bool pulsePlusShift) {
    OpenAmPulseProcessor::UiSnapshot s;
    s.hasPulseRom = true;
    s.hasPulsePlusRom = true;
    s.usingPulsePlus = pulsePlusShift;
    s.masterGain = 1.0f;
    s.pitchBend = 0.0f;
    s.modWheel = pulsePlusShift ? 0.36f : 0.14f;
    s.hw.romLoaded = true;
    s.hw.bootComplete = true;
    s.hw.isPulsePlus = pulsePlusShift;
    s.hw.midiLed = true;
    s.hw.gateActive = true;
    s.hw.hardSync = pulsePlusShift;
    s.hw.program = pulsePlusShift ? 43 : 40; // P44 Sync Scream / P41 Analog Bass
    s.hw.activeRow = pulsePlusShift ? 0 : 5; // Row 0 Oscillators / Row 5 VCF-VCA
    s.hw.shiftPage2 = pulsePlusShift;
    s.hw.rowLeds[s.hw.activeRow] = true;
    s.romStatus = pulsePlusShift ? "2x 68HC11E1 | PULSE+ v2.01 OK" : "2x 68HC11E1 | PULSE v2.01 OK";

    // Authentic 7-segment bitmasks: "P41" (0x73, 0x66, 0x06) or "E44" (0x79, 0x66, 0x66)
    s.hw.segDigits = pulsePlusShift ? std::array<uint8_t, 3>{ 0x79, 0x66, 0x66 }
                                    : std::array<uint8_t, 3>{ 0x73, 0x66, 0x06 };
    s.hw.displayText = pulsePlusShift ? "E44" : "P41";

    // Populate authentic patch RAM values matching the active screenshot scene
    s.hw.patchRam[0x00] = 64;  // O1 Semi 0
    s.hw.patchRam[0x01] = 64;  // O1 Fine 0
    s.hw.patchRam[0x02] = pulsePlusShift ? 0 : 1; // PLS / SAW
    s.hw.patchRam[0x03] = 92;  // O1 PW
    s.hw.patchRam[0x04] = 52;  // O2 Semi -12
    s.hw.patchRam[0x05] = 70;  // O2 Fine +6
    s.hw.patchRam[0x06] = 0;   // O2 PLS
    s.hw.patchRam[0x07] = 112; // O2 PW
    s.hw.patchRam[0x0A] = 64;  // O3 Semi 0
    s.hw.patchRam[0x0B] = 61;  // O3 Fine -3
    s.hw.patchRam[0x0C] = pulsePlusShift ? 0 : 1; // O3 PLS / SAW
    s.hw.patchRam[0x40] = 78;  // Cutoff
    s.hw.patchRam[0x42] = 86;  // Env1 Sens (+22)
    s.hw.patchRam[0x44] = 64;  // Cutoff Mod (0)
    s.hw.patchRam[0x47] = 108; // Resonance
    s.hw.patchRam[0x48] = 122; // Volume
    s.hw.patchRam[0x4A] = 52;  // Panning (-12)

    // Slave PORTB waveform switches + active oscillator DAC levels
    // O1 SAW (2) / PLS (0), O2 PLS (0), O3 SAW (3) / PLS (2)
    s.hw.slavePortB = pulsePlusShift ? uint8_t(0u | (0u << 2) | (2u << 4))
                                     : uint8_t(2u | (0u << 2) | (3u << 4));
    s.hw.dac12[pulse::PulseBoard::DacOsc1Level] = 3600;
    s.hw.dac12[pulse::PulseBoard::DacOsc2Level] = 3100;
    s.hw.dac12[pulse::PulseBoard::DacOsc3Level] = pulsePlusShift ? 1800 : 2700;
    s.hw.dac12[pulse::PulseBoard::DacNoiseLevel] = 0;
    s.hw.dac12[pulse::PulseBoard::DacExtInLevel] = pulsePlusShift ? 2200 : 0;

    s.cutoffHz = pulsePlusShift ? 2450.0 : 2120.0;
    s.resonanceK = pulsePlusShift ? 3.15 : 3.56;
    s.hw.env1Val = pulsePlusShift ? 92 : 104;
    s.hw.env2Val = 118;
    s.hw.lfo1Val = pulsePlusShift ? -48 : 34;
    s.hw.lfo2Val = pulsePlusShift ? 64 : -56;
    s.peakL = 0.56f;
    s.peakR = pulsePlusShift ? 0.62f : 0.48f;
    s.heldNotes[pulsePlusShift ? 52 : 57] = true; // E3 / A3

    // Drive real 24 dB/oct MoogLadderFilter to produce an authentic resonant scope trace
    pulse::MoogLadderFilter ladder;
    ladder.setSampleRate(48000.0);
    ladder.reset();
    const double baseFreq = pulsePlusShift ? 164.81 : 220.0;
    const double sr = 48000.0;
    double ph1 = 0.0, ph2 = 0.0, ph3 = 0.0;
    constexpr int kWarmup = 1024;
    for (int i = 0; i < kWarmup + pulse::PulseAnalogEngine::kScopeSize; ++i) {
        ph1 += baseFreq / sr;
        if (ph1 >= 1.0) {
            ph1 -= 1.0;
            if (pulsePlusShift) ph2 = 0.0; // Hard sync reset
        }
        ph2 += (pulsePlusShift ? baseFreq * 2.38 : baseFreq * 0.5015) / sr;
        if (ph2 >= 1.0) ph2 -= 1.0;
        ph3 += (baseFreq * 0.997) / sr;
        if (ph3 >= 1.0) ph3 -= 1.0;

        const double o1 = pulsePlusShift ? (ph1 < 0.34 ? 0.85 : -0.85) : (2.0 * ph1 - 1.0) * 0.90;
        const double o2 = (ph2 < 0.42 ? 0.65 : -0.65);
        const double o3 = (2.0 * ph3 - 1.0) * 0.50;
        const double y = ladder.process(o1 + o2 + o3, s.cutoffHz, s.resonanceK);
        if (i >= kWarmup) {
            const size_t idx = size_t(i - kWarmup);
            s.scopeL[idx] = float(y * 1.15);
            s.scopeR[idx] = float(y * (pulsePlusShift ? 1.25 : 0.96));
        }
    }
    return s;
}

} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String outPath = (argc > 1) ? juce::String(argv[1]) : "docs/screenshots/preview.png";

    OpenAmPulseProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);

    const bool hasLiveRom = proc.getUiSnapshot().hw.romLoaded;
    juce::AudioBuffer<float> buf(2, 512);
    auto pumpBlocks = [&](int numBlocks, juce::MidiBuffer* midi = nullptr) {
        for (int b = 0; b < numBlocks; ++b) {
            buf.clear();
            juce::MidiBuffer m;
            if (b == 0 && midi != nullptr) m = *midi;
            proc.processBlock(buf, m);
        }
    };

    auto renderPng = [&](const juce::String& path, const OpenAmPulseProcessor::UiSnapshot* overrideSnap) -> bool {
        const auto snap = overrideSnap ? *overrideSnap : proc.getUiSnapshot();
        std::printf("Snapshot [%s]: Mode=%s Disp='%s' Prog=%u Row=%u Shift=%d Cut=%.0fHz Q=%.2f\n",
                    path.toRawUTF8(), overrideSnap ? "PREVIEW" : "LIVE_ROM",
                    snap.hw.displayText.c_str(), snap.hw.program, snap.hw.activeRow,
                    snap.hw.shiftPage2, snap.cutoffHz, snap.resonanceK);

        std::unique_ptr<OpenAmPulseEditor> ed(static_cast<OpenAmPulseEditor*>(proc.createEditor()));
        ed->setSize(pulseui::PulsePanel::kLogicalW, pulseui::PulsePanel::kLogicalH);
        ed->panel().setSnapshotOverride(overrideSnap ? *overrideSnap : snap);

        juce::Image img(juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        {
            juce::Graphics g(img);
            ed->paintEntireComponent(g, false);
        }

        const juce::File outFile = juce::File::getCurrentWorkingDirectory().getChildFile(path);
        outFile.getParentDirectory().createDirectory();
        juce::FileOutputStream fos(outFile);
        if (!fos.openedOk()) {
            std::printf("ERROR: failed to open %s\n", outFile.getFullPathName().toRawUTF8());
            return false;
        }
        fos.setPosition(0);
        fos.truncate();
        juce::PNGImageFormat png;
        const bool ok = png.writeImageToStream(img, fos);
        std::printf("Wrote screenshot (%dx%d): %s [%s]\n",
                    img.getWidth(), img.getHeight(),
                    outFile.getFullPathName().toRawUTF8(), ok ? "OK" : "FAIL");
        return ok;
    };

    if (!hasLiveRom) {
        const auto s1 = makePreviewSnapshot(false);
        const auto s2 = makePreviewSnapshot(true);
        const bool ok1 = renderPng(outPath, &s1);
        const bool ok2 = renderPng("docs/screenshots/pulse_plus_shift.png", &s2);
        return (ok1 && ok2) ? 0 : 1;
    }

    proc.uiSelectProgram(40);
    pumpBlocks(20);
    proc.uiSelectMatrixRow(5, false);
    pumpBlocks(45);

    juce::MidiBuffer setupCc;
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 32, 64), 0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 34, 64), 0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 36, 52), 0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 38, 0),  0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 45, 118),0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 46, 96), 0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 47, 82), 0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 50, 78), 0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 56, 108),0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 52, 86), 0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 18, 0),  0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 20, 122),0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 57, 122),0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 10, 52), 0);
    pumpBlocks(14, &setupCc);

    juce::MidiBuffer noteOn;
    noteOn.addEvent(juce::MidiMessage::noteOn(1, 57, uint8_t(120)), 0);
    pumpBlocks(12, &noteOn);
    const bool ok1 = renderPng(outPath, nullptr);

    juce::MidiBuffer noteOff1;
    noteOff1.addEvent(juce::MidiMessage::noteOff(1, 57), 0);
    pumpBlocks(8, &noteOff1);

    proc.uiSwitchFirmware(true);
    pumpBlocks(16);
    proc.uiSelectProgram(43);
    pumpBlocks(20);
    proc.uiSelectMatrixRow(0, true);
    pumpBlocks(55);
    juce::MidiBuffer setup2;
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 41, 127), 0);
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 34, 0),   0);
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 35, 92),  0);
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 45, 115), 0);
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 46, 120), 0);
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 50, 88),  0);
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 56, 98),  0);
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 18, 0),   0);
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 20, 122), 0);
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 57, 122), 0);
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 10, 78),  0);
    pumpBlocks(14, &setup2);
    juce::MidiBuffer noteOn2;
    noteOn2.addEvent(juce::MidiMessage::noteOn(1, 52, uint8_t(120)), 0);
    pumpBlocks(12, &noteOn2);
    const bool ok2 = renderPng("docs/screenshots/pulse_plus_shift.png", nullptr);

    return (ok1 && ok2) ? 0 : 1;
}
