#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "BinaryData.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#if defined(_M_X64) || defined(_M_IX86) || defined(__i386__) || defined(__x86_64__)
 #include <immintrin.h>
#endif

namespace {

constexpr const char* kAlanMBankId = "alan_m_bank_a";
constexpr const char* kAlanMBankName = "Alan M Bank A";
constexpr size_t kPulseDumpBytes = 77;
constexpr int kAlanMBankSlots = 40;
constexpr size_t kAlanMBankBytes = kPulseDumpBytes * static_cast<size_t>(kAlanMBankSlots);

const uint8_t* getBundledPatchFrame(int slotIndex) noexcept {
    if (slotIndex < 0 || slotIndex >= kAlanMBankSlots) return nullptr;
    if (BinaryData::Alan_M_Pulse_Bank_A_syx == nullptr
        || BinaryData::Alan_M_Pulse_Bank_A_syxSize < static_cast<int>(kAlanMBankBytes))
        return nullptr;
    return reinterpret_cast<const uint8_t*>(BinaryData::Alan_M_Pulse_Bank_A_syx)
         + static_cast<size_t>(slotIndex) * kPulseDumpBytes;
}

juce::StringArray loadBundledPatchNames() {
    juce::StringArray names;
    if (BinaryData::Alan_M_Pulse_Bank_A_names_txt == nullptr
        || BinaryData::Alan_M_Pulse_Bank_A_names_txtSize <= 0)
        return names;
    names.addLines(juce::String::fromUTF8(BinaryData::Alan_M_Pulse_Bank_A_names_txt,
                                          BinaryData::Alan_M_Pulse_Bank_A_names_txtSize));
    names.trim();
    names.removeEmptyStrings();
    return names;
}

const juce::StringArray& cachedBundledPatchNames() {
    static const juce::StringArray names = loadBundledPatchNames();
    return names;
}

suite::BankRecord buildAlanMBankRecord() {
    suite::BankRecord b;
    b.id = kAlanMBankId;
    b.name = kAlanMBankName;
    b.kind = suite::BankKind::Factory;
    b.readOnly = true;
    b.originalIndex = 0;

    const auto& names = cachedBundledPatchNames();
    if (names.size() < kAlanMBankSlots) return b;

    b.patches.reserve(static_cast<size_t>(kAlanMBankSlots));
    for (int i = 0; i < kAlanMBankSlots; ++i) {
        const uint8_t* frame = getBundledPatchFrame(i);
        if (frame == nullptr) break;
        suite::PatchRecord r;
        r.uri = juce::String(kAlanMBankId) + "::" + juce::String(i + 1).paddedLeft('0', 2);
        r.bankId = b.id;
        r.bankIndex = 0;
        r.slotIndex = i;
        r.name = names[i];
        const juce::String nativeCat = r.name.startsWithIgnoreCase("PLK ") ? "Pluck" : juce::String{};
        r.stdCategory = suite::mapNativeCategoryToStandard(nativeCat, r.name);
        r.readOnly = true;
        r.contentHash = suite::fnv1a64(frame, kPulseDumpBytes);
        b.patches.push_back(std::move(r));
    }
    return b;
}

template <size_t N>
void copyCString(char (&dst)[N], const char* src) noexcept {
    if (!src) { dst[0] = '\0'; return; }
    const size_t n = std::min(std::strlen(src), N - 1);
    std::memcpy(dst, src, n);
    dst[n] = '\0';
}

const char* getFactoryPatchHint(int idx0to99) {
    if (idx0to99 == 99) return "RANDOM GENERATOR";
    if (idx0to99 < 40)  return "USER RAM";
    // A Pulse program dump has no name field, so the ROM programs get a neutral label.
    return "Factory ROM";
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout OpenAmPulseProcessor::createParamLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto oscGrp = std::make_unique<juce::AudioProcessorParameterGroup>("osc", "Oscillators & Mixer", "|");
    auto fltGrp = std::make_unique<juce::AudioProcessorParameterGroup>("vcf", "Filter & Amp", "|");
    auto modGrp = std::make_unique<juce::AudioProcessorParameterGroup>("mod", "Envelopes, LFO & Mod", "|");
    auto arpGrp = std::make_unique<juce::AudioProcessorParameterGroup>("arp", "Arp, Pitch & Global", "|");

    for (const auto& s : pulseparams::allParams()) {
        auto p = std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{ s.apvtsId, 1 }, s.fullName, s.minVal, s.maxVal, s.defaultVal,
            juce::AudioParameterIntAttributes()
                .withStringFromValueFunction([s](int v, int) {
                    return pulseparams::formatValue(s, v);
                })
                .withValueFromStringFunction([s](const juce::String& text) {
                    const auto typed = text.trim();
                    const auto plusTyped = (typed.isNotEmpty() && typed[0] >= '1' && typed[0] <= '9')
                                               ? ("+" + typed)
                                               : juce::String{};
                    for (int v = s.minVal; v <= s.maxVal; ++v) {
                        const juce::String fmt(pulseparams::formatValue(s, v));
                        if (fmt.equalsIgnoreCase(typed) || (plusTyped.isNotEmpty() && fmt.equalsIgnoreCase(plusTyped)))
                            return v;
                        if (juce::String(pulseparams::formatOption(s, v)).equalsIgnoreCase(typed))
                            return v;
                    }
                    if (s.fmt == pulseparams::ParamFormat::PanLR) {
                        if (typed.startsWithIgnoreCase("L"))
                            return pulseparams::clampParam(s, 64 - typed.substring(1).trim().getIntValue());
                        if (typed.startsWithIgnoreCase("R"))
                            return pulseparams::clampParam(s, 64 + typed.substring(1).trim().getIntValue());
                    }
                    if (s.bipolar)
                        return pulseparams::clampParam(s, 64 + typed.removeCharacters("+").getIntValue());
                    return pulseparams::clampParam(s, typed.getIntValue());
                }));
        const int idx = static_cast<int>(s.id);
        if (idx < 18)      oscGrp->addChild(std::move(p));
        else if (idx < 28) fltGrp->addChild(std::move(p));
        else if (idx < 58) modGrp->addChild(std::move(p));
        else               arpGrp->addChild(std::move(p));
    }

    fltGrp->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "master_gain", 1 }, "Master Output",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.001f), 0.90f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                return juce::String(juce::roundToInt(v * 100.0f)) + "%";
            })
            .withValueFromStringFunction([](const juce::String& text) {
                return text.trim().getFloatValue() * 0.01f;
            })));

    layout.add(std::move(oscGrp));
    layout.add(std::move(fltGrp));
    layout.add(std::move(modGrp));
    layout.add(std::move(arpGrp));
    layout.add(suite::createAnalogUnisonParamGroup());
    return layout;
}

OpenAmPulseProcessor::OpenAmPulseProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Ext In (Pulse+)", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "PARAMS", createParamLayout())
{
    (void)suite::StandaloneAudioBridge::instance();
    copyCString(romStatusBuf_, "NO ROM - CLICK LOAD ROM");
    pulseparams::initDefaultCcState(ccState_);
    uiOverlay_.cc = ccState_;
    uiOverlay_.masterGain = 0.90f;

    autoParams_.reserve(pulseparams::kParamCount);
    for (const auto& s : pulseparams::allParams()) {
        AutoParam ap;
        ap.paramId = s.id;
        ap.raw = apvts_.getRawParameterValue(s.apvtsId);
        ap.ccEntry = midiCc_.findEntry(ap.raw);
        ap.lastSent = ap.raw ? pulseparams::clampParam(s, int(std::lround(ap.raw->load()))) : s.defaultVal;
        autoParams_.push_back(ap);
    }
    masterGainParam_ = apvts_.getRawParameterValue("master_gain");
    masterGainCcEntry_ = midiCc_.findEntry(masterGainParam_);
    unisonRefs_.bind(apvts_, &midiCc_);
    unisonEnsemble_.prepare(48000.0);

    // Pre-allocate default RT scratch buffers so even early processBlock calls before prepareToPlay never allocate
    rtExtL_.assign(2048, 0.0f);
    rtExtR_.assign(2048, 0.0f);
    rtTmpL_.assign(2048, 0.0f);
    rtTmpR_.assign(2048, 0.0f);
    rtVoiceL_.assign(2048, 0.0f);
    rtVoiceR_.assign(2048, 0.0f);

    userBanksRoot_ = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                         .getChildFile("Alan Marcero")
                         .getChildFile("OpenAM-Pulse")
                         .getChildFile("UserBanks");
    if (wrapperType != wrapperType_Undefined) {
        extSettings_.loadDefaults("OpenAM-Pulse");
        patchManager_.loadDatabase();
    }
    // Phase 3 Post-FX bypassed by default for authentic dry analog playback
    rtSettings_.publish(extSettings_.rt);

    discoverRoms();
    {
        std::lock_guard<std::mutex> lock(hwMutex_);
        bootSelectedRomLocked(false);
        publishSnapshotLocked();
    }

    rebuildPatchManagerBanks();
    lastSession_.initialize();
    if (!stateRestored_) {
        bool loaded = false;
        bool romLoaded = false;
        std::array<uint8_t, 128> syncedCc{};
        {
            std::lock_guard<std::mutex> lock(hwMutex_);
            loaded = loadBundledPatchLocked(0, true, false);
            romLoaded = rack_.primaryBoard().isRomLoaded();
            if (loaded)
                syncedCc = ccState_;
            publishSnapshotLocked();
        }
        if (loaded) {
            auto suppress = lastSession_.suppressMarkingDirty();
            for (auto& ap : autoParams_) {
                const auto& s = pulseparams::spec(ap.paramId);
                if (s.cc == pulseparams::kNoCc) continue;
                if (romLoaded && s.ramOffset >= 0x50) continue;
                const int val = pulseparams::clampParam(s, int(syncedCc[s.cc]));
                if (auto* p = apvts_.getParameter(s.apvtsId))
                    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(val)));
                ap.lastSent = val;
            }
        }
        lastSavedBlock_ = capturePatchStateBlock();
        abSlots_.captureCurrentIntoActive(lastSavedBlock_);
    }
    undo_.reset(lastSavedBlock_);
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(5);
}

OpenAmPulseProcessor::~OpenAmPulseProcessor() {
    stopTimer();
    lastSession_.shutdown();
}

void OpenAmPulseProcessor::timerCallback() {
    // Sync hardware/patch/SysEx/MIDI ccState_ & globals_ changes back to APVTS so
    // Save User Patch, Copy/Paste, Undo/Redo, A/B, and Mutate stay aligned with live hardware.
    const auto pod = snapPodBuf_.read();
    if (!hasSyncedCcToApvts_) {
        lastSyncedCcToApvts_ = pod.ccValues;
        lastSyncedGlobalsToApvts_ = pod.globals;
        hasSyncedCcToApvts_ = true;
    } else if (pod.ccValues != lastSyncedCcToApvts_ ||
               std::memcmp(&pod.globals, &lastSyncedGlobalsToApvts_, sizeof(pod.globals)) != 0) {
        const auto prevCc = lastSyncedCcToApvts_;
        const auto prevGlb = lastSyncedGlobalsToApvts_;
        lastSyncedCcToApvts_ = pod.ccValues;
        lastSyncedGlobalsToApvts_ = pod.globals;

        auto suppress = lastSession_.suppressMarkingDirty();
        std::vector<std::pair<size_t, int>> synced;
        synced.reserve(autoParams_.size());
        for (size_t i = 0; i < autoParams_.size(); ++i) {
            const auto& ap = autoParams_[i];
            const auto& s = pulseparams::spec(ap.paramId);
            if (midiCc_.isLocked(s.apvtsId)) continue;
            const int nextVal = (s.cc == pulseparams::kNoCc)
                ? pulseparams::readGlobalParam(pod.globals, ap.paramId)
                : pulseparams::clampParam(s, int(pod.ccValues[s.cc]));
            const int prevVal = (s.cc == pulseparams::kNoCc)
                ? pulseparams::readGlobalParam(prevGlb, ap.paramId)
                : pulseparams::clampParam(s, int(prevCc[s.cc]));
            if (nextVal == prevVal) continue;
            if (auto* p = apvts_.getParameter(s.apvtsId)) {
                const int curApvts = int(std::lround(p->convertFrom0to1(p->getValue())));
                if (curApvts != nextVal)
                    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(nextVal)));
            }
            synced.emplace_back(i, nextVal);
        }
        if (!synced.empty()) {
            std::lock_guard<std::mutex> lk(hwMutex_);
            for (const auto& [idx, val] : synced)
                autoParams_[idx].lastSent = val;
        }
    }

    uint64_t h = 14695981039346656037ULL;
    auto mix = [&](uint32_t v) {
        h ^= static_cast<uint64_t>(v);
        h *= 1099511628211ULL;
    };
    for (const auto& ap : autoParams_) {
        if (!ap.raw) continue;
        float fv = ap.raw->load(std::memory_order_relaxed);
        uint32_t bits = 0;
        std::memcpy(&bits, &fv, sizeof(bits));
        mix(bits);
    }
    if (masterGainParam_) {
        float fv = masterGainParam_->load(std::memory_order_relaxed);
        uint32_t bits = 0;
        std::memcpy(&bits, &fv, sizeof(bits));
        mix(bits);
    }
    if (h == lastUndoHash_)
        return;
    lastUndoHash_ = h;
    undo_.pushSnapshot(capturePatchStateBlock(), "panel");
}

