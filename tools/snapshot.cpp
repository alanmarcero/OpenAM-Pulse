#include <algorithm>
// Headless host verification + high-resolution PNG screenshot renderer for OpenAM-Pulse.
// Boots the real Pulse Dual-68HC11E1 firmware when ROMs are present in roms/, or falls
// back to a realistic 24 dB ladder preview snapshot for headless UI verification without proprietary ROMs.
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "PulseParams.h"
#include "dsp/MoogLadderFilter.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <thread>

namespace {

// Synthesizes a realistic analog-filtered waveform through the actual 24 dB Ladder VCF DSP
// when proprietary EPROM dumps are not present on the build machine.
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

    // Drive real 24 dB/oct Ladder VCF to produce an authentic resonant scope trace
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

    // 1. Default expanded state, logical dimensions, and Alan M Bank A startup patch
    check(ed->panel().isEditorExpanded(), "Full Editor Deck defaults to expanded");
    check(ed->panel().currentLogicalH() == pulseui::PulsePanel::kExpandedH, "Expanded height is 1260");
    check(proc.getActivePatchDisplayName() == "P01 - BA AlwaysMono", "Startup active patch is P01 - BA AlwaysMono");
    check(proc.activePatchUri() == "alan_m_bank_a::01", "Startup activePatchUri is alan_m_bank_a::01");
    check(proc.activeBundledSlot() == 0, "Startup activeBundledSlot is 0");
    check(!proc.isPatchDirty(), "Startup patch is not marked dirty");
    check(proc.getNumPrograms() == 100, "getNumPrograms remains 100");
    check(proc.getProgramName(0) == "P01 - BA AlwaysMono"
          && proc.getProgramName(38) == "P39 - PLK MiniSeven"
          && proc.getProgramName(39) == "P40 - PLK Wrath"
          && proc.getProgramName(40) == "P41 - Factory ROM"
          && proc.getProgramName(99) == "Prn - Random Generator"
          && OpenAmPulseProcessor::hardwareProgramName(0) == "P01 - USER RAM",
          "Program names map 0..39 to Alan M Bank A while hardwareProgramName preserves USER RAM");
    bool neutralRomNames = true;
    for (int p = 40; p < 99; ++p)
        neutralRomNames = neutralRomNames && proc.getProgramName(p) == "P" + juce::String(p + 1) + " - Factory ROM";
    check(neutralRomNames, "Host program names list P41..P99 as Factory ROM");
    {
        juce::String toolbarPatchText;
        std::function<void(juce::Component&)> findPatchBtn = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* btn = dynamic_cast<juce::TextButton*>(child); btn != nullptr && btn->getTitle() == "Patch Browser")
                    toolbarPatchText = btn->getButtonText();
                findPatchBtn(*child);
            }
        };
        findPatchBtn(*ed);
        check(toolbarPatchText == "P01 - BA AlwaysMono  v",
              "SuiteToolbar displays P01 - BA AlwaysMono immediately on editor construction");
    }
    {
        suite::SuiteToolbar* toolbar = nullptr;
        suite::HoverInfoBar* hoverBar = nullptr;
        std::function<void(juce::Component&)> findToolbar = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* t = dynamic_cast<suite::SuiteToolbar*>(child)) toolbar = t;
                if (auto* h = dynamic_cast<suite::HoverInfoBar*>(child)) hoverBar = h;
                findToolbar(*child);
            }
        };
        findToolbar(*ed);
        check(hoverBar != nullptr && hoverBar->versionText() == juce::String("v" JucePlugin_VersionString),
              "HoverInfoBar defaults to plugin version string");
        const juce::StringArray limLabels{ "LIM:-", "SOFT", "BRKW", "LOOK" };
        juce::TextButton* limBtn = nullptr;
        for (auto* child : toolbar->getChildren())
            if (auto* btn = dynamic_cast<juce::TextButton*>(child); btn != nullptr && limLabels.contains(btn->getButtonText()))
                limBtn = btn;
        juce::Colour clickColour[4], hostColour[4];
        // Four clicks return LIM to its start mode.
        for (int i = 0; i < 4; ++i) {
            limBtn->onClick();
            clickColour[limLabels.indexOf(limBtn->getButtonText())] = limBtn->findColour(juce::TextButton::buttonColourId);
        }
        const auto ext = proc.getExtendedSettings();
        for (int mode = 0; mode < 4; ++mode) {
            toolbar->setMasterState(ext.rt.masterVolumeDb, mode, ext.rt.lockMasterSection);
            hostColour[mode] = limBtn->findColour(juce::TextButton::buttonColourId);
        }
        toolbar->setMasterState(ext.rt.masterVolumeDb, ext.rt.limiterMode, ext.rt.lockMasterSection);
        std::printf("LIM colour off/on: click %08x/%08x, host %08x/%08x\n", (unsigned) clickColour[0].getARGB(),
                    (unsigned) clickColour[1].getARGB(), (unsigned) hostColour[0].getARGB(), (unsigned) hostColour[1].getARGB());
        check(clickColour[0] != clickColour[1] && clickColour[1] == clickColour[3]
                  && hostColour[0] != hostColour[1] && hostColour[1] == hostColour[3],
              "LIM lights only while a limiter mode is on");
    }
    {
        juce::TextButton* setupBtn = nullptr;
        juce::TabbedComponent* settingsTabs = nullptr;
        std::function<void(juce::Component&)> findSettings = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* b = dynamic_cast<juce::TextButton*>(child); b != nullptr && b->getTooltip().startsWith("Open Extended Settings"))
                    setupBtn = b;
                if (auto* t = dynamic_cast<juce::TabbedComponent*>(child)) settingsTabs = t;
                findSettings(*child);
            }
        };
        findSettings(*ed);
        setupBtn->onClick();
        findSettings(*ed);
        const juce::StringArray unreadLabels{ "Realtime Quality:", "Offline Render Quality:", "HW Safety Buffer:",
            "Turbo MIDI (vs Authentic 31.25 kbps UART)", "CPU Multicore Processing", "OpenGL UI Acceleration (restart editor)",
            "Aftertouch Curve:", "Pitch Bend Override:", "Enable MPE (Per-Note Bend / Slide CC74 / Pressure)",
            "Assignable Macros (1-8):", "Master A4 (Hz):", "Fine Tune (cents):", "Polyphony Limit (0=Def):", "Vintage Drift:",
            "Stereo Voice Spread:", "Voice Steal Priority:", "Mono Note Priority:", "Authentic Hardware DAC Character",
            "Show On-Screen Keyboard" };
        juce::StringArray shown;
        std::function<void(juce::Component&)> collect = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* l = dynamic_cast<juce::Label*>(child); l != nullptr && unreadLabels.contains(l->getText()))
                    shown.addIfNotAlreadyThere(l->getText());
                if (auto* b = dynamic_cast<juce::Button*>(child); b != nullptr && unreadLabels.contains(b->getButtonText()))
                    shown.addIfNotAlreadyThere(b->getButtonText());
                collect(*child);
            }
        };
        for (int t = 0; settingsTabs != nullptr && t < settingsTabs->getNumTabs(); ++t) {
            settingsTabs->setCurrentTabIndex(t);
            collect(*settingsTabs);
        }
        setupBtn->onClick();
        std::printf("Extended Settings: %d controls for settings Pulse does not read\n", shown.size());
        check(settingsTabs != nullptr && shown.isEmpty(), "Extended Settings hides the settings Pulse does not read");
    }
    if (proc.getUiSnapshot().hw.romLoaded) {
        check(proc.getUiSnapshot().hw.program == 0, "Startup ROM program is slot 0");
        check(proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 4,
              "Startup ROM snapshot reflects BA AlwaysMono cutoff");
        if (auto* cutRaw = proc.apvts().getRawParameterValue("cutoff"))
            check(int(std::lround(cutRaw->load())) == 4, "Startup APVTS cutoff anchored at BA AlwaysMono");
    }

    // 2. Verify all 72 controls exist, are unique, stay strictly inside Full Editor Deck, and never overlap
    const auto& slots = ed->panel().editorDeck().controlSlots();
    const auto& cards = ed->panel().editorDeck().cardBoxes();
    check(slots.size() == pulseparams::kParamCount, "All 72 parameter controls exist in PulseEditorDeck");
    check(cards.size() == 17, "All 17 Pulse module cards exist in PulseEditorDeck");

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

    // 2b. Verify worst-case formatted value strings fit inside every single control pill / menu box
    for (size_t i = 0; i < slots.size(); ++i) {
        const auto& slot = slots[i];
        const auto& s = pulseparams::spec(slot.id);
        float maxAvailW = slot.bounds.getWidth() - 4.0f;
        juce::Font f(juce::FontOptions(slot.compactRow4 ? 8.5f : 8.9f, juce::Font::bold));
        switch (s.kind) {
            case pulseparams::ControlKind::Menu: {
                const float pillW = slot.compactRow4 ? (slot.bounds.getWidth() - 4.0f) : (slot.bounds.getWidth() - 6.0f);
                maxAvailW = pillW - 18.0f; // 5px left + 13px right chevron clearance
                f = juce::Font(juce::FontOptions(slot.compactRow4 ? 9.3f : 9.0f, juce::Font::bold));
                break;
            }
            case pulseparams::ControlKind::Toggle:
                maxAvailW = std::min(44.0f, slot.bounds.getWidth() - 10.0f) - 2.0f;
                f = juce::Font(juce::FontOptions(8.6f, juce::Font::bold));
                break;
            case pulseparams::ControlKind::Segmented:
                maxAvailW = slot.bounds.getWidth() - 6.0f;
                f = juce::Font(juce::FontOptions(9.2f, juce::Font::bold));
                break;
            case pulseparams::ControlKind::Knob:
            case pulseparams::ControlKind::RedKnob:
                break;
        }

        const int span = s.maxVal - s.minVal;
        std::vector<int> testVals = { s.minVal, s.defaultVal, s.maxVal, (s.minVal + s.maxVal) / 2, 0, 1, 64, 127 };
        if (span <= 34) {
            testVals.clear();
            for (int v = s.minVal; v <= s.maxVal; ++v) testVals.push_back(v);
        }
        for (int v : testVals) {
            const juce::String txt = pulseparams::formatValue(s, v);
            float w = juce::GlyphArrangement::getStringWidth(f, txt);
            if (slot.compactRow4 && (s.kind == pulseparams::ControlKind::Knob || s.kind == pulseparams::ControlKind::RedKnob)) {
                const juce::Font fTag(juce::FontOptions(7.6f, juce::Font::bold));
                w += juce::GlyphArrangement::getStringWidth(fTag, "AMT ");
            }
            if (w > maxAvailW) {
                std::printf("UI TEXT OVERFLOW: %s val='%s' width=%.1f > avail=%.1f\n",
                            s.apvtsId, txt.toRawUTF8(), w, maxAvailW);
                ++fails;
            }
        }
    }

    // 2c. Verify upper 6 hardware knobs never overflow their 111px readout cell across all 6 rows x 2 pages
    {
        const juce::Font fLbl(juce::FontOptions(9.5f, juce::Font::bold));
        const juce::Font fVal(juce::FontOptions(10.0f, juce::Font::bold));
        const float availUpperW = ed->panel().getPotRect(0).getWidth() - 4.0f;
        OpenAmPulseProcessor::UiSnapshot worstSnap = makePreviewSnapshot(true);
        // Set longest formatted extremes on discrete/range params
        worstSnap.ccValues[103] = 9;   // 10 OCT
        worstSnap.ccValues[104] = 15;  // 1/32t
        worstSnap.ccValues[106] = 6;   // A.ALT
        worstSnap.ccValues[63]  = 24;  // 24 ST
        worstSnap.ccValues[10]  = 0;   // L64
        worstSnap.ccValues[54]  = 2;   // L1*MW
        worstSnap.ccValues[108] = 2;   // L1*MW
        worstSnap.ccValues[110] = 9;   // NOISE
        ed->panel().setSnapshotOverride(worstSnap);
        for (int row = 0; row < 6; ++row) {
            for (int p2 = 0; p2 < 2; ++p2) {
                for (int col = 0; col < 6; ++col) {
                    const auto info = ed->panel().getUpperKnobInfo(row, col, p2 != 0);
                    const float totalW = juce::GlyphArrangement::getStringWidth(fLbl, juce::String(info.label) + " ")
                                       + juce::GlyphArrangement::getStringWidth(fVal, info.valueStr);
                    if (totalW > availUpperW) {
                        std::printf("UPPER KNOB OVERFLOW: row=%d p2=%d col=%d '%s %s' width=%.1f > avail=%.1f\n",
                                    row, p2, col, info.label, info.valueStr.toRawUTF8(), totalW, availUpperW);
                        ++fails;
                    }
                }
            }
        }
        ed->panel().refreshSnapshot();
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

    // 3b. Real synthesized MouseEvent + JUCE host automation gesture pairing tests
    struct GestureRecorder : public juce::AudioProcessorParameter::Listener {
        explicit GestureRecorder(juce::AudioProcessor& p) : proc_(p) {
            const auto& params = proc_.getParameters();
            const size_t n = size_t(params.size());
            depth.assign(n, 0);
            begins.assign(n, 0);
            ends.assign(n, 0);
            changes.assign(n, 0);
            for (auto* param : params) {
                param->addListener(this);
            }
        }
        ~GestureRecorder() override {
            for (auto* param : proc_.getParameters()) {
                param->removeListener(this);
            }
        }
        void parameterValueChanged(int idx, float) override {
            if (idx < 0 || size_t(idx) >= depth.size()) return;
            ++changes[size_t(idx)];
            if (depth[size_t(idx)] != 1) ++valueOutsideGesture;
        }
        void parameterGestureChanged(int idx, bool starting) override {
            if (idx < 0 || size_t(idx) >= depth.size()) return;
            if (starting) {
                ++begins[size_t(idx)];
                ++depth[size_t(idx)];
                if (depth[size_t(idx)] > 1) ++nestedBegins;
                return;
            }
            ++ends[size_t(idx)];
            --depth[size_t(idx)];
            if (depth[size_t(idx)] < 0) ++unmatchedEnds;
        }
        void resetCounts() {
            std::fill(begins.begin(), begins.end(), 0);
            std::fill(ends.begin(), ends.end(), 0);
            std::fill(changes.begin(), changes.end(), 0);
            nestedBegins = 0;
            unmatchedEnds = 0;
            valueOutsideGesture = 0;
        }
        bool allClosed() const {
            for (int d : depth) {
                if (d != 0) return false;
            }
            return true;
        }
        juce::AudioProcessor& proc_;
        std::vector<int> depth;
        std::vector<int> begins;
        std::vector<int> ends;
        std::vector<int> changes;
        int nestedBegins = 0;
        int unmatchedEnds = 0;
        int valueOutsideGesture = 0;
    };

    auto paramIndexOf = [&](const char* apvtsId) -> size_t {
        auto* p = proc.apvts().getParameter(apvtsId);
        return (p != nullptr && p->getParameterIndex() >= 0) ? size_t(p->getParameterIndex()) : 0;
    };

    ed->setSize(pulseui::PulsePanel::kLogicalW, pulseui::PulsePanel::kExpandedH);
    ed->resized();
    auto toPanelPx = [&](juce::Point<float> lp) -> juce::Point<float> {
        const float sx = float(ed->panel().getWidth()) / float(pulseui::PulsePanel::kLogicalW);
        const float sy = float(ed->panel().getHeight()) / float(ed->panel().currentLogicalH());
        return { lp.x * sx, lp.y * sy };
    };
    auto makeMouse = [&](juce::Point<float> pos, juce::ModifierKeys mods,
                         juce::Point<float> downPos, int clicks = 1) {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                                toPanelPx(pos), mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                &ed->panel(), &ed->panel(), now, toPanelPx(downPos), now, clicks, false);
    };

    // Right-click and Alt-click on EDITOR toggle must NOT collapse; left-click MUST collapse and re-expand
    const auto togPt = ed->panel().getEditorToggleRect().getCentre();
    ed->panel().mouseDown(makeMouse(togPt, juce::ModifierKeys::rightButtonModifier, togPt));
    check(ed->panel().isEditorExpanded(), "Right-click on EDITOR toggle does not collapse");
    ed->panel().mouseDown(makeMouse(togPt, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier, togPt));
    check(ed->panel().isEditorExpanded(), "Alt-click on EDITOR toggle does not collapse");
    ed->panel().mouseMove(makeMouse({ 976.0f, 23.0f }, juce::ModifierKeys(), { 976.0f, 23.0f }));
    check(ed->panel().getTooltip().startsWith("P.rn"), "Top random button uses P.rn label and tooltip");
    ed->panel().mouseDown(makeMouse(togPt, juce::ModifierKeys::leftButtonModifier, togPt));
    check(!ed->panel().isEditorExpanded(), "Left-click on EDITOR toggle collapses panel");
    ed->panel().mouseDown(makeMouse(togPt, juce::ModifierKeys::leftButtonModifier, togPt));
    check(ed->panel().isEditorExpanded(), "Second left-click on EDITOR toggle re-expands panel");
    ed->setSize(pulseui::PulsePanel::kLogicalW, pulseui::PulsePanel::kExpandedH);
    ed->resized();

    // Verify formatted text parsing (ATC1-c11), bipolar center Value submenu (VA-c11), and overlay button menu-click guards
    {
        auto* mg = proc.apvts().getParameter("master_gain");
        auto* semi = proc.apvts().getParameter("osc1_semi");
        auto* pan = proc.apvts().getParameter("pan");
        check(mg != nullptr && std::fabs(mg->convertFrom0to1(mg->getValueForText("90%")) - 0.90f) < 0.01f
                  && std::fabs(mg->convertFrom0to1(mg->getValueForText("0")) - 0.0f) < 0.001f,
              "master_gain parses formatted percentage text accurately");
        check(semi != nullptr && juce::roundToInt(semi->convertFrom0to1(semi->getValueForText("0"))) == 64
                  && juce::roundToInt(semi->convertFrom0to1(semi->getValueForText("12"))) == 76
                  && juce::roundToInt(semi->convertFrom0to1(semi->getValueForText("-12"))) == 52,
              "Bipolar osc1_semi parses signed and unsigned formatted values");
        check(pan != nullptr && juce::roundToInt(pan->convertFrom0to1(pan->getValueForText("C"))) == 64
                  && juce::roundToInt(pan->convertFrom0to1(pan->getValueForText("L12"))) == 52
                  && juce::roundToInt(pan->convertFrom0to1(pan->getValueForText("R14"))) == 78,
              "Panning parses C / L / R formatted strings");

        juce::PopupMenu valMenu;
        std::vector<float> vals;
        proc.midiCc().addValueMenuItems(valMenu, "env1_amt", vals);
        bool hasZeroCenter = false;
        for (juce::PopupMenu::MenuItemIterator it(valMenu); it.next();)
            if (it.getItem().text == "0") hasZeroCenter = true;
        check(hasZeroCenter, "Bipolar 0..127 Value submenu includes center 0 (64)");

        ed->setBrowserOverlayVisible(true);
        juce::Component* browserClose = nullptr;
        for (auto* c : ed->getChildren())
            for (auto* sub : c->getChildren())
                if (auto* tb = dynamic_cast<juce::TextButton*>(sub); tb != nullptr && tb->getButtonText() == "Close")
                    browserClose = tb;
        check(browserClose != nullptr, "PatchBrowser Close button found");
        if (browserClose != nullptr) {
            juce::Component::SafePointer<juce::Component> safeClose(browserClose);
            const auto now = juce::Time::getCurrentTime();
            for (const auto mod : { juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),
                                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier) }) {
                if (safeClose == nullptr) break;
                safeClose->mouseDown({ juce::Desktop::getInstance().getMainMouseSource(), { 8.0f, 8.0f }, mod,
                                       1.0f, 0.0f, 0.0f, 0.0f, 0.0f, safeClose, safeClose, now, { 8.0f, 8.0f }, now, 1, false });
                safeClose->mouseDrag({ juce::Desktop::getInstance().getMainMouseSource(), { 10.0f, 9.0f }, mod,
                                       1.0f, 0.0f, 0.0f, 0.0f, 0.0f, safeClose, safeClose, now, { 8.0f, 8.0f }, now, 1, false });
                safeClose->mouseUp({ juce::Desktop::getInstance().getMainMouseSource(), { 10.0f, 9.0f }, mod,
                                     1.0f, 0.0f, 0.0f, 0.0f, 0.0f, safeClose, safeClose, now, { 8.0f, 8.0f }, now, 1, false });
            }
            const bool stayedOpen = (safeClose != nullptr && safeClose->isVisible());
            if (safeClose != nullptr) {
                const juce::ModifierKeys leftMod(juce::ModifierKeys::leftButtonModifier);
                safeClose->mouseDown({ juce::Desktop::getInstance().getMainMouseSource(), { 8.0f, 8.0f }, leftMod,
                                       1.0f, 0.0f, 0.0f, 0.0f, 0.0f, safeClose, safeClose, now, { 8.0f, 8.0f }, now, 1, false });
                safeClose->mouseUp({ juce::Desktop::getInstance().getMainMouseSource(), { 8.0f, 8.0f }, leftMod,
                                     1.0f, 0.0f, 0.0f, 0.0f, 0.0f, safeClose, safeClose, now, { 8.0f, 8.0f }, now, 1, false });
            }
            check(stayedOpen && (safeClose == nullptr || !safeClose->isVisible()),
                  "Right-click and Alt-click + 2px drag on PatchBrowser Close do not fire onClick");
        }
        ed->setBrowserOverlayVisible(false);
    }

    // Drag Cutoff knob up, verify value rises and host automation gesture is strictly balanced
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    auto pumpOne = [&]() {
        buf.clear();
        midi.clear();
        proc.processBlock(buf, midi);
        ed->panel().refreshSnapshot();
    };

    {
        GestureRecorder gestures(proc);
        const size_t cutIdx = paramIndexOf("cutoff");
        const size_t syncIdx = paramIndexOf("osc2_sync");
        const size_t shapeIdx = paramIndexOf("osc1_shape");
        const size_t resIdx = paramIndexOf("resonance");
        const size_t modSrcIdx = paramIndexOf("vcf_mod_src");
        const size_t masterIdx = paramIndexOf("master_gain");

        const auto cutPt = ed->panel().editorDeck().getControlRect(pulseparams::ParamId::Cutoff).getCentre();
        const int cutBeforeDrag = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff);
        ed->panel().mouseDown(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt));
        check(gestures.depth[cutIdx] == 1 && gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 0,
              "Knob mouseDown opens exactly one automation gesture");
        ed->panel().mouseDrag(makeMouse(cutPt.translated(0.0f, -20.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
        ed->panel().mouseDrag(makeMouse(cutPt.translated(0.0f, -40.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
        check(gestures.depth[cutIdx] == 1 && gestures.begins[cutIdx] == 1 && gestures.changes[cutIdx] >= 1,
              "Knob multi-drag keeps single gesture open across value notifications");
        ed->panel().mouseUp(makeMouse(cutPt.translated(0.0f, -40.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
        pumpOne();
        const int cutAfterDrag = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff);
        check(cutAfterDrag > cutBeforeDrag, "Mouse drag up raises Cutoff above starting value");
        check(gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 1
              && gestures.nestedBegins == 0 && gestures.unmatchedEnds == 0
              && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
              "Knob drag gesture cleanly opens and closes 1:1 with zero out-of-gesture writes");
        check(ed->panel().getUpperKnobInfo(5, 0, false).rawVal == cutAfterDrag,
              "Upper faceplate Cutoff knob stays 100% synced with Full Editor after refreshSnapshot");

        // Double-click Cutoff + 4px jitter before mouseUp must stay at default (96) with balanced gesture
        gestures.resetCounts();
        ed->panel().mouseDown(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt, 2));
        ed->panel().mouseDoubleClick(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt, 2));
        ed->panel().mouseDrag(makeMouse(cutPt.translated(0.0f, -4.0f), juce::ModifierKeys::leftButtonModifier, cutPt, 2));
        ed->panel().mouseUp(makeMouse(cutPt.translated(0.0f, -4.0f), juce::ModifierKeys::leftButtonModifier, cutPt, 2));
        pumpOne();
        check(proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 96,
              "Double-click Cutoff + jitter stays at default 96 (no snap-back)");
        check(gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 1 && gestures.changes[cutIdx] == 1
              && gestures.nestedBegins == 0 && gestures.unmatchedEnds == 0
              && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
              "Double-click reset after mouseDown pairs 1:1 without double-begin or leaked end");

        // Synthetic double-click reset WITHOUT prior mouseDown also pairs 1:1
        ed->panel().mouseDown(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt));
        ed->panel().mouseDrag(makeMouse(cutPt.translated(0.0f, -35.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
        ed->panel().mouseUp(makeMouse(cutPt.translated(0.0f, -35.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
        pumpOne();
        gestures.resetCounts();
        ed->panel().mouseDoubleClick(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt, 2));
        pumpOne();
        check(proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 96,
              "Standalone double-click resets Cutoff to default 96");
        check(gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 1 && gestures.changes[cutIdx] == 1
              && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
              "Standalone double-click wraps reset in balanced automation gesture");

        // Toggle (Osc2Sync) click flips state inside balanced gesture, double-click does not reset it
        gestures.resetCounts();
        const auto syncPt = ed->panel().editorDeck().getControlRect(pulseparams::ParamId::Osc2Sync).getCentre();
        const int syncInit = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Osc2Sync);
        ed->panel().mouseDown(makeMouse(syncPt, juce::ModifierKeys::leftButtonModifier, syncPt));
        ed->panel().mouseDoubleClick(makeMouse(syncPt, juce::ModifierKeys::leftButtonModifier, syncPt, 2));
        ed->panel().mouseUp(makeMouse(syncPt, juce::ModifierKeys::leftButtonModifier, syncPt));
        pumpOne();
        check(proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Osc2Sync) == (syncInit == 0 ? 1 : 0),
              "Toggle Osc2Sync flips state and double-click does not reset it");
        check(gestures.begins[syncIdx] == 1 && gestures.ends[syncIdx] == 1 && gestures.changes[syncIdx] == 1
              && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
              "Toggle click wraps flip in balanced automation gesture");

        // Segmented selector (Osc1Shape) click cycles option inside balanced gesture
        gestures.resetCounts();
        const auto shapePt = ed->panel().editorDeck().getControlRect(pulseparams::ParamId::Osc1Shape).getCentre();
        const int shapeBefore = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Osc1Shape);
        ed->panel().mouseDown(makeMouse(shapePt, juce::ModifierKeys::leftButtonModifier, shapePt));
        ed->panel().mouseUp(makeMouse(shapePt, juce::ModifierKeys::leftButtonModifier, shapePt));
        pumpOne();
        check(proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Osc1Shape) == ((shapeBefore + 1) % 3),
              "Segmented Osc1Shape cycles to next waveform");
        check(gestures.begins[shapeIdx] == 1 && gestures.ends[shapeIdx] == 1 && gestures.changes[shapeIdx] == 1
              && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
              "Segmented selector click wraps step in balanced automation gesture");

        // Menu control (VcfModSrc): cancel emits zero gestures; choosing an option wraps change 1:1
        gestures.resetCounts();
        const auto modSrcPt = ed->panel().editorDeck().getControlRect(pulseparams::ParamId::VcfModSrc).getCentre();
        ed->panel().mouseDown(makeMouse(modSrcPt, juce::ModifierKeys::leftButtonModifier, modSrcPt));
        juce::PopupMenu::dismissAllActiveMenus();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
        check(gestures.begins[modSrcIdx] == 0 && gestures.ends[modSrcIdx] == 0 && gestures.allClosed(),
              "Cancelled menu emits zero automation gestures");

        ed->panel().mouseDown(makeMouse(modSrcPt, juce::ModifierKeys::leftButtonModifier, modSrcPt));
        if (auto* modalMenu = juce::Component::getCurrentlyModalComponent()) {
            // Section header is skipped automatically; first down selects item 0 (Off), second down selects item 1 (LFO 1)
            modalMenu->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
            modalMenu->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
            modalMenu->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        pumpOne();
        check(proc.getUiSnapshot().getParamValue(pulseparams::ParamId::VcfModSrc) == 1,
              "PopupMenu selection updates VcfModSrc to LFO 1");
        check(gestures.begins[modSrcIdx] == 1 && gestures.ends[modSrcIdx] == 1 && gestures.changes[modSrcIdx] == 1
              && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
              "PopupMenu item selection wraps update in balanced automation gesture");

        // Re-selecting already-active PopupMenu option must emit zero phantom gestures
        gestures.resetCounts();
        ed->panel().mouseDown(makeMouse(modSrcPt, juce::ModifierKeys::leftButtonModifier, modSrcPt));
        if (auto* modalMenu = juce::Component::getCurrentlyModalComponent()) {
            modalMenu->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
            modalMenu->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
            modalMenu->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        pumpOne();
        check(gestures.begins[modSrcIdx] == 0 && gestures.ends[modSrcIdx] == 0
              && gestures.changes[modSrcIdx] == 0 && gestures.allClosed(),
              "Re-selecting already-active PopupMenu item emits zero phantom gestures");

        // Scroll wheel on Resonance steps cleanly inside balanced gesture, and no-ops at boundary
        gestures.resetCounts();
        const auto resPt = ed->panel().editorDeck().getControlRect(pulseparams::ParamId::Resonance).getCentre();
        const int resBefore = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Resonance);
        juce::MouseWheelDetails wheel{};
        wheel.deltaY = 1.0f;
        ed->panel().mouseWheelMove(makeMouse(resPt, juce::ModifierKeys(), resPt), wheel);
        pumpOne();
        check(proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Resonance) == resBefore + 4,
              "Scroll wheel steps Resonance by +4");
        check(gestures.begins[resIdx] == 1 && gestures.ends[resIdx] == 1 && gestures.changes[resIdx] == 1
              && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
              "Scroll wheel step wraps change in balanced automation gesture");
        proc.uiSetParam(pulseparams::ParamId::Resonance, 127);
        pumpOne();
        gestures.resetCounts();
        ed->panel().mouseWheelMove(makeMouse(resPt, juce::ModifierKeys(), resPt), wheel);
        pumpOne();
        check(gestures.begins[resIdx] == 0 && gestures.ends[resIdx] == 0 && gestures.allClosed(),
              "Scroll wheel at max boundary emits zero redundant gestures");

        // Mid-drag collapse via setEditorExpanded(false) must close active knob gesture cleanly
        gestures.resetCounts();
        ed->panel().mouseDown(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt));
        check(gestures.depth[cutIdx] == 1, "Mid-drag collapse test starts with open gesture");
        ed->setEditorExpanded(false);
        check(gestures.depth[cutIdx] == 0 && gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 1
              && gestures.allClosed(),
              "Collapsing editor mid-drag closes active gesture without leak");
        ed->setEditorExpanded(true);
        ed->setSize(pulseui::PulsePanel::kLogicalW, pulseui::PulsePanel::kExpandedH);
        ed->resized();

        // Master output knob drag & double-click reset pair gestures cleanly
        gestures.resetCounts();
        const auto masterPt = ed->panel().getMasterKnobRect().getCentre();
        ed->panel().mouseDown(makeMouse(masterPt, juce::ModifierKeys::leftButtonModifier, masterPt));
        ed->panel().mouseDrag(makeMouse(masterPt.translated(0.0f, 30.0f), juce::ModifierKeys::leftButtonModifier, masterPt));
        ed->panel().mouseUp(makeMouse(masterPt.translated(0.0f, 30.0f), juce::ModifierKeys::leftButtonModifier, masterPt));
        pumpOne();
        check(gestures.begins[masterIdx] == 1 && gestures.ends[masterIdx] == 1 && gestures.changes[masterIdx] >= 1
              && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
              "Master knob drag pairs automation gesture 1:1");
        gestures.resetCounts();
        ed->panel().mouseDown(makeMouse(masterPt, juce::ModifierKeys::leftButtonModifier, masterPt, 2));
        ed->panel().mouseDoubleClick(makeMouse(masterPt, juce::ModifierKeys::leftButtonModifier, masterPt, 2));
        ed->panel().mouseUp(makeMouse(masterPt, juce::ModifierKeys::leftButtonModifier, masterPt, 2));
        pumpOne();
        check(gestures.begins[masterIdx] == 1 && gestures.ends[masterIdx] == 1 && gestures.changes[masterIdx] == 1
              && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
              "Master knob double-click reset pairs automation gesture 1:1");

        // Upper faceplate knob drag, double-click, and scroll in no-ROM mode pair gestures cleanly
        if (!proc.getUiSnapshot().hw.romLoaded) {
            gestures.resetCounts();
            const auto pot0Pt = ed->panel().getPotRect(0).getCentre();
            ed->panel().mouseDown(makeMouse(pot0Pt, juce::ModifierKeys::leftButtonModifier, pot0Pt));
            ed->panel().mouseDrag(makeMouse(pot0Pt.translated(0.0f, -24.0f), juce::ModifierKeys::leftButtonModifier, pot0Pt));
            ed->panel().mouseUp(makeMouse(pot0Pt.translated(0.0f, -24.0f), juce::ModifierKeys::leftButtonModifier, pot0Pt));
            pumpOne();
            check(gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 1 && gestures.changes[cutIdx] >= 1
                  && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
                  "Upper faceplate knob drag in no-ROM mode pairs automation gesture 1:1");

            gestures.resetCounts();
            ed->panel().mouseDown(makeMouse(pot0Pt, juce::ModifierKeys::leftButtonModifier, pot0Pt, 2));
            ed->panel().mouseDoubleClick(makeMouse(pot0Pt, juce::ModifierKeys::leftButtonModifier, pot0Pt, 2));
            ed->panel().mouseUp(makeMouse(pot0Pt, juce::ModifierKeys::leftButtonModifier, pot0Pt, 2));
            pumpOne();
            check(proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 96,
                  "Upper faceplate double-click resets Cutoff to default 96");
            check(gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 1 && gestures.changes[cutIdx] == 1
                  && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
                  "Upper faceplate knob double-click pairs automation gesture 1:1");

            gestures.resetCounts();
            ed->panel().mouseWheelMove(makeMouse(pot0Pt, juce::ModifierKeys(), pot0Pt), wheel);
            pumpOne();
            check(proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 100,
                  "Upper faceplate scroll wheel steps Cutoff by +4");
            check(gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 1 && gestures.changes[cutIdx] == 1
                  && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
                  "Upper faceplate scroll wheel pairs automation gesture 1:1");
        }

        // Regression: UI edits persist across refreshSnapshot() even when processBlock() has not run yet
        {
            gestures.resetCounts();
            const int cutStart = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff);
            ed->panel().mouseDown(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt));
            ed->panel().mouseDrag(makeMouse(cutPt.translated(0.0f, -18.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
            ed->panel().mouseUp(makeMouse(cutPt.translated(0.0f, -18.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
            ed->panel().refreshSnapshot(); // Deliberately NO processBlock()
            const int cutNoPump = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff);
            check(cutNoPump > cutStart && ed->panel().getUpperKnobInfo(5, 0, false).rawVal == cutNoPump,
                  "Editor knob edit survives refreshSnapshot() without processBlock() snap-back");

            const int syncBefore = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Osc2Sync);
            ed->panel().mouseDown(makeMouse(syncPt, juce::ModifierKeys::leftButtonModifier, syncPt));
            ed->panel().mouseUp(makeMouse(syncPt, juce::ModifierKeys::leftButtonModifier, syncPt));
            ed->panel().refreshSnapshot();
            ed->panel().mouseDown(makeMouse(syncPt, juce::ModifierKeys::leftButtonModifier, syncPt));
            ed->panel().mouseUp(makeMouse(syncPt, juce::ModifierKeys::leftButtonModifier, syncPt));
            ed->panel().refreshSnapshot();
            check(proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Osc2Sync) == syncBefore,
                  "Rapid toggle clicks with intervening refreshSnapshot() flip cleanly without snap-back");

            const float masterBefore = proc.getUiSnapshot().masterGain;
            ed->panel().mouseDown(makeMouse(masterPt, juce::ModifierKeys::leftButtonModifier, masterPt));
            ed->panel().mouseDrag(makeMouse(masterPt.translated(0.0f, 25.0f), juce::ModifierKeys::leftButtonModifier, masterPt));
            ed->panel().mouseUp(makeMouse(masterPt.translated(0.0f, 25.0f), juce::ModifierKeys::leftButtonModifier, masterPt));
            ed->panel().refreshSnapshot();
            check(proc.getUiSnapshot().masterGain < masterBefore - 0.05f,
                  "Master knob drag survives refreshSnapshot() without processBlock()");
            pumpOne();
        }

        // Regression: pressing/releasing Shift mid-drag does not cause a backward value jump
        {
            proc.uiSetParam(pulseparams::ParamId::Cutoff, 60);
            pumpOne();
            gestures.resetCounts();
            ed->panel().mouseDown(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt));
            const auto midPt = cutPt.translated(0.0f, -40.0f);
            ed->panel().mouseDrag(makeMouse(midPt, juce::ModifierKeys::leftButtonModifier, cutPt));
            const int beforeShift = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff);
            const auto shiftMods = juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier;
            ed->panel().mouseDrag(makeMouse(midPt.translated(0.0f, -2.0f), shiftMods, cutPt));
            const int afterShift = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff);
            ed->panel().mouseDrag(makeMouse(midPt.translated(0.0f, -3.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
            const int afterRelease = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff);
            ed->panel().mouseUp(makeMouse(midPt.translated(0.0f, -3.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
            pumpOne();
            check(beforeShift > 80 && afterShift >= beforeShift && afterRelease >= afterShift,
                  "Toggling Shift mid-drag fine-tunes continuously with zero backward snap jump");
            check(gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 1 && gestures.allClosed(),
                  "Shift-toggle drag keeps a single balanced automation gesture");
        }

        // Regression: scroll wheel while dragging same knob preserves wheel delta & no nested gesture;
        // scrolling a different knob while dragging pairs cleanly without closing the dragged gesture
        {
            proc.uiSetParam(pulseparams::ParamId::Cutoff, 60);
            proc.uiSetParam(pulseparams::ParamId::Resonance, 40);
            pumpOne();
            gestures.resetCounts();
            ed->panel().mouseDown(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt));
            const auto p1 = cutPt.translated(0.0f, -10.0f);
            ed->panel().mouseDrag(makeMouse(p1, juce::ModifierKeys::leftButtonModifier, cutPt));
            const int afterDrag1 = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff);
            ed->panel().mouseWheelMove(makeMouse(cutPt, juce::ModifierKeys(), cutPt), wheel);
            const int afterWheel = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff);
            ed->panel().mouseDrag(makeMouse(p1.translated(0.0f, -1.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
            const int afterDrag2 = proc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff);
            ed->panel().mouseWheelMove(makeMouse(resPt, juce::ModifierKeys(), resPt), wheel);
            check(gestures.depth[cutIdx] == 1 && gestures.depth[resIdx] == 0
                  && gestures.begins[resIdx] == 1 && gestures.ends[resIdx] == 1,
                  "Scrolling another knob while dragging pairs cleanly without closing dragged gesture");
            ed->panel().mouseUp(makeMouse(p1.translated(0.0f, -1.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
            pumpOne();
            check(afterWheel == afterDrag1 + 4 && afterDrag2 >= afterWheel,
                  "Scrolling currently dragged knob rebases drag accumulator (no snap-back)");
            check(gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 1
                  && gestures.nestedBegins == 0 && gestures.unmatchedEnds == 0
                  && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
                  "Concurrent drag + scroll maintains strict 1:1 gestures with zero nested begins");
        }

        // Regression: right-click outside editor deck emits zero gestures; right-click mid-drag closes prior gesture
        {
            gestures.resetCounts();
            ed->panel().mouseDown(makeMouse(masterPt, juce::ModifierKeys::rightButtonModifier, masterPt));
            ed->panel().mouseDrag(makeMouse(masterPt.translated(0.0f, -30.0f), juce::ModifierKeys::rightButtonModifier, masterPt));
            ed->panel().mouseUp(makeMouse(masterPt.translated(0.0f, -30.0f), juce::ModifierKeys::rightButtonModifier, masterPt));
            const auto pot0Pt = ed->panel().getPotRect(0).getCentre();
            ed->panel().mouseDown(makeMouse(pot0Pt, juce::ModifierKeys::rightButtonModifier, pot0Pt));
            ed->panel().mouseUp(makeMouse(pot0Pt, juce::ModifierKeys::rightButtonModifier, pot0Pt));
            check(gestures.begins[masterIdx] == 0 && gestures.ends[masterIdx] == 0
                  && gestures.begins[cutIdx] == 0 && gestures.ends[cutIdx] == 0 && gestures.allClosed(),
                  "Right-click on Master or upper faceplate knobs emits zero automation gestures");

            ed->panel().mouseDown(makeMouse(resPt, juce::ModifierKeys::leftButtonModifier, resPt));
            check(gestures.depth[resIdx] == 1, "Mid-drag right-click starts with open Resonance gesture");
            ed->panel().mouseDown(makeMouse(cutPt, juce::ModifierKeys::rightButtonModifier, cutPt));
            check(gestures.depth[resIdx] == 0 && gestures.begins[resIdx] == 1 && gestures.ends[resIdx] == 1,
                  "Right-click opening menu mid-drag closes prior knob gesture cleanly");
            juce::PopupMenu::dismissAllActiveMenus();
            juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
            check(gestures.allClosed() && gestures.nestedBegins == 0 && gestures.unmatchedEnds == 0,
                  "Dismissing menu after mid-drag right-click leaves all gestures balanced");
        }

        // Regression: purely horizontal scroll (deltaY == 0) must not alter upper knobs or switch patches
        {
            gestures.resetCounts();
            const auto snapBeforeHoriz = proc.getUiSnapshot();
            juce::MouseWheelDetails horizWheel{};
            horizWheel.deltaX = 1.0f;
            horizWheel.deltaY = 0.0f;
            const auto pot0Pt = ed->panel().getPotRect(0).getCentre();
            const juce::Point<float> displayPt(339.0f, 197.0f);
            ed->panel().mouseWheelMove(makeMouse(pot0Pt, juce::ModifierKeys(), pot0Pt), horizWheel);
            ed->panel().mouseWheelMove(makeMouse(displayPt, juce::ModifierKeys(), displayPt), horizWheel);
            pumpOne();
            const auto snapAfterHoriz = proc.getUiSnapshot();
            check(snapAfterHoriz.pots[0] == snapBeforeHoriz.pots[0]
                  && snapAfterHoriz.hw.program == snapBeforeHoriz.hw.program
                  && snapAfterHoriz.getParamValue(pulseparams::ParamId::Cutoff)
                         == snapBeforeHoriz.getParamValue(pulseparams::ParamId::Cutoff)
                  && gestures.begins[cutIdx] == 0 && gestures.ends[cutIdx] == 0,
                  "Horizontal trackpad scroll (deltaY == 0) does not mutate pots, params, or patch");
        }

        // Regression: Master Output clamped drag does not spam redundant host updates
        {
            gestures.resetCounts();
            ed->panel().mouseDown(makeMouse(masterPt, juce::ModifierKeys::leftButtonModifier, masterPt));
            ed->panel().mouseDrag(makeMouse(masterPt.translated(0.0f, 250.0f), juce::ModifierKeys::leftButtonModifier, masterPt));
            const int changesAtFloor = gestures.changes[masterIdx];
            ed->panel().mouseDrag(makeMouse(masterPt.translated(0.0f, 280.0f), juce::ModifierKeys::leftButtonModifier, masterPt));
            ed->panel().mouseDrag(makeMouse(masterPt.translated(0.0f, 310.0f), juce::ModifierKeys::leftButtonModifier, masterPt));
            ed->panel().mouseUp(makeMouse(masterPt.translated(0.0f, 310.0f), juce::ModifierKeys::leftButtonModifier, masterPt));
            pumpOne();
            check(gestures.changes[masterIdx] == changesAtFloor && gestures.allClosed(),
                  "Clamped Master Output drag does not spam redundant host parameter notifications");
            // The screenshots render this processor next, so Master Output goes back to its default.
            auto* masterParam = proc.apvts().getParameter("master_gain");
            masterParam->setValueNotifyingHost(masterParam->getDefaultValue());
            pumpOne();
        }

        // Regression: concurrent host automation write while dragging keeps gestures strictly balanced
        {
            gestures.resetCounts();
            ed->panel().mouseDown(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt));
            if (auto* cutParam = proc.apvts().getParameter("cutoff")) {
                cutParam->setValue(0.2f);
            }
            pumpOne();
            ed->panel().mouseDrag(makeMouse(cutPt.translated(0.0f, -12.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
            ed->panel().mouseUp(makeMouse(cutPt.translated(0.0f, -12.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
            pumpOne();
            check(gestures.begins[cutIdx] == 1 && gestures.ends[cutIdx] == 1
                  && gestures.nestedBegins == 0 && gestures.unmatchedEnds == 0
                  && gestures.valueOutsideGesture == 0 && gestures.allClosed(),
                  "Concurrent host automation write during knob drag keeps gestures balanced 1:1");
        }
    }
    {
        GestureRecorder gestures(proc);
        const juce::ModifierKeys altClick(juce::ModifierKeys::altModifier | juce::ModifierKeys::leftButtonModifier);
        const auto cutPt = ed->panel().editorDeck().getControlRect(pulseparams::ParamId::Cutoff).getCentre();
        const auto masterPt = ed->panel().getMasterKnobRect().getCentre();
        for (const auto pt : { cutPt, masterPt }) {
            ed->panel().mouseDown(makeMouse(pt, altClick, pt));
            ed->panel().mouseDrag(makeMouse(pt.translated(0.0f, -40.0f), altClick, pt));
            ed->panel().mouseUp(makeMouse(pt.translated(0.0f, -40.0f), altClick, pt));
        }
        juce::PopupMenu::dismissAllActiveMenus();
        const int cutBegins = gestures.begins[paramIndexOf("cutoff")];
        const int masterBegins = gestures.begins[paramIndexOf("master_gain")];
        std::printf("Alt-click gestures: deck Cutoff %d, master knob %d\n", cutBegins, masterBegins);
        check(cutBegins == 0 && masterBegins == 0, "Alt-click opens the menu instead of dragging a knob");
    }
    {
        suite::AnalogUnisonStrip* strip = nullptr;
        for (auto* child : ed->panel().getChildren())
            if (auto* s = dynamic_cast<suite::AnalogUnisonStrip*>(child)) strip = s;
        juce::PopupMenu quick;
        if (strip != nullptr) strip->buildAnalogModeMenu(quick);
        int midiItem = 0;
        for (juce::PopupMenu::MenuItemIterator it(quick); it.next();)
            if (it.getItem().text == "Lock / MIDI CC...") midiItem = it.getItem().itemID;
        if (midiItem != 0) strip->applyAnalogModeMenuResult(midiItem);
        check(midiItem != 0 && juce::PopupMenu::dismissAllActiveMenus(), "ANALOG quick menu opens the Lock / MIDI CC menu");
    }

    // 4. Round-trip EVERY SINGLE ONE of the 72 parameters through uiSetParam + processBlock + snapshot + APVTS
    for (size_t i = 0; i < pulseparams::kParamCount; ++i) {
        const auto& s = pulseparams::allParams()[i];
        const int target = (s.defaultVal < s.maxVal) ? s.maxVal : s.minVal;
        proc.uiSetParam(s.id, target + 99); // Deliberately out-of-range to test clamping too
    }
    pumpOne();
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

    // 5. State persistence round-trip (v1.2+ state + dirty APVTS without processBlock + open editor sync)
    proc.uiSetParam(pulseparams::ParamId::Mod3Amount, 99);
    proc.uiSetParam(pulseparams::ParamId::ExtInLevel, 87);
    proc.uiSetParam(pulseparams::ParamId::GlobalMasterTune, 68);
    proc.setEditorExpanded(false);
    pumpOne();
    // Mutate an APVTS param directly WITHOUT running processBlock before getStateInformation!
    if (auto* cutP = proc.apvts().getParameter("cutoff")) {
        cutP->setValueNotifyingHost(cutP->convertTo0to1(117.0f));
    }

    juce::MemoryBlock stateBlob;
    proc.getStateInformation(stateBlob);
    check(stateBlob.getSize() > 32, "getStateInformation writes non-empty blob");

    OpenAmPulseProcessor proc2;
    proc2.prepareToPlay(48000.0, 256);
    std::unique_ptr<OpenAmPulseEditor> ed2(static_cast<OpenAmPulseEditor*>(proc2.createEditor()));
    check(ed2->panel().isEditorExpanded(), "Fresh editor starts expanded");
    proc2.setStateInformation(stateBlob.getData(), int(stateBlob.getSize()));
    const auto snap2 = proc2.getUiSnapshot();
    check(snap2.getParamValue(pulseparams::ParamId::Mod3Amount) == 99, "State restores Mod3Amount");
    check(snap2.getParamValue(pulseparams::ParamId::ExtInLevel) == 87, "State restores ExtInLevel");
    check(snap2.getParamValue(pulseparams::ParamId::GlobalMasterTune) == 68, "State restores GlobalMasterTune");
    check(snap2.getParamValue(pulseparams::ParamId::Cutoff) == 117, "State captures dirty APVTS edit without processBlock");
    check(snap2.globals.startupProgram == 40, "Editing GlobalMasterTune preserves startupProgram 40");
    check(!proc2.isEditorExpanded(), "State restores editorExpanded flag");
    ed2->panel().refreshSnapshot();
    check(!ed2->panel().isEditorExpanded(), "Open editor syncs collapsed state on refreshSnapshot after setStateInformation");
    ed2.reset();

    // 5b. v1.1.0 legacy state restore (XML with APVTS params ONLY, NO ccState / glb* properties)
    {
        auto legacyTree = proc2.apvts().copyState();
        legacyTree.removeProperty("ccState", nullptr);
        legacyTree.removeProperty("glbTune", nullptr);
        legacyTree.removeProperty("glbCtrlX", nullptr);
        legacyTree.removeProperty("glbMidiCh", nullptr);
        legacyTree.removeProperty("glbDevId", nullptr);
        legacyTree.removeProperty("editorExpanded", nullptr);
        juce::MemoryBlock legacyBlob;
        if (auto xml = legacyTree.createXml()) {
            juce::AudioProcessor::copyXmlToBinary(*xml, legacyBlob);
        }
        OpenAmPulseProcessor procLegacy;
        procLegacy.prepareToPlay(48000.0, 256);
        procLegacy.setStateInformation(legacyBlob.getData(), int(legacyBlob.getSize()));
        const auto snapLeg = procLegacy.getUiSnapshot();
        check(snapLeg.getParamValue(pulseparams::ParamId::Cutoff) == 117,
              "Legacy v1.1.0 state without ccState restores APVTS Cutoff into UiSnapshot");
        check(snapLeg.getParamValue(pulseparams::ParamId::GlobalMasterTune) == 68,
              "Legacy state without glbTune restores APVTS GlobalMasterTune into UiSnapshot");
        check(procLegacy.isEditorExpanded(), "Legacy state defaults editorExpanded to true");
    }

    // 6. Teardown safety while dragging a knob AND while async PopupMenu is open (no leaked gesture or orphan MenuWindow)
    {
        GestureRecorder destroyGestures(proc);
        const size_t cutIdx = paramIndexOf("cutoff");
        ed->setEditorExpanded(true);
        ed->setSize(pulseui::PulsePanel::kLogicalW, pulseui::PulsePanel::kExpandedH);
        ed->resized();
        const auto cutPt = ed->panel().editorDeck().getControlRect(pulseparams::ParamId::Cutoff).getCentre();
        ed->panel().mouseDown(makeMouse(cutPt, juce::ModifierKeys::leftButtonModifier, cutPt));
        ed->panel().mouseDrag(makeMouse(cutPt.translated(0.0f, -20.0f), juce::ModifierKeys::leftButtonModifier, cutPt));
        check(destroyGestures.depth[cutIdx] == 1, "Mid-drag destruction starts with open gesture");
        ed->panel().showPatchBrowserMenu();
        ed.reset();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
        check(destroyGestures.depth[cutIdx] == 0 && destroyGestures.begins[cutIdx] == 1
              && destroyGestures.ends[cutIdx] == 1 && destroyGestures.unmatchedEnds == 0
              && destroyGestures.nestedBegins == 0 && destroyGestures.allClosed(),
              "Panel destruction mid-drag closes active automation gesture 1:1");
        check(!juce::PopupMenu::dismissAllActiveMenus(), "Editor teardown dismisses open PopupMenu cleanly");
    }

    // 7. Phase 0-3 Suite Regression Checks: clean v2 state separation, MidiOutFramer, PostFx default bypass,
    //    QWERTY default OFF, Undo/Redo, A/B compare, and PatchBrowser/ExtendedSettings overlays.
    {
        juce::MemoryBlock v2Blob;
        proc.getStateInformation(v2Blob);
        auto v2Xml = juce::AudioProcessor::getXmlFromBinary(v2Blob.getData(), int(v2Blob.getSize()));
        check(v2Xml != nullptr && v2Xml->hasTagName("OpenPulseState"),
              "Phase 0: State serializes clean v2 <OpenPulseState> wrapper");
        if (v2Xml != nullptr) {
            auto* paramsChild = v2Xml->getChildByName("PARAMS");
            check(paramsChild != nullptr, "Phase 0: <OpenPulseState> contains clean <PARAMS> child");
            if (paramsChild != nullptr) {
                check(!paramsChild->hasAttribute("ccState")
                      && !paramsChild->hasAttribute("nvram")
                      && !paramsChild->hasAttribute("romPath")
                      && !paramsChild->hasAttribute("editorExpanded"),
                      "Phase 0: Non-parameter metadata separated cleanly from APVTS <PARAMS>");
            }
        }
        check(!proc.apvts().state.hasProperty("ccState")
              && !proc.apvts().state.hasProperty("nvram")
              && !proc.apvts().state.hasProperty("romPath"),
              "Phase 0: apvts().state remains free of non-parameter properties");

        // PostFxRack must default bypassed for authentic hardware playback
        OpenAmPulseProcessor freshProc;
        freshProc.prepareToPlay(48000.0, 256);
        check(!freshProc.getExtendedSettings().rt.postFx.enabled,
              "Phase 3: Optional PostFxRack defaults to bypassed");

        // MidiOutFramer split SysEx + interleaved realtime + 3-byte CC
        suite::MidiOutFramer<> framer;
        juce::MidiBuffer outMidi;
        const uint8_t stream[] = { 0xF0, 0x3E, 0x0B, 0xF8, 0x00, 0x20, 0x7F, 0xF7, 0xB0, 0x32, 0x55 };
        for (uint8_t b : stream) framer.pushByteToMidiBuffer(b, 0, outMidi);
        int syxCount = 0, rtCount = 0, ccCount = 0;
        for (const auto meta : outMidi) {
            const auto msg = meta.getMessage();
            if (msg.isSysEx() && msg.getRawDataSize() == 7) ++syxCount;
            else if (msg.isMidiClock()) ++rtCount;
            else if (msg.isController() && msg.getControllerNumber() == 50 && msg.getControllerValue() == 85) ++ccCount;
        }
        check(syxCount == 1 && rtCount == 1 && ccCount == 1,
              "Phase 0: MidiOutFramer frames split SysEx + interleaved clock + CC cleanly");

        // QWERTY capture defaults OFF in plugin formats, overlays open/close cleanly
        std::unique_ptr<OpenAmPulseEditor> edSuite(static_cast<OpenAmPulseEditor*>(freshProc.createEditor()));
        check(edSuite != nullptr && !edSuite->getWantsKeyboardFocus(),
              "Phase 1: QWERTY keyboard capture defaults OFF in plugin editor");
        if (edSuite) {
            edSuite->setSize(1200, 1050);
            edSuite->setBrowserOverlayVisible(true);
            edSuite->setBrowserOverlayVisible(false);
            edSuite->setSettingsOverlayVisible(true);
            edSuite->setSettingsOverlayVisible(false);
        }

        // Undo / Redo + A/B Compare
        freshProc.uiSetParam(pulseparams::ParamId::Cutoff, 42);
        freshProc.pushUndoSnapshot("Cut 42");
        freshProc.uiSetParam(pulseparams::ParamId::Cutoff, 110);
        freshProc.pushUndoSnapshot("Cut 110");
        check(freshProc.canUndo(), "Phase 1: Undo stack records snapshots");
        freshProc.performUndo();
        check(freshProc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 42,
              "Phase 1: Undo restores prior Cutoff value");
        freshProc.performRedo();
        check(freshProc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 110,
              "Phase 1: Redo restores Cutoff value");
        freshProc.selectAbSlot(1);
        freshProc.uiSetParam(pulseparams::ParamId::Cutoff, 30);
        freshProc.selectAbSlot(0);
        check(freshProc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 110,
              "Phase 1: A/B Compare restores Slot A Cutoff");

        // Regression: lockMasterSection preserves master volume & limiter across setStateInformation()
        juce::MemoryBlock stateV2;
        freshProc.getStateInformation(stateV2);
        auto lockExt = freshProc.getExtendedSettings();
        lockExt.rt.lockMasterSection = true;
        lockExt.rt.masterVolumeDb = -4.5f;
        lockExt.rt.limiterMode = 2;
        freshProc.applyExtendedSettings(lockExt);
        if (auto* mg = freshProc.apvts().getParameter("master_gain"))
            mg->setValueNotifyingHost(0.36f);
        freshProc.setStateInformation(stateV2.getData(), static_cast<int>(stateV2.getSize()));
        const auto afterExt = freshProc.getExtendedSettings();
        const float lockedGain = freshProc.apvts().getParameter("master_gain") != nullptr
                                     ? freshProc.apvts().getParameter("master_gain")->getValue()
                                     : 0.0f;
        check(afterExt.rt.lockMasterSection
                  && std::fabs(afterExt.rt.masterVolumeDb - (-4.5f)) < 0.01f
                  && afterExt.rt.limiterMode == 2
                  && std::fabs(lockedGain - 0.36f) < 0.01f,
              "Regression: lockMasterSection preserves master volume & limiter across setStateInformation()");

        // Regression: pastePatchFromClipboard preserves locked master_gain & locked parameters
        if (auto* mg = freshProc.apvts().getParameter("master_gain")) mg->setValueNotifyingHost(0.90f);
        freshProc.uiSetParam(pulseparams::ParamId::Cutoff, 30);
        freshProc.copyPatchToClipboard();
        if (auto* mg = freshProc.apvts().getParameter("master_gain")) mg->setValueNotifyingHost(0.24f);
        freshProc.uiSetParam(pulseparams::ParamId::Cutoff, 95);
        freshProc.midiCc().setLocked("cutoff", true);
        freshProc.pastePatchFromClipboard();
        const float pasteGain = freshProc.apvts().getParameter("master_gain") != nullptr
                                    ? freshProc.apvts().getParameter("master_gain")->getValue()
                                    : 0.0f;
        check(std::fabs(pasteGain - 0.24f) < 0.01f
                  && freshProc.getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 95,
              "Regression: pastePatchFromClipboard preserves locked master_gain and locked cutoff");
        freshProc.midiCc().setLocked("cutoff", false);

        suite::SafetyLimiter softClip;
        softClip.prepare(48000.0);
        softClip.setMode(suite::SafetyLimiter::Mode::SoftClip);
        float maxDiff = 0.0f;
        float maxLoud = 0.0f;
        for (const float amp : { 0.5012f, 1.9953f }) { // -6 and +6 dBFS
            std::vector<float> sine(4800);
            for (size_t i = 0; i < sine.size(); ++i)
                sine[i] = amp * float(std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * double(i) / 48000.0));
            auto out = sine;
            softClip.process(out.data(), out.data(), int(out.size()));
            for (size_t i = 0; i < out.size(); ++i) {
                if (amp < 1.0f) maxDiff = std::max(maxDiff, std::fabs(out[i] - sine[i]));
                else maxLoud = std::max(maxLoud, std::fabs(out[i]));
            }
        }
        std::printf("SoftClip: -6 dBFS max change %.6f, +6 dBFS peak %.6f\n", maxDiff, maxLoud);
        check(maxDiff == 0.0f && maxLoud <= std::pow(10.0f, -0.3f / 20.0f) + 1.0e-6f,
              "SoftClip is transparent at -6 dBFS and stays at the ceiling at +6 dBFS");

        check(suite::LastSessionState::isPluginHelperProcessName("auvaltool")
                  && suite::LastSessionState::isPluginHelperProcessName("pluginval")
                  && suite::LastSessionState::isPluginHelperProcessName("vst3plugintesthost")
                  && suite::LastSessionState::isPluginHelperProcessName("python")
                  && suite::LastSessionState::isPluginHelperProcessName("python3")
                  && suite::LastSessionState::isPluginHelperProcessName("python3.12")
                  && suite::LastSessionState::isPluginHelperProcessName("pythonw")
                  && !suite::LastSessionState::isPluginHelperProcessName("reaper"),
              "Validators, test hosts, and python helpers do not write the last-session file");
#if JUCE_MAC
        suite::LastSessionState settingsProbe(freshProc, "OpenAM-Pulse");
        check(settingsProbe.standaloneSettingsFile() == juce::File("~/Library/Application Support/OpenAM-Pulse.settings"),
              "Crash recovery checks the settings file the Standalone writes");
#endif

        suite::ExtendedSettingsDialog::Callbacks editorCb;
        editorCb.onSaveDefaults = [] {};
        suite::ExtendedSettingsDialog settingsDlg(freshProc.getExtendedSettings(), &freshProc.midiCc(), &freshProc.mtsClient(),
                                                  freshProc.buildHardwareRomInfo(), std::move(editorCb));
        int deadButtons = 0;
        std::function<void(juce::Component&)> countDeadButtons = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* tb = dynamic_cast<juce::TextButton*>(child)) {
                    const juce::StringArray deadLabels{ "Load Scala (.scl)...", "Load Keyboard Map (.kbm)...", "Load AnaMark (.tun)...",
                                                        "Reset to 12-TET", "Save CC Profile", "Load CC Profile" };
                    if (deadLabels.contains(tb->getButtonText())) ++deadButtons;
                }
                countDeadButtons(*child);
            }
        };
        for (auto* child : settingsDlg.getChildren()) {
            if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(child)) {
                for (int t = 0; t < tabs->getNumTabs(); ++t) {
                    tabs->setCurrentTabIndex(t);
                    countDeadButtons(*tabs);
                }
            }
        }
        std::printf("Extended Settings: %d buttons without a callback\n", deadButtons);
        check(deadButtons == 0, "Extended Settings shows no button whose callback is empty");

        juce::MemoryBlock tuneState;
        freshProc.getStateInformation(tuneState);
        auto tuneXml = juce::AudioProcessor::getXmlFromBinary(tuneState.getData(), (int) tuneState.getSize());
        const int masterTune = tuneXml->getChildByName("PARAMS")->getChildByAttribute("id", "glb_tune")->getIntAttribute("value");
        tuneXml->setAttribute("glbTune", masterTune == 74 ? 64 : 74);
        juce::AudioProcessor::copyXmlToBinary(*tuneXml, tuneState);
        freshProc.setStateInformation(tuneState.getData(), (int) tuneState.getSize());
        freshProc.getStateInformation(tuneState);
        tuneXml = juce::AudioProcessor::getXmlFromBinary(tuneState.getData(), (int) tuneState.getSize());
        std::printf("Global tune: glb_tune %d, glbTune %d after restoring a stale glbTune\n", masterTune, tuneXml->getIntAttribute("glbTune"));
        check(tuneXml->getIntAttribute("glbTune") == masterTune, "Master Tune wins over a stale saved glbTune");
    }

    // 8. Alan M Bank A startup stepping, hardware bank access, clearing triggers, and v2 state compatibility
    {
        auto pumpProc = [&](OpenAmPulseProcessor& p, int blocks, const juce::MidiBuffer* firstMidi = nullptr) {
            for (int b = 0; b < blocks; ++b) {
                buf.clear();
                midi.clear();
                if (b == 0 && firstMidi != nullptr) midi = *firstMidi;
                p.processBlock(buf, midi);
            }
        };

        OpenAmPulseProcessor navProc;
        navProc.prepareToPlay(48000.0, 256);
        const auto* alanRec = navProc.patchManager().findByUri("alan_m_bank_a::01");
        const auto* userRec = navProc.patchManager().findByUri("hw_user_ram::01");
        const auto* factRec = navProc.patchManager().findByUri("factory_rom::41");
        check(alanRec != nullptr && alanRec->name == "BA AlwaysMono", "PatchBankManager exposes alan_m_bank_a::01");
        check(userRec != nullptr && userRec->name == "P01 - USER RAM", "hw_user_ram::01 keeps USER RAM label");
        check(factRec != nullptr && factRec->name == "P41 - Factory ROM", "factory_rom::41 remains accessible");

        navProc.stepPatch(-1);
        check(navProc.activeBundledSlot() == 39 && navProc.getActivePatchDisplayName() == "P40 - PLK Wrath",
              "stepPatch(-1) wraps from slot 0 to 39");
        navProc.stepPatch(1);
        check(navProc.activeBundledSlot() == 0 && navProc.getActivePatchDisplayName() == "P01 - BA AlwaysMono",
              "stepPatch(+1) wraps from slot 39 to 0");
        navProc.stepPatch(1);
        pumpProc(navProc, 24);
        check(navProc.activeBundledSlot() == 1 && navProc.getActivePatchDisplayName() == "P02 - BA Bass Sink",
              "stepPatch(+1) to slot 1 stays active after SNDP finishes arriving");

        juce::MemoryBlock bundledV2;
        navProc.getStateInformation(bundledV2);
        auto bundledXml = juce::AudioProcessor::getXmlFromBinary(bundledV2.getData(), int(bundledV2.getSize()));
        check(bundledXml != nullptr && bundledXml->getIntAttribute("activeBundledSlot", -1) == 1,
              "v2 state records activeBundledSlot when a bundled patch is active");

        if (factRec != nullptr)
            check(navProc.loadPatchRecord(*factRec), "loadPatchRecord loads factory_rom::41");
        check(navProc.activeBundledSlot() == -1 && navProc.getActivePatchDisplayName() == "P41 - Factory ROM",
              "Loading factory_rom::41 clears activeBundledSlot and shows P41");
        navProc.stepPatch(-1);
        check(navProc.activeBundledSlot() == -1 && navProc.getActivePatchDisplayName() == "P40 - USER RAM",
              "stepPatch(-1) in hardware mode steps P41 -> P40 USER RAM");
        if (userRec != nullptr)
            check(navProc.loadPatchRecord(*userRec), "loadPatchRecord loads hw_user_ram::01");
        check(navProc.activeBundledSlot() == -1 && navProc.getActivePatchDisplayName() == "P01 - USER RAM",
              "Loading hw_user_ram::01 stays in User RAM (not Alan M Bank A)");

        navProc.setCurrentProgram(0);
        check(navProc.activeBundledSlot() == 0 && navProc.getActivePatchDisplayName() == "P01 - BA AlwaysMono",
              "setCurrentProgram(0) loads Alan M Bank A slot 0");
        juce::MidiBuffer pcMidi;
        pcMidi.addEvent(juce::MidiMessage::programChange(1, 41), 0);
        pumpProc(navProc, 8, &pcMidi);
        check(navProc.activeBundledSlot() == -1, "Incoming MIDI Program Change clears activeBundledSlot");

        navProc.setCurrentProgram(2);
        navProc.initPatch();
        check(navProc.activeBundledSlot() == -1, "initPatch clears activeBundledSlot");

        navProc.setCurrentProgram(40);
        pumpProc(navProc, 32); // Drain queued SNDP + 72 initPatch CCs before PC 40 settles on hardware.
        juce::MemoryBlock preChangeV2;
        navProc.getStateInformation(preChangeV2);
        auto preXml = juce::AudioProcessor::getXmlFromBinary(preChangeV2.getData(), int(preChangeV2.getSize()));
        check(preXml != nullptr && !preXml->hasAttribute("activeBundledSlot")
                  && preXml->getIntAttribute("program", -1) == 40,
              "v2 state omits activeBundledSlot and captures program 40 when on a hardware program");

        OpenAmPulseProcessor restoredProc;
        restoredProc.prepareToPlay(48000.0, 256);
        restoredProc.stepPatch(5); // Queued bundled SNDP must be cleared by setStateInformation
        restoredProc.setStateInformation(preChangeV2.getData(), int(preChangeV2.getSize()));
        pumpProc(restoredProc, 12);
        check(restoredProc.activeBundledSlot() == -1
                  && restoredProc.getActivePatchDisplayName() == "P41 - Factory ROM",
              "Pre-change v2 state without activeBundledSlot overrides startup back to hardware P41");

        if (preXml != nullptr) {
            preXml->setAttribute("program", 0);
            juce::MemoryBlock preUserRamV2;
            juce::AudioProcessor::copyXmlToBinary(*preXml, preUserRamV2);
            restoredProc.setStateInformation(preUserRamV2.getData(), int(preUserRamV2.getSize()));
            pumpProc(restoredProc, 12);
            check(restoredProc.activeBundledSlot() == -1
                      && restoredProc.getActivePatchDisplayName() == "P01 - USER RAM",
                  "Pre-change v2 state on program 0 restores User RAM (not Alan M Bank A)");
        }

        restoredProc.setStateInformation(bundledV2.getData(), int(bundledV2.getSize()));
        pumpProc(restoredProc, 12);
        check(restoredProc.activeBundledSlot() == 1
                  && restoredProc.getActivePatchDisplayName() == "P02 - BA Bass Sink",
              "v2 state with activeBundledSlot restores bundled slot cleanly");
    }

    // 9. Stuck notes (needs the ROM in roms/ under the working directory)
    {
        OpenAmPulseProcessor sp;
        sp.prepareToPlay(48000.0, 512);
        juce::AudioBuffer<float> sb(2, 512);
        auto render = [&](int noteOn, int noteOff) {
            juce::MidiBuffer m;
            if (noteOn >= 0) m.addEvent(juce::MidiMessage::noteOn(1, noteOn, (juce::uint8) 100), 10);
            if (noteOff >= 0) m.addEvent(juce::MidiMessage::noteOff(1, noteOff), 10);
            sb.clear();
            sp.processBlock(sb, m);
            std::this_thread::sleep_for(std::chrono::microseconds(200)); // audio callback pacing
            return sb.getMagnitude(0, 512);
        };
        auto releaseTailPeak = [&] {
            float tail = 0.0f;
            for (int b = 0; b < 200; ++b) {
                const float pk = render(-1, -1);
                if (b >= 150) tail = std::max(tail, pk);
            }
            return tail;
        };
        if (sp.getUiSnapshot().hw.romLoaded) {
            // The host saves state on the message thread while notes play, so some blocks miss hwMutex_
            std::atomic<bool> stop{ false };
            std::thread saver([&] {
                while (!stop.load()) {
                    juce::MemoryBlock mb;
                    sp.getStateInformation(mb);
                }
            });
            for (int i = 0; i < 100; ++i) {
                render(60 + i % 5, -1);
                render(-1, 60 + i % 5);
            }
            stop = true;
            saver.join();
            const float tail = releaseTailPeak();
            std::printf("Stuck notes: tail peak after 100 notes during state saves %.6f\n", tail);
            check(tail < 1.0e-4f, "Notes played during host state saves are released");

            render(60, -1);
            juce::MidiBuffer offMidi;
            offMidi.addEvent(juce::MidiMessage::noteOff(1, 60), 10);
            sb.clear();
            sp.processBlockBypassed(sb, offMidi);
            const float bypassTail = releaseTailPeak();
            std::printf("Stuck notes: tail peak after a note-off during host bypass %.6f\n", bypassTail);
            check(bypassTail < 1.0e-4f, "A note-off sent during host bypass releases the note");

            // A VST3 host can send MIDI in a zero-sample call.
            render(60, -1);
            juce::AudioBuffer<float> emptyBuf(2, 0);
            juce::MidiBuffer zeroOff;
            zeroOff.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
            sp.processBlock(emptyBuf, zeroOff);
            const float zeroBlockTail = releaseTailPeak();
            std::printf("Stuck notes: tail peak after a note-off in a zero-sample block %.6f\n", zeroBlockTail);
            check(zeroBlockTail < 1.0e-4f, "A note-off in a zero-sample block releases the note");

            juce::MidiBuffer pedalMidi;
            pedalMidi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
            pedalMidi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100), 10);
            sb.clear();
            sp.processBlock(sb, pedalMidi);
            render(-1, 60);
            pedalMidi.clear();
            pedalMidi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 63), 0);
            sb.clear();
            sp.processBlock(sb, pedalMidi);
            const float pedalTail = releaseTailPeak();
            std::printf("Stuck notes: tail peak after sustain up with value 63 %.6f\n", pedalTail);
            check(pedalTail < 1.0e-4f, "Sustain values 0 to 63 release the pedal");

            // Auto-Audition plays a note on a patch-list click; it must end, also when the editor closes first
            for (const bool closeEditorEarly : { false, true }) {
                std::unique_ptr<OpenAmPulseEditor> aed(static_cast<OpenAmPulseEditor*>(sp.createEditor()));
                aed->setBrowserOverlayVisible(true);
                juce::TextButton* auditionBtn = nullptr;
                juce::ListBox* patchList = nullptr;
                std::function<void(juce::Component&)> findBrowserParts = [&](juce::Component& c) {
                    for (auto* child : c.getChildren()) {
                        if (auto* tb = dynamic_cast<juce::TextButton*>(child); tb != nullptr && tb->getButtonText() == "Audition")
                            auditionBtn = tb;
                        if (auto* lb = dynamic_cast<juce::ListBox*>(child); lb != nullptr && lb->getName() == "Patches")
                            patchList = lb;
                        findBrowserParts(*child);
                    }
                };
                findBrowserParts(*aed);
                check(auditionBtn != nullptr && patchList != nullptr, "Patch browser has Auto-Audition and a patch list");
                if (auditionBtn == nullptr || patchList == nullptr) continue;
                auditionBtn->setToggleState(true, juce::dontSendNotification);
                const auto now = juce::Time::getCurrentTime();
                patchList->getListBoxModel()->listBoxItemClicked(0, juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                    { 40.0f, 5.0f }, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, patchList, patchList, now, { 40.0f, 5.0f }, now, 1, false));
                float auditionPeak = 0.0f;
                for (int b = 0; b < 20; ++b) auditionPeak = std::max(auditionPeak, render(-1, -1));
                if (closeEditorEarly) aed.reset();
                juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
                const float auditionTail = releaseTailPeak();
                std::printf("Stuck notes: Auto-Audition peak %.6f, tail peak %.6f (editor closed early %d)\n", auditionPeak, auditionTail, closeEditorEarly);
                check(auditionPeak > 0.01f && auditionTail < 1.0e-4f, "Auto-Audition releases its note");
            }
        } else {
            std::printf("Stuck-note checks skipped: no ROM in roms/\n");
        }
    }

    // 10. Analog Unison APVTS defaults, legacy state recall, and finite stereo DSP
    {
        auto uProc = std::make_unique<OpenAmPulseProcessor>();
        uProc->prepareToPlay(48000.0, 256);
        check(uProc->apvts().getRawParameterValue(suite::kParamUnisonOn)->load() < 0.5f
              && juce::roundToInt(uProc->apvts().getRawParameterValue(suite::kParamUnisonModel)->load()) == 1
              && juce::roundToInt(uProc->apvts().getRawParameterValue(suite::kParamUnisonVoices)->load()) == 4,
              "Analog Unison: default state is Off, Analog 60%, 4 voices");

        if (auto* p = uProc->apvts().getParameter(suite::kParamUnisonOn)) p->setValueNotifyingHost(1.0f);
        if (auto* p = uProc->apvts().getParameter(suite::kParamUnisonVoices)) p->setValueNotifyingHost(p->convertTo0to1(8.0f));
        juce::AudioBuffer<float> uBuf(2, 256);
        juce::MidiBuffer uMidi;
        uMidi.addEvent(juce::MidiMessage::noteOn(1, 48, uint8_t(108)), 0);
        uProc->processBlock(uBuf, uMidi);
        bool uFinite = true;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 256; ++i)
                if (!std::isfinite(uBuf.getSample(c, i))) uFinite = false;
        check(uFinite, "Analog Unison: 8-voice processing produces finite stereo audio");

        // 24-voice polyphonic chord verification through OpenAmPulseProcessor
        {
            auto polyProc = std::make_unique<OpenAmPulseProcessor>();
            polyProc->prepareToPlay(48000.0, 256);
            juce::AudioBuffer<float> pBuf(2, 256);
            juce::MidiBuffer pMidi;
            for (int i = 0; i < pulse::PulseRack::kRackBoards; ++i)
                pMidi.addEvent(juce::MidiMessage::noteOn(1, 36 + i, uint8_t(100)), 0);
            pBuf.clear();
            polyProc->processBlock(pBuf, pMidi);
            check(polyProc->getUiSnapshot().activeVoices == pulse::PulseRack::kRackBoards,
                  "24-note chord engages all 24 rack voices in UiSnapshot");
            pMidi.clear();
            for (int i = 0; i < pulse::PulseRack::kRackBoards; ++i)
                pMidi.addEvent(juce::MidiMessage::noteOff(1, 36 + i), 0);
            pBuf.clear();
            polyProc->processBlock(pBuf, pMidi);
            for (int b = 0; b < 60; ++b) {
                pBuf.clear();
                pMidi.clear();
                polyProc->processBlock(pBuf, pMidi);
            }
            check(polyProc->getUiSnapshot().activeVoices == 0 || !polyProc->getUiSnapshot().hw.gateActive,
                  "24-note chord releases all gates cleanly");
        }

        juce::MemoryBlock legacyBlob;
        uProc->getStateInformation(legacyBlob);
        if (auto lXml = juce::AudioProcessor::getXmlFromBinary(legacyBlob.getData(), int(legacyBlob.getSize()))) {
            if (auto* pXml = lXml->getChildByName(uProc->apvts().state.getType())) {
                for (int i = pXml->getNumChildElements() - 1; i >= 0; --i) {
                    if (pXml->getChildElement(i)->getStringAttribute("id").startsWith("openam_unison_"))
                        pXml->removeChildElement(pXml->getChildElement(i), true);
                }
            }
            juce::MemoryBlock stripped;
            juce::AudioProcessor::copyXmlToBinary(*lXml, stripped);
            uProc->setStateInformation(stripped.getData(), int(stripped.getSize()));
            check(uProc->apvts().getRawParameterValue(suite::kParamUnisonOn)->load() < 0.5f
                  && juce::roundToInt(uProc->apvts().getRawParameterValue(suite::kParamUnisonModel)->load()) == 1,
                  "Analog Unison: legacy state without openam_unison_* recalls cleanly as Off / Analog 60%");
        }
    }

    // 10b. Interactive MIDI Learn: arm, ignore CC 120/121/123, capture CC 64 even with sustainInverted,
    //      capture normal CC + Analog Unison CC with immediate apply, flushHostNotification, unlearn, and Esc banner cancel.
    {
        auto lp = std::make_unique<OpenAmPulseProcessor>();
        lp->prepareToPlay(48000.0, 256);
        lp->uiSetParam(pulseparams::ParamId::Cutoff, 60);
        juce::AudioBuffer<float> lb(2, 256);
        juce::MidiBuffer lm;
        lp->processBlock(lb, lm);

        auto savedExt = lp->getExtendedSettings();
        auto invExt = savedExt;
        invExt.rt.sustainInverted = true;
        lp->applyExtendedSettings(invExt);

        std::unique_ptr<OpenAmPulseEditor> edLearn(static_cast<OpenAmPulseEditor*>(lp->createEditor()));
        auto* cutParam = lp->apvts().getParameter("cutoff");
        const int baseChildren = edLearn->getNumChildComponents();
        lp->midiCc().startLearn("cutoff", edLearn.get());
        const bool armedOk = lp->midiCc().isLearning("cutoff")
                             && cutParam != nullptr
                             && lp->midiCc().learningDisplayName() == cutParam->getName(64)
                             && edLearn->getNumChildComponents() == baseChildren + 1;

        juce::MidiBuffer modeMsgs;
        modeMsgs.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
        modeMsgs.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 1);
        modeMsgs.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 2);
        lp->processBlock(lb, modeMsgs);
        const bool ignoredModeMsgs = lp->midiCc().isLearning("cutoff")
                                     && lp->midiCc().assignment("cutoff") == -1;

        juce::MidiBuffer learnCc64;
        learnCc64.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
        lp->processBlock(lb, learnCc64);
        const bool learnedCc64 = !lp->midiCc().isLearning()
                                 && lp->midiCc().assignment("cutoff") == 64
                                 && lp->midiCc().hasMapping(64)
                                 && lp->getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 127
                                 && lp->midiCc().flushHostNotification()
                                 && !lp->midiCc().flushHostNotification();

        lp->midiCc().startLearn("cutoff", edLearn.get());
        juce::MidiBuffer learnCc74;
        learnCc74.addEvent(juce::MidiMessage::controllerEvent(1, 74, 0), 0);
        lp->processBlock(lb, learnCc74);
        const bool learnedCc74 = !lp->midiCc().isLearning()
                                 && lp->midiCc().assignment("cutoff") == 74
                                 && lp->midiCc().hasMapping(74)
                                 && lp->getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 0
                                 && lp->midiCc().flushHostNotification()
                                 && !lp->midiCc().hasMapping(64);

        lp->midiCc().assignCc("cutoff", -1);
        lm.clear();
        lp->processBlock(lb, lm);
        const bool unlearnedOk = lp->midiCc().assignment("cutoff") == -1
                                 && !lp->midiCc().hasMapping(74)
                                 && lp->getUiSnapshot().getParamValue(pulseparams::ParamId::Cutoff) == 60;

        lp->midiCc().startLearn(suite::kParamUnisonDetune, edLearn.get());
        juce::MidiBuffer learnCc75;
        learnCc75.addEvent(juce::MidiMessage::controllerEvent(1, 75, 127), 0);
        lp->processBlock(lb, learnCc75);
        const bool unisonLearnOk = !lp->midiCc().isLearning()
                                   && lp->midiCc().assignment(suite::kParamUnisonDetune) == 75
                                   && lp->midiCc().valueFor(suite::kParamUnisonDetune) > 49.0f;
        lp->midiCc().assignCc(suite::kParamUnisonDetune, -1);

        lp->midiCc().startLearn("cutoff", edLearn.get());
        const bool escHandled = edLearn->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        const bool cancelledOk = escHandled
                                 && !lp->midiCc().isLearning()
                                 && edLearn->getNumChildComponents() == baseChildren;

        lp->applyExtendedSettings(savedExt);
        check(armedOk && ignoredModeMsgs && learnedCc64 && learnedCc74
                  && unlearnedOk && unisonLearnOk && cancelledOk,
              "MIDI Learn ignores CC 120/121/123, captures CC 64/74 and Analog Unison CC with immediate apply, flushHostNotification, unlearn, and Esc banner cancel");
    }

    // SUITE-022: the longest REL 127 release through the Post-FX delay and reverb at their maximums ends within the tail.
    {
        OpenAmPulseProcessor tp;
        tp.setPlayConfigDetails(0, 2, 48000.0, 512);
        tp.prepareToPlay(48000.0, 512);
        if (!tp.getUiSnapshot().hw.romLoaded) {
            std::printf("Tail: skipped without a ROM\n");
        } else {
            juce::MemoryBlock savedState;
            tp.getStateInformation(savedState);
            const auto savedExt = tp.getExtendedSettings();
            // At 30 BPM the half-note delay clamps to its 1.9 s maximum.
            struct SlowTempo final : juce::AudioPlayHead {
                juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm(30.0); return p; }
            } slowTempo;
            tp.setPlayHead(&slowTempo);
            juce::AudioBuffer<float> b(2, 512);
            // Renders up to maxSecs and returns the last time the output reaches `level`.
            // With stopAfterQuiet > 0 it stops once the output stays below `level` that long.
            auto render = [&](const std::vector<juce::MidiMessage>& events, double maxSecs, float level, float* peak,
                              double stopAfterQuiet) {
                double lastLoud = -1.0;
                const int blocks = int(std::ceil(maxSecs * 48000.0 / 512.0));
                for (int i = 0; i < blocks; ++i) {
                    b.clear();
                    juce::MidiBuffer m;
                    if (i == 0) for (const auto& e : events) m.addEvent(e, 0);
                    tp.processBlock(b, m);
                    for (int s = 0; s < 512; ++s) {
                        const float x = std::max(std::abs(b.getSample(0, s)), std::abs(b.getSample(1, s)));
                        if (peak != nullptr) *peak = std::max(*peak, x);
                        if (x >= level) lastLoud = (i * 512 + s + 1) / 48000.0;
                    }
                    if (stopAfterQuiet > 0.0 && (i + 1) * 512 / 48000.0 - std::max(lastLoud, 0.0) > stopAfterQuiet) break;
                }
                return lastLoud;
            };
            tp.uiSwitchFirmware(false);
            render({}, 2.0, 2.0f, nullptr, 0.0);
            tp.uiSelectProgram(40);
            // One saw through the open filter with no modulation; ENV 2 (the VCA) at A 0, S 127.
            // KEY -64 on the lowest note gives the longest release (KEY +63 on the highest note gives the same).
            auto playLowestNote = [&](int release, float* heldPeak) {
                std::vector<juce::MidiMessage> cc;
                for (const auto& [num, val] : std::initializer_list<std::pair<int, int>>{
                         { 34, 1 }, { 45, 127 }, { 46, 0 }, { 47, 0 }, { 48, 0 }, { 49, 0 }, { 50, 127 }, { 56, 0 },
                         { 52, 64 }, { 55, 64 }, { 57, 127 }, { 58, 64 }, { 61, 64 }, { 108, 0 }, { 111, 0 }, { 114, 0 },
                         { 117, 0 }, { 102, 0 }, { 5, 0 }, { 18, 0 }, { 19, 0 }, { 20, 127 }, { 21, release }, { 30, 0 },
                         { 31, 0 } })
                    cc.push_back(juce::MidiMessage::controllerEvent(1, num, val));
                render(cc, 0.5, 2.0f, nullptr, 0.0);
                render({ juce::MidiMessage::noteOn(1, 0, uint8_t(127)) }, 2.0, 2.0f, heldPeak, 0.0);
            };
            float peak = 0.0f;
            playLowestNote(127, &peak);
            const double release = render({ juce::MidiMessage::noteOff(1, 0) }, 300.0, peak * 1.0e-3f, nullptr, 5.0);
            auto ext = savedExt;
            auto& fx = ext.rt.postFx;
            fx.enabled = fx.delayOn = fx.delaySync = fx.reverbOn = true;
            fx.delayDiv = 5;
            fx.delayFeedback = 0.88f;
            fx.reverbSize = 0.95f;
            fx.delayDamp = fx.reverbDamp = 0.0f;
            fx.delayMix = fx.reverbMix = 1.0f;
            tp.applyExtendedSettings(ext);
            float outPeak = 0.0f;
            playLowestNote(127, &outPeak);
            // The output's peak while the note is held stands for 0 dBFS, so -60 dBFS is 60 dB below it.
            const double ring = render({ juce::MidiMessage::noteOff(1, 0) }, 300.0, outPeak * 1.0e-3f, nullptr, 5.0);
            const double tail = tp.getTailLengthSeconds();
            std::printf("Tail: REL 127 falls 60 dB in %.1f s; with the delay and reverb at maximum the output peaks at %.1f dBFS "
                        "and stays 60 dB below that from %.1f s after note-off; tail %.0f s\n",
                        release, double(juce::Decibels::gainToDecibels(outPeak)), ring, tail);
            check(release > 0.0 && ring > 0.0 && ring < tail,
                  "The longest REL 127 release through the Post-FX delay and reverb ends within the tail");
            tp.setPlayHead(nullptr);
            tp.applyExtendedSettings(savedExt);
            tp.setStateInformation(savedState.getData(), int(savedState.getSize()));
        }
    }

    std::printf("UI Invariants summary: %s (%d failures)\n", fails == 0 ? "ALL PASSED" : "FAILED", fails);
    return fails;
}

} // namespace

int main(int argc, char** argv) {
#if JUCE_LINUX
    juce::JUCEApplicationBase::createInstance = []() -> juce::JUCEApplicationBase* { return nullptr; };
#endif
    juce::ScopedJuceInitialiser_GUI gui;

    bool testUiOnly = false;
    bool demoSingle = false;
    juce::String outPath = "docs/screenshots/preview.png";
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--test-ui") == 0 || std::strcmp(argv[i], "--verify-ui") == 0) {
            testUiOnly = true;
            continue;
        }
        if (std::strcmp(argv[i], "--demo-single") == 0 && i + 1 < argc) {
            demoSingle = true;
            outPath = juce::String(argv[++i]);
            continue;
        }
        outPath = juce::String(argv[i]);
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

    if (demoSingle) {
        const auto s1 = makePreviewSnapshot(false);
        return renderPng(outPath, &s1, true) ? 0 : 1;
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
