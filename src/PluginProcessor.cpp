#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace {

// Curated names for the 60 factory ROM patches (P41..P99 + Prn) & 40 User RAM patches (P01..P40)
const char* getFactoryPatchHint(int idx0to99) {
    if (idx0to99 == 99) return "RANDOM GENERATOR";
    if (idx0to99 < 40)  return "USER RAM";
    static constexpr const char* kRomHints[59] = {
        "ANALOG BASS", "ACID LINE", "PULSE LEAD", "SYNC SCREAM", "SUB WEIGHT",
        "MOOG FUNK", "SAW STACK", "PWM PAD", "RESO ZAP", "TECHNO BASS",
        "DARK ARPEG", "CROSS MOD", "FAT UNISON", "DIRTY 303", "SQUARE SUB",
        "BRASS STAB", "PLUCK SEQ", "KICK DRUM", "SNARE HIT", "NOISE SWEEP",
        "FM BELL", "LASER FX", "DEEP HOUSE", "TRANCE ARP", "MONO LEAD",
        "FUNK CLAV", "DETUNE BASS", "WARM TRI", "FILTER PING", "ACID SQUELCH",
        "ROBOT VOICE", "RETRO GAME", "DUB CHORD", "HARD SYNC", "SWEEP BASS",
        "PERC TOM", "HI-HAT", "SPACE DRONE", "SINE SUB", "ELECTRO ZAP",
        "POWER FIFTH", "GROWL BASS", "SHARP LEAD", "CHIRP ARP", "LIQUID ACID",
        "RING BELL", "DARK TECH", "BUZZ SAW", "HOLLOW PWM", "VELO BASS",
        "MOD MATRIX", "PANNING ARP", "RESO LEAD", "SUB DROP", "RAVE STAB",
        "CLASSIC MOOG", "WALDORF FAT", "INIT SAW", "TEST TONE"
    };
    return kRomHints[idx0to99 - 40];
}

int expectedChannelDataLen(uint8_t status) {
    const uint8_t hi = status & 0xF0;
    if (hi == 0xC0 || hi == 0xD0) return 1;
    if (hi >= 0x80 && hi <= 0xE0) return 2;
    return 0;
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout OpenAmPulseProcessor::createParamLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.reserve(pulseparams::kParamCount + 1);

    for (const auto& s : pulseparams::allParams()) {
        p.push_back(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{ s.apvtsId, 1 }, s.fullName, s.minVal, s.maxVal, s.defaultVal));
    }

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "master_gain", 1 }, "Master Output",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.001f), 0.90f));

    return { p.begin(), p.end() };
}

OpenAmPulseProcessor::OpenAmPulseProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Ext In (Pulse+)", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "PARAMS", createParamLayout())
{
    pulseparams::initDefaultCcState(ccState_);

    autoParams_.reserve(pulseparams::kParamCount);
    for (const auto& s : pulseparams::allParams()) {
        AutoParam ap;
        ap.paramId = s.id;
        ap.raw = apvts_.getRawParameterValue(s.apvtsId);
        ap.lastSent = ap.raw ? pulseparams::clampParam(s, int(std::lround(ap.raw->load()))) : s.defaultVal;
        autoParams_.push_back(ap);
    }
    masterGainParam_ = apvts_.getRawParameterValue("master_gain");

    discoverRoms();
    bootSelectedRom(false);
    publishSnapshot();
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

    const char* pulseNames[] = { "Waldorf Pulse v201.bin", "waldorf_pulse_v201.bin", "pulse.bin" };
    const char* plusNames[]  = { "Waldorf Pulse Plus v201.bin", "waldorf_pulse_plus_v201.bin", "pulse_plus.bin" };

    for (const auto& dir : searchDirs) {
        if (pulseRomBytes_.empty()) {
            for (const char* n : pulseNames) {
                if (tryReadFile(dir.getChildFile(n), pulseRomBytes_)) break;
            }
        }
        if (pulsePlusRomBytes_.empty()) {
            for (const char* n : plusNames) {
                if (tryReadFile(dir.getChildFile(n), pulsePlusRomBytes_)) break;
            }
        }
    }

    if (!pulseRomBytes_.empty()) {
        usingPulsePlus_ = false;
        return;
    }
    if (!pulsePlusRomBytes_.empty()) {
        usingPulsePlus_ = true;
    }
}

