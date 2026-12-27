#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "PulseParams.h"
#include "PulseRack.h"
#include "dsp/PulseAnalogEngine.h"
#include "emu/PulseBoard.h"
#include "suite/AbSlots.h"
#include "suite/AnalogUnisonStrip.h"
#include "suite/ExtendedSettings.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/LastSessionState.h"
#include "suite/LockFreeQueue.h"
#include "suite/MidiCcMapping.h"
#include "suite/MidiOutFramer.h"
#include "suite/ParameterUndo.h"
#include "suite/PatchBankManager.h"
#include "suite/PostFxRack.h"
#include "suite/SafetyLimiter.h"
#include "suite/StandaloneAudioBridge.h"

#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

class OpenAmPulseProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    struct UiSnapshot {
        pulse::PulseBoard::HardwareState hw;
        std::array<float, pulse::PulseAnalogEngine::kScopeSize> scopeL{};
        std::array<float, pulse::PulseAnalogEngine::kScopeSize> scopeR{};
        float peakL = 0.0f;
        float peakR = 0.0f;
        float limiterGrDb = 0.0f;
        bool clipped = false;
        int activeVoices = 0;
        float cpuLoadPct = 0.0f;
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
            if (s.cc == pulseparams::kNoCc)
                return pulseparams::readGlobalParam(globals, id);
            return pulseparams::clampParam(s, int(ccValues[s.cc]));
        }
    };

    OpenAmPulseProcessor();
    ~OpenAmPulseProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenAM-Pulse"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    // 62 s amp release at REL 127 (measured, longest key follow) + 92 s Post-FX delay ring, both to -60 dB.
    double getTailLengthSeconds() const override { return 154.0; }

    int getNumPrograms() override { return 100; }
    int getCurrentProgram() override { return currentProgram_.load(std::memory_order_relaxed); }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    static juce::String hardwareProgramName(int index);
    juce::String getActivePatchDisplayName() const;
    juce::String activePatchUri() const;
    int activeBundledSlot() const noexcept { return activeBundledSlot_.load(std::memory_order_relaxed); }
    void stepPatch(int delta);
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // UI interaction API (lock-free)
    UiSnapshot getUiSnapshot() const;
    suite::HardwareRomInfo buildHardwareRomInfo() const;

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
    void allNotesOff();
    bool uiLoadRomFile(const juce::File& file);
    bool uiLoadSysexData(const uint8_t* data, size_t len);
    bool uiLoadSysexFile(const juce::File& file);
    bool uiSaveSysexDump(const juce::File& file);
    bool exportNvramBackup(const juce::File& file);
    bool importNvramBackup(const juce::File& file);

    bool isEditorExpanded() const { return editorExpanded_.load(std::memory_order_relaxed); }
    void setEditorExpanded(bool expanded) { editorExpanded_.store(expanded, std::memory_order_relaxed); }

    juce::AudioProcessorValueTreeState& apvts() { return apvts_; }

    // Shared Suite Layer API
    MidiCcMapping& midiCc() { return midiCc_; }
    const suite::ExtendedSettings& getExtendedSettings() const noexcept { return extSettings_; }
    void applyExtendedSettings(const suite::ExtendedSettings& next);
    suite::MtsEspClient& mtsClient() noexcept { return mtsEsp_; }
    suite::PatchBankManager& patchManager() noexcept { return patchManager_; }
    void rebuildPatchManagerBanks();
    bool loadPatchRecord(const suite::PatchRecord& rec);
    bool saveCurrentPatchToUserBank(const juce::String& name, const juce::String& bankId);
    void revertToSavedPatch();
    void initPatch();
    void mutateCurrentPatch(float amount);
    void copyPatchToClipboard();
    bool pastePatchFromClipboard();
    bool importPatchFile(const juce::File& file);
    bool exportPatchPackZip(const juce::File& destZip);
    bool createUserPatchBank(const juce::String& name);
    bool renameUserPatchBank(const juce::String& bankId, const juce::String& newName);
    bool duplicateUserPatchBank(const juce::String& bankId);
    bool deleteUserPatchBank(const juce::String& bankId);
    void pushUndoSnapshot(const juce::String& label = "edit") { undo_.pushSnapshot(capturePatchStateBlock(), label); }
    bool performUndo();
    bool performRedo();
    bool canUndo() const;
    bool canRedo() const;
    void selectAbSlot(int slot);
    void copyActiveAbSlot();
    int abActiveSlot() const noexcept { return abSlots_.activeSlot(); }
    bool isPatchDirty() const noexcept { return patchDirty_.load(std::memory_order_relaxed); }
    juce::File renderPreviewWav();

    int savedEditorWidth() const noexcept { return savedEditorW_.load(std::memory_order_relaxed); }
    int savedEditorHeight() const noexcept { return savedEditorH_.load(std::memory_order_relaxed); }
    void setSavedEditorSize(int w, int h) noexcept {
        savedEditorW_.store(w, std::memory_order_relaxed);
        savedEditorH_.store(h, std::memory_order_relaxed);
    }

