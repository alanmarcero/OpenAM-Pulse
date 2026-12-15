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
    // Factory ROM banks P41..P99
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

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout OpenAmPulseProcessor::createParamLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto addCc = [&](const char* id, const char* name, int defVal) {
        p.push_back(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{ id, 1 }, name, 0, 127, defVal));
    };

    addCc("cutoff",     "Filter Cutoff",        96);
    addCc("resonance",  "Filter Resonance",     32);
    addCc("env1_amt",   "Cutoff Env 1 Amt",     80);
    addCc("env1_a",     "Env 1 Attack",         0);
    addCc("env1_d",     "Env 1 Decay",          52);
    addCc("env1_s",     "Env 1 Sustain",        24);
    addCc("env1_r",     "Env 1 Release",        44);
    addCc("env2_a",     "Env 2 Attack",         0);
    addCc("env2_d",     "Env 2 Decay",          64);
    addCc("env2_s",     "Env 2 Sustain",        100);
    addCc("env2_r",     "Env 2 Release",        40);
    addCc("osc1_lvl",   "OSC 1 Level",          110);
    addCc("osc2_lvl",   "OSC 2 Level",          90);
    addCc("osc3_lvl",   "OSC 3 Level",          75);
    addCc("noise_lvl",  "Noise Level",          0);
    addCc("osc1_pw",    "OSC 1 Pulse Width",    64);
    addCc("osc2_pw",    "OSC 2 Pulse Width",    64);
    addCc("lfo1_spd",   "LFO 1 Speed",          48);
    addCc("lfo2_spd",   "LFO 2 Speed",          48);
    addCc("glide",      "Glide Rate",           0);
    addCc("volume",     "Amp Volume",           115);
    addCc("pan",        "Stereo Panning",       64);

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
    auto bindCc = [&](const char* id, uint8_t cc) {
        AutoParam ap;
        ap.id = id;
        ap.cc = cc;
        ap.raw = apvts_.getRawParameterValue(id);
        ap.lastSent = ap.raw ? int(std::round(ap.raw->load())) : 0;
        autoParams_.push_back(ap);
    };
    bindCc("cutoff",    50);
    bindCc("resonance", 56);
    bindCc("env1_amt",  52);
    bindCc("env1_a",    14);
    bindCc("env1_d",    15);
    bindCc("env1_s",    16);
    bindCc("env1_r",    17);
    bindCc("env2_a",    18);
    bindCc("env2_d",    19);
    bindCc("env2_s",    20);
    bindCc("env2_r",    21);
    bindCc("osc1_lvl",  45);
    bindCc("osc2_lvl",  46);
    bindCc("osc3_lvl",  47);
    bindCc("noise_lvl", 48);
    bindCc("osc1_pw",   35);
    bindCc("osc2_pw",   39);
    bindCc("lfo1_spd",  24);
    bindCc("lfo2_spd",  26);
    bindCc("glide",     5);
    bindCc("volume",    57);
    bindCc("pan",       10);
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
    } else if (!pulsePlusRomBytes_.empty()) {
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

    bool ok = board_.bootToReady(150000000);
    engine_.reset();
    if (ok) {
        board_.saveNvram(savedNvram_.data());
        hasSavedNvram_ = true;
        romStatus_ = usingPulsePlus_ ? "2x 68HC11E1 | PULSE+ v2.01 OK" : "2x 68HC11E1 | PULSE v2.01 OK";
        // Start on Patch P41 (classic fat analog lead/bass) or keep hardware boot patch P81 -> let's keep P81 or P01!
        currentProgram_.store(board_.getState().program);
    } else {
        romStatus_ = "BOOT TIMEOUT";
    }
    return ok;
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
    int p = std::clamp(program0to99, 0, 99);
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
    float v = std::clamp(normMinus1To1, -1.0f, 1.0f);
    pitchBendNorm_ = v;
    int pb14 = std::clamp(int(std::round((v * 0.5f + 0.5f) * 16383.0f)), 0, 16383);
    UiCmd c;
    c.type = CmdType::MidiBytes;
    c.bytes = { 0xE0, uint8_t(pb14 & 0x7F), uint8_t((pb14 >> 7) & 0x7F) };
    pushCmd(std::move(c));
}

void OpenAmPulseProcessor::uiSetModWheel(float norm0To1) {
    float v = std::clamp(norm0To1, 0.0f, 1.0f);
    modWheelNorm_ = v;
    uint8_t ccVal = uint8_t(std::clamp(int(std::round(v * 127.0f)), 0, 127));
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
    return true;
}

