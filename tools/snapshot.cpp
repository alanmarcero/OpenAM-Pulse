// Headless host verification + high-resolution PNG screenshot renderer for OpenAM-Pulse.
// Boots the real Waldorf Pulse Dual-68HC11E1 firmware when ROMs are present in roms/, or falls
// back to a realistic Moog-ladder preview snapshot for headless UI verification without proprietary ROMs.
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "PulseParams.h"
#include "dsp/MoogLadderFilter.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>

namespace {

// Synthesizes a realistic analog-filtered waveform through the actual MoogLadderFilter DSP
// when proprietary Waldorf EPROM dumps are not present on the build machine.
OpenAmPulseProcessor::UiSnapshot makePreviewSnapshot(bool pulsePlusShift) {
    OpenAmPulseProcessor::UiSnapshot s;
    pulseparams::initDefaultCcState(s.ccValues);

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

    auto setParam = [&](pulseparams::ParamId id, int val) {
        const auto& sp = pulseparams::spec(id);
        const int clamped = pulseparams::clampParam(sp, val);
        if (sp.cc == pulseparams::kNoCc) {
            pulseparams::writeGlobalParam(s.globals, id, clamped);
            return;
        }
        s.ccValues[sp.cc] = static_cast<uint8_t>(clamped);
        if (sp.ramOffset < s.hw.patchRam.size()) {
            s.hw.patchRam[sp.ramOffset] = static_cast<uint8_t>(clamped);
        }
    };

    using pulseparams::ParamId;
    // Oscillators & Mixer
    setParam(ParamId::Osc1Semi,     64);                         // 0
    setParam(ParamId::Osc1Tune,     64);                         // 0
    setParam(ParamId::Osc1Shape,    pulsePlusShift ? 0 : 1);     // PLS / SAW
    setParam(ParamId::Osc1Pw,       92);
    setParam(ParamId::Osc2Semi,     pulsePlusShift ? 71 : 52);   // +7 / -12
    setParam(ParamId::Osc2Tune,     76);                         // +6
    setParam(ParamId::Osc2Shape,    0);                          // PLS
    setParam(ParamId::Osc2Pw,       112);
    setParam(ParamId::Osc2Sync,     pulsePlusShift ? 1 : 0);     // ON / OFF
    setParam(ParamId::Osc2Keytrack, 1);                          // ON
    setParam(ParamId::Osc3Semi,     pulsePlusShift ? 64 : 52);   // 0 / -12
    setParam(ParamId::Osc3Tune,     58);                         // -3
    setParam(ParamId::Osc3Shape,    pulsePlusShift ? 0 : 1);     // PLS / SAW
    setParam(ParamId::Osc1Level,    118);
    setParam(ParamId::Osc2Level,    pulsePlusShift ? 120 : 96);
    setParam(ParamId::Osc3Level,    pulsePlusShift ? 68 : 84);
    setParam(ParamId::NoiseLevel,   pulsePlusShift ? 18 : 0);
    setParam(ParamId::ExtInLevel,   pulsePlusShift ? 74 : 0);

    // VCF & VCA
    setParam(ParamId::Cutoff,       pulsePlusShift ? 88 : 78);
    setParam(ParamId::Resonance,    pulsePlusShift ? 98 : 108);
    setParam(ParamId::VcfKeytrack,  pulsePlusShift ? 84 : 76);
    setParam(ParamId::VcfEnv1Sens,  86);                         // +22
    setParam(ParamId::VcfVeloSens,  pulsePlusShift ? 78 : 72);
    setParam(ParamId::VcfModAmt,    64);                         // 0
    setParam(ParamId::VcfModSrc,    12);                         // Modwheel
    setParam(ParamId::Volume,       122);
    setParam(ParamId::VcaVeloSens,  pulsePlusShift ? 74 : 68);
    setParam(ParamId::Panning,      pulsePlusShift ? 78 : 52);   // R14 / L12

    // Envelopes & LFOs
    setParam(ParamId::Env1Attack,   0);
    setParam(ParamId::Env1Decay,    pulsePlusShift ? 46 : 58);
    setParam(ParamId::Env1Sustain,  pulsePlusShift ? 34 : 24);
    setParam(ParamId::Env1Release,  44);
    setParam(ParamId::Env1Keytrack, 68);
    setParam(ParamId::Env1Trigger,  pulsePlusShift ? 2 : 0);     // RET1 / SGL1
    setParam(ParamId::Env2Attack,   0);
    setParam(ParamId::Env2Decay,    62);
    setParam(ParamId::Env2Sustain,  112);
    setParam(ParamId::Env2Release,  38);
    setParam(ParamId::Env2Keytrack, 64);
    setParam(ParamId::Env2Trigger,  0);

    setParam(ParamId::Lfo1Speed,    pulsePlusShift ? 66 : 42);
    setParam(ParamId::Lfo1Shape,    pulsePlusShift ? 2 : 0);     // SAW / SIN
    setParam(ParamId::Lfo2Speed,    54);
    setParam(ParamId::Lfo2Delay,    pulsePlusShift ? 12 : 24);

    // Pitch / Portamento / Arpeggiator
    setParam(ParamId::PitchModAmt,    pulsePlusShift ? 74 : 68);
    setParam(ParamId::PitchModSrc,    2);                        // LFO1 * Modwheel
    setParam(ParamId::GlideTime,      pulsePlusShift ? 28 : 16);
    setParam(ParamId::GlideMode,      1);                        // LEG
    setParam(ParamId::PitchbendScale, pulsePlusShift ? 12 : 2);

    setParam(ParamId::ArpActive, pulsePlusShift ? 1 : 0);        // ON / OFF
    setParam(ParamId::ArpRange,  1);                             // 2 OCT
    setParam(ParamId::ArpClock,  11);                            // 1/16
    setParam(ParamId::ArpTempo,  41);                            // 128 BPM
    setParam(ParamId::ArpMode,   pulsePlusShift ? 2 : 0);        // ALT / UP

    // Global
    setParam(ParamId::GlobalMasterTune,  64);                    // 440 Hz
    setParam(ParamId::GlobalControlX,    4);                     // CC 4
    setParam(ParamId::GlobalMidiChannel, 0);                     // OMNI
    setParam(ParamId::GlobalDeviceId,    0);

    // Mod Matrix Slots 1..4 + Pulse+ CV 2
    setParam(ParamId::Mod1Source, 1);                            // LFO1
    setParam(ParamId::Mod1Amount, 82);                           // +18
    setParam(ParamId::Mod1Dest,   4);                            // PW 1
    setParam(ParamId::Mod2Source, 6);                            // ENV1
    setParam(ParamId::Mod2Amount, pulsePlusShift ? 96 : 64);     // +32 / 0
    setParam(ParamId::Mod2Dest,   2);                            // O2 Pitch
    setParam(ParamId::Mod3Source, 12);                           // MODW
    setParam(ParamId::Mod3Amount, 88);                           // +24
    setParam(ParamId::Mod3Dest,   10);                           // Cutoff
    setParam(ParamId::Mod4Source, 8);                            // VELO
    setParam(ParamId::Mod4Amount, 76);                           // +12
    setParam(ParamId::Mod4Dest,   11);                           // Reso
    setParam(ParamId::Cv2Source,  pulsePlusShift ? 4 : 0);       // LFO2 / OFF
    setParam(ParamId::Cv2Amount,  pulsePlusShift ? 92 : 64);     // +28 / 0

    // Slave PORTB waveform switches + active oscillator DAC levels
    s.hw.slavePortB = pulsePlusShift ? uint8_t(0u | (0u << 2) | (2u << 4))
                                     : uint8_t(2u | (0u << 2) | (3u << 4));
    s.hw.dac12[pulse::PulseBoard::DacOsc1Level] = 3600;
    s.hw.dac12[pulse::PulseBoard::DacOsc2Level] = 3100;
    s.hw.dac12[pulse::PulseBoard::DacOsc3Level] = pulsePlusShift ? 1800 : 2700;
    s.hw.dac12[pulse::PulseBoard::DacNoiseLevel] = pulsePlusShift ? 620 : 0;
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

int runUiInvariants(OpenAmPulseProcessor& proc) {
    int fails = 0;
    auto check = [&](bool cond, const char* msg) {
        if (!cond) {
            std::printf("UI INVARIANT FAIL: %s\n", msg);
            ++fails;
        }
    };

    std::unique_ptr<OpenAmPulseEditor> ed(static_cast<OpenAmPulseEditor*>(proc.createEditor()));
    check(ed != nullptr, "Editor created");
    if (!ed) return 1;

    // 1. Default expanded state & logical dimensions
    check(ed->panel().isEditorExpanded(), "Full Editor Deck defaults to expanded");
    check(ed->panel().currentLogicalH() == pulseui::PulsePanel::kExpandedH, "Expanded height is 1260");

    // 2. Verify all 72 controls exist, are unique, stay strictly inside Full Editor Deck, and never overlap
    const auto& slots = ed->panel().editorDeck().controlSlots();
    const auto& cards = ed->panel().editorDeck().cardBoxes();
    check(slots.size() == pulseparams::kParamCount, "All 72 parameter controls exist in PulseEditorDeck");
    check(cards.size() == 17, "All 17 Waldorf module cards exist in PulseEditorDeck");

    std::set<int> seenIds;
    for (size_t i = 0; i < slots.size(); ++i) {
        const auto& r = slots[i].bounds;
        seenIds.insert(int(slots[i].id));
        check(!r.isEmpty() && r.getWidth() >= 40.0f && r.getHeight() >= 48.0f, "Control rect has valid size");
        check(r.getX() >= 44.0f && r.getRight() <= 1396.0f, "Control rect stays inside Nextel cheeks");
        check(r.getY() >= pulseui::PulseEditorDeck::kDeckTopY && r.getBottom() <= pulseui::PulseEditorDeck::kDeckBottomY,
              "Control rect stays strictly inside additive lower deck (y = 810..1260)");
        check(ed->panel().editorDeck().hitTestParam(r.getCentre()) == int(i),
              "hitTestParam(center) uniquely resolves control");
        for (size_t j = i + 1; j < slots.size(); ++j) {
            check(!r.intersects(slots[j].bounds), "Zero pairwise overlap among all 72 controls");
        }
    }
    check(seenIds.size() == pulseparams::kParamCount, "Every ParamId 0..71 appears exactly once");

    for (size_t i = 0; i < cards.size(); ++i) {
        for (size_t j = i + 1; j < cards.size(); ++j) {
            check(!cards[i].bounds.intersects(cards[j].bounds), "Zero pairwise overlap among all 17 module cards");
        }
    }

    // 3. Toggle collapse -> compact (1440 x 810) and back -> expanded (1440 x 1260)
    ed->setEditorExpanded(false);
    check(!ed->panel().isEditorExpanded(), "Collapse toggles editorExpanded false");
    check(ed->panel().currentLogicalH() == pulseui::PulsePanel::kCompactH, "Compact height is 810");
    check(!proc.isEditorExpanded(), "Processor remembers collapsed state");
    const double compactRatio = double(ed->getWidth()) / double(std::max(1, ed->getHeight()));
    check(std::fabs(compactRatio - (1440.0 / 810.0)) < 0.02, "Compact window aspect ratio matches 1440:810");

    ed->setEditorExpanded(true);
    check(ed->panel().isEditorExpanded(), "Re-expand toggles editorExpanded true");
    check(ed->panel().currentLogicalH() == pulseui::PulsePanel::kExpandedH, "Expanded height restored to 1260");
    const double expRatio = double(ed->getWidth()) / double(std::max(1, ed->getHeight()));
    check(std::fabs(expRatio - (1440.0 / 1260.0)) < 0.02, "Expanded window aspect ratio matches 1440:1260");

    // 4. Round-trip EVERY SINGLE ONE of the 72 parameters through uiSetParam + processBlock + snapshot + APVTS
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    for (size_t i = 0; i < pulseparams::kParamCount; ++i) {
        const auto& s = pulseparams::allParams()[i];
        const int target = (s.defaultVal < s.maxVal) ? s.maxVal : s.minVal;
        proc.uiSetParam(s.id, target + 99); // Deliberately out-of-range to test clamping too
    }
    buf.clear();
    midi.clear();
    proc.processBlock(buf, midi);
    const auto snapAfter = proc.getUiSnapshot();
    for (size_t i = 0; i < pulseparams::kParamCount; ++i) {
        const auto& s = pulseparams::allParams()[i];
        const int target = (s.defaultVal < s.maxVal) ? s.maxVal : s.minVal;
        const int expected = pulseparams::clampParam(s, target + 99);
        check(snapAfter.getParamValue(s.id) == expected, "uiSetParam + clamp round-trips into UiSnapshot");
        if (auto* raw = proc.apvts().getRawParameterValue(s.apvtsId)) {
            check(int(std::lround(raw->load())) == expected, "uiSetParam syncs APVTS value");
        }
    }

    // 5. State persistence round-trip (getStateInformation -> setStateInformation)
    proc.uiSetParam(pulseparams::ParamId::Mod3Amount, 99);
    proc.uiSetParam(pulseparams::ParamId::ExtInLevel, 87);
    proc.uiSetParam(pulseparams::ParamId::GlobalMasterTune, 68);
    proc.setEditorExpanded(false);
    buf.clear();
    midi.clear();
    proc.processBlock(buf, midi);

    juce::MemoryBlock stateBlob;
    proc.getStateInformation(stateBlob);
    check(stateBlob.getSize() > 32, "getStateInformation writes non-empty blob");

    OpenAmPulseProcessor proc2;
    proc2.prepareToPlay(48000.0, 256);
    proc2.setStateInformation(stateBlob.getData(), int(stateBlob.getSize()));
    const auto snap2 = proc2.getUiSnapshot();
    check(snap2.getParamValue(pulseparams::ParamId::Mod3Amount) == 99, "State restores Mod3Amount");
    check(snap2.getParamValue(pulseparams::ParamId::ExtInLevel) == 87, "State restores ExtInLevel");
    check(snap2.getParamValue(pulseparams::ParamId::GlobalMasterTune) == 68, "State restores GlobalMasterTune");
    check(!proc2.isEditorExpanded(), "State restores editorExpanded flag");

    // 6. Teardown safety while async PopupMenu is open (no orphan MenuWindow)
    ed->setSize(pulseui::PulsePanel::kLogicalW, pulseui::PulsePanel::kExpandedH);
    ed->panel().showPatchBrowserMenu();
    ed.reset();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
    check(!juce::PopupMenu::dismissAllActiveMenus(), "Editor teardown dismisses open PopupMenu cleanly");

    std::printf("UI Invariants summary: %s (%d failures)\n", fails == 0 ? "ALL PASSED" : "FAILED", fails);
    return fails;
}

} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;