bool OpenAmPulseProcessor::tryReadFile(const juce::File& f, std::vector<uint8_t>& out) {
    if (!f.existsAsFile() || f.getSize() != pulse::PulseBoard::kRomSize) return false;
    juce::MemoryBlock mb;
    if (!f.loadFileAsData(mb) || mb.getSize() != pulse::PulseBoard::kRomSize) return false;
    out.resize(pulse::PulseBoard::kRomSize);
    std::memcpy(out.data(), mb.getData(), pulse::PulseBoard::kRomSize);
    return true;
}

void OpenAmPulseProcessor::discoverRoms() {
    auto cwd = juce::File::getCurrentWorkingDirectory();
    auto exeDir = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                    .getChildFile("OpenAM-Pulse").getChildFile("roms");
    auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    auto devRoms = home.getChildFile("Development").getChildFile("OpenAM-Pulse").getChildFile("roms");

    std::vector<juce::File> searchDirs = {
        cwd.getChildFile("roms"),
        exeDir.getChildFile("roms"),
        exeDir,
        docs,
        devRoms
    };

    const char* pulseNames[] = { "pulse_v201.bin", "pulse.bin" };
    const char* plusNames[]  = { "pulse_plus_v201.bin", "pulse_plus.bin" };

    for (const auto& dir : searchDirs) {
        if (pulseRomBytes_.empty()) {
            for (const char* n : pulseNames) {
                auto f = dir.getChildFile(n);
                if (tryReadFile(f, pulseRomBytes_)) { pulseRomPath_ = f.getFullPathName(); break; }
            }
        }
        if (pulsePlusRomBytes_.empty()) {
            for (const char* n : plusNames) {
                auto f = dir.getChildFile(n);
                if (tryReadFile(f, pulsePlusRomBytes_)) { pulsePlusRomPath_ = f.getFullPathName(); break; }
            }
        }
    }

    if (!pulseRomBytes_.empty()) { usingPulsePlus_ = false; return; }
    if (!pulsePlusRomBytes_.empty()) usingPulsePlus_ = true;
}

bool OpenAmPulseProcessor::bootSelectedRomLocked(bool preserveNvram) {
    const auto& bytes = (usingPulsePlus_ && !pulsePlusRomBytes_.empty())
        ? pulsePlusRomBytes_
        : (!pulseRomBytes_.empty() ? pulseRomBytes_ : pulsePlusRomBytes_);

    if (bytes.size() != pulse::PulseBoard::kRomSize) {
        copyCString(romStatusBuf_, "NO ROM - CLICK LOAD ROM");
        return false;
    }

    loadedRomSha256_ = suite::sha256Hex(bytes.data(), bytes.size());
    loadedRomCrc32_ = suite::crc32(bytes.data(), bytes.size());

    auto& board0 = rack_.primaryBoard();
    board0.loadRom(bytes.data(), bytes.size());
    usingPulsePlus_ = board0.isPulsePlus();
    if (preserveNvram && hasSavedNvram_) {
        board0.loadNvram(savedNvram_.data());
        board0.reset(true);
    } else {
        board0.reset(false);
    }

    const bool ok = board0.bootToReady(150000000);
    txParser_.reset();
    midiOutFramer_.reset();
    heldNotes_.fill(false);
    if (ok) {
        board0.saveNvram(savedNvram_.data());
        hasSavedNvram_ = true;
        copyCString(romStatusBuf_, usingPulsePlus_ ? "2x 68HC11E1 | PULSE+ v2.01 OK" : "2x 68HC11E1 | PULSE v2.01 OK");
        const auto st = board0.getState();
        rack_.onPrimaryBooted(st.program);
        currentProgram_.store(st.program, std::memory_order_relaxed);
        pulseparams::syncKnownRamToCc(st.patchRam, ccState_);
        lastPatchRam_ = st.patchRam;
        hasLastPatchRam_ = true;
        lastSyncedProgram_ = st.program;
        pendingSyncDelaySamples_ = int(sampleRate_ * 0.05);
        activeBundledSlot_.store(-1, std::memory_order_relaxed);
        pendingBundledMask_ = 0;
        return true;
    }

    rack_.primaryEngine().reset();
    rack_.sleepAllSecondaryBoards();
    hasLastPatchRam_ = false;
    copyCString(romStatusBuf_, "BOOT TIMEOUT");
    return false;
}

void OpenAmPulseProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    int latency = 0;
    {
        std::lock_guard<std::mutex> lock(hwMutex_);
        sampleRate_ = std::max(8000.0, sampleRate);
        rack_.setSampleRate(sampleRate_);
        masterGainRamp_.prepare(sampleRate_);
        unisonEnsemble_.prepare(sampleRate_);
        postFx_.prepare(sampleRate_);
        safetyLimiter_.prepare(sampleRate_);
        const auto mode = suite::SafetyLimiter::effectiveMode(extSettings_.rt.limiterMode, extSettings_.rt.zeroLatencyMode);
        safetyLimiter_.setMode(mode);
        latency = suite::SafetyLimiter::latencyForMode(mode);
        midiOutFramer_.reset();
        midiClockPhase_ = 0.0;
        hostWasPlaying_ = false;
        const size_t cap = static_cast<size_t>(std::max(4096, samplesPerBlock * 2));
        rtExtL_.assign(cap, 0.0f);
        rtExtR_.assign(cap, 0.0f);
        rtTmpL_.assign(cap, 0.0f);
        rtTmpR_.assign(cap, 0.0f);
        rtVoiceL_.assign(cap, 0.0f);
        rtVoiceR_.assign(cap, 0.0f);
        deferredMidi_.ensureSize(4096);
    }
    setLatencySamples(latency);
}

void OpenAmPulseProcessor::releaseResources() {
    std::lock_guard<std::mutex> lock(hwMutex_);
    unisonEnsemble_.reset();
}

void OpenAmPulseProcessor::reset() {
    std::lock_guard<std::mutex> lock(hwMutex_);
    releaseHeldNotesLocked();
}

void OpenAmPulseProcessor::releaseHeldNotesLocked() {
    const uint8_t ch = pulseparams::activeChannelZeroBased(globals_.midiChannel);
    heldNotes_.fill(false);
    rack_.allSoundOff(ch);
    midiOutFramer_.reset();
    masterGainRamp_.snap();
    unisonEnsemble_.reset();
    safetyLimiter_.reset();
    postFx_.reset();
}

bool OpenAmPulseProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    const auto& in = layouts.getMainInputChannelSet();
    if (!in.isDisabled() && in != juce::AudioChannelSet::stereo() && in != juce::AudioChannelSet::mono())
        return false;
    return true;
}

void OpenAmPulseProcessor::pushCmd(const UiCmd& cmd) noexcept {
    (void)uiCmdFifo_.push(cmd);
}

void OpenAmPulseProcessor::uiSetButton(pulse::PulseBoard::Button btn, bool pressed) {
    UiCmd c; c.type = CmdType::ButtonState; c.arg1 = int(btn); c.arg2 = pressed ? 1 : 0; pushCmd(c);
}

void OpenAmPulseProcessor::uiTapButton(pulse::PulseBoard::Button btn) {
    UiCmd c; c.type = CmdType::ButtonTap; c.arg1 = int(btn); pushCmd(c);
}

void OpenAmPulseProcessor::uiSetPot(uint8_t potIdx, uint8_t val0to255) {
    UiCmd c; c.type = CmdType::PotValue; c.arg1 = potIdx; c.arg2 = val0to255; pushCmd(c);
}

void OpenAmPulseProcessor::uiSelectMatrixRow(uint8_t row, bool page2) {
    UiCmd c; c.type = CmdType::SelectRowPage; c.arg1 = std::clamp<int>(row, 0, 5); c.arg2 = page2 ? 1 : 0; pushCmd(c);
}

void OpenAmPulseProcessor::uiSelectProgram(int program0to99) {
    const int p = std::clamp(program0to99, 0, 99);
    activeBundledSlot_.store(-1, std::memory_order_relaxed);
    currentProgram_.store(p, std::memory_order_relaxed);
    UiCmd c; c.type = CmdType::MidiShort; c.bytes[0] = 0xC0; c.bytes[1] = uint8_t(p); c.byteLen = 2; pushCmd(c);
    patchDirty_.store(false, std::memory_order_relaxed);
    lastSession_.markDirty();
}

void OpenAmPulseProcessor::stepPatch(int delta) {
    const int slot = activeBundledSlot_.load(std::memory_order_relaxed);
    if (slot >= 0) {
        const int next = ((slot + delta) % kAlanMBankSlots + kAlanMBankSlots) % kAlanMBankSlots;
        std::lock_guard<std::mutex> lock(hwMutex_);
        loadBundledPatchLocked(next, false, true);
        return;
    }
    const int cur = currentProgram_.load(std::memory_order_relaxed);
    uiSelectProgram(((cur + delta) % 100 + 100) % 100);
}

void OpenAmPulseProcessor::uiSendMidiCC(uint8_t cc, uint8_t value0to127) {
    UiCmd c; c.type = CmdType::MidiShort;
    c.bytes[0] = 0xB0; c.bytes[1] = uint8_t(cc & 0x7F); c.bytes[2] = uint8_t(value0to127 & 0x7F); c.byteLen = 3;
    pushCmd(c);
}

void OpenAmPulseProcessor::uiSetParam(pulseparams::ParamId id, int rawValue) {
    const auto& s = pulseparams::spec(id);
    const int clamped = pulseparams::clampParam(s, rawValue);

    UiCmd c; c.type = CmdType::SetParam; c.arg1 = int(id); c.arg2 = clamped;
    pushCmd(c);

    // Record immediately into UI overlay so getUiSnapshot() reflects UI edit even before processBlock() runs
    {
        const uint64_t curSeq = snapPodBuf_.read().audioSeq;
        std::lock_guard<std::mutex> ovLock(uiOverlayMutex_);
        if (s.cc == pulseparams::kNoCc) {
            pulseparams::writeGlobalParam(uiOverlay_.globals, id, clamped);
            uiOverlay_.globalsAtAudioSeq = curSeq + 1;
        } else {
            uiOverlay_.cc[s.cc] = static_cast<uint8_t>(clamped);
            uiOverlay_.ccAtAudioSeq[s.cc] = curSeq + 1;
        }
    }

    if (auto* param = apvts_.getParameter(s.apvtsId)) {
        const float norm = param->convertTo0to1(static_cast<float>(clamped));
        if (std::fabs(param->getValue() - norm) > 1.0e-5f)
            param->setValueNotifyingHost(norm);
    }
    patchDirty_.store(true, std::memory_order_relaxed);
    lastSession_.markDirty();
}

void OpenAmPulseProcessor::uiRequestHardwareSync() {
    UiCmd c; c.type = CmdType::RequestSync; pushCmd(c);
}

void OpenAmPulseProcessor::uiNoteOn(int midiNote, uint8_t velocity) {
    if (midiNote < 0 || midiNote > 127) return;
    UiCmd c; c.type = CmdType::MidiShort;
    c.bytes[0] = 0x90; c.bytes[1] = uint8_t(midiNote); c.bytes[2] = uint8_t(std::clamp<int>(velocity, 1, 127));
    c.byteLen = 3;
    pushCmd(c);
}

void OpenAmPulseProcessor::uiNoteOff(int midiNote) {
    if (midiNote < 0 || midiNote > 127) return;
    UiCmd c; c.type = CmdType::MidiShort;
    c.bytes[0] = 0x80; c.bytes[1] = uint8_t(midiNote); c.bytes[2] = 0;
    c.byteLen = 3;
    pushCmd(c);
}

void OpenAmPulseProcessor::uiSetPitchBend(float normMinus1To1) {
    const float v = std::clamp(normMinus1To1, -1.0f, 1.0f);
    pitchBendNorm_.store(v, std::memory_order_relaxed);
    const int pb14 = std::clamp(int(std::round((v * 0.5f + 0.5f) * 16383.0f)), 0, 16383);
    UiCmd c; c.type = CmdType::MidiShort;
    c.bytes[0] = 0xE0; c.bytes[1] = uint8_t(pb14 & 0x7F); c.bytes[2] = uint8_t((pb14 >> 7) & 0x7F);
    c.byteLen = 3;
    pushCmd(c);
}

void OpenAmPulseProcessor::uiSetModWheel(float norm0To1) {
    const float v = std::clamp(norm0To1, 0.0f, 1.0f);
    modWheelNorm_.store(v, std::memory_order_relaxed);
    uiSendMidiCC(1, uint8_t(std::clamp(int(std::round(v * 127.0f)), 0, 127)));
}

void OpenAmPulseProcessor::uiSetMasterGain(float gain0To1) {
    const float clamped = std::clamp(gain0To1, 0.0f, 1.5f);
    {
        const uint64_t curSeq = snapPodBuf_.read().audioSeq;
        std::lock_guard<std::mutex> ovLock(uiOverlayMutex_);
        uiOverlay_.masterGain = clamped;
        uiOverlay_.masterAtAudioSeq = curSeq + 1;
    }
    if (auto* param = apvts_.getParameter("master_gain")) {
        const float norm = param->convertTo0to1(clamped);
        if (std::fabs(param->getValue() - norm) > 1.0e-5f)
            param->setValueNotifyingHost(norm);
    }
    lastSession_.markDirty();
}