private:
    enum class CmdType : uint8_t {
        ButtonState,
        ButtonTap,
        PotValue,
        SelectRowPage,
        MidiShort,
        SetParam,
        RequestSync,
        SwitchRom,
        Reboot,
        Panic
    };

    struct UiCmd {
        CmdType type = CmdType::MidiShort;
        int arg1 = 0;
        int arg2 = 0;
        uint8_t bytes[8]{};
        uint8_t byteLen = 0;
    };

    struct SysexDumpPod {
        std::array<uint8_t, 512> data{};
        size_t len = 0;
        uint32_t seq = 0;
    };

    struct UiSnapshotPod {
        // Pure POD mirror of HardwareState + telemetry (zero heap strings on RT thread!)
        bool romLoaded = false;
        bool bootComplete = false;
        bool isPulsePlus = false;
        bool midiLed = false;
        bool gateActive = false;
        bool hardSync = false;
        uint8_t program = 40;
        uint8_t activeRow = 5;
        bool shiftPage2 = false;
        std::array<bool, 6> rowLeds{};
        std::array<uint8_t, 3> segDigits{};
        char displayText[16]{};
        uint8_t slavePortB = 0;
        std::array<uint16_t, 16> dac12{};
        std::array<uint8_t, 0x50> patchRam{};
        int8_t env1Val = 0;
        int8_t env2Val = 0;
        int8_t lfo1Val = 0;
        int8_t lfo2Val = 0;
        std::array<float, pulse::PulseAnalogEngine::kScopeSize> scopeL{};
        std::array<float, pulse::PulseAnalogEngine::kScopeSize> scopeR{};
        float peakL = 0.0f;
        float peakR = 0.0f;
        float limiterGrDb = 0.0f;
        bool clipped = false;
        int activeVoices = 0;
        float cpuLoadPct = 0.0f;
        double cutoffHz = 1000.0;
        double resonanceK = 0.0;
        std::array<uint8_t, 6> pots{ 128, 128, 128, 128, 128, 128 };
        std::array<uint8_t, 128> ccValues{};
        pulseparams::GlobalState globals{};
        float masterGain = 0.90f;
        float pitchBend = 0.0f;
        float modWheel = 0.0f;
        bool hasPulseRom = false;
        bool hasPulsePlusRom = false;
        bool usingPulsePlus = false;
        char romStatus[96]{};
        std::array<bool, 128> heldNotes{};
        uint64_t audioSeq = 0;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParamLayout();
    void timerCallback() override;
    void discoverRoms();
    bool tryReadFile(const juce::File& f, std::vector<uint8_t>& out);
    bool bootSelectedRomLocked(bool preserveNvram);
    bool loadBundledPatchLocked(int slot, bool syncNow, bool markDirty);
    void pushCmd(const UiCmd& cmd) noexcept;
    void applyParamToHardwareLocked(pulseparams::ParamId id, int rawValue);
    void replayEditBufferToHardwareLocked();
    void sendHardwareSyncRequestsLocked();
    void releaseHeldNotesLocked();
    void mirrorIncomingMidiLocked(const uint8_t* data, size_t len);
    void syncDirtyApvtsToMirrorLocked();
    void processUiCommandsLocked();
    void pollDawAutomationLocked();
    void emitMidiClockIfNeededLocked(int numSamples, double bpm, bool playing);
    void publishSnapshotLocked();
    juce::MemoryBlock capturePatchStateBlock();
    void applyPatchStateBlock(const juce::MemoryBlock& mb, bool preserveLocked = false);

    juce::AudioProcessorValueTreeState apvts_;

    mutable std::mutex hwMutex_;
    pulse::PulseRack rack_;

    // Pre-allocated RT work buffers (sized in prepareToPlay, zero allocs in processBlock!)
    std::vector<float> rtExtL_;
    std::vector<float> rtExtR_;
    std::vector<float> rtTmpL_;
    std::vector<float> rtTmpR_;
    std::vector<float> rtVoiceL_;
    std::vector<float> rtVoiceR_;
    juce::MidiBuffer deferredMidi_; // MIDI from blocks that could not take hwMutex_

    std::vector<uint8_t> pulseRomBytes_;
    std::vector<uint8_t> pulsePlusRomBytes_;
    juce::String pulseRomPath_;
    juce::String pulsePlusRomPath_;
    std::string loadedRomSha256_;
    uint32_t loadedRomCrc32_ = 0;
    bool usingPulsePlus_ = false;
    char romStatusBuf_[96]{};
    std::array<uint8_t, pulse::PulseBoard::kNvramSize> savedNvram_{};
    bool hasSavedNvram_ = false;

    int tapReleaseSamples_[4]{ 0, 0, 0, 0 };
    int btnHoldSamples_[4]{ 0, 0, 0, 0 };
    bool btnPendingRelease_[4]{ false, false, false, false };
    int pendingRowTarget_ = -1;
    int pendingPageTarget_ = -1;
    int pendingStepCooldown_ = 0;

    std::array<uint8_t, 128> ccState_{};
    std::array<uint8_t, 0x50> lastPatchRam_{};
    bool hasLastPatchRam_ = false;
    pulseparams::GlobalState globals_{};
    int lastSyncedProgram_ = -1;
    int pendingSyncDelaySamples_ = 0;
    int pendingReplayDelaySamples_ = 0;
    bool pendingStateReplay_ = false;
    bool stateRestored_ = false;
    uint64_t pendingBundledMask_ = 0;
    int suppressSyncMidiOutSamples_ = 0;

    uint8_t virtualActiveRow_ = 5;
    bool virtualShiftPage2_ = false;
    uint8_t virtualProgram_ = 40;
    uint8_t virtualModSlot_ = 0;
    bool virtualBtnPrev_[4]{ false, false, false, false };

    struct AutoParam {
        pulseparams::ParamId paramId = pulseparams::ParamId::Count;
        std::atomic<float>* raw = nullptr;
        const MidiCcMapping::Entry* ccEntry = nullptr;
        int lastSent = -1;
    };
    std::vector<AutoParam> autoParams_;
    std::atomic<float>* masterGainParam_ = nullptr;
    const MidiCcMapping::Entry* masterGainCcEntry_ = nullptr;
    uint64_t lastUndoHash_ = 0;
    std::array<uint8_t, 128> lastSyncedCcToApvts_{};
    pulseparams::GlobalState lastSyncedGlobalsToApvts_{};
    bool hasSyncedCcToApvts_ = false;

    // Lock-free UI -> Audio & Audio -> UI transport
    suite::SpscRing<UiCmd, 256> uiCmdFifo_;
    suite::SpscRing<uint8_t, 4096> sysexTxFifo_;
    mutable suite::TripleBuffer<UiSnapshotPod> snapPodBuf_;
    mutable suite::TripleBuffer<SysexDumpPod> sysexDumpBuf_;
    uint32_t sysexDumpSeq_ = 0;
    uint64_t audioSeq_ = 0;

    // Immediate UI-thread pending param mirror (guarantees zero snap-back before processBlock runs!)
    struct PendingUiOverlay {
        std::array<uint8_t, 128> cc{};
        std::array<uint64_t, 128> ccAtAudioSeq{};
        pulseparams::GlobalState globals{};
        uint64_t globalsAtAudioSeq = 0;
        float masterGain = 0.90f;
        uint64_t masterAtAudioSeq = 0;
    };
    mutable std::mutex uiOverlayMutex_;
    PendingUiOverlay uiOverlay_{};

    std::atomic<int> currentProgram_{ 40 };
    std::atomic<int> activeBundledSlot_{ -1 };
    std::atomic<bool> editorExpanded_{ true };
    std::atomic<bool> patchDirty_{ false };
    std::atomic<int> savedEditorW_{ 0 };
    std::atomic<int> savedEditorH_{ 0 };

    std::array<bool, 128> heldNotes_{};
    std::atomic<float> pitchBendNorm_{ 0.0f };
    std::atomic<float> modWheelNorm_{ 0.0f };
    struct LinearGainRamp {
        float cur = -1.0f, target = 0.0f, step = 0.0f;
        int len = 240, left = 0;
        void prepare(double sr, float sec = 0.005f) noexcept {
            len = std::max(1, static_cast<int>(std::lround(std::max(1.0, sr) * double(sec))));
            cur = -1.0f;
            left = 0;
        }
        void snap() noexcept { cur = -1.0f; left = 0; }
        float next(float to) noexcept {
            if (cur < 0.0f) {
                cur = target = to;
                left = 0;
            } else if (std::fabs(to - target) > 0.0f) {
                target = to;
                step = (target - cur) / static_cast<float>(len);
                left = len;
            }
            if (left > 0)
                cur = (--left > 0) ? (cur + step) : target;
            return cur;
        }
    };
    LinearGainRamp masterGainRamp_{};
    double sampleRate_ = 48000.0;
    bool hostWasPlaying_ = false;
    bool bypassReleased_ = false;
    double midiClockPhase_ = 0.0;
    float lastCpuPct_ = 0.0f;

    pulseparams::MidiOutStreamParser txParser_;
    suite::MidiOutFramer<> midiOutFramer_;

    MidiCcMapping midiCc_{ apvts_ };
    suite::StateUndoManager undo_;
    suite::AbCompareSlots abSlots_;
    suite::ExtendedSettings extSettings_;
    mutable suite::TripleBuffer<suite::RtSettings> rtSettings_;
    suite::MtsEspClient mtsEsp_;
    suite::AnalogUnisonEnsemble unisonEnsemble_;
    suite::AnalogUnisonParamRefs unisonRefs_;
    suite::PostFxRack postFx_;
    suite::SafetyLimiter safetyLimiter_;
    suite::PatchBankManager patchManager_{ "OpenAM-Pulse" };
    juce::File userBanksRoot_;
    juce::MemoryBlock lastSavedBlock_;
    juce::MemoryBlock clipboardBlock_;
    suite::LastSessionState lastSession_{ *this, "OpenAM-Pulse" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAmPulseProcessor)
};