    bool testUiOnly = false;
    juce::String outPath = "docs/screenshots/preview.png";
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--test-ui") == 0) {
            testUiOnly = true;
        } else {
            outPath = juce::String(argv[i]);
        }
    }

    OpenAmPulseProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);

    if (testUiOnly) {
        return runUiInvariants(proc) == 0 ? 0 : 1;
    }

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

    auto renderPng = [&](const juce::String& path, const OpenAmPulseProcessor::UiSnapshot* overrideSnap,
                         bool expanded) -> bool {
        const auto snap = overrideSnap ? *overrideSnap : proc.getUiSnapshot();
        std::printf("Snapshot [%s]: Mode=%s Expanded=%d Disp='%s' Prog=%u Row=%u Shift=%d Cut=%.0fHz Q=%.2f\n",
                    path.toRawUTF8(), overrideSnap ? "PREVIEW" : "LIVE_ROM",
                    expanded ? 1 : 0, snap.hw.displayText.c_str(), snap.hw.program,
                    snap.hw.activeRow, snap.hw.shiftPage2, snap.cutoffHz, snap.resonanceK);

        std::unique_ptr<OpenAmPulseEditor> ed(static_cast<OpenAmPulseEditor*>(proc.createEditor()));
        ed->setEditorExpanded(expanded);
        ed->setSize(pulseui::PulsePanel::kLogicalW, ed->panel().currentLogicalH());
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

    // Always run UI invariants before rendering screenshots
    if (runUiInvariants(proc) != 0) {
        return 1;
    }

    if (!hasLiveRom) {
        const auto s1 = makePreviewSnapshot(false);
        const auto s2 = makePreviewSnapshot(true);
        const bool ok1 = renderPng(outPath, &s1, true);
        const bool ok2 = renderPng("docs/screenshots/pulse_plus_shift.png", &s2, true);
        return (ok1 && ok2) ? 0 : 1;
    }

    proc.uiSelectProgram(40);
    pumpBlocks(20);
    proc.uiSelectMatrixRow(5, false);
    pumpBlocks(45);

    juce::MidiBuffer setupCc;
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 32, 64), 0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 34, 1),  0); // SAW (0..2)
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 36, 52), 0);
    setupCc.addEvent(juce::MidiMessage::controllerEvent(1, 38, 0),  0); // PLS (0..3)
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
    const bool ok1 = renderPng(outPath, nullptr, true);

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
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 41, 1),   0); // Sync ON (0..1)
    setup2.addEvent(juce::MidiMessage::controllerEvent(1, 34, 0),   0); // PLS (0..2)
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
    const bool ok2 = renderPng("docs/screenshots/pulse_plus_shift.png", nullptr, true);

    return (ok1 && ok2) ? 0 : 1;
}