void OpenAmPulseProcessor::uiSwitchFirmware(bool usePulsePlus) {
    UiCmd c; c.type = CmdType::SwitchRom; c.arg1 = usePulsePlus ? 1 : 0; pushCmd(c);
}

void OpenAmPulseProcessor::uiReboot(bool factoryReset) {
    if (factoryReset)
        activeBundledSlot_.store(-1, std::memory_order_relaxed);
    UiCmd c; c.type = CmdType::Reboot; c.arg1 = factoryReset ? 1 : 0; pushCmd(c);
}

void OpenAmPulseProcessor::allNotesOff() {
    midiCc_.clearPerformance();
    UiCmd c; c.type = CmdType::Panic; pushCmd(c);
}

bool OpenAmPulseProcessor::uiLoadRomFile(const juce::File& file) {
    std::vector<uint8_t> bytes;
    if (!tryReadFile(file, bytes)) return false;
    std::lock_guard<std::mutex> lock(hwMutex_);
    const bool firstRom = !hasSavedNvram_;
    const int prevBundled = activeBundledSlot_.load(std::memory_order_relaxed);
    const uint16_t resetVec = uint16_t((uint16_t(bytes[32766]) << 8) | bytes[32767]);
    const bool isPlus = (resetVec == 0x8010);
    if (isPlus) { pulsePlusRomBytes_ = std::move(bytes); pulsePlusRomPath_ = file.getFullPathName(); }
    else        { pulseRomBytes_ = std::move(bytes); pulseRomPath_ = file.getFullPathName(); }
    usingPulsePlus_ = isPlus;
    const bool ok = bootSelectedRomLocked(hasSavedNvram_);
    if (ok && firstRom && prevBundled >= 0)
        loadBundledPatchLocked(prevBundled, true, false);
    publishSnapshotLocked();
    if (ok) lastSession_.markDirty();
    return ok;
}

bool OpenAmPulseProcessor::loadBundledPatchLocked(int slot, bool syncNow, bool markDirty) {
    const uint8_t* frame = getBundledPatchFrame(slot);
    if (frame == nullptr) return false;

    auto& board0 = rack_.primaryBoard();
    if (board0.isRomLoaded() && syncNow) {
        // Send raw 77-byte SNDP edit-buffer frame directly to avoid EEPROM writes.
        board0.queueMidiMessage(frame, kPulseDumpBytes);
        board0.runCycles(150000);
        board0.clearTimerEvents();
        rack_.primaryEngine().reset();
        rack_.sleepAllSecondaryBoards();
        txParser_.reset();
        midiOutFramer_.reset();
        pulseparams::parseProgramDumpSysex(frame, kPulseDumpBytes, ccState_);
        const auto st = board0.getState();
        pulseparams::syncKnownRamToCc(st.patchRam, ccState_);
        lastPatchRam_ = st.patchRam;
        hasLastPatchRam_ = true;
        lastSyncedProgram_ = slot;
        pendingSyncDelaySamples_ = 0;
        pendingBundledMask_ = 0;
        rack_.captureCleanPatchTemplateFromPrimary(static_cast<uint8_t>(slot));
    } else if (board0.isRomLoaded()) {
        const size_t freeBytes = decltype(sysexTxFifo_)::kMask - sysexTxFifo_.sizeApprox();
        if (kPulseDumpBytes > freeBytes) return false;
        for (size_t i = 0; i < kPulseDumpBytes; ++i) (void)sysexTxFifo_.push(frame[i]);
        if (slot != lastSyncedProgram_ || pendingBundledMask_ != 0)
            pendingBundledMask_ |= (uint64_t{ 1 } << slot);
        uiRequestHardwareSync();
    } else {
        pulseparams::parseProgramDumpSysex(frame, kPulseDumpBytes, ccState_);
        virtualProgram_ = static_cast<uint8_t>(slot);
        rack_.markPatchDirty(true);
    }

    currentProgram_.store(slot, std::memory_order_relaxed);
    activeBundledSlot_.store(slot, std::memory_order_relaxed);
    patchDirty_.store(false, std::memory_order_relaxed);
    if (!syncNow && !board0.isRomLoaded())
        publishSnapshotLocked();
    if (markDirty)
        lastSession_.markDirty();
    return true;
}

bool OpenAmPulseProcessor::uiLoadSysexData(const uint8_t* data, size_t len) {
    const size_t freeBytes = decltype(sysexTxFifo_)::kMask - sysexTxFifo_.sizeApprox();
    if (data == nullptr || len < 8 || len > freeBytes) return false;
    activeBundledSlot_.store(-1, std::memory_order_relaxed);
    for (size_t i = 0; i < len; ++i) (void)sysexTxFifo_.push(data[i]);
    uiRequestHardwareSync();
    patchDirty_.store(true, std::memory_order_relaxed);
    lastSession_.markDirty();
    return true;
}

bool OpenAmPulseProcessor::uiLoadSysexFile(const juce::File& file) {
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb)) return false;
    return uiLoadSysexData(static_cast<const uint8_t*>(mb.getData()), mb.getSize());
}

bool OpenAmPulseProcessor::uiSaveSysexDump(const juce::File& file) {
    const uint32_t prevSeq = sysexDumpBuf_.read().seq;
    const int prog = currentProgram_.load(std::memory_order_relaxed);
    const uint8_t req[7] = { 0xF0, 0x3E, 0x0B, 0x7F, 0x40, uint8_t(prog & 0x7F), 0xF7 };
    for (uint8_t b : req) (void)sysexTxFifo_.push(b);

    for (int wait = 0; wait < 25; ++wait) {
        juce::Thread::sleep(20);
        const auto d = sysexDumpBuf_.read();
        if (d.seq != prevSeq && d.len > 0)
            return file.replaceWithData(d.data.data(), d.len);
    }

    // Fallback offline Pulse Program Dump (77 bytes) in exact wire order
    std::lock_guard<std::mutex> lock(hwMutex_);
    std::array<uint8_t, 77> syx{};
    pulseparams::buildProgramDumpSysex(syx.data(), uint8_t(prog & 0x7F), ccState_);
    return file.replaceWithData(syx.data(), syx.size());
}

bool OpenAmPulseProcessor::exportNvramBackup(const juce::File& file) {
    std::lock_guard<std::mutex> lock(hwMutex_);
    uint8_t nvram[pulse::PulseBoard::kNvramSize];
    rack_.primaryBoard().saveNvram(nvram);
    return file.replaceWithData(nvram, sizeof(nvram));
}

bool OpenAmPulseProcessor::importNvramBackup(const juce::File& file) {
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb) || mb.getSize() != pulse::PulseBoard::kNvramSize) return false;
    std::lock_guard<std::mutex> lock(hwMutex_);
    std::memcpy(savedNvram_.data(), mb.getData(), pulse::PulseBoard::kNvramSize);
    hasSavedNvram_ = true;
    bootSelectedRomLocked(true);
    publishSnapshotLocked();
    lastSession_.markDirty();
    return true;
}

void OpenAmPulseProcessor::applyParamToHardwareLocked(pulseparams::ParamId id, int rawValue) {
    const auto& s = pulseparams::spec(id);
    const int clamped = pulseparams::clampParam(s, rawValue);
    const size_t idx = static_cast<size_t>(id);
    if (idx < autoParams_.size()) autoParams_[idx].lastSent = clamped;

    if (s.cc == pulseparams::kNoCc) {
        pulseparams::writeGlobalParam(globals_, id, clamped);
        uint8_t sysex[12]{};
        const size_t len = pulseparams::buildGlobalDumpSysex(sysex, globals_);
        rack_.broadcastPatchMessage(sysex, len);
        return;
    }

    ccState_[s.cc] = static_cast<uint8_t>(clamped);
    const uint8_t ch = pulseparams::activeChannelZeroBased(globals_.midiChannel);
    const uint8_t msg[3] = { static_cast<uint8_t>(0xB0 | ch), s.cc, static_cast<uint8_t>(clamped) };
    rack_.broadcastPatchMessage(msg, 3);
    if (id == pulseparams::ParamId::ArpActive && clamped != 0)
        rack_.releaseSecondaryForArp();
}

void OpenAmPulseProcessor::replayEditBufferToHardwareLocked() {
    if (!rack_.primaryBoard().isRomLoaded()) return;
    uint8_t sysex[12]{};
    const size_t len = pulseparams::buildGlobalDumpSysex(sysex, globals_);
    rack_.broadcastPatchMessage(sysex, len, true);

    const uint8_t ch = pulseparams::activeChannelZeroBased(globals_.midiChannel);
    for (const auto& s : pulseparams::allParams()) {
        if (s.cc == pulseparams::kNoCc) continue;
        const uint8_t val = static_cast<uint8_t>(pulseparams::clampParam(s, int(ccState_[s.cc])));
        const uint8_t msg[3] = { static_cast<uint8_t>(0xB0 | ch), s.cc, val };
        rack_.broadcastPatchMessage(msg, 3);
    }
    suppressSyncMidiOutSamples_ = int(sampleRate_ * 0.40);
}

void OpenAmPulseProcessor::syncDirtyApvtsToMirrorLocked() {
    for (auto& ap : autoParams_) {
        if (!ap.raw) continue;
        const auto& s = pulseparams::spec(ap.paramId);
        const int cur = pulseparams::clampParam(s, int(std::lround(ap.raw->load())));
        if (cur == ap.lastSent) continue;
        ap.lastSent = cur;
        if (s.cc == pulseparams::kNoCc) {
            pulseparams::writeGlobalParam(globals_, ap.paramId, cur);
            continue;
        }
        ccState_[s.cc] = static_cast<uint8_t>(cur);
    }
}

void OpenAmPulseProcessor::sendHardwareSyncRequestsLocked() {
    auto& board0 = rack_.primaryBoard();
    if (!board0.isRomLoaded()) return;
    static constexpr uint8_t kCtrlDumpReq[6] = { 0xF0, 0x3E, 0x0B, 0x7F, 0x4B, 0xF7 };
    static constexpr uint8_t kGlbDumpReq[6]  = { 0xF0, 0x3E, 0x0B, 0x7F, 0x48, 0xF7 };
    board0.queueMidiMessage(kCtrlDumpReq, sizeof(kCtrlDumpReq));
    board0.queueMidiMessage(kGlbDumpReq, sizeof(kGlbDumpReq));
    suppressSyncMidiOutSamples_ = int(sampleRate_ * 0.40);
}

void OpenAmPulseProcessor::mirrorIncomingMidiLocked(const uint8_t* data, size_t len) {
    if (data == nullptr || len == 0) return;
    if (data[0] == 0xF0) {
        pulseparams::parseProgramDumpSysex(data, len, ccState_);
        pulseparams::parseGlobalDumpSysex(data, len, globals_);
        return;
    }
    if (len >= 3 && (data[0] & 0xF0) == 0xB0) {
        const uint8_t cc = data[1] & 0x7F;
        const uint8_t val = data[2] & 0x7F;
        const int idx = pulseparams::indexForCc(cc);
        if (idx >= 0) {
            const auto& s = pulseparams::allParams()[size_t(idx)];
            if (int(val) >= s.minVal && int(val) <= s.maxVal)
                ccState_[cc] = val;
        }
    }
}