bool OpenAmPulseProcessor::uiSaveSysexDump(const juce::File& file) {
    // Send Waldorf Pulse Sound Dump Request: F0 3E 0B 7F 40 <prog> F7 (or all 40 patches!)
    // Trigger dump request through real hardware UART and wait briefly for Master to emit SysEx!
    {
        std::lock_guard<std::mutex> sl(sysexMutex_);
        lastSysexDump_.clear();
    }
    int prog = currentProgram_.load();
    UiCmd c;
    c.type = CmdType::MidiBytes;
    c.bytes = { 0xF0, 0x3E, 0x0B, 0x7F, 0x40, uint8_t(prog & 0x7F), 0xF7 };
    pushCmd(std::move(c));

    // Also allow saving raw 2560-byte NVRAM / SysEx if captured
    for (int wait = 0; wait < 25; ++wait) {
        juce::Thread::sleep(20);
        std::lock_guard<std::mutex> sl(sysexMutex_);
        if (!lastSysexDump_.empty()) {
            return file.replaceWithData(lastSysexDump_.data(), lastSysexDump_.size());
        }
    }
    return false;
}

void OpenAmPulseProcessor::processUiCommands() {
    std::deque<UiCmd> local;
    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        local.swap(cmdQueue_);
    }

    for (auto& c : local) {
        switch (c.type) {
            case CmdType::ButtonState:
                board_.setButton(static_cast<pulse::PulseBoard::Button>(c.arg1), c.arg2 != 0);
                break;

            case CmdType::ButtonTap: {
                int idx = std::clamp(c.arg1, 0, 3);
                board_.setButton(static_cast<pulse::PulseBoard::Button>(idx), true);
                tapReleaseSamples_[idx] = int(sampleRate_ * 0.14); // 140 ms clean debounce press
                break;
            }

            case CmdType::PotValue:
                board_.setPot(uint8_t(c.arg1), uint8_t(c.arg2));
                break;

            case CmdType::SelectRowPage:
                pendingRowTarget_ = c.arg1;
                pendingPageTarget_ = c.arg2;
                break;

            case CmdType::MidiBytes:
                if (!c.bytes.empty()) {
                    board_.queueMidiMessage(c.bytes.data(), c.bytes.size());
                    // Track UI keyboard notes
                    if (c.bytes.size() == 3) {
                        uint8_t st = c.bytes[0] & 0xF0;
                        uint8_t n = c.bytes[1] & 0x7F;
                        if (st == 0x90 && c.bytes[2] > 0) heldNotes_[n] = true;
                        else if (st == 0x80 || (st == 0x90 && c.bytes[2] == 0)) heldNotes_[n] = false;
                    }
                }
                break;

            case CmdType::SwitchRom: {
                bool wantPlus = (c.arg1 != 0);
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
                    uint16_t resetVec = uint16_t((uint16_t(c.bytes[32766]) << 8) | c.bytes[32767]);
                    bool isPlus = (resetVec == 0x8010);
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
        int cur = std::clamp(int(std::round(ap.raw->load())), 0, 127);
        if (cur != ap.lastSent) {
            ap.lastSent = cur;
            const uint8_t msg[3] = { 0xB0, ap.cc, uint8_t(cur) };
            board_.queueMidiMessage(msg, 3);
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
        auto st = board_.getState();
        if (pendingRowTarget_ >= 0 && st.activeRow != pendingRowTarget_) {
            // Directly set Master's matrix row cleanly or tap MODE!
            // Using real MODE hardware tap steps through rows authentically, and for instant UX
            // when jumping multiple rows we step via MODE button!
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

    // 3. Deliver incoming host MIDI events directly to Master 68HC11E1 SCI UART
    for (const auto metadata : midiMessages) {
        auto msg = metadata.getMessage();
        const uint8_t* raw = msg.getRawData();
        int sz = msg.getRawDataSize();
        if (raw && sz > 0) {
            board_.queueMidiMessage(raw, size_t(sz));
            if (msg.isNoteOn())       heldNotes_[msg.getNoteNumber() & 0x7F] = true;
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
    if (board_.isPulsePlus() && numInCh > 0) {
        extL.assign(buffer.getReadPointer(0), buffer.getReadPointer(0) + numSamples);
        extPtrL = extL.data();
        if (numInCh > 1) {
            extR.assign(buffer.getReadPointer(1), buffer.getReadPointer(1) + numSamples);
            extPtrR = extR.data();
        }
    }

    // 5. Render stereo analog audio directly from Dual-68HC11E1 + Analog Voice Board
    std::vector<float> tmpL(size_t(numSamples), 0.0f);
    std::vector<float> tmpR(size_t(numSamples), 0.0f);
    engine_.renderBlock(board_, tmpL.data(), tmpR.data(), numSamples, extPtrL, extPtrR);

    float masterGain = masterGainParam_ ? masterGainParam_->load() : 0.90f;
    if (numOutCh >= 2) {
        float* outL = buffer.getWritePointer(0);
        float* outR = buffer.getWritePointer(1);
        for (int i = 0; i < numSamples; ++i) {
            outL[i] = tmpL[i] * masterGain;
            outR[i] = tmpR[i] * masterGain;
        }
        for (int ch = 2; ch < numOutCh; ++ch) buffer.clear(ch, 0, numSamples);
    } else if (numOutCh == 1) {
        float* outM = buffer.getWritePointer(0);
        for (int i = 0; i < numSamples; ++i) {
            outM[i] = 0.5f * (tmpL[i] + tmpR[i]) * masterGain;
        }
    }

    // 6. Drain hardware MIDI Out bytes (CCs, Arpeggiator notes, SysEx dumps!) from Master SCI TX
    uint8_t outByte = 0;
    std::vector<uint8_t> outStream;
    while (board_.popMidiOutByte(outByte)) {
        outStream.push_back(outByte);
        if (outByte == 0xF0) {
            capturingSysex_ = true;
            sysexAccum_.clear();
            sysexAccum_.push_back(0xF0);
        } else if (capturingSysex_) {
            sysexAccum_.push_back(outByte);
            if (outByte == 0xF7) {
                capturingSysex_ = false;
                std::lock_guard<std::mutex> sl(sysexMutex_);
                lastSysexDump_ = sysexAccum_;
            }
        }
    }
    if (!outStream.empty()) {
        // Parse standard 2/3-byte channel messages for host MIDI Out
        size_t pos = 0;
        while (pos < outStream.size()) {
            uint8_t b = outStream[pos];
            if (b == 0xF0) {
                size_t end = pos + 1;
                while (end < outStream.size() && outStream[end] != 0xF7) ++end;
                if (end < outStream.size()) {
                    midiMessages.addEvent(juce::MidiMessage(outStream.data() + pos, int(end - pos + 1)), 0);
                    pos = end + 1;
                } else break;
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

    // 7. Publish snapshot for UI thread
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
    for (int i = 0; i < 6; ++i) s.pots[i] = board_.getPot(uint8_t(i));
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
    int p = std::clamp(index, 0, 99);
    if (p == 99) return "Prn - Random Generator";
    juce::String num = (p + 1 < 10) ? ("P0" + juce::String(p + 1)) : ("P" + juce::String(p + 1));
    return num + " - " + juce::String(getFactoryPatchHint(p));
}

void OpenAmPulseProcessor::getStateInformation(juce::MemoryBlock& destData) {
    std::lock_guard<std::mutex> lock(hwMutex_);
    auto state = apvts_.copyState();
    uint8_t nvram[pulse::PulseBoard::kNvramSize];
    board_.saveNvram(nvram);
    state.setProperty("nvram", juce::MemoryBlock(nvram, sizeof(nvram)).toBase64Encoding(), nullptr);
    state.setProperty("usePulsePlus", usingPulsePlus_, nullptr);
    state.setProperty("program", int(board_.getState().program), nullptr);
    if (auto xml = state.createXml()) {
        copyXmlToBinary(*xml, destData);
    }
}

void OpenAmPulseProcessor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml || !xml->hasTagName(apvts_.state.getType())) return;
    auto tree = juce::ValueTree::fromXml(*xml);
    apvts_.replaceState(tree);

    std::lock_guard<std::mutex> lock(hwMutex_);
    bool wantPlus = tree.getProperty("usePulsePlus", false);
    if (wantPlus && !pulsePlusRomBytes_.empty()) usingPulsePlus_ = true;
    else if (!wantPlus && !pulseRomBytes_.empty()) usingPulsePlus_ = false;

    juce::String nvB64 = tree.getProperty("nvram", "").toString();
    if (nvB64.isNotEmpty()) {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding(nvB64) && mb.getSize() == pulse::PulseBoard::kNvramSize) {
            std::memcpy(savedNvram_.data(), mb.getData(), pulse::PulseBoard::kNvramSize);
            hasSavedNvram_ = true;
            bootSelectedRom(true);
        }
    }
    int prog = tree.getProperty("program", -1);
    if (prog >= 0 && prog < 100) {
        const uint8_t pc[2] = { 0xC0, uint8_t(prog) };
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
