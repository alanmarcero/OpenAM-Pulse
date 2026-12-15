#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "PulseParams.h"
#include "dsp/PulseAnalogEngine.h"
#include "emu/PulseBoard.h"

#include <array>
#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

class OpenAmPulseProcessor : public juce::AudioProcessor {
public:
    struct UiSnapshot {
        pulse::PulseBoard::HardwareState hw;
        std::array<float, pulse::PulseAnalogEngine::kScopeSize> scopeL{};
        std::array<float, pulse::PulseAnalogEngine::kScopeSize> scopeR{};
        float peakL = 0.0f;
        float peakR = 0.0f;
        double cutoffHz = 1000.0;
        double resonanceK = 0.0;
        std::array<uint8_t, 6> pots{ 128, 128, 128, 128, 128, 128 };
        std::array<uint8_t, 128> ccValues{};
        pulseparams::GlobalState globals{};
        float masterGain = 0.85f;
        float pitchBend = 0.0f;
        float modWheel = 0.0f;
        bool hasPulseRom = false;
        bool hasPulsePlusRom = false;
        bool usingPulsePlus = false;
        std::string romStatus;
        std::array<bool, 128> heldNotes{};

        int getParamValue(pulseparams::ParamId id) const {
            const auto& s = pulseparams::spec(id);
            if (s.cc == pulseparams::kNoCc) {
                return pulseparams::readGlobalParam(globals, id);
            }
            return pulseparams::clampParam(s, int(ccValues[s.cc]));
        }
    };

    OpenAmPulseProcessor();
    ~OpenAmPulseProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenAM-Pulse"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.5; }

    int getNumPrograms() override { return 100; }
    int getCurrentProgram() override { return currentProgram_.load(); }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // UI interaction API (thread-safe)
    UiSnapshot getUiSnapshot() const;

    void uiSetButton(pulse::PulseBoard::Button btn, bool pressed);
    void uiTapButton(pulse::PulseBoard::Button btn);
    void uiSetPot(uint8_t potIdx, uint8_t val0to255);
    void uiSelectMatrixRow(uint8_t row, bool page2);
    void uiSelectProgram(int program0to99);
    void uiSendMidiCC(uint8_t cc, uint8_t value0to127);
    void uiSetParam(pulseparams::ParamId id, int rawValue);
    void uiRequestHardwareSync();
    void uiNoteOn(int midiNote, uint8_t velocity = 105);
    void uiNoteOff(int midiNote);
    void uiSetPitchBend(float normMinus1To1);
    void uiSetModWheel(float norm0To1);
    void uiSetMasterGain(float gain0To1);
    void uiSwitchFirmware(bool usePulsePlus);
    void uiReboot(bool factoryReset = false);
    bool uiLoadRomFile(const juce::File& file);
    bool uiLoadSysexFile(const juce::File& file);
    bool uiSaveSysexDump(const juce::File& file);

    bool isEditorExpanded() const { return editorExpanded_.load(); }
    void setEditorExpanded(bool expanded) { editorExpanded_.store(expanded); }

    // Parameter value tree for DAW automation
    juce::AudioProcessorValueTreeState& apvts() { return apvts_; }

private:
    enum class CmdType : uint8_t {
        ButtonState,
        ButtonTap,
        PotValue,
        SelectRowPage,
        MidiBytes,
        SetParam,
        RequestSync,
        SwitchRom,
        Reboot,
        LoadRomBytes
    };

    struct UiCmd {
        CmdType type = CmdType::MidiBytes;
        int arg1 = 0;
        int arg2 = 0;
        std::vector<uint8_t> bytes;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParamLayout();
    void discoverRoms();
    bool tryReadFile(const juce::File& f, std::vector<uint8_t>& out);
    bool bootSelectedRom(bool preserveNvram);
    void pushCmd(UiCmd cmd);
    void applyParamToHardware(pulseparams::ParamId id, int rawValue);
    void replayEditBufferToHardware();
    void sendHardwareSyncRequests();
    void mirrorIncomingMidi(const uint8_t* data, size_t len);
    void syncDirtyApvtsToMirror();
    void processUiCommands();
    void pollDawAutomation();
    void publishSnapshot();

    juce::AudioProcessorValueTreeState apvts_;

    // Hardware core (audio thread owned after construction; locked by hwMutex_ during state/ROM ops)
    mutable std::mutex hwMutex_;
    pulse::PulseBoard board_;
    pulse::PulseAnalogEngine engine_;

    std::vector<uint8_t> pulseRomBytes_;
    std::vector<uint8_t> pulsePlusRomBytes_;
    bool usingPulsePlus_ = false;
    std::string romStatus_ = "NO ROM";
    std::array<uint8_t, pulse::PulseBoard::kNvramSize> savedNvram_{};
    bool hasSavedNvram_ = false;

    // Button tap timers (audio-thread managed, in samples)
    int tapReleaseSamples_[4]{ 0, 0, 0, 0 };
    int pendingRowTarget_ = -1;
    int pendingPageTarget_ = -1;
    int pendingStepCooldown_ = 0;

    // Live 68-param CC mirror + Global SysEx state (audio-thread owned under hwMutex_)
    std::array<uint8_t, 128> ccState_{};
    std::array<uint8_t, 0x50> lastPatchRam_{};
    bool hasLastPatchRam_ = false;
    pulseparams::GlobalState globals_{};
    int lastSyncedProgram_ = -1;
    int pendingSyncDelaySamples_ = 0;
    int pendingReplayDelaySamples_ = 0;
    bool pendingStateReplay_ = false;
    int suppressSyncMidiOutSamples_ = 0;

    // Virtual front-panel state when no EPROM binary is loaded yet
    uint8_t virtualActiveRow_ = 5;   // Row 5 (VCF/VCA) by default
    bool virtualShiftPage2_ = false;
    uint8_t virtualProgram_ = 40;    // P41 default
    uint8_t virtualModSlot_ = 0;
    bool virtualBtnPrev_[4]{ false, false, false, false };

    // DAW automation change tracking (all 72 Pulse/Pulse+ parameters)
    struct AutoParam {
        pulseparams::ParamId paramId = pulseparams::ParamId::Cutoff;
        std::atomic<float>* raw = nullptr;
        int lastSent = -1;
    };
    std::vector<AutoParam> autoParams_;
    std::atomic<float>* masterGainParam_ = nullptr;

    // UI command queue
    std::mutex cmdMutex_;
    std::deque<UiCmd> cmdQueue_;

    // Snapshot for UI thread
    mutable std::mutex snapMutex_;
    UiSnapshot snapshot_;
    std::atomic<int> currentProgram_{ 0 };
    std::atomic<bool> editorExpanded_{ true };

    // Live performance telemetry
    std::array<bool, 128> heldNotes_{};
    float pitchBendNorm_ = 0.0f;
    float modWheelNorm_ = 0.0f;
    double sampleRate_ = 48000.0;

    // Captured MIDI SysEx dump & stateful MIDI Out reassembler
    std::mutex sysexMutex_;
    std::vector<uint8_t> lastSysexDump_;
    pulseparams::MidiOutStreamParser txParser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAmPulseProcessor)
};