void OpenAmPulseProcessor::processUiCommandsLocked() {
    auto& board0 = rack_.primaryBoard();
    auto dispatchSysex = [&](const uint8_t* sx, size_t len) {
        if (len == 0) return;
        const bool isPulseReq = (len >= 5 && sx[0] == 0xF0u && sx[1] == 0x3Eu && sx[2] == 0x0Bu && sx[4] >= 0x40u);
        if (isPulseReq) {
            board0.queueMidiMessage(sx, len);
            return;
        }
        const bool isProgDump = (len == 77 && sx[0] == 0xF0u && sx[1] == 0x3Eu && sx[2] == 0x0Bu
                                 && (sx[4] == 0x00u || sx[4] == 0x01u));
        mirrorIncomingMidiLocked(sx, len);
        rack_.broadcastPatchMessage(sx, len, isProgDump);
        if (isProgDump && ccState_[102] != 0)
            rack_.releaseSecondaryForArp();
    };

    // 1. Drain lock-free SysEx FIFO frame-by-frame (splitting on F0..F7) so back-to-back dumps never concatenate
    uint8_t sxBuf[256];
    size_t sxCount = 0;
    uint8_t sxByte = 0;
    int popped = 0;
    while (popped < 512 && sysexTxFifo_.pop(sxByte)) {
        ++popped;
        if (sxByte == 0xF0 && sxCount > 0) {
            dispatchSysex(sxBuf, sxCount);
            sxCount = 0;
        }
        if (sxCount < sizeof(sxBuf))
            sxBuf[sxCount++] = sxByte;
        if (sxByte == 0xF7) {
            dispatchSysex(sxBuf, sxCount);
            sxCount = 0;
        }
    }
    if (sxCount > 0) {
        dispatchSysex(sxBuf, sxCount);
    }

    const uint8_t activeCh = pulseparams::activeChannelZeroBased(globals_.midiChannel);

    UiCmd c;
    while (uiCmdFifo_.pop(c)) {
        switch (c.type) {
            case CmdType::ButtonState: {
                const int btnIdx = std::clamp(c.arg1, 0, 3);
                const bool pressed = (c.arg2 != 0);
                if (pressed) {
                    board0.setButton(static_cast<pulse::PulseBoard::Button>(btnIdx), true);
                    btnHoldSamples_[btnIdx] = board0.isRomLoaded() ? int(sampleRate_ * 0.14) : 0;
                    btnPendingRelease_[btnIdx] = false;
                } else if (btnHoldSamples_[btnIdx] > 0) {
                    btnPendingRelease_[btnIdx] = true;
                } else {
                    board0.setButton(static_cast<pulse::PulseBoard::Button>(btnIdx), false);
                }
                if (pressed && !virtualBtnPrev_[btnIdx]
                    && (btnIdx == pulse::PulseBoard::BtnDown || btnIdx == pulse::PulseBoard::BtnUp)
                    && !(board0.isRomLoaded() ? board0.getState().shiftPage2 : virtualShiftPage2_)) {
                    activeBundledSlot_.store(-1, std::memory_order_relaxed);
                    pendingBundledMask_ = 0;
                }
                if (!board0.isRomLoaded() && pressed && !virtualBtnPrev_[btnIdx]) {
                    if (btnIdx == pulse::PulseBoard::BtnDown)  virtualProgram_ = uint8_t((virtualProgram_ + 99) % 100);
                    if (btnIdx == pulse::PulseBoard::BtnUp)    virtualProgram_ = uint8_t((virtualProgram_ + 1) % 100);
                    if (btnIdx == pulse::PulseBoard::BtnMode)  virtualActiveRow_ = uint8_t((virtualActiveRow_ + 1) % 6);
                    if (btnIdx == pulse::PulseBoard::BtnShift) virtualShiftPage2_ = !virtualShiftPage2_;
                }
                virtualBtnPrev_[btnIdx] = pressed;
                break;
            }
            case CmdType::ButtonTap: {
                const int idx = std::clamp(c.arg1, 0, 3);
                board0.setButton(static_cast<pulse::PulseBoard::Button>(idx), true);
                tapReleaseSamples_[idx] = int(sampleRate_ * 0.14);
                if ((idx == pulse::PulseBoard::BtnDown || idx == pulse::PulseBoard::BtnUp)
                    && !(board0.isRomLoaded() ? board0.getState().shiftPage2 : virtualShiftPage2_)) {
                    activeBundledSlot_.store(-1, std::memory_order_relaxed);
                    pendingBundledMask_ = 0;
                }
                if (!board0.isRomLoaded()) {
                    if (idx == pulse::PulseBoard::BtnDown)  virtualProgram_ = uint8_t((virtualProgram_ + 99) % 100);
                    if (idx == pulse::PulseBoard::BtnUp)    virtualProgram_ = uint8_t((virtualProgram_ + 1) % 100);
                    if (idx == pulse::PulseBoard::BtnMode)  virtualActiveRow_ = uint8_t((virtualActiveRow_ + 1) % 6);
                    if (idx == pulse::PulseBoard::BtnShift) virtualShiftPage2_ = !virtualShiftPage2_;
                }
                break;
            }
            case CmdType::PotValue:
                board0.setPot(uint8_t(c.arg1), uint8_t(c.arg2));
                if (!board0.isRomLoaded() && virtualActiveRow_ == 3 && c.arg1 == 2)
                    virtualModSlot_ = uint8_t(std::clamp(c.arg2 >> 6, 0, 3));
                break;
            case CmdType::SelectRowPage:
                if (!board0.isRomLoaded()) {
                    virtualActiveRow_ = uint8_t(std::clamp(c.arg1, 0, 5));
                    virtualShiftPage2_ = (c.arg2 != 0);
                    pendingRowTarget_ = -1;
                    pendingPageTarget_ = -1;
                    break;
                }
                pendingRowTarget_ = c.arg1;
                pendingPageTarget_ = c.arg2;
                break;
            case CmdType::SetParam:
                if (c.arg1 >= 0 && c.arg1 < int(pulseparams::kParamCount))
                    applyParamToHardwareLocked(static_cast<pulseparams::ParamId>(c.arg1), c.arg2);
                break;
            case CmdType::RequestSync:
                pendingSyncDelaySamples_ = int(sampleRate_ * 0.08);
                break;
            case CmdType::MidiShort:
                if (c.byteLen > 0) {
                    if (c.bytes[0] >= 0x80 && c.bytes[0] < 0xF0)
                        c.bytes[0] = static_cast<uint8_t>((c.bytes[0] & 0xF0) | activeCh);
                    const uint8_t st = c.bytes[0] & 0xF0;
                    if (c.byteLen == 2 && st == 0xC0) {
                        virtualProgram_ = uint8_t(std::clamp<int>(c.bytes[1] & 0x7F, 0, 99));
                        activeBundledSlot_.store(-1, std::memory_order_relaxed);
                        pendingBundledMask_ = 0;
                        rack_.broadcastProgramChange(c.bytes, c.byteLen, virtualProgram_);
                        break;
                    }
                    if (c.byteLen == 3 && st == 0x90 && c.bytes[2] > 0) {
                        const uint8_t n = c.bytes[1] & 0x7F;
                        rack_.noteOn(c.bytes[0], n, c.bytes[2], ccState_, globals_);
                        heldNotes_[n] = true;
                        break;
                    }
                    if (c.byteLen == 3 && (st == 0x80 || (st == 0x90 && c.bytes[2] == 0))) {
                        const uint8_t n = c.bytes[1] & 0x7F;
                        rack_.noteOff(c.bytes[0], n, c.bytes[2]);
                        heldNotes_[n] = false;
                        break;
                    }
                    if (c.byteLen == 3 && st == 0xE0) {
                        rack_.setPitchBend(c.bytes[0], c.bytes[1], c.bytes[2]);
                        break;
                    }
                    if (c.byteLen == 2 && st == 0xD0) {
                        rack_.setChannelPressure(c.bytes[0], c.bytes[1]);
                        break;
                    }
                    if (c.byteLen == 3 && st == 0xB0) {
                        const uint8_t cc = c.bytes[1] & 0x7F;
                        const uint8_t val = c.bytes[2] & 0x7F;
                        if (cc == 1) { rack_.setModWheel(c.bytes[0], val); break; }
                        if (cc == 2) { rack_.setBreath(c.bytes[0], val); break; }
                        if (cc == 64) { rack_.setSustain(c.bytes[0], val >= 64); break; }
                        if (pulseparams::indexForCc(cc) >= 0) {
                            mirrorIncomingMidiLocked(c.bytes, c.byteLen);
                            rack_.broadcastPatchMessage(c.bytes, c.byteLen);
                            if (cc == 102 && val != 0) rack_.releaseSecondaryForArp();
                            break;
                        }
                        if (cc == globals_.controlX) { rack_.setControlX(c.bytes[0], cc, val); break; }
                    }
                    mirrorIncomingMidiLocked(c.bytes, c.byteLen);
                    rack_.broadcastRealtimeOrClock(c.bytes, c.byteLen);
                }
                break;
            case CmdType::SwitchRom: {
                const bool wantPlus = (c.arg1 != 0);
                if (wantPlus && !pulsePlusRomBytes_.empty()) {
                    board0.saveNvram(savedNvram_.data());
                    hasSavedNvram_ = true;
                    usingPulsePlus_ = true;
                    bootSelectedRomLocked(true);
                } else if (!wantPlus && !pulseRomBytes_.empty()) {
                    board0.saveNvram(savedNvram_.data());
                    hasSavedNvram_ = true;
                    usingPulsePlus_ = false;
                    bootSelectedRomLocked(true);
                }
                break;
            }
            case CmdType::Reboot:
                if (c.arg1 == 0) { board0.saveNvram(savedNvram_.data()); hasSavedNvram_ = true; }
                else             { hasSavedNvram_ = false; activeBundledSlot_.store(-1, std::memory_order_relaxed); pendingBundledMask_ = 0; }
                bootSelectedRomLocked(c.arg1 == 0);
                break;
            case CmdType::Panic: {
                heldNotes_.fill(false);
                rack_.allSoundOff(activeCh);
                unisonEnsemble_.reset();
                safetyLimiter_.reset();
                postFx_.reset();
                break;
            }
        }
    }
}

void OpenAmPulseProcessor::pollDawAutomationLocked() {
    for (auto& ap : autoParams_) {
        if (!ap.raw) continue;
        const auto& s = pulseparams::spec(ap.paramId);
        const float val = ap.ccEntry ? MidiCcMapping::valueForEntry(ap.ccEntry) : ap.raw->load(std::memory_order_relaxed);
        const int cur = pulseparams::clampParam(s, int(std::lround(val)));
        if (cur != ap.lastSent)
            applyParamToHardwareLocked(ap.paramId, cur);
    }
}

void OpenAmPulseProcessor::emitMidiClockIfNeededLocked(int numSamples, double bpm, bool playing) {
    if (playing && !hostWasPlaying_) {
        const uint8_t start = 0xFA;
        rack_.broadcastRealtimeOrClock(&start, 1);
        midiClockPhase_ = 0.0;
    } else if (!playing && hostWasPlaying_) {
        const uint8_t stop = 0xFC;
        rack_.broadcastRealtimeOrClock(&stop, 1);
    }
    hostWasPlaying_ = playing;
    if (!playing) return;

    const double safeBpm = std::clamp(std::isfinite(bpm) ? bpm : 120.0, 20.0, 300.0);
    const double clocksPerSample = (safeBpm * 24.0) / (60.0 * sampleRate_);
    midiClockPhase_ += clocksPerSample * static_cast<double>(numSamples);
    while (midiClockPhase_ >= 1.0) {
        const uint8_t clk = 0xF8;
        rack_.broadcastRealtimeOrClock(&clk, 1);
        midiClockPhase_ -= 1.0;
    }
}

void OpenAmPulseProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    // The host drops MIDI while bypassed, so a note-off sent then would be lost.
    // A lock miss tries again in the next bypassed block.
    std::unique_lock<std::mutex> lock(hwMutex_, std::defer_lock);
    if (!bypassReleased_ && lock.try_lock()) {
        releaseHeldNotesLocked();
        deferredMidi_.clear();
        bypassReleased_ = true;
    }
    buffer.clear();
}

void OpenAmPulseProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    bypassReleased_ = false;
    const auto t0 = std::chrono::steady_clock::now();

    const int numSamples = buffer.getNumSamples();
    const int numOutCh = getTotalNumOutputChannels();
    const int numInCh = getTotalNumInputChannels();
    if (numSamples <= 0 || numOutCh <= 0) {
        // Keep MIDI from a zero-sample VST3 call for the next block.
        deferredMidi_.addEvents(midiMessages, 0, -1, 0);
        midiMessages.clear();
        return;
    }

    std::unique_lock<std::mutex> lock(hwMutex_, std::try_to_lock);
    int retry = 0;
    while (!lock.owns_lock() && retry < 8) {
        int spin = 0;
        while (spin < 64) {
#if defined(_M_X64) || defined(_M_IX86) || defined(__i386__) || defined(__x86_64__)
            _mm_pause();
#elif defined(__aarch64__)
            __asm__ __volatile__("yield" ::: "memory");
#endif
            ++spin;
        }
        (void)lock.try_lock();
        ++retry;
    }
    if (!lock.owns_lock()) {
        // Keep the MIDI for the next block, so a note-off is not lost while another thread holds the lock.
        deferredMidi_.addEvents(midiMessages, 0, -1, 0);
        midiMessages.clear();
        buffer.clear();
        return;
    }

    const auto rt = rtSettings_.read();
    auto& board0 = rack_.primaryBoard();
    processUiCommandsLocked();
    pollDawAutomationLocked();

    for (int i = 0; i < 4; ++i) {
        if (tapReleaseSamples_[i] > 0) {
            tapReleaseSamples_[i] -= numSamples;
            if (tapReleaseSamples_[i] <= 0) {
                tapReleaseSamples_[i] = 0;
                board0.setButton(static_cast<pulse::PulseBoard::Button>(i), false);
            }
        }
        if (btnHoldSamples_[i] > 0) {
            btnHoldSamples_[i] -= numSamples;
            if (btnHoldSamples_[i] <= 0) {
                btnHoldSamples_[i] = 0;
                if (btnPendingRelease_[i]) {
                    btnPendingRelease_[i] = false;
                    board0.setButton(static_cast<pulse::PulseBoard::Button>(i), false);
                }
            }
        }
    }

    if (pendingStepCooldown_ > 0) pendingStepCooldown_ -= numSamples;
    if (board0.isRomLoaded() && pendingStepCooldown_ <= 0 && (pendingRowTarget_ >= 0 || pendingPageTarget_ >= 0)) {
        const auto st = board0.getState();
        if (pendingRowTarget_ >= 0 && st.activeRow != pendingRowTarget_) {
            board0.setButton(pulse::PulseBoard::BtnMode, true);
            tapReleaseSamples_[pulse::PulseBoard::BtnMode] = int(sampleRate_ * 0.08);
            pendingStepCooldown_ = int(sampleRate_ * 0.16);
        } else if (pendingPageTarget_ >= 0 && (st.shiftPage2 ? 1 : 0) != pendingPageTarget_) {
            board0.setButton(pulse::PulseBoard::BtnShift, true);
            tapReleaseSamples_[pulse::PulseBoard::BtnShift] = int(sampleRate_ * 0.08);
            pendingStepCooldown_ = int(sampleRate_ * 0.16);
        } else {
            pendingRowTarget_ = -1;
            pendingPageTarget_ = -1;
        }
    }

    if (pendingReplayDelaySamples_ > 0) {
        pendingReplayDelaySamples_ -= numSamples;
        if (pendingReplayDelaySamples_ <= 0) {
            pendingReplayDelaySamples_ = 0;
            pendingStateReplay_ = false;
            replayEditBufferToHardwareLocked();
        }
    }
    if (pendingSyncDelaySamples_ > 0) {
        pendingSyncDelaySamples_ -= numSamples;
        if (pendingSyncDelaySamples_ <= 0) {
            pendingSyncDelaySamples_ = 0;
            if (!pendingStateReplay_) sendHardwareSyncRequestsLocked();
        }
    }
    if (suppressSyncMidiOutSamples_ > 0)
        suppressSyncMidiOutSamples_ = std::max(0, suppressSyncMidiOutSamples_ - numSamples);

    double hostBpm = 120.0;
    bool hostPlaying = false;
    if (auto* ph = getPlayHead()) {
        if (const auto pos = ph->getPosition()) {
            if (const auto bpm = pos->getBpm()) hostBpm = *bpm;
            hostPlaying = pos->getIsPlaying();
        }
    }
    emitMidiClockIfNeededLocked(numSamples, hostBpm, hostPlaying);

    // Zero-allocation capture of optional Pulse+ external audio input into pre-allocated scratch buffers
    const int safeN = std::min(numSamples, static_cast<int>(rtTmpL_.size()));
    const float* extPtrL = nullptr;
    const float* extPtrR = nullptr;
    if (board0.isPulsePlus() && numInCh > 0 && safeN > 0) {
        std::memcpy(rtExtL_.data(), buffer.getReadPointer(0), sizeof(float) * size_t(safeN));
        extPtrL = rtExtL_.data();
        if (numInCh > 1) {
            std::memcpy(rtExtR_.data(), buffer.getReadPointer(1), sizeof(float) * size_t(safeN));
            extPtrR = rtExtR_.data();
        }
    }

    auto handleMidiMsg = [&](const juce::MidiMessage& msg) {
        const uint8_t* raw = msg.getRawData();
        const int sz = msg.getRawDataSize();
        if (raw == nullptr || sz <= 0) return;
        if (msg.isSysEx()) {
            const bool isPulseReq = (sz >= 5 && raw[1] == 0x3Eu && raw[2] == 0x0Bu && raw[4] >= 0x40u);
            if (isPulseReq) {
                board0.queueMidiMessage(raw, size_t(sz));
                return;
            }
            const bool isProgDump = (sz == 77 && raw[1] == 0x3Eu && raw[2] == 0x0Bu
                                     && (raw[4] == 0x00u || raw[4] == 0x01u));
            mirrorIncomingMidiLocked(raw, size_t(sz));
            rack_.broadcastPatchMessage(raw, size_t(sz), isProgDump);
            if (isProgDump && ccState_[102] != 0) rack_.releaseSecondaryForArp();
            return;
        }
        if (rt.midiChannelFilter > 0 && msg.getChannel() != rt.midiChannelFilter) return;
        if (msg.isController()) {
            const int cc = msg.getControllerNumber();
            const int val = msg.getControllerValue();
            if (cc == 120) {
                heldNotes_.fill(false);
                rack_.allSoundOff(raw[0] & 0x0Fu);
                unisonEnsemble_.reset();
                safetyLimiter_.reset();
                postFx_.reset();
                return;
            }
            if (cc == 123) {
                heldNotes_.fill(false);
                rack_.allNotesOff(raw[0] & 0x0Fu);
                return;
            }
            if (cc == 121) {
                pitchBendNorm_.store(0.0f, std::memory_order_relaxed);
                modWheelNorm_.store(0.0f, std::memory_order_relaxed);
                midiCc_.clearPerformance();
                rack_.resetAllControllers(raw[0]);
                return;
            }
            if (midiCc_.applyCc(cc, val)) {
                pollDawAutomationLocked();
                return;
            }
            if (cc == 64 && rt.sustainInverted) {
                rack_.setSustain(raw[0], val < 64);
                return;
            }
            // The firmware holds the pedal for any value above 0, but MIDI reads 0 to 63 as up.
            if (cc == 64) {
                rack_.setSustain(raw[0], val >= 64);
                return;
            }
            if (cc == 1) {
                modWheelNorm_.store(float(val) / 127.0f, std::memory_order_relaxed);
                rack_.setModWheel(raw[0], uint8_t(val));
                return;
            }
            if (cc == 2) {
                rack_.setBreath(raw[0], uint8_t(val));
                return;
            }
            if (pulseparams::indexForCc(uint8_t(cc)) >= 0) {
                mirrorIncomingMidiLocked(raw, size_t(sz));
                rack_.broadcastPatchMessage(raw, size_t(sz));
                if (cc == 102 && val != 0) rack_.releaseSecondaryForArp();
                return;
            }
            if (cc == int(globals_.controlX)) {
                rack_.setControlX(raw[0], uint8_t(cc), uint8_t(val));
                return;
            }
            rack_.broadcastRealtimeOrClock(raw, size_t(sz));
            return;
        }
        if (msg.isProgramChange()) {
            if (rt.ignoreProgramChange) return;
            midiCc_.clearPerformance();
            activeBundledSlot_.store(-1, std::memory_order_relaxed);
            pendingBundledMask_ = 0;
            virtualProgram_ = uint8_t(std::clamp(msg.getProgramChangeNumber(), 0, 99));
            rack_.broadcastProgramChange(raw, size_t(sz), virtualProgram_);
            return;
        }
        if (msg.isPitchWheel()) {
            pitchBendNorm_.store((float(msg.getPitchWheelValue()) - 8192.0f) / 8192.0f, std::memory_order_relaxed);
            rack_.setPitchBend(raw[0], raw[1], raw[2]);
            return;
        }
        if (msg.isChannelPressure()) {
            rack_.setChannelPressure(raw[0], uint8_t(msg.getChannelPressureValue()));
            return;
        }
        if (msg.isNoteOn()) {
            const int note = suite::applyScaleLock(msg.getNoteNumber(), rt.scaleLockRoot,
                                                   static_cast<suite::ScaleLockType>(rt.scaleLockType));
            const uint8_t vel = static_cast<uint8_t>(suite::shapeVelocity127(msg.getVelocity(), rt.velocityCurve));
            rack_.noteOn(raw[0], note, vel, ccState_, globals_);
            heldNotes_[note & 0x7F] = (vel > 0);
            return;
        }
        if (msg.isNoteOff(true)) {
            const int note = suite::applyScaleLock(msg.getNoteNumber(), rt.scaleLockRoot,
                                                   static_cast<suite::ScaleLockType>(rt.scaleLockType));
            rack_.noteOff(raw[0], note, raw[2]);
            heldNotes_[note & 0x7F] = false;
            return;
        }
        mirrorIncomingMidiLocked(raw, size_t(sz));
        rack_.broadcastRealtimeOrClock(raw, size_t(sz));
    };

    // Sample-accurate MIDI sub-block rendering into pre-allocated scratch buffers (zero heap allocs!)
    std::memset(rtTmpL_.data(), 0, sizeof(float) * size_t(safeN));
    std::memset(rtTmpR_.data(), 0, sizeof(float) * size_t(safeN));
    for (const auto metadata : deferredMidi_)
        handleMidiMsg(metadata.getMessage());
    deferredMidi_.clear();
    int cursor = 0;
    for (const auto metadata : midiMessages) {
        const int evPos = std::clamp(metadata.samplePosition, cursor, safeN);
        if (evPos > cursor) {
            const int len = evPos - cursor;
            rack_.renderBlock(rtTmpL_.data() + cursor, rtTmpR_.data() + cursor,
                              rtVoiceL_.data(), rtVoiceR_.data(), len,
                              extPtrL ? extPtrL + cursor : nullptr,
                              extPtrR ? extPtrR + cursor : nullptr);
            cursor = evPos;
        }
        handleMidiMsg(metadata.getMessage());
    }
    if (cursor < safeN) {
        const int len = safeN - cursor;
        rack_.renderBlock(rtTmpL_.data() + cursor, rtTmpR_.data() + cursor,
                          rtVoiceL_.data(), rtVoiceR_.data(), len,
                          extPtrL ? extPtrL + cursor : nullptr,
                          extPtrR ? extPtrR + cursor : nullptr);
    }
    midiMessages.clear();

    const float masterGain = masterGainCcEntry_ ? MidiCcMapping::valueForEntry(masterGainCcEntry_) : midiCc_.valueFor("master_gain");
    for (int i = 0; i < safeN; ++i) {
        const float g = masterGainRamp_.next(masterGain);
        rtTmpL_[size_t(i)] *= g;
        rtTmpR_[size_t(i)] *= g;
    }

    unisonEnsemble_.process(rtTmpL_.data(), rtTmpR_.data(), safeN, unisonRefs_.read());

    // Phase 3 optional bypassable Studio Post-FX Rack (bypassed by default!)
    postFx_.process(rtTmpL_.data(), rtTmpR_.data(), safeN, rt.postFx, hostBpm);

    // Master Volume + Safety Limiter
    safetyLimiter_.setMasterVolumeDb(rt.masterVolumeDb);
    safetyLimiter_.setMode(suite::SafetyLimiter::effectiveMode(rt.limiterMode, rt.zeroLatencyMode));
    safetyLimiter_.setCeilingDb(rt.limiterCeilingDb);
    safetyLimiter_.process(rtTmpL_.data(), rtTmpR_.data(), safeN);

    auto& bridge = suite::StandaloneAudioBridge::instance();
    bridge.mixMetronomeIfEnabled(rtTmpL_.data(), rtTmpR_.data(), safeN, sampleRate_);
    const float* tapPtrs[2] = { rtTmpL_.data(), rtTmpR_.data() };
    bridge.tapAudioBlock(tapPtrs, 2, safeN);

    if (numOutCh >= 2) {
        std::memcpy(buffer.getWritePointer(0), rtTmpL_.data(), sizeof(float) * size_t(safeN));
        std::memcpy(buffer.getWritePointer(1), rtTmpR_.data(), sizeof(float) * size_t(safeN));
        for (int ch = 2; ch < numOutCh; ++ch) buffer.clear(ch, 0, numSamples);
    } else {
        float* outM = buffer.getWritePointer(0);
        for (int i = 0; i < safeN; ++i) outM[i] = 0.5f * (rtTmpL_[size_t(i)] + rtTmpR_[size_t(i)]);
    }

    // Zero-allocation hardware MIDI Out framing (SysEx + realtime + channel messages)
    uint8_t outByte = 0;
    const bool forwardMidiOut = (suppressSyncMidiOutSamples_ <= 0);
    while (board0.popMidiOutByte(outByte)) {
        const auto ev = txParser_.feed(outByte);
        if (ev.kind == pulseparams::MidiOutStreamParser::EventKind::Sysex) {
            const auto prevCc = ccState_;
            const auto prevGlb = globals_;
            const bool gotProg = pulseparams::parseProgramDumpSysex(ev.sysexData, ev.sysexLen, ccState_);
            const bool gotGlb = pulseparams::parseGlobalDumpSysex(ev.sysexData, ev.sysexLen, globals_);
            if (gotProg || gotGlb)
                rack_.clearHwProgramSyncPending();
            if (ccState_ != prevCc || std::memcmp(&globals_, &prevGlb, sizeof(globals_)) != 0)
                rack_.markPatchDirty(true);
            SysexDumpPod dump;
            dump.len = std::min(ev.sysexLen, dump.data.size());
            if (dump.len > 0) std::memcpy(dump.data.data(), ev.sysexData, dump.len);
            dump.seq = ++sysexDumpSeq_;
            sysexDumpBuf_.publish(dump);
        } else if (ev.kind == pulseparams::MidiOutStreamParser::EventKind::ChannelMsg) {
            if ((ev.shortBytes[0] & 0xF0) == 0xB0 && ev.shortLen == 3) {
                const uint8_t cc = ev.shortBytes[1] & 0x7F;
                const uint8_t val = ev.shortBytes[2] & 0x7F;
                const int idx = pulseparams::indexForCc(cc);
                if (idx >= 0) {
                    const auto& s = pulseparams::allParams()[size_t(idx)];
                    const uint8_t clamped = static_cast<uint8_t>(pulseparams::clampParam(s, int(val)));
                    if (ccState_[cc] != clamped) {
                        ccState_[cc] = clamped;
                        rack_.markPatchDirty(false);
                    }
                }
            }
        }
        if (forwardMidiOut)
            midiOutFramer_.pushByteToMidiBuffer(outByte, 0, midiMessages);
    }

    if (board0.isRomLoaded()) {
        const auto st = board0.getState();
        if (st.bootComplete) {
            const bool hadPrevRam = hasLastPatchRam_;
            if (!hadPrevRam) {
                pulseparams::syncKnownRamToCc(st.patchRam, ccState_);
                hasLastPatchRam_ = true;
            }
            if (hadPrevRam && !pendingStateReplay_) {
                const auto prevCc = ccState_;
                pulseparams::syncChangedRamToCc(st.patchRam, lastPatchRam_, ccState_);
                if (ccState_ != prevCc) {
                    const uint8_t ch = pulseparams::activeChannelZeroBased(globals_.midiChannel);
                    for (const auto& s : pulseparams::allParams()) {
                        if (s.cc == pulseparams::kNoCc || ccState_[s.cc] == prevCc[s.cc]) continue;
                        const uint8_t msg[3] = { static_cast<uint8_t>(0xB0u | ch), s.cc, ccState_[s.cc] };
                        rack_.mirrorPatchEditToActiveSecondary(msg, 3);
                    }
                }
            }
            lastPatchRam_ = st.patchRam;
            if (int(st.program) != lastSyncedProgram_) {
                lastSyncedProgram_ = int(st.program);
                if (!pendingStateReplay_) {
                    const uint8_t ch = pulseparams::activeChannelZeroBased(globals_.midiChannel);
                    const uint8_t pc[2] = { static_cast<uint8_t>(0xC0u | ch), st.program };
                    rack_.onPrimaryProgramChanged(pc, 2, st.program);
                    pendingSyncDelaySamples_ = int(sampleRate_ * 0.06);
                    const int active = activeBundledSlot_.load(std::memory_order_relaxed);
                    const uint64_t bit = (st.program < kAlanMBankSlots) ? (uint64_t{ 1 } << st.program) : 0;
                    if (bit != 0 && (pendingBundledMask_ & bit) != 0) {
                        pendingBundledMask_ = (int(st.program) == active) ? 0 : (pendingBundledMask_ & ~bit);
                    } else if (active >= 0) {
                        activeBundledSlot_.store(-1, std::memory_order_relaxed);
                        pendingBundledMask_ = 0;
                    }
                }
            }
        }
    }

    const auto t1 = std::chrono::steady_clock::now();
    const double blockUs = (static_cast<double>(safeN) / sampleRate_) * 1e6;
    const double spentUs = std::chrono::duration<double, std::micro>(t1 - t0).count();
    const float instantPct = (blockUs > 1.0) ? static_cast<float>(std::clamp(spentUs / blockUs * 100.0, 0.0, 100.0)) : 0.0f;
    lastCpuPct_ = 0.85f * lastCpuPct_ + 0.15f * instantPct;

    publishSnapshotLocked();
}