bool OpenAmPulseProcessor::bootSelectedRom(bool preserveNvram) {
    const auto& bytes = (usingPulsePlus_ && !pulsePlusRomBytes_.empty())
        ? pulsePlusRomBytes_
        : (!pulseRomBytes_.empty() ? pulseRomBytes_ : pulsePlusRomBytes_);

    if (bytes.size() != pulse::PulseBoard::kRomSize) {
        romStatus_ = "NO ROM - CLICK LOAD ROM";
        return false;
    }

    board_.loadRom(bytes.data(), bytes.size());
    usingPulsePlus_ = board_.isPulsePlus();
    if (preserveNvram && hasSavedNvram_) {
        board_.loadNvram(savedNvram_.data());
        board_.reset(true);
    } else {
        board_.reset(false);
    }

    const bool ok = board_.bootToReady(150000000);
    engine_.reset();
    if (ok) {
        board_.saveNvram(savedNvram_.data());
        hasSavedNvram_ = true;
        romStatus_ = usingPulsePlus_ ? "2x 68HC11E1 | PULSE+ v2.01 OK" : "2x 68HC11E1 | PULSE v2.01 OK";
        const auto st = board_.getState();
        currentProgram_.store(st.program);
        pulseparams::syncKnownRamToCc(st.patchRam, ccState_);
        lastSyncedProgram_ = st.program;
        pendingSyncDelaySamples_ = int(sampleRate_ * 0.05);
        return true;
    }

    romStatus_ = "BOOT TIMEOUT";
    return false;
}

void OpenAmPulseProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/) {
    std::lock_guard<std::mutex> lock(hwMutex_);
    sampleRate_ = std::max(8000.0, sampleRate);
    engine_.setSampleRate(sampleRate_);
}

void OpenAmPulseProcessor::releaseResources() {}

bool OpenAmPulseProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    const auto& in = layouts.getMainInputChannelSet();
    if (!in.isDisabled() && in != juce::AudioChannelSet::stereo() && in != juce::AudioChannelSet::mono())
        return false;
    return true;
}

void OpenAmPulseProcessor::pushCmd(UiCmd cmd) {
    std::lock_guard<std::mutex> lock(cmdMutex_);
    cmdQueue_.push_back(std::move(cmd));
}