void OpenAmPulseProcessor::publishSnapshotLocked() {
    UiSnapshotPod s;
    const auto& board0 = rack_.primaryBoard();
    const auto hw = board0.getState();
    s.romLoaded = hw.romLoaded;
    s.bootComplete = hw.bootComplete;
    s.isPulsePlus = hw.isPulsePlus;
    s.midiLed = hw.midiLed;
    s.activeVoices = rack_.activeVoiceCount();
    s.gateActive = rack_.hasAnyGateActive();
    s.hardSync = hw.hardSync;
    s.program = hw.program;
    s.activeRow = hw.activeRow;
    s.shiftPage2 = hw.shiftPage2;
    for (size_t i = 0; i < 6; ++i) s.rowLeds[i] = hw.rowLeds[i];
    s.segDigits = hw.segDigits;
    copyCString(s.displayText, hw.displayText.c_str());
    s.slavePortB = hw.slavePortB;
    s.dac12 = hw.dac12;
    s.patchRam = hw.patchRam;
    s.env1Val = hw.env1Val;
    s.env2Val = hw.env2Val;
    s.lfo1Val = hw.lfo1Val;
    s.lfo2Val = hw.lfo2Val;

    if (!board0.isRomLoaded()) {
        s.activeRow = virtualActiveRow_;
        s.shiftPage2 = virtualShiftPage2_;
        s.rowLeds[virtualActiveRow_] = true;
        s.program = virtualProgram_;
        s.patchRam[0x4E] = virtualModSlot_;
    }
    rack_.copyScope(s.scopeL.data(), s.scopeR.data());
    s.peakL = safetyLimiter_.peakL();
    s.peakR = safetyLimiter_.peakR();
    s.limiterGrDb = safetyLimiter_.gainReductionDb();
    s.clipped = safetyLimiter_.clipped();
    s.cpuLoadPct = lastCpuPct_;
    s.cutoffHz = rack_.primaryEngine().currentCutoffHz();
    s.resonanceK = rack_.primaryEngine().currentResonanceK();
    for (int i = 0; i < 6; ++i) s.pots[size_t(i)] = board0.getPot(uint8_t(i));
    s.ccValues = ccState_;
    s.globals = globals_;
    s.masterGain = 0.90f;
    if (masterGainParam_ != nullptr)
        s.masterGain = masterGainParam_->load(std::memory_order_relaxed);
    if (masterGainCcEntry_ != nullptr)
        s.masterGain = MidiCcMapping::valueForEntry(masterGainCcEntry_);
    s.pitchBend = pitchBendNorm_.load(std::memory_order_relaxed);
    s.modWheel = modWheelNorm_.load(std::memory_order_relaxed);
    s.hasPulseRom = !pulseRomBytes_.empty();
    s.hasPulsePlusRom = !pulsePlusRomBytes_.empty();
    s.usingPulsePlus = usingPulsePlus_;
    copyCString(s.romStatus, romStatusBuf_);
    s.heldNotes = heldNotes_;
    s.audioSeq = ++audioSeq_;
    currentProgram_.store(s.program, std::memory_order_relaxed);
    snapPodBuf_.publish(s);
}

OpenAmPulseProcessor::UiSnapshot OpenAmPulseProcessor::getUiSnapshot() const {
    const auto pod = snapPodBuf_.read();
    UiSnapshot s;
    s.hw.romLoaded = pod.romLoaded;
    s.hw.bootComplete = pod.bootComplete;
    s.hw.isPulsePlus = pod.isPulsePlus;
    s.hw.midiLed = pod.midiLed;
    s.hw.gateActive = pod.gateActive;
    s.hw.hardSync = pod.hardSync;
    s.hw.program = pod.program;
    s.hw.activeRow = pod.activeRow;
    s.hw.shiftPage2 = pod.shiftPage2;
    for (size_t i = 0; i < 6; ++i) s.hw.rowLeds[i] = pod.rowLeds[i];
    s.hw.segDigits = pod.segDigits;
    s.hw.displayText = pod.displayText;
    s.hw.slavePortB = pod.slavePortB;
    s.hw.dac12 = pod.dac12;
    s.hw.patchRam = pod.patchRam;
    s.hw.env1Val = pod.env1Val;
    s.hw.env2Val = pod.env2Val;
    s.hw.lfo1Val = pod.lfo1Val;
    s.hw.lfo2Val = pod.lfo2Val;
    s.scopeL = pod.scopeL;
    s.scopeR = pod.scopeR;
    s.peakL = pod.peakL;
    s.peakR = pod.peakR;
    s.limiterGrDb = pod.limiterGrDb;
    s.clipped = pod.clipped;
    s.activeVoices = pod.activeVoices;
    s.cpuLoadPct = pod.cpuLoadPct;
    s.cutoffHz = pod.cutoffHz;
    s.resonanceK = pod.resonanceK;
    s.pots = pod.pots;
    s.ccValues = pod.ccValues;
    s.globals = pod.globals;
    s.masterGain = pod.masterGain;
    s.pitchBend = pod.pitchBend;
    s.modWheel = pod.modWheel;
    s.hasPulseRom = pod.hasPulseRom;
    s.hasPulsePlusRom = pod.hasPulsePlusRom;
    s.usingPulsePlus = pod.usingPulsePlus;
    s.romStatus = pod.romStatus;
    s.heldNotes = pod.heldNotes;

    // Merge pending UI-thread edits made before the next processBlock() runs (prevents UI snap-back!)
    {
        std::lock_guard<std::mutex> ovLock(uiOverlayMutex_);
        if (uiOverlay_.masterAtAudioSeq > pod.audioSeq)
            s.masterGain = uiOverlay_.masterGain;
        if (uiOverlay_.globalsAtAudioSeq > pod.audioSeq)
            s.globals = uiOverlay_.globals;
        for (size_t cc = 0; cc < 128; ++cc) {
            if (uiOverlay_.ccAtAudioSeq[cc] > pod.audioSeq) {
                s.ccValues[cc] = uiOverlay_.cc[cc];
                if (!s.hw.romLoaded) {
                    const int idx = pulseparams::indexForCc(uint8_t(cc));
                    if (idx >= 0) {
                        const auto& sp = pulseparams::allParams()[size_t(idx)];
                        if (sp.ramOffset < s.hw.patchRam.size())
                            s.hw.patchRam[sp.ramOffset] = uiOverlay_.cc[cc];
                    }
                }
            }
        }
    }
    return s;
}

suite::HardwareRomInfo OpenAmPulseProcessor::buildHardwareRomInfo() const {
    std::lock_guard<std::mutex> lock(hwMutex_);
    suite::HardwareRomInfo info;
    info.isHardwareEmulator = true;
    info.expectedFiles = "Pulse / Pulse+ v2.01 32 KB EPROM (pulse_v201.bin / pulse_plus_v201.bin)";
    info.loadedPath = usingPulsePlus_ ? pulsePlusRomPath_ : pulseRomPath_;
    info.sha256 = juce::String(loadedRomSha256_);
    info.crc32Hex = rack_.primaryBoard().isRomLoaded() ? juce::String::formatted("0x%08X", loadedRomCrc32_) : "";
    info.firmwareRevision = juce::String(romStatusBuf_);
    info.dspTelemetry = juce::String::formatted(
        "24-Voice Polyphonic Rack (Dual MC68HC11E1 + 3x VCO + 24 dB Ladder) | Load %.1f%%", lastCpuPct_);
    return info;
}

void OpenAmPulseProcessor::setCurrentProgram(int index) {
    const int p = std::clamp(index, 0, 99);
    if (p < kAlanMBankSlots) {
        std::lock_guard<std::mutex> lock(hwMutex_);
        loadBundledPatchLocked(p, false, true);
        return;
    }
    uiSelectProgram(p);
}

juce::String OpenAmPulseProcessor::hardwareProgramName(int index) {
    const int p = std::clamp(index, 0, 99);
    if (p == 99) return "Prn - Random Generator";
    const juce::String num = (p + 1 < 10) ? ("P0" + juce::String(p + 1)) : ("P" + juce::String(p + 1));
    return num + " - " + juce::String(getFactoryPatchHint(p));
}

const juce::String OpenAmPulseProcessor::getProgramName(int index) {
    const int p = std::clamp(index, 0, 99);
    if (p < kAlanMBankSlots) {
        const auto& names = cachedBundledPatchNames();
        if (p < names.size())
            return "P" + juce::String(p + 1).paddedLeft('0', 2) + " - " + names[p];
    }
    return hardwareProgramName(p);
}

juce::String OpenAmPulseProcessor::getActivePatchDisplayName() const {
    const int slot = activeBundledSlot_.load(std::memory_order_relaxed);
    if (slot >= 0 && slot < kAlanMBankSlots) {
        const auto& names = cachedBundledPatchNames();
        if (slot < names.size())
            return "P" + juce::String(slot + 1).paddedLeft('0', 2) + " - " + names[slot];
    }
    return hardwareProgramName(currentProgram_.load(std::memory_order_relaxed));
}

juce::String OpenAmPulseProcessor::activePatchUri() const {
    const int slot = activeBundledSlot_.load(std::memory_order_relaxed);
    if (slot >= 0 && slot < kAlanMBankSlots)
        return juce::String(kAlanMBankId) + "::" + juce::String(slot + 1).paddedLeft('0', 2);
    const int p = std::clamp(currentProgram_.load(std::memory_order_relaxed), 0, 99);
    return juce::String((p < 40) ? "hw_user_ram" : "factory_rom") + "::" + juce::String(p + 1).paddedLeft('0', 2);
}

void OpenAmPulseProcessor::getStateInformation(juce::MemoryBlock& destData) {
    // Copy compact hardware state onto the stack under hwMutex_, then perform ValueTree/XML/Base64 allocations unlocked.
    uint8_t nvram[pulse::PulseBoard::kNvramSize];
    std::array<uint8_t, 128> ccSnap{};
    pulseparams::GlobalState glbSnap{};
    bool usePlusSnap = false;
    int curProg = 0;
    juce::String romPathSnap;
    juce::String plusRomPathSnap;
    {
        std::lock_guard<std::mutex> lock(hwMutex_);
        syncDirtyApvtsToMirrorLocked();
        const auto& board0 = rack_.primaryBoard();
        board0.saveNvram(nvram);
        ccSnap = ccState_;
        glbSnap = globals_;
        usePlusSnap = usingPulsePlus_;
        const int hwProg = int(board0.masterCpu().ram()[0x7E]);
        const int virtProg = int(virtualProgram_);
        curProg = board0.isRomLoaded() ? hwProg : virtProg;
        romPathSnap = pulseRomPath_;
        plusRomPathSnap = pulsePlusRomPath_;
    }

    juce::ValueTree root("OpenPulseState");
    root.setProperty("version", 2, nullptr);
    root.addChild(apvts_.copyState(), -1, nullptr);
    root.setProperty("nvram", juce::MemoryBlock(nvram, sizeof(nvram)).toBase64Encoding(), nullptr);
    root.setProperty("ccState", juce::MemoryBlock(ccSnap.data(), ccSnap.size()).toBase64Encoding(), nullptr);
    root.setProperty("glbStartupProg", int(glbSnap.startupProgram), nullptr);
    root.setProperty("glbTune", int(glbSnap.masterTune), nullptr);
    root.setProperty("glbCtrlX", int(glbSnap.controlX), nullptr);
    root.setProperty("glbMidiCh", int(glbSnap.midiChannel), nullptr);
    root.setProperty("glbDevId", int(glbSnap.deviceId), nullptr);
    root.setProperty("usePulsePlus", usePlusSnap, nullptr);
    root.setProperty("program", curProg, nullptr);
    const int bundledSlot = activeBundledSlot_.load(std::memory_order_relaxed);
    if (bundledSlot >= 0)
        root.setProperty("activeBundledSlot", bundledSlot, nullptr);
    root.setProperty("editorExpanded", editorExpanded_.load(std::memory_order_relaxed), nullptr);
    root.setProperty("romPath", romPathSnap, nullptr);
    root.setProperty("plusRomPath", plusRomPathSnap, nullptr);
    root.setProperty("editorWidth", savedEditorW_.load(std::memory_order_relaxed), nullptr);
    root.setProperty("editorHeight", savedEditorH_.load(std::memory_order_relaxed), nullptr);
    midiCc_.writeState(root);
    if (auto abXml = abSlots_.toXml()) root.addChild(juce::ValueTree::fromXml(*abXml), -1, nullptr);
    if (auto extXml = extSettings_.toXml()) root.addChild(juce::ValueTree::fromXml(*extXml), -1, nullptr);

    if (auto xml = root.createXml())
        copyXmlToBinary(*xml, destData);
}

void OpenAmPulseProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (lastSession_.shouldIgnoreIncomingState()) return;
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml) return;

    bool extRestored = false;
    int restoredLat = 0;
    {
        auto suppress = lastSession_.suppressMarkingDirty();
        const bool isLegacyV1 = xml->hasTagName(apvts_.state.getType());
        const auto root = juce::ValueTree::fromXml(*xml);
        if (!root.isValid()) return;
        stateRestored_ = true;

        bool prevLock = false;
        float prevMasterDb = 0.0f;
        int prevLimiterMode = 0;
        float prevCeilingDb = -0.3f;
        {
            std::lock_guard<std::mutex> lock(hwMutex_);
            prevLock = extSettings_.rt.lockMasterSection;
            prevMasterDb = extSettings_.rt.masterVolumeDb;
            prevLimiterMode = extSettings_.rt.limiterMode;
            prevCeilingDb = extSettings_.rt.limiterCeilingDb;
        }
        auto* masterGainParam = apvts_.getParameter("master_gain");
        const float prevMasterGainNorm = masterGainParam != nullptr ? masterGainParam->getValue() : 0.5f;

        if (isLegacyV1) {
            // Strip legacy v1 non-param attributes before loading APVTS!
            juce::ValueTree cleanParams = root.createCopy();
            for (const char* prop : { "nvram", "ccState", "glbStartupProg", "glbTune", "glbCtrlX",
                                      "glbMidiCh", "glbDevId", "usePulsePlus", "program", "editorExpanded" })
                cleanParams.removeProperty(prop, nullptr);
            apvts_.replaceState(cleanParams);
            suite::resetMissingUnisonParams(apvts_, xml.get());
        } else {
            if (auto paramsTree = root.getChildWithName(apvts_.state.getType()); paramsTree.isValid()) {
                apvts_.replaceState(paramsTree.createCopy());
                const auto paramsXml = paramsTree.createXml();
                suite::resetMissingUnisonParams(apvts_, paramsXml.get());
            } else {
                suite::resetMissingUnisonParams(apvts_, nullptr);
            }
        }
        // replaceState keeps a raw bool value that snaps to the saved value. Snap it here.
        for (auto* param : getParameters())
            if (auto* boolParam = dynamic_cast<juce::AudioParameterBool*>(param))
                param->setValue(boolParam->get() ? 1.0f : 0.0f);
        if (prevLock && masterGainParam != nullptr)
            masterGainParam->setValueNotifyingHost(prevMasterGainNorm);

        // Reload saved ROM paths if provided and not yet loaded
        const juce::String savedRom = root.getProperty("romPath", "").toString();
        const juce::String savedPlusRom = root.getProperty("plusRomPath", "").toString();
        if (savedRom.isNotEmpty() && savedRom != pulseRomPath_) {
            const juce::File rf(savedRom);
            if (rf.existsAsFile()) uiLoadRomFile(rf);
        }
        if (savedPlusRom.isNotEmpty() && savedPlusRom != pulsePlusRomPath_) {
            const juce::File pf(savedPlusRom);
            if (pf.existsAsFile()) uiLoadRomFile(pf);
        }

        std::lock_guard<std::mutex> lock(hwMutex_);
        unisonEnsemble_.reset();
        sysexTxFifo_.clear();
        uiCmdFifo_.clear();
        pendingBundledMask_ = 0;
        const bool wantPlus = root.getProperty("usePulsePlus", false);
        if (wantPlus && !pulsePlusRomBytes_.empty()) usingPulsePlus_ = true;
        else if (!wantPlus && !pulseRomBytes_.empty()) usingPulsePlus_ = false;

        editorExpanded_.store(bool(root.getProperty("editorExpanded", true)), std::memory_order_relaxed);

        const juce::String nvB64 = root.getProperty("nvram", "").toString();
        if (nvB64.isNotEmpty()) {
            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding(nvB64) && mb.getSize() == pulse::PulseBoard::kNvramSize) {
                std::memcpy(savedNvram_.data(), mb.getData(), pulse::PulseBoard::kNvramSize);
                hasSavedNvram_ = true;
                bootSelectedRomLocked(true);
            }
        }

        pulseparams::initDefaultCcState(ccState_);
        globals_ = pulseparams::GlobalState{};
        for (auto& ap : autoParams_) {
            if (!ap.raw) continue;
            const auto& s = pulseparams::spec(ap.paramId);
            const int cur = pulseparams::clampParam(s, int(std::lround(ap.raw->load())));
            ap.lastSent = cur;
            if (s.cc == pulseparams::kNoCc) {
                pulseparams::writeGlobalParam(globals_, ap.paramId, cur);
                continue;
            }
            ccState_[s.cc] = static_cast<uint8_t>(cur);
        }

        const juce::String ccB64 = root.getProperty("ccState", "").toString();
        const bool hasCcBlob = ccB64.isNotEmpty();
        if (hasCcBlob) {
            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding(ccB64) && mb.getSize() == ccState_.size()) {
                std::memcpy(ccState_.data(), mb.getData(), ccState_.size());
                pulseparams::clampAllKnownCcs(ccState_);
            }
        }
        if (root.hasProperty("glbStartupProg"))
            globals_.startupProgram = static_cast<uint8_t>(std::clamp<int>(root.getProperty("glbStartupProg", 40), 0, 99));
        // The glb_* parameters above set the other globals. Their saved attributes can be stale.

        const int savedBundled = int(root.getProperty("activeBundledSlot", -1));
        activeBundledSlot_.store((savedBundled >= 0 && savedBundled < kAlanMBankSlots) ? savedBundled : -1,
                                 std::memory_order_relaxed);
        const int prog = root.getProperty("program", -1);
        const bool hasValidProg = (prog >= 0 && prog < 100);
        auto& board0 = rack_.primaryBoard();
        rack_.sleepAllSecondaryBoards();
        rack_.markPatchDirty(true);
        if (hasValidProg) {
            virtualProgram_ = uint8_t(prog);
            if (board0.isRomLoaded()) {
                const uint8_t ch = pulseparams::activeChannelZeroBased(globals_.midiChannel);
                const uint8_t pc[2] = { static_cast<uint8_t>(0xC0 | ch), uint8_t(prog) };
                board0.queueMidiMessage(pc, 2);
                lastSyncedProgram_ = prog;
                pendingSyncDelaySamples_ = 0;
                pendingStateReplay_ = true;
                pendingReplayDelaySamples_ = int(sampleRate_ * 0.08);
            }
        }
        if (!hasValidProg && board0.isRomLoaded() && hasCcBlob) {
            pendingSyncDelaySamples_ = 0;
            pendingStateReplay_ = true;
            pendingReplayDelaySamples_ = int(sampleRate_ * 0.05);
        }

        if (!isLegacyV1) {
            midiCc_.restoreState(root);
            if (auto abTree = root.getChildWithName("OpenAMAbCompare"); abTree.isValid()) {
                if (auto abXml = abTree.createXml()) abSlots_.fromXml(abXml.get());
            }
            if (auto extTree = root.getChildWithName("OpenAMExtendedSettings"); extTree.isValid()) {
                if (auto extXml = extTree.createXml()) {
                    suite::ExtendedSettings restored;
                    restored.fromXml(extXml.get());
                    if (prevLock) {
                        restored.rt.lockMasterSection = true;
                        restored.rt.masterVolumeDb = prevMasterDb;
                        restored.rt.limiterMode = prevLimiterMode;
                        restored.rt.limiterCeilingDb = prevCeilingDb;
                    }
                    extSettings_ = restored;
                    rtSettings_.publish(extSettings_.rt);
                    const auto mode = suite::SafetyLimiter::effectiveMode(extSettings_.rt.limiterMode, extSettings_.rt.zeroLatencyMode);
                    safetyLimiter_.setMode(mode);
                    safetyLimiter_.setCeilingDb(extSettings_.rt.limiterCeilingDb);
                    safetyLimiter_.setMasterVolumeDb(extSettings_.rt.masterVolumeDb);
                    restoredLat = suite::SafetyLimiter::latencyForMode(mode);
                    extRestored = true;
                }
            }
            if (root.hasProperty("editorWidth"))
                savedEditorW_.store(int(root.getProperty("editorWidth")), std::memory_order_relaxed);
            if (root.hasProperty("editorHeight"))
                savedEditorH_.store(int(root.getProperty("editorHeight")), std::memory_order_relaxed);
        }

        // Clear any stale UI overlay so freshly restored snapshot takes precedence cleanly
        {
            std::lock_guard<std::mutex> ovLock(uiOverlayMutex_);
            uiOverlay_.ccAtAudioSeq.fill(0);
            uiOverlay_.globalsAtAudioSeq = 0;
            uiOverlay_.masterAtAudioSeq = 0;
        }
        publishSnapshotLocked();
        if (hasValidProg)
            currentProgram_.store(prog, std::memory_order_relaxed);
    }
    if (extRestored)
        setLatencySamples(restoredLat);

    lastSavedBlock_ = capturePatchStateBlock();
    lastSession_.onExternalStateRestored();
}

void OpenAmPulseProcessor::applyExtendedSettings(const suite::ExtendedSettings& next) {
    extSettings_ = next;
    rtSettings_.publish(extSettings_.rt);
    const auto mode = suite::SafetyLimiter::effectiveMode(extSettings_.rt.limiterMode, extSettings_.rt.zeroLatencyMode);
    safetyLimiter_.setMode(mode);
    safetyLimiter_.setCeilingDb(extSettings_.rt.limiterCeilingDb);
    safetyLimiter_.setMasterVolumeDb(extSettings_.rt.masterVolumeDb);
    setLatencySamples(suite::SafetyLimiter::latencyForMode(mode));
    lastSession_.markDirty();
}

void OpenAmPulseProcessor::rebuildPatchManagerBanks() {
    std::vector<suite::BankRecord> banks;
    banks.push_back(buildAlanMBankRecord());
    {
        suite::BankRecord b;
        b.id = "hw_user_ram";
        b.name = "Pulse User RAM (P01-P40)";
        b.kind = suite::BankKind::HardwareRom;
        b.readOnly = false;
        b.originalIndex = 1;
        for (int i = 0; i < 40; ++i) {
            suite::PatchRecord r;
            r.uri = "hw_user_ram::" + juce::String(i + 1).paddedLeft('0', 2);
            r.bankId = b.id; r.bankIndex = 1; r.slotIndex = i;
            r.name = hardwareProgramName(i);
            r.stdCategory = "Bass";
            r.readOnly = false;
            r.contentHash = suite::fnv1a64(r.uri.toRawUTF8(), r.uri.getNumBytesAsUTF8());
            b.patches.push_back(std::move(r));
        }
        banks.push_back(std::move(b));
    }
    {
        suite::BankRecord b;
        b.id = "factory_rom";
        b.name = "Pulse Factory ROM (P41-P99 + Prn)";
        b.kind = suite::BankKind::Factory;
        b.readOnly = true;
        b.originalIndex = 2;
        for (int i = 40; i < 100; ++i) {
            suite::PatchRecord r;
            r.uri = "factory_rom::" + juce::String(i + 1).paddedLeft('0', 2);
            r.bankId = b.id; r.bankIndex = 2; r.slotIndex = i;
            r.name = getProgramName(i);
            r.stdCategory = (i < 55) ? "Bass" : (i < 75) ? "Lead" : "FX";
            r.readOnly = true;
            r.contentHash = suite::fnv1a64(r.uri.toRawUTF8(), r.uri.getNumBytesAsUTF8());
            b.patches.push_back(std::move(r));
        }
        banks.push_back(std::move(b));
    }

    auto scanFolder = [&](const juce::String& bankId, const juce::String& bankName, const juce::File& folder, int idx, bool readOnly = false) {
        suite::BankRecord b;
        b.id = bankId; b.name = bankName; b.kind = suite::BankKind::User;
        b.readOnly = readOnly; b.originalIndex = idx; b.folderPath = folder;
        const auto files = suite::PatchBankManager::collectPatchFiles(
            folder, ".pulsepatch;.syx;.xml", patchManager_.zipCacheDirectory(), true);
        int slot = 0;
        for (const auto& f : files) {
            suite::PatchRecord rec;
            rec.uri = bankId + "::" + juce::String(slot) + "::" + f.getFileNameWithoutExtension();
            rec.bankId = bankId; rec.bankIndex = idx; rec.slotIndex = slot++;
            rec.name = f.getFileNameWithoutExtension();
            rec.stdCategory = "Bass";
            rec.readOnly = readOnly;
            rec.sourceFile = f;
            juce::MemoryBlock bytes;
            if (f.loadFileAsData(bytes) && bytes.getSize() > 0)
                rec.contentHash = suite::fnv1a64(bytes.getData(), bytes.getSize());
            b.patches.push_back(std::move(rec));
        }
        banks.push_back(std::move(b));
    };

    int nextIdx = 3;
    scanFolder("user_default", "User Patches", userBanksRoot_.getChildFile("User"), nextIdx++);
    if (userBanksRoot_.isDirectory()) {
        const auto rootFiles = suite::PatchBankManager::collectPatchFiles(
            userBanksRoot_, ".pulsepatch;.syx;.xml", patchManager_.zipCacheDirectory(), false);
        if (!rootFiles.empty()) {
            suite::BankRecord rootBank;
            rootBank.id = "user_root";
            rootBank.name = "UserBanks Root";
            rootBank.kind = suite::BankKind::User;
            rootBank.readOnly = false;
            rootBank.originalIndex = nextIdx;
            rootBank.folderPath = userBanksRoot_;
            int slot = 0;
            for (const auto& f : rootFiles) {
                suite::PatchRecord rec;
                rec.uri = "user_root::" + juce::String(slot) + "::" + f.getFileNameWithoutExtension();
                rec.bankId = rootBank.id; rec.bankIndex = nextIdx; rec.slotIndex = slot++;
                rec.name = f.getFileNameWithoutExtension();
                rec.stdCategory = "Bass";
                rec.readOnly = false;
                rec.sourceFile = f;
                juce::MemoryBlock bytes;
                if (f.loadFileAsData(bytes) && bytes.getSize() > 0)
                    rec.contentHash = suite::fnv1a64(bytes.getData(), bytes.getSize());
                rootBank.patches.push_back(std::move(rec));
            }
            banks.push_back(std::move(rootBank));
            ++nextIdx;
        }
        for (const auto& sub : userBanksRoot_.findChildFiles(juce::File::findDirectories, false)) {
            if (sub.getFileName() == "User") continue;
            scanFolder("user_" + sub.getFileName(), sub.getFileName(), sub, nextIdx++);
        }
    }
    for (const auto& src : patchManager_.externalSources()) {
        if (!src.enabled) continue;
        const juce::File target(src.path);
        if (!target.exists()) continue;
        scanFolder("ext_" + src.id, target.getFileNameWithoutExtension(), target, nextIdx++, true);
    }
    patchManager_.setBanks(std::move(banks));
}

bool OpenAmPulseProcessor::loadPatchRecord(const suite::PatchRecord& rec) {
    auto recordRecent = [&](const juce::String& uri) {
        if (wrapperType != wrapperType_Undefined)
            patchManager_.recordRecent(uri);
    };
    if (rec.bankId == kAlanMBankId) {
        bool ok = false;
        {
            std::lock_guard<std::mutex> lock(hwMutex_);
            ok = loadBundledPatchLocked(rec.slotIndex, false, true);
        }
        if (!ok) return false;
        recordRecent(rec.uri);
        return true;
    }
    if (rec.bankId == "hw_user_ram" || rec.bankId == "factory_rom") {
        uiSelectProgram(rec.slotIndex);
        recordRecent(rec.uri);
        return true;
    }
    if (rec.sourceFile.existsAsFile()) {
        if (rec.sourceFile.hasFileExtension(".syx")) {
            if (uiLoadSysexFile(rec.sourceFile)) { recordRecent(rec.uri); return true; }
            return false;
        }
        juce::MemoryBlock mb;
        if (rec.sourceFile.loadFileAsData(mb) && mb.getSize() > 0) {
            activeBundledSlot_.store(-1, std::memory_order_relaxed);
            applyPatchStateBlock(mb, true);
            recordRecent(rec.uri);
            return true;
        }
    }
    return false;
}

bool OpenAmPulseProcessor::saveCurrentPatchToUserBank(const juce::String& name, const juce::String& bankId) {
    juce::File folder = userBanksRoot_.getChildFile("User");
    for (const auto& b : patchManager_.banks()) {
        if (b.id == bankId && b.kind == suite::BankKind::User && b.folderPath.getFullPathName().isNotEmpty()) {
            folder = b.folderPath;
            break;
        }
    }
    folder.createDirectory();
    const auto safe = juce::File::createLegalFileName(name.trim().isEmpty() ? "Untitled" : name.trim());
    const juce::File dst = folder.getChildFile(safe + ".pulsepatch");
    const auto mb = capturePatchStateBlock();
    if (!dst.replaceWithData(mb.getData(), mb.getSize())) return false;
    lastSavedBlock_ = mb;
    patchDirty_.store(false, std::memory_order_relaxed);
    rebuildPatchManagerBanks();
    return true;
}

void OpenAmPulseProcessor::revertToSavedPatch() {
    if (lastSavedBlock_.getSize() > 0) applyPatchStateBlock(lastSavedBlock_);
}

void OpenAmPulseProcessor::initPatch() {
    activeBundledSlot_.store(-1, std::memory_order_relaxed);
    for (const auto& s : pulseparams::allParams())
        uiSetParam(s.id, s.defaultVal);
    patchDirty_.store(true, std::memory_order_relaxed);
}

void OpenAmPulseProcessor::mutateCurrentPatch(float amount) {
    suite::PatchBankManager::mutateApvtsParameters(
        apvts_, std::clamp(amount, 0.05f, 1.0f),
        [this](const juce::String& id) { return midiCc_.isLocked(id); },
        [this](const juce::String& id) {
            return (extSettings_.rt.lockMasterSection && id == "master_gain")
                || id.startsWith("glb_")
                || id.startsWith("openam_unison_");
        },
        static_cast<uint32_t>(juce::Time::getMillisecondCounter()));
    patchDirty_.store(true, std::memory_order_relaxed);
    lastSession_.markDirty();
}

void OpenAmPulseProcessor::copyPatchToClipboard() { clipboardBlock_ = capturePatchStateBlock(); }
bool OpenAmPulseProcessor::pastePatchFromClipboard() {
    if (clipboardBlock_.getSize() == 0) return false;
    applyPatchStateBlock(clipboardBlock_, true);
    return true;
}

bool OpenAmPulseProcessor::importPatchFile(const juce::File& file) {
    if (!file.existsAsFile()) return false;
    const auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".syx") return uiLoadSysexFile(file);
    if (ext == ".bin" || ext == ".rom") return uiLoadRomFile(file);
    juce::MemoryBlock mb;
    if (file.loadFileAsData(mb) && mb.getSize() > 0) { applyPatchStateBlock(mb, true); return true; }
    return false;
}

bool OpenAmPulseProcessor::exportPatchPackZip(const juce::File& destZip) {
    std::vector<juce::File> files;
    if (userBanksRoot_.isDirectory()) {
        for (const auto& f : userBanksRoot_.findChildFiles(juce::File::findFiles, true, "*.pulsepatch;*.syx"))
            files.push_back(f);
    }
    if (files.empty()) {
        juce::File tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("pulse_patch.syx");
        if (uiSaveSysexDump(tmp)) files.push_back(tmp);
    }
    return suite::PatchBankManager::exportFilesToZip(destZip, files);
}

bool OpenAmPulseProcessor::createUserPatchBank(const juce::String& name) {
    const auto safe = juce::File::createLegalFileName(name.trim());
    if (safe.isEmpty()) return false;
    const bool ok = userBanksRoot_.getChildFile(safe).createDirectory().wasOk();
    rebuildPatchManagerBanks();
    return ok;
}

bool OpenAmPulseProcessor::renameUserPatchBank(const juce::String& bankId, const juce::String& newName) {
    const auto safe = juce::File::createLegalFileName(newName.trim());
    if (safe.isEmpty()) return false;
    for (const auto& b : patchManager_.banks()) {
        if (b.id == bankId && b.kind == suite::BankKind::User && b.folderPath.isDirectory()) {
            const bool ok = b.folderPath.moveFileTo(b.folderPath.getParentDirectory().getChildFile(safe));
            rebuildPatchManagerBanks();
            return ok;
        }
    }
    return false;
}

bool OpenAmPulseProcessor::duplicateUserPatchBank(const juce::String& bankId) {
    for (const auto& b : patchManager_.banks()) {
        if (b.id == bankId && b.kind == suite::BankKind::User && b.folderPath.isDirectory()) {
            const auto dst = b.folderPath.getParentDirectory().getChildFile(b.folderPath.getFileName() + " Copy");
            const bool ok = b.folderPath.copyDirectoryTo(dst);
            rebuildPatchManagerBanks();
            return ok;
        }
    }
    return false;
}

bool OpenAmPulseProcessor::deleteUserPatchBank(const juce::String& bankId) {
    if (bankId == "user_default") return false;
    for (const auto& b : patchManager_.banks()) {
        if (b.id == bankId && b.kind == suite::BankKind::User && b.folderPath.isDirectory()) {
            const bool ok = b.folderPath.deleteRecursively();
            rebuildPatchManagerBanks();
            return ok;
        }
    }
    return false;
}

juce::MemoryBlock OpenAmPulseProcessor::capturePatchStateBlock() {
    juce::ValueTree t("PulsePatch");
    t.addChild(apvts_.copyState(), -1, nullptr);
    juce::MemoryBlock mb;
    juce::MemoryOutputStream mos(mb, false);
    t.writeToStream(mos);
    return mb;
}

void OpenAmPulseProcessor::applyPatchStateBlock(const juce::MemoryBlock& mb, bool preserveLocked) {
    if (mb.getSize() == 0) return;
    auto t = juce::ValueTree::readFromData(mb.getData(), mb.getSize());
    if (!t.isValid()) return;
    std::vector<std::pair<juce::RangedAudioParameter*, float>> preserved;
    if (preserveLocked) {
        const bool lockMaster = extSettings_.rt.lockMasterSection;
        for (auto* p : getParameters()) {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p)) {
                const auto id = ranged->getParameterID();
                if (midiCc_.isLocked(id) || (lockMaster && id == "master_gain"))
                    preserved.emplace_back(ranged, ranged->getValue());
            }
        }
    }
    if (auto paramsTree = t.getChildWithName(apvts_.state.getType()); paramsTree.isValid()) {
        apvts_.replaceState(paramsTree.createCopy());
        const auto paramsXml = paramsTree.createXml();
        suite::resetMissingUnisonParams(apvts_, paramsXml.get());
    }
    for (const auto& [ranged, val] : preserved)
        ranged->setValueNotifyingHost(val);
    std::lock_guard<std::mutex> lock(hwMutex_);
    syncDirtyApvtsToMirrorLocked();
    replayEditBufferToHardwareLocked();
    publishSnapshotLocked();
}

bool OpenAmPulseProcessor::performUndo() {
    juce::MemoryBlock state;
    if (!undo_.undo(state)) return false;
    applyPatchStateBlock(state);
    lastSession_.markDirty();
    return true;
}

bool OpenAmPulseProcessor::performRedo() {
    juce::MemoryBlock state;
    if (!undo_.redo(state)) return false;
    applyPatchStateBlock(state);
    lastSession_.markDirty();
    return true;
}

bool OpenAmPulseProcessor::canUndo() const { return undo_.canUndo(); }
bool OpenAmPulseProcessor::canRedo() const { return undo_.canRedo(); }

void OpenAmPulseProcessor::selectAbSlot(int slot) {
    abSlots_.selectSlot(
        slot,
        [this]() { return capturePatchStateBlock(); },
        [this](const juce::MemoryBlock& mb) { applyPatchStateBlock(mb); });
    lastSession_.markDirty();
}

void OpenAmPulseProcessor::copyActiveAbSlot() {
    abSlots_.copyActiveToOther([this]() { return capturePatchStateBlock(); });
    lastSession_.markDirty();
}

juce::File OpenAmPulseProcessor::renderPreviewWav() {
    constexpr double sr = 44100.0;
    constexpr int totalSamples = 44100 * 2;
    juce::AudioBuffer<float> out(2, totalSamples);
    out.clear();
    for (int i = 0; i < totalSamples; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(sr);
        const float env = std::exp(-t * 1.8f);
        const float saw = 2.0f * std::fmod(t * 110.0f, 1.0f) - 1.0f;
        const float s = 0.28f * env * saw;
        out.setSample(0, i, s);
        out.setSample(1, i, s);
    }
    const juce::File dst = juce::File::getSpecialLocation(juce::File::tempDirectory)
                               .getChildFile("OpenAM-Pulse-Preview.wav");
    dst.deleteFile();
    juce::WavAudioFormat wav;
    if (std::unique_ptr<juce::OutputStream> os = dst.createOutputStream()) {
        auto opts = juce::AudioFormatWriterOptions().withSampleRate(sr).withNumChannels(2).withBitsPerSample(24);
        if (auto writer = wav.createWriterFor(os, opts))
            writer->writeFromAudioSampleBuffer(out, 0, totalSamples);
    }
    return dst;
}

juce::AudioProcessorEditor* OpenAmPulseProcessor::createEditor() {
    return new OpenAmPulseEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new OpenAmPulseProcessor();
}