void OpenAmPulseProcessor::uiSetButton(pulse::PulseBoard::Button btn, bool pressed) {
    UiCmd c;
    c.type = CmdType::ButtonState;
    c.arg1 = int(btn);
    c.arg2 = pressed ? 1 : 0;
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiTapButton(pulse::PulseBoard::Button btn) {
    UiCmd c;
    c.type = CmdType::ButtonTap;
    c.arg1 = int(btn);
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiSetPot(uint8_t potIdx, uint8_t val0to255) {
    UiCmd c;
    c.type = CmdType::PotValue;
    c.arg1 = potIdx;
    c.arg2 = val0to255;
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiSelectMatrixRow(uint8_t row, bool page2) {
    UiCmd c;
    c.type = CmdType::SelectRowPage;
    c.arg1 = std::clamp<int>(row, 0, 5);
    c.arg2 = page2 ? 1 : 0;
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiSelectProgram(int program0to99) {
    const int p = std::clamp(program0to99, 0, 99);
    UiCmd c;
    c.type = CmdType::MidiBytes;
    c.bytes = { 0xC0, uint8_t(p) };
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiSendMidiCC(uint8_t cc, uint8_t value0to127) {
    UiCmd c;
    c.type = CmdType::MidiBytes;
    c.bytes = { 0xB0, uint8_t(cc & 0x7F), uint8_t(value0to127 & 0x7F) };
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiSetParam(pulseparams::ParamId id, int rawValue) {
    const auto& s = pulseparams::spec(id);
    const int clamped = pulseparams::clampParam(s, rawValue);

    UiCmd c;
    c.type = CmdType::SetParam;
    c.arg1 = int(id);
    c.arg2 = clamped;
    pushCmd(std::move(c));

    if (auto* param = apvts_.getParameter(s.apvtsId)) {
        const float norm = param->convertTo0to1(static_cast<float>(clamped));
        if (std::fabs(param->getValue() - norm) > 1.0e-5f) {
            param->setValueNotifyingHost(norm);
        }
    }
}

void OpenAmPulseProcessor::uiRequestHardwareSync() {
    UiCmd c;
    c.type = CmdType::RequestSync;
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiNoteOn(int midiNote, uint8_t velocity) {
    if (midiNote < 0 || midiNote > 127) return;
    UiCmd c;
    c.type = CmdType::MidiBytes;
    c.bytes = { 0x90, uint8_t(midiNote), uint8_t(std::clamp<int>(velocity, 1, 127)) };
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiNoteOff(int midiNote) {
    if (midiNote < 0 || midiNote > 127) return;
    UiCmd c;
    c.type = CmdType::MidiBytes;
    c.bytes = { 0x80, uint8_t(midiNote), 0 };
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiSetPitchBend(float normMinus1To1) {
    const float v = std::clamp(normMinus1To1, -1.0f, 1.0f);
    pitchBendNorm_ = v;
    const int pb14 = std::clamp(int(std::round((v * 0.5f + 0.5f) * 16383.0f)), 0, 16383);
    UiCmd c;
    c.type = CmdType::MidiBytes;
    c.bytes = { 0xE0, uint8_t(pb14 & 0x7F), uint8_t((pb14 >> 7) & 0x7F) };
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiSetModWheel(float norm0To1) {
    const float v = std::clamp(norm0To1, 0.0f, 1.0f);
    modWheelNorm_ = v;
    const uint8_t ccVal = uint8_t(std::clamp(int(std::round(v * 127.0f)), 0, 127));
    uiSendMidiCC(1, ccVal);
}

void OpenAmPulseProcessor::uiSetMasterGain(float gain0To1) {
    if (auto* param = apvts_.getParameter("master_gain")) {
        param->setValueNotifyingHost(param->convertTo0to1(std::clamp(gain0To1, 0.0f, 1.5f)));
    }
}

void OpenAmPulseProcessor::uiSwitchFirmware(bool usePulsePlus) {
    UiCmd c;
    c.type = CmdType::SwitchRom;
    c.arg1 = usePulsePlus ? 1 : 0;
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiReboot(bool factoryReset) {
    UiCmd c;
    c.type = CmdType::Reboot;
    c.arg1 = factoryReset ? 1 : 0;
    pushCmd(std::move(c));
}

bool OpenAmPulseProcessor::uiLoadRomFile(const juce::File& file) {
    std::vector<uint8_t> bytes;
    if (!tryReadFile(file, bytes)) return false;
    UiCmd c;
    c.type = CmdType::LoadRomBytes;
    c.bytes = std::move(bytes);
    pushCmd(std::move(c));
    return true;
}

bool OpenAmPulseProcessor::uiLoadSysexFile(const juce::File& file) {
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb) || mb.getSize() < 8) return false;
    UiCmd c;
    c.type = CmdType::MidiBytes;
    c.bytes.resize(mb.getSize());
    std::memcpy(c.bytes.data(), mb.getData(), mb.getSize());
    pushCmd(std::move(c));
    uiRequestHardwareSync();
    return true;
}

bool OpenAmPulseProcessor::uiSaveSysexDump(const juce::File& file) {
    {
        std::lock_guard<std::mutex> sl(sysexMutex_);
        lastSysexDump_.clear();
    }
    const int prog = currentProgram_.load();
    UiCmd c;
    c.type = CmdType::MidiBytes;
    c.bytes = { 0xF0, 0x3E, 0x0B, 0x7F, 0x40, uint8_t(prog & 0x7F), 0xF7 };
    pushCmd(std::move(c));

    for (int wait = 0; wait < 25; ++wait) {
        juce::Thread::sleep(20);
        std::lock_guard<std::mutex> sl(sysexMutex_);
        if (!lastSysexDump_.empty()) {
            return file.replaceWithData(lastSysexDump_.data(), lastSysexDump_.size());
        }
    }
    return false;
}

void OpenAmPulseProcessor::applyParamToHardware(pulseparams::ParamId id, int rawValue) {
    const auto& s = pulseparams::spec(id);
    const int clamped = pulseparams::clampParam(s, rawValue);
    const size_t idx = static_cast<size_t>(id);
    if (idx < autoParams_.size()) {
        autoParams_[idx].lastSent = clamped;
    }

    if (s.cc == pulseparams::kNoCc) {
        globals_.startupProgram = board_.isRomLoaded() ? board_.getState().program : globals_.startupProgram;
        pulseparams::writeGlobalParam(globals_, id, clamped);
        uint8_t sysex[12]{};
        const size_t len = pulseparams::buildGlobalDumpSysex(sysex, globals_);
        board_.queueMidiMessage(sysex, len);
        return;
    }

    ccState_[s.cc] = static_cast<uint8_t>(clamped);
    const uint8_t ch = pulseparams::activeChannelZeroBased(globals_.midiChannel);
    const uint8_t msg[3] = { static_cast<uint8_t>(0xB0 | ch), s.cc, static_cast<uint8_t>(clamped) };
    board_.queueMidiMessage(msg, 3);
}

void OpenAmPulseProcessor::sendHardwareSyncRequests() {
    if (!board_.isRomLoaded()) return;
    // Waldorf Pulse Controller Dump Request ($4B) + Global Parameter Dump Request ($48)
    static constexpr uint8_t kCtrlDumpReq[6] = { 0xF0, 0x3E, 0x0B, 0x7F, 0x4B, 0xF7 };
    static constexpr uint8_t kGlbDumpReq[6]  = { 0xF0, 0x3E, 0x0B, 0x7F, 0x48, 0xF7 };
    board_.queueMidiMessage(kCtrlDumpReq, sizeof(kCtrlDumpReq));
    board_.queueMidiMessage(kGlbDumpReq, sizeof(kGlbDumpReq));
    suppressSyncMidiOutSamples_ = int(sampleRate_ * 0.40);
}

void OpenAmPulseProcessor::mirrorIncomingMidi(const uint8_t* data, size_t len) {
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
            if (int(val) >= s.minVal && int(val) <= s.maxVal) {
                ccState_[cc] = val;
            }
        }
    }
}

void OpenAmPulseProcessor::processUiCommands() {
    std::deque<UiCmd> local;
    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        local.swap(cmdQueue_);
    }

    const uint8_t activeCh = pulseparams::activeChannelZeroBased(globals_.midiChannel);

    for (auto& c : local) {
        switch (c.type) {
            case CmdType::ButtonState:
                board_.setButton(static_cast<pulse::PulseBoard::Button>(c.arg1), c.arg2 != 0);
                break;

            case CmdType::ButtonTap: {
                const int idx = std::clamp(c.arg1, 0, 3);
                board_.setButton(static_cast<pulse::PulseBoard::Button>(idx), true);
                tapReleaseSamples_[idx] = int(sampleRate_ * 0.14);
                break;
            }

            case CmdType::PotValue:
                board_.setPot(uint8_t(c.arg1), uint8_t(c.arg2));
                break;

            case CmdType::SelectRowPage:
                pendingRowTarget_ = c.arg1;
                pendingPageTarget_ = c.arg2;
                break;

            case CmdType::SetParam: {
                if (c.arg1 >= 0 && c.arg1 < int(pulseparams::kParamCount)) {
                    applyParamToHardware(static_cast<pulseparams::ParamId>(c.arg1), c.arg2);
                }
                break;
            }

            case CmdType::RequestSync:
                pendingSyncDelaySamples_ = int(sampleRate_ * 0.08);
                break;

            case CmdType::MidiBytes:
                if (!c.bytes.empty()) {
                    // Rewrite UI channel voice messages to the Pulse's configured MIDI channel
                    if (c.bytes[0] >= 0x80 && c.bytes[0] < 0xF0) {
                        c.bytes[0] = static_cast<uint8_t>((c.bytes[0] & 0xF0) | activeCh);
                    }
                    mirrorIncomingMidi(c.bytes.data(), c.bytes.size());
                    board_.queueMidiMessage(c.bytes.data(), c.bytes.size());

                    if (c.bytes.size() == 3) {
                        const uint8_t st = c.bytes[0] & 0xF0;
                        const uint8_t n = c.bytes[1] & 0x7F;
                        if (st == 0x90 && c.bytes[2] > 0) heldNotes_[n] = true;
                        else if (st == 0x80 || (st == 0x90 && c.bytes[2] == 0)) heldNotes_[n] = false;
                    }
                }
                break;

            case CmdType::SwitchRom: {
                const bool wantPlus = (c.arg1 != 0);
                if (wantPlus && !pulsePlusRomBytes_.empty()) {
                    board_.saveNvram(savedNvram_.data());
                    hasSavedNvram_ = true;
                    usingPulsePlus_ = true;
                    bootSelectedRom(true);
                } else if (!wantPlus && !pulseRomBytes_.empty()) {
                    board_.saveNvram(savedNvram_.data());
                    hasSavedNvram_ = true;
                    usingPulsePlus_ = false;
                    bootSelectedRom(true);
                }
                break;
            }

            case CmdType::Reboot:
                if (c.arg1 == 0) {
                    board_.saveNvram(savedNvram_.data());
                    hasSavedNvram_ = true;
                } else {
                    hasSavedNvram_ = false;
                }
                bootSelectedRom(c.arg1 == 0);
                break;

            case CmdType::LoadRomBytes:
                if (c.bytes.size() == pulse::PulseBoard::kRomSize) {
                    const uint16_t resetVec = uint16_t((uint16_t(c.bytes[32766]) << 8) | c.bytes[32767]);
                    const bool isPlus = (resetVec == 0x8010);
                    if (isPlus) pulsePlusRomBytes_ = c.bytes;
                    else        pulseRomBytes_ = c.bytes;
                    usingPulsePlus_ = isPlus;
                    bootSelectedRom(hasSavedNvram_);
                }
                break;
        }
    }
}

void OpenAmPulseProcessor::pollDawAutomation() {
    for (auto& ap : autoParams_) {
        if (!ap.raw) continue;
        const auto& s = pulseparams::spec(ap.paramId);
        const int cur = pulseparams::clampParam(s, int(std::lround(ap.raw->load())));
        if (cur != ap.lastSent) {
            applyParamToHardware(ap.paramId, cur);
        }
    }
}

void OpenAmPulseProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    std::lock_guard<std::mutex> lock(hwMutex_);

    const int numSamples = buffer.getNumSamples();
    const int numOutCh = getTotalNumOutputChannels();
    const int numInCh = getTotalNumInputChannels();

    // 1. Apply UI commands & DAW automation
    processUiCommands();
    pollDawAutomation();

    // 2. Manage timed hardware button tap releases & row/page auto-stepping
    for (int i = 0; i < 4; ++i) {
        if (tapReleaseSamples_[i] > 0) {
            tapReleaseSamples_[i] -= numSamples;
            if (tapReleaseSamples_[i] <= 0) {
                tapReleaseSamples_[i] = 0;
                board_.setButton(static_cast<pulse::PulseBoard::Button>(i), false);
            }
        }
    }

    if (pendingStepCooldown_ > 0) {
        pendingStepCooldown_ -= numSamples;
    }
    if (pendingStepCooldown_ <= 0 && (pendingRowTarget_ >= 0 || pendingPageTarget_ >= 0)) {
        const auto st = board_.getState();
        if (pendingRowTarget_ >= 0 && st.activeRow != pendingRowTarget_) {
            board_.setButton(pulse::PulseBoard::BtnMode, true);
            tapReleaseSamples_[pulse::PulseBoard::BtnMode] = int(sampleRate_ * 0.08);
            pendingStepCooldown_ = int(sampleRate_ * 0.16);
        } else if (pendingPageTarget_ >= 0 && (st.shiftPage2 ? 1 : 0) != pendingPageTarget_) {
            board_.setButton(pulse::PulseBoard::BtnShift, true);
            tapReleaseSamples_[pulse::PulseBoard::BtnShift] = int(sampleRate_ * 0.08);
            pendingStepCooldown_ = int(sampleRate_ * 0.16);
        } else {
            pendingRowTarget_ = -1;
            pendingPageTarget_ = -1;
        }
    }

    if (pendingSyncDelaySamples_ > 0) {
        pendingSyncDelaySamples_ -= numSamples;
        if (pendingSyncDelaySamples_ <= 0) {
            pendingSyncDelaySamples_ = 0;
            sendHardwareSyncRequests();
        }
    }
    if (suppressSyncMidiOutSamples_ > 0) {
        suppressSyncMidiOutSamples_ = std::max(0, suppressSyncMidiOutSamples_ - numSamples);
    }

    // 3. Deliver incoming host MIDI events directly to Master 68HC11E1 SCI UART
    for (const auto metadata : midiMessages) {
        auto msg = metadata.getMessage();
        const uint8_t* raw = msg.getRawData();
        const int sz = msg.getRawDataSize();
        if (raw && sz > 0) {
            mirrorIncomingMidi(raw, size_t(sz));
            board_.queueMidiMessage(raw, size_t(sz));
            if (msg.isNoteOn()) heldNotes_[msg.getNoteNumber() & 0x7F] = true;
            else if (msg.isNoteOff()) heldNotes_[msg.getNoteNumber() & 0x7F] = false;
            else if (msg.isAllNotesOff() || msg.isAllSoundOff()) heldNotes_.fill(false);
            else if (msg.isPitchWheel()) {
                pitchBendNorm_ = (float(msg.getPitchWheelValue()) - 8192.0f) / 8192.0f;
            } else if (msg.isController() && msg.getControllerNumber() == 1) {
                modWheelNorm_ = float(msg.getControllerValue()) / 127.0f;
            }
        }
    }
    midiMessages.clear();

    // 4. Capture optional Pulse+ external audio input before overwriting output buffers
    std::vector<float> extL, extR;
    const float* extPtrL = nullptr;
    const float* extPtrR = nullptr;
    if (board_.isPulsePlus() && numInCh > 0 && numSamples > 0) {
        extL.assign(buffer.getReadPointer(0), buffer.getReadPointer(0) + numSamples);
        extPtrL = extL.data();
        if (numInCh > 1) {
            extR.assign(buffer.getReadPointer(1), buffer.getReadPointer(1) + numSamples);
            extPtrR = extR.data();
        }
    }

    // 5. Render stereo analog audio directly from Dual-68HC11E1 + Analog Voice Board
    std::vector<float> tmpL(size_t(std::max(0, numSamples)), 0.0f);
    std::vector<float> tmpR(size_t(std::max(0, numSamples)), 0.0f);
    if (numSamples > 0) {
        engine_.renderBlock(board_, tmpL.data(), tmpR.data(), numSamples, extPtrL, extPtrR);
    }

    const float masterGain = masterGainParam_ ? masterGainParam_->load() : 0.90f;
    if (numOutCh >= 2) {
        float* outL = buffer.getWritePointer(0);
        float* outR = buffer.getWritePointer(1);
        for (int i = 0; i < numSamples; ++i) {
            outL[i] = tmpL[size_t(i)] * masterGain;
            outR[i] = tmpR[size_t(i)] * masterGain;
        }
        for (int ch = 2; ch < numOutCh; ++ch) buffer.clear(ch, 0, numSamples);
    } else if (numOutCh == 1) {
        float* outM = buffer.getWritePointer(0);
        for (int i = 0; i < numSamples; ++i) {
            outM[i] = 0.5f * (tmpL[size_t(i)] + tmpR[size_t(i)]) * masterGain;
        }
    }

    // 6. Drain hardware MIDI Out bytes (CCs, Arpeggiator notes, SysEx dumps) from Master SCI TX
    uint8_t outByte = 0;
    std::vector<uint8_t> outStream;
    while (board_.popMidiOutByte(outByte)) {
        outStream.push_back(outByte);

        if (outByte == 0xF0) {
            capturingSysex_ = true;
            sysexAccum_.clear();
            sysexAccum_.push_back(0xF0);
            continue;
        }
        if (capturingSysex_) {
            sysexAccum_.push_back(outByte);
            if (outByte == 0xF7) {
                capturingSysex_ = false;
                pulseparams::parseProgramDumpSysex(sysexAccum_.data(), sysexAccum_.size(), ccState_);
                pulseparams::parseGlobalDumpSysex(sysexAccum_.data(), sysexAccum_.size(), globals_);
                std::lock_guard<std::mutex> sl(sysexMutex_);
                lastSysexDump_ = sysexAccum_;
            }
            continue;
        }
        if (outByte >= 0xF8) {
            continue;
        }
        if (outByte >= 0x80) {
            txRunningStatus_ = outByte;
            txDataCount_ = 0;
            continue;
        }
        const int need = expectedChannelDataLen(txRunningStatus_);
        if (need > 0) {
            txDataBytes_[txDataCount_++] = outByte;
            if (txDataCount_ >= need) {
                if ((txRunningStatus_ & 0xF0) == 0xB0 && need == 2) {
                    const uint8_t cc = txDataBytes_[0] & 0x7F;
                    const uint8_t val = txDataBytes_[1] & 0x7F;
                    const int idx = pulseparams::indexForCc(cc);
                    if (idx >= 0) {
                        const auto& s = pulseparams::allParams()[size_t(idx)];
                        ccState_[cc] = static_cast<uint8_t>(pulseparams::clampParam(s, int(val)));
                    }
                }
                txDataCount_ = 0;
            }
        }
    }

    if (!outStream.empty() && suppressSyncMidiOutSamples_ <= 0) {
        size_t pos = 0;
        while (pos < outStream.size()) {
            const uint8_t b = outStream[pos];
            if (b == 0xF0) {
                size_t end = pos + 1;
                while (end < outStream.size() && outStream[end] != 0xF7) ++end;
                if (end < outStream.size()) {
                    midiMessages.addEvent(juce::MidiMessage(outStream.data() + pos, int(end - pos + 1)), 0);
                    pos = end + 1;
                } else {
                    break;
                }
            } else if (b >= 0xF8) {
                midiMessages.addEvent(juce::MidiMessage(b), 0);
                ++pos;
            } else if ((b & 0xF0) == 0xC0 || (b & 0xF0) == 0xD0) {
                if (pos + 1 < outStream.size()) {
                    midiMessages.addEvent(juce::MidiMessage(b, outStream[pos + 1]), 0);
                }
                pos += 2;
            } else if (b >= 0x80 && b < 0xF0) {
                if (pos + 2 < outStream.size()) {
                    midiMessages.addEvent(juce::MidiMessage(b, outStream[pos + 1], outStream[pos + 2]), 0);
                }
                pos += 3;
            } else {
                ++pos;
            }
        }
    }

    // 7. Sync live hardware RAM mirror and detect program changes for full 68-param CC refresh
    if (board_.isRomLoaded()) {
        const auto st = board_.getState();
        if (st.bootComplete) {
            pulseparams::syncKnownRamToCc(st.patchRam, ccState_);
            if (int(st.program) != lastSyncedProgram_) {
                lastSyncedProgram_ = int(st.program);
                pendingSyncDelaySamples_ = int(sampleRate_ * 0.06);
            }
        }
    }

    // 8. Publish snapshot for UI thread
    publishSnapshot();
}

void OpenAmPulseProcessor::publishSnapshot() {
    UiSnapshot s;
    s.hw = board_.getState();
    engine_.copyScope(s.scopeL.data(), s.scopeR.data());
    s.peakL = engine_.peakLevelL();
    s.peakR = engine_.peakLevelR();
    s.cutoffHz = engine_.currentCutoffHz();
    s.resonanceK = engine_.currentResonanceK();
    for (int i = 0; i < 6; ++i) s.pots[size_t(i)] = board_.getPot(uint8_t(i));
    s.ccValues = ccState_;
    s.globals = globals_;
    s.masterGain = masterGainParam_ ? masterGainParam_->load() : 0.90f;
    s.pitchBend = pitchBendNorm_;
    s.modWheel = modWheelNorm_;
    s.hasPulseRom = !pulseRomBytes_.empty();
    s.hasPulsePlusRom = !pulsePlusRomBytes_.empty();
    s.usingPulsePlus = usingPulsePlus_;
    s.romStatus = romStatus_;
    s.heldNotes = heldNotes_;
    currentProgram_.store(s.hw.program);

    std::lock_guard<std::mutex> lock(snapMutex_);
    snapshot_ = std::move(s);
}

OpenAmPulseProcessor::UiSnapshot OpenAmPulseProcessor::getUiSnapshot() const {
    std::lock_guard<std::mutex> lock(snapMutex_);
    return snapshot_;
}

void OpenAmPulseProcessor::setCurrentProgram(int index) {
    uiSelectProgram(index);
}

const juce::String OpenAmPulseProcessor::getProgramName(int index) {
    const int p = std::clamp(index, 0, 99);
    if (p == 99) return "Prn - Random Generator";
    const juce::String num = (p + 1 < 10) ? ("P0" + juce::String(p + 1)) : ("P" + juce::String(p + 1));
    return num + " - " + juce::String(getFactoryPatchHint(p));
}

void OpenAmPulseProcessor::getStateInformation(juce::MemoryBlock& destData) {
    std::lock_guard<std::mutex> lock(hwMutex_);
    auto state = apvts_.copyState();
    uint8_t nvram[pulse::PulseBoard::kNvramSize];
    board_.saveNvram(nvram);
    state.setProperty("nvram", juce::MemoryBlock(nvram, sizeof(nvram)).toBase64Encoding(), nullptr);
    state.setProperty("ccState", juce::MemoryBlock(ccState_.data(), ccState_.size()).toBase64Encoding(), nullptr);
    state.setProperty("glbTune", int(globals_.masterTune), nullptr);
    state.setProperty("glbCtrlX", int(globals_.controlX), nullptr);
    state.setProperty("glbMidiCh", int(globals_.midiChannel), nullptr);
    state.setProperty("glbDevId", int(globals_.deviceId), nullptr);
    state.setProperty("usePulsePlus", usingPulsePlus_, nullptr);
    state.setProperty("program", int(board_.getState().program), nullptr);
    state.setProperty("editorExpanded", editorExpanded_.load(), nullptr);
    if (auto xml = state.createXml()) {
        copyXmlToBinary(*xml, destData);
    }
}

void OpenAmPulseProcessor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml || !xml->hasTagName(apvts_.state.getType())) return;
    const auto tree = juce::ValueTree::fromXml(*xml);
    apvts_.replaceState(tree);

    std::lock_guard<std::mutex> lock(hwMutex_);
    const bool wantPlus = tree.getProperty("usePulsePlus", false);
    if (wantPlus && !pulsePlusRomBytes_.empty()) usingPulsePlus_ = true;
    else if (!wantPlus && !pulseRomBytes_.empty()) usingPulsePlus_ = false;

    editorExpanded_.store(bool(tree.getProperty("editorExpanded", true)));

    const juce::String ccB64 = tree.getProperty("ccState", "").toString();
    if (ccB64.isNotEmpty()) {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding(ccB64) && mb.getSize() == ccState_.size()) {
            std::memcpy(ccState_.data(), mb.getData(), ccState_.size());
        }
    }
    globals_.masterTune  = static_cast<uint8_t>(std::clamp<int>(tree.getProperty("glbTune", 64), 54, 74));
    globals_.controlX    = static_cast<uint8_t>(std::clamp<int>(tree.getProperty("glbCtrlX", 4), 0, 127));
    globals_.midiChannel = static_cast<uint8_t>(std::clamp<int>(tree.getProperty("glbMidiCh", 0), 0, 33));
    globals_.deviceId    = static_cast<uint8_t>(std::clamp<int>(tree.getProperty("glbDevId", 0), 0, 126));

    // Re-align DAW automation tracker so restored APVTS state does not trigger redundant bursts
    for (auto& ap : autoParams_) {
        if (!ap.raw) continue;
        const auto& s = pulseparams::spec(ap.paramId);
        ap.lastSent = pulseparams::clampParam(s, int(std::lround(ap.raw->load())));
    }

    const juce::String nvB64 = tree.getProperty("nvram", "").toString();
    if (nvB64.isNotEmpty()) {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding(nvB64) && mb.getSize() == pulse::PulseBoard::kNvramSize) {
            std::memcpy(savedNvram_.data(), mb.getData(), pulse::PulseBoard::kNvramSize);
            hasSavedNvram_ = true;
            bootSelectedRom(true);
        }
    }
    const int prog = tree.getProperty("program", -1);
    if (prog >= 0 && prog < 100) {
        const uint8_t ch = pulseparams::activeChannelZeroBased(globals_.midiChannel);
        const uint8_t pc[2] = { static_cast<uint8_t>(0xC0 | ch), uint8_t(prog) };
        board_.queueMidiMessage(pc, 2);
    }
    publishSnapshot();
}

juce::AudioProcessorEditor* OpenAmPulseProcessor::createEditor() {
    return new OpenAmPulseEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new OpenAmPulseProcessor();
}
