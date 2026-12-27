#pragma once

#include "PulseParams.h"
#include "dsp/PulseAnalogEngine.h"
#include "emu/PulseBoard.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>

namespace pulse {

// 24-voice polyphonic multi-board Pulse / Pulse+ rack.
// Board 0 is primary (always booted when a ROM is loaded; owns display, LEDs, front panel,
// SysEx readback, NVRAM, and arpeggiator). Boards 1..23 are lazily cloned from a clean
// post-boot template and only stepped while holding a note or decaying above -80 dBFS.
class PulseRack {
public:
    static constexpr int kRackBoards = 24;
    static constexpr float kSleepThreshold = 1.0e-4f; // -80 dBFS
    static constexpr int kScopeSize = PulseAnalogEngine::kScopeSize;

    struct VoiceSlot {
        PulseBoard board;
        PulseAnalogEngine engine;

        bool active = false;
        bool keyHeld = false;
        bool sustained = false;
        bool releasing = false;
        int8_t note = -1;
        uint8_t channel = 0;
        uint64_t noteOrder = 0;
        uint64_t releaseOrder = 0;
        int minActiveSamples = 0;
        int quietSamples = 0;

        uint64_t syncedRomGen = 0;
        uint64_t syncedPatchRev = 0;
        bool everCloned = false;

        uint16_t lastPitchBend14 = 8192;
        uint8_t lastModWheel = 0;
        uint8_t lastPressure = 0;
        uint8_t lastBreath = 0;
        uint8_t lastCtrlX = 0;
        bool lastSustainDown = false;
    };

    PulseRack() {
        for (int i = 0; i < kRackBoards; ++i) {
            voices_[static_cast<size_t>(i)] = std::make_unique<VoiceSlot>();
            if (i > 0)
                voices_[static_cast<size_t>(i)]->board.setMidiOutEnabled(false);
        }
        bootTemplate_ = std::make_unique<PulseBoard>();
        bootTemplate_->setMidiOutEnabled(false);
        patchTemplate_ = std::make_unique<PulseBoard>();
        patchTemplate_->setMidiOutEnabled(false);
        setSampleRate(48000.0);
    }

    PulseBoard& primaryBoard() noexcept { return voices_[0]->board; }
    const PulseBoard& primaryBoard() const noexcept { return voices_[0]->board; }
    PulseAnalogEngine& primaryEngine() noexcept { return voices_[0]->engine; }
    const PulseAnalogEngine& primaryEngine() const noexcept { return voices_[0]->engine; }

    const VoiceSlot& voice(int index) const noexcept {
        return *voices_[static_cast<size_t>(std::clamp(index, 0, kRackBoards - 1))];
    }

    void setSampleRate(double sampleRate) {
        sampleRate_ = std::max(8000.0, sampleRate);
        tailHoldSamples_ = std::max(1, static_cast<int>(std::lround(sampleRate_ * 0.12)));
        quietHoldSamples_ = std::max(1, static_cast<int>(std::lround(sampleRate_ * 0.10)));
        for (auto& slot : voices_)
            slot->engine.setSampleRate(sampleRate_);
        scopeL_.fill(0.0f);
        scopeR_.fill(0.0f);
        scopeWritePos_ = 0;
    }

    void onPrimaryBooted(uint8_t initialProgram) {
        ++romGen_;
        bootTemplate_->copyStateFrom(voices_[0]->board, true);
        patchTemplateSyncedRev_ = 0;
        patchTemplateRomGen_ = 0;
        patchRevision_ = 1;
        lastHwProgram_ = initialProgram;
        hwProgramSyncPending_ = false;
        resetPerformanceState();
        resetAllVoiceMetadata();
        voices_[0]->active = true;
        voices_[0]->syncedRomGen = romGen_;
        voices_[0]->syncedPatchRev = patchRevision_;
        voices_[0]->engine.reset();
        scopeL_.fill(0.0f);
        scopeR_.fill(0.0f);
        scopeWritePos_ = 0;
    }

    // Snapshot primary board directly as the idle patch template after a synchronous startup load.
    void captureCleanPatchTemplateFromPrimary(uint8_t program) {
        ++patchRevision_;
        lastHwProgram_ = program;
        hwProgramSyncPending_ = false;
        voices_[0]->syncedPatchRev = patchRevision_;
        if (!voices_[0]->board.isRomLoaded()) return;
        patchTemplate_->copyStateFrom(voices_[0]->board, patchTemplateRomGen_ != romGen_);
        patchTemplateRomGen_ = romGen_;
        patchTemplateSyncedRev_ = patchRevision_;
    }

    void markPatchDirty(bool clearPendingPc = false) noexcept {
        ++patchRevision_;
        voices_[0]->syncedPatchRev = patchRevision_;
        if (clearPendingPc)
            hwProgramSyncPending_ = false;
    }

    void clearHwProgramSyncPending() noexcept {
        hwProgramSyncPending_ = false;
    }

    uint64_t patchRevision() const noexcept { return patchRevision_; }
    uint64_t secondaryRenderCalls() const noexcept { return secondaryRenderCalls_; }

    void broadcastPatchMessage(const uint8_t* data, size_t len, bool clearPendingPc = false) {
        if (data == nullptr || len == 0) return;
        if (clearPendingPc)
            hwProgramSyncPending_ = false;
        voices_[0]->board.queueMidiMessage(data, len);
        mirrorPatchEditToActiveSecondary(data, len);
    }

    void broadcastProgramChange(const uint8_t* data, size_t len, uint8_t prog) {
        if (data == nullptr || len == 0) return;
        voices_[0]->board.queueMidiMessage(data, len);
        onPrimaryProgramChanged(data, len, prog);
    }

    void onPrimaryProgramChanged(const uint8_t* pcData, size_t len, uint8_t prog) {
        lastHwProgram_ = prog;
        hwProgramSyncPending_ = (prog < 99);
        // Prn (99) generates a random patch per board; keep secondary boards dirty until Board 0 syncs it.
        if (prog >= 99 || pcData == nullptr || len == 0) {
            markPatchDirty(false);
            return;
        }
        mirrorPatchEditToActiveSecondary(pcData, len);
    }

    void mirrorPatchEditToActiveSecondary(const uint8_t* data, size_t len) {
        if (data == nullptr || len == 0) return;
        const uint64_t prevRev = patchRevision_;
        ++patchRevision_;
        voices_[0]->syncedPatchRev = patchRevision_;
        for (int b = 1; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (!v.active) continue;
            v.board.queueMidiMessage(data, len);
            if (v.syncedPatchRev == prevRev)
                v.syncedPatchRev = patchRevision_;
        }
    }

    void broadcastRealtimeOrClock(const uint8_t* data, size_t len) {
        if (data == nullptr || len == 0) return;
        voices_[0]->board.queueMidiMessage(data, len);
        for (int b = 1; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (v.active)
                v.board.queueMidiMessage(data, len);
        }
    }

    void releaseSecondaryForArp() {
        for (int b = 1; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (!v.active) continue;
            if ((v.keyHeld || v.sustained) && v.note >= 0) {
                const uint8_t off[3] = { static_cast<uint8_t>(0x80u | v.channel), static_cast<uint8_t>(v.note), 0u };
                v.board.queueMidiMessage(off, 3);
                v.keyHeld = false;
                v.sustained = false;
                v.note = -1;
                v.releasing = true;
                v.releaseOrder = ++eventSeq_;
                v.quietSamples = 0;
                v.minActiveSamples = tailHoldSamples_;
            }
        }
    }

    int noteOn(uint8_t statusByte,
               int note,
               uint8_t velocity,
               const std::array<uint8_t, 128>& ccState,
               const pulseparams::GlobalState& globals) {
        if (note < 0 || note > 127) return -1;
        if (velocity == 0) {
            noteOff(statusByte, note, 0);
            return -1;
        }

        const uint8_t msgCh = statusByte & 0x0Fu;
        const bool omni = (globals.midiChannel == 0 || globals.midiChannel == 17);
        const uint8_t expectedCh = pulseparams::activeChannelZeroBased(globals.midiChannel);
        if (!omni && msgCh != expectedCh) {
            const uint8_t msg[3] = { static_cast<uint8_t>(0x90u | msgCh), static_cast<uint8_t>(note), velocity };
            voices_[0]->board.queueMidiMessage(msg, 3);
            return -1;
        }

        const bool monoArp = (ccState[102] != 0);
        const int idx = allocateVoice(note, monoArp);
        auto& v = *voices_[static_cast<size_t>(idx)];

        if (idx >= 1 && !v.active)
            wakeSecondaryVoice(idx, msgCh, ccState, globals);

        // Release stolen note first so Pulse's single-voice note stack never jumps back to it on Note Off.
        if (!monoArp && (v.keyHeld || v.sustained) && v.note >= 0 && v.note != note) {
            const uint8_t off[3] = { static_cast<uint8_t>(0x80u | v.channel), static_cast<uint8_t>(v.note), 0u };
            if (v.lastSustainDown) {
                const uint8_t susUp[3] = { static_cast<uint8_t>(0xB0u | v.channel), 64u, 0u };
                v.board.queueMidiMessage(susUp, 3);
            }
            v.board.queueMidiMessage(off, 3);
            if (v.lastSustainDown) {
                const uint8_t susDn[3] = { static_cast<uint8_t>(0xB0u | msgCh), 64u, 127u };
                v.board.queueMidiMessage(susDn, 3);
            }
        }

        const uint8_t on[3] = { static_cast<uint8_t>(0x90u | msgCh), static_cast<uint8_t>(note), velocity };
        v.board.queueMidiMessage(on, 3);
        v.active = true;
        v.keyHeld = true;
        v.sustained = false;
        v.releasing = false;
        v.note = static_cast<int8_t>(note);
        v.channel = msgCh;
        v.noteOrder = ++eventSeq_;
        v.quietSamples = 0;
        v.minActiveSamples = tailHoldSamples_;
        if (monoArp && idx == 0)
            board0ArpNotes_[static_cast<size_t>(note)] = true;
        return idx;
    }

    void noteOff(uint8_t statusByte, int note, uint8_t velocity) {
        if (note < 0 || note > 127) return;
        const uint8_t msgCh = statusByte & 0x0Fu;
        const uint8_t off[3] = { static_cast<uint8_t>(0x80u | msgCh), static_cast<uint8_t>(note), velocity };

        if (board0ArpNotes_[static_cast<size_t>(note)]) {
            board0ArpNotes_[static_cast<size_t>(note)] = false;
            auto& v0 = *voices_[0];
            v0.board.queueMidiMessage(off, 3);
            const bool anyArpLeft = std::any_of(board0ArpNotes_.begin(), board0ArpNotes_.end(), [](bool b) { return b; });
            if (!anyArpLeft) {
                v0.keyHeld = false;
                releaseOrSustainVoice(v0);
            }
            return;
        }

        for (int b = 0; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (!v.keyHeld || v.note != note) continue;
            v.board.queueMidiMessage(off, 3);
            v.keyHeld = false;
            releaseOrSustainVoice(v);
        }
    }

    void setSustain(uint8_t statusByte, bool down) {
        sustainDown_ = down;
        const uint8_t msg[3] = { static_cast<uint8_t>(0xB0u | (statusByte & 0x0Fu)), 64u, uint8_t(down ? 127u : 0u) };
        for (int b = 0; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (b > 0 && !v.active) continue;
            v.board.queueMidiMessage(msg, 3);
            v.lastSustainDown = down;
            if (!down && v.sustained) {
                v.sustained = false;
                v.note = -1;
                v.releasing = true;
                v.releaseOrder = ++eventSeq_;
                v.quietSamples = 0;
                v.minActiveSamples = tailHoldSamples_;
            }
        }
    }

    void setPitchBend(uint8_t statusByte, uint8_t lsb, uint8_t msb) {
        pitchBend14_ = static_cast<uint16_t>((uint16_t(msb & 0x7Fu) << 7) | (lsb & 0x7Fu));
        const uint8_t msg[3] = { static_cast<uint8_t>(0xE0u | (statusByte & 0x0Fu)),
                                 static_cast<uint8_t>(lsb & 0x7Fu),
                                 static_cast<uint8_t>(msb & 0x7Fu) };
        for (int b = 0; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (b > 0 && !v.active) continue;
            v.board.queueMidiMessage(msg, 3);
            v.lastPitchBend14 = pitchBend14_;
        }
    }

    void setModWheel(uint8_t statusByte, uint8_t val) {
        modWheel_ = static_cast<uint8_t>(val & 0x7Fu);
        const uint8_t msg[3] = { static_cast<uint8_t>(0xB0u | (statusByte & 0x0Fu)), 1u, modWheel_ };
        for (int b = 0; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (b > 0 && !v.active) continue;
            v.board.queueMidiMessage(msg, 3);
            v.lastModWheel = modWheel_;
        }
    }

    void setChannelPressure(uint8_t statusByte, uint8_t val) {
        channelPressure_ = static_cast<uint8_t>(val & 0x7Fu);
        const uint8_t msg[2] = { static_cast<uint8_t>(0xD0u | (statusByte & 0x0Fu)), channelPressure_ };
        for (int b = 0; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (b > 0 && !v.active) continue;
            v.board.queueMidiMessage(msg, 2);
            v.lastPressure = channelPressure_;
        }
    }

    void setBreath(uint8_t statusByte, uint8_t val) {
        breathCc_ = static_cast<uint8_t>(val & 0x7Fu);
        const uint8_t msg[3] = { static_cast<uint8_t>(0xB0u | (statusByte & 0x0Fu)), 2u, breathCc_ };
        for (int b = 0; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (b > 0 && !v.active) continue;
            v.board.queueMidiMessage(msg, 3);
            v.lastBreath = breathCc_;
        }
    }

    void setControlX(uint8_t statusByte, uint8_t ccNum, uint8_t val) {
        controlXVal_ = static_cast<uint8_t>(val & 0x7Fu);
        controlXSeen_ = true;
        const uint8_t msg[3] = { static_cast<uint8_t>(0xB0u | (statusByte & 0x0Fu)),
                                 static_cast<uint8_t>(ccNum & 0x7Fu), controlXVal_ };
        for (int b = 0; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (b > 0 && !v.active) continue;
            v.board.queueMidiMessage(msg, 3);
            v.lastCtrlX = controlXVal_;
        }
    }

    void resetAllControllers(uint8_t statusByte) {
        resetPerformanceState();
        const uint8_t msg[3] = { static_cast<uint8_t>(0xB0u | (statusByte & 0x0Fu)), 121u, 0u };
        for (int b = 0; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (b > 0 && !v.active) continue;
            v.board.queueMidiMessage(msg, 3);
            v.lastPitchBend14 = 8192;
            v.lastModWheel = 0;
            v.lastPressure = 0;
            v.lastBreath = 0;
            v.lastCtrlX = 0;
            v.lastSustainDown = false;
            if (v.sustained) {
                v.sustained = false;
                v.note = -1;
                v.releasing = true;
                v.releaseOrder = ++eventSeq_;
                v.quietSamples = 0;
                v.minActiveSamples = tailHoldSamples_;
            }
        }
    }

    void allNotesOff(uint8_t ch) {
        board0ArpNotes_.fill(false);
        const uint8_t cc123[3] = { static_cast<uint8_t>(0xB0u | (ch & 0x0Fu)), 123u, 0u };
        for (int b = 0; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (b > 0 && !v.active) continue;
            if (v.keyHeld && v.note >= 0) {
                const uint8_t off[3] = { static_cast<uint8_t>(0x80u | v.channel), static_cast<uint8_t>(v.note), 0u };
                v.board.queueMidiMessage(off, 3);
            }
            v.board.queueMidiMessage(cc123, 3);
            v.keyHeld = false;
            releaseOrSustainVoice(v);
        }
    }

    void allSoundOff(uint8_t ch) {
        board0ArpNotes_.fill(false);
        sustainDown_ = false;
        const uint8_t safeCh = ch & 0x0Fu;
        auto& v0 = *voices_[0];
        if (v0.note >= 0) {
            const uint8_t off[3] = { static_cast<uint8_t>(0x80u | v0.channel), static_cast<uint8_t>(v0.note), 0u };
            v0.board.queueMidiMessage(off, 3);
        }
        const uint8_t cc64[3]  = { static_cast<uint8_t>(0xB0u | safeCh), 64u, 0u };
        const uint8_t cc123[3] = { static_cast<uint8_t>(0xB0u | safeCh), 123u, 0u };
        const uint8_t cc120[3] = { static_cast<uint8_t>(0xB0u | safeCh), 120u, 0u };
        v0.board.queueMidiMessage(cc64, 3);
        v0.board.queueMidiMessage(cc123, 3);
        v0.board.queueMidiMessage(cc120, 3);
        v0.keyHeld = false;
        v0.sustained = false;
        v0.releasing = false;
        v0.note = -1;
        v0.quietSamples = 0;
        v0.minActiveSamples = 0;
        v0.lastSustainDown = false;
        sleepAllSecondaryBoards();
    }

    void sleepAllSecondaryBoards() {
        for (int b = 1; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            v.active = false;
            v.keyHeld = false;
            v.sustained = false;
            v.releasing = false;
            v.note = -1;
            v.quietSamples = 0;
            v.minActiveSamples = 0;
            // Force a fresh template clone on next wake so no prior note or envelope state lingers.
            v.syncedPatchRev = 0;
            v.lastSustainDown = false;
            v.engine.reset();
        }
    }

    void renderBlock(float* outL,
                     float* outR,
                     float* scratchL,
                     float* scratchR,
                     int numSamples,
                     const float* extInL = nullptr,
                     const float* extInR = nullptr) {
        if (numSamples <= 0 || outL == nullptr || outR == nullptr) return;
        const bool romLoaded = voices_[0]->board.isRomLoaded();

        voices_[0]->engine.renderBlock(voices_[0]->board, outL, outR, numSamples, extInL, extInR);
        float peak0 = 0.0f;
        for (int i = 0; i < numSamples; ++i)
            peak0 = std::max(peak0, std::max(std::fabs(outL[i]), std::fabs(outR[i])));
        updateVoiceSleepState(*voices_[0], peak0, numSamples, romLoaded, true);

        for (int b = 1; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            if (!v.active) continue;
            ++secondaryRenderCalls_;
            float voicePeak = 0.0f;
            if (romLoaded && scratchL != nullptr && scratchR != nullptr) {
                v.engine.renderBlock(v.board, scratchL, scratchR, numSamples, extInL, extInR);
                for (int i = 0; i < numSamples; ++i) {
                    const float l = scratchL[i];
                    const float r = scratchR[i];
                    outL[i] += l;
                    outR[i] += r;
                    voicePeak = std::max(voicePeak, std::max(std::fabs(l), std::fabs(r)));
                }
            }
            updateVoiceSleepState(v, voicePeak, numSamples, romLoaded, false);
        }

        for (int i = 0; i < numSamples; ++i) {
            scopeL_[static_cast<size_t>(scopeWritePos_)] = outL[i];
            scopeR_[static_cast<size_t>(scopeWritePos_)] = outR[i];
            scopeWritePos_ = (scopeWritePos_ + 1) & (kScopeSize - 1);
        }
    }

    void copyScope(float outL[kScopeSize], float outR[kScopeSize]) const noexcept {
        const int p = scopeWritePos_;
        for (int i = 0; i < kScopeSize; ++i) {
            const int idx = (p + i) & (kScopeSize - 1);
            outL[i] = scopeL_[static_cast<size_t>(idx)];
            outR[i] = scopeR_[static_cast<size_t>(idx)];
        }
    }

    int activeVoiceCount() const noexcept {
        const bool romLoaded = voices_[0]->board.isRomLoaded();
        int count = 0;
        const auto& v0 = *voices_[0];
        if (v0.keyHeld || v0.sustained || v0.releasing
            || (romLoaded && (v0.board.isGateActive() || !v0.board.isVcaSilent()))) {
            ++count;
        }
        for (int b = 1; b < kRackBoards; ++b) {
            if (voices_[static_cast<size_t>(b)]->active)
                ++count;
        }
        return count;
    }

    bool hasAnyGateActive() const noexcept {
        const bool romLoaded = voices_[0]->board.isRomLoaded();
        for (int b = 0; b < kRackBoards; ++b) {
            const auto& v = *voices_[static_cast<size_t>(b)];
            if (v.keyHeld || v.sustained) return true;
            if (romLoaded && (b == 0 || v.active) && v.board.isGateActive()) return true;
        }
        return false;
    }

    int activeSecondaryCount() const noexcept {
        int count = 0;
        for (int b = 1; b < kRackBoards; ++b) {
            if (voices_[static_cast<size_t>(b)]->active)
                ++count;
        }
        return count;
    }

private:
    int allocateVoice(int note, bool monoArp) const noexcept {
        if (monoArp) return 0;

        // 1. Retrigger same held/sustained note on its existing board.
        for (int b = 0; b < kRackBoards; ++b) {
            const auto& v = *voices_[static_cast<size_t>(b)];
            if ((v.keyHeld || v.sustained) && v.note == note)
                return b;
        }

        // 2. First idle board (preferring board 0 so monophonic lines stay on board 0).
        const auto& v0 = *voices_[0];
        if (!v0.keyHeld && !v0.sustained && !v0.releasing)
            return 0;
        for (int b = 1; b < kRackBoards; ++b) {
            if (!voices_[static_cast<size_t>(b)]->active)
                return b;
        }

        // 3. Oldest releasing board.
        int bestRel = -1;
        uint64_t bestRelOrder = std::numeric_limits<uint64_t>::max();
        for (int b = 0; b < kRackBoards; ++b) {
            const auto& v = *voices_[static_cast<size_t>(b)];
            if (v.keyHeld || v.sustained) continue;
            if (v.releaseOrder < bestRelOrder) {
                bestRelOrder = v.releaseOrder;
                bestRel = b;
            }
        }
        if (bestRel >= 0) return bestRel;

        // 4. Oldest held/sustained board.
        int bestHeld = 0;
        uint64_t bestHeldOrder = voices_[0]->noteOrder;
        for (int b = 1; b < kRackBoards; ++b) {
            const auto& v = *voices_[static_cast<size_t>(b)];
            if (v.noteOrder < bestHeldOrder) {
                bestHeldOrder = v.noteOrder;
                bestHeld = b;
            }
        }
        return bestHeld;
    }

    void syncPatchTemplate(const std::array<uint8_t, 128>& ccState, const pulseparams::GlobalState& globals) {
        if (patchTemplateSyncedRev_ == patchRevision_ && patchTemplateRomGen_ == romGen_) return;
        if (!bootTemplate_->isRomLoaded()) return;

        patchTemplate_->copyStateFrom(*bootTemplate_, patchTemplateRomGen_ != romGen_);
        patchTemplateRomGen_ = romGen_;

        uint8_t glbSyx[12]{};
        const size_t glbLen = pulseparams::buildGlobalDumpSysex(glbSyx, globals);
        patchTemplate_->queueMidiMessage(glbSyx, glbLen);

        if (hwProgramSyncPending_ && lastHwProgram_ < 99) {
            const uint8_t ch = pulseparams::activeChannelZeroBased(globals.midiChannel);
            const uint8_t pc[2] = { static_cast<uint8_t>(0xC0u | ch), lastHwProgram_ };
            patchTemplate_->queueMidiMessage(pc, 2);
            patchTemplate_->runCycles(45000);
            patchTemplate_->clearTimerEvents();
            patchTemplateSyncedRev_ = patchRevision_;
            return;
        }

        uint8_t progSyx[77]{};
        pulseparams::buildProgramDumpSysex(progSyx, lastHwProgram_, ccState);
        progSyx[3] = 0x7Fu; // Broadcast device ID so edit buffer always loads regardless of global deviceId.
        patchTemplate_->queueMidiMessage(progSyx, sizeof(progSyx));
        patchTemplate_->runCycles(150000);
        patchTemplate_->clearTimerEvents();
        patchTemplateSyncedRev_ = patchRevision_;
    }

    void releaseOrSustainVoice(VoiceSlot& v) noexcept {
        if (sustainDown_ && v.note >= 0) {
            v.sustained = true;
            return;
        }
        v.sustained = false;
        v.note = -1;
        v.releasing = true;
        v.releaseOrder = ++eventSeq_;
        v.quietSamples = 0;
        v.minActiveSamples = tailHoldSamples_;
    }

    void wakeSecondaryVoice(int idx,
                            uint8_t msgCh,
                            const std::array<uint8_t, 128>& ccState,
                            const pulseparams::GlobalState& globals) {
        auto& v = *voices_[static_cast<size_t>(idx)];
        const bool romLoaded = voices_[0]->board.isRomLoaded();

        if (!romLoaded) {
            v.syncedPatchRev = patchRevision_;
            v.everCloned = true;
            v.lastPitchBend14 = pitchBend14_;
            v.lastModWheel = modWheel_;
            v.lastPressure = channelPressure_;
            v.lastBreath = breathCc_;
            v.lastCtrlX = controlXVal_;
            v.lastSustainDown = sustainDown_;
            return;
        }

        if (!v.everCloned || v.syncedPatchRev != patchRevision_ || v.syncedRomGen != romGen_) {
            syncPatchTemplate(ccState, globals);
            v.board.copyStateFrom(*patchTemplate_, v.syncedRomGen != romGen_);
            v.syncedRomGen = romGen_;
            v.syncedPatchRev = patchRevision_;
            v.everCloned = true;
            v.engine.reset();
            v.lastPitchBend14 = 8192;
            v.lastModWheel = 0;
            v.lastPressure = 0;
            v.lastBreath = 0;
            v.lastCtrlX = 0;
            v.lastSustainDown = false;
        }

        uint32_t ctrlBytes = 0;
        if (pitchBend14_ != v.lastPitchBend14) {
            const uint8_t pb[3] = { static_cast<uint8_t>(0xE0u | msgCh),
                                    static_cast<uint8_t>(pitchBend14_ & 0x7Fu),
                                    static_cast<uint8_t>((pitchBend14_ >> 7) & 0x7Fu) };
            v.board.queueMidiMessage(pb, 3);
            v.lastPitchBend14 = pitchBend14_;
            ctrlBytes += 3;
        }
        if (modWheel_ != v.lastModWheel) {
            const uint8_t mw[3] = { static_cast<uint8_t>(0xB0u | msgCh), 1u, modWheel_ };
            v.board.queueMidiMessage(mw, 3);
            v.lastModWheel = modWheel_;
            ctrlBytes += 3;
        }
        if (channelPressure_ != v.lastPressure) {
            const uint8_t at[2] = { static_cast<uint8_t>(0xD0u | msgCh), channelPressure_ };
            v.board.queueMidiMessage(at, 2);
            v.lastPressure = channelPressure_;
            ctrlBytes += 2;
        }
        if (breathCc_ != v.lastBreath) {
            const uint8_t br[3] = { static_cast<uint8_t>(0xB0u | msgCh), 2u, breathCc_ };
            v.board.queueMidiMessage(br, 3);
            v.lastBreath = breathCc_;
            ctrlBytes += 3;
        }
        if (controlXSeen_ && controlXVal_ != v.lastCtrlX) {
            const uint8_t cx[3] = { static_cast<uint8_t>(0xB0u | msgCh),
                                    static_cast<uint8_t>(globals.controlX & 0x7Fu), controlXVal_ };
            v.board.queueMidiMessage(cx, 3);
            v.lastCtrlX = controlXVal_;
            ctrlBytes += 3;
        }
        if (sustainDown_ != v.lastSustainDown) {
            const uint8_t sus[3] = { static_cast<uint8_t>(0xB0u | msgCh), 64u, uint8_t(sustainDown_ ? 127u : 0u) };
            v.board.queueMidiMessage(sus, 3);
            v.lastSustainDown = sustainDown_;
            ctrlBytes += 3;
        }
        if (ctrlBytes > 0) {
            v.board.runCycles(ctrlBytes * 960u + 8000u);
            v.board.clearTimerEvents();
        }
    }

    void updateVoiceSleepState(VoiceSlot& v, float blockPeak, int numSamples, bool romLoaded, bool isPrimary) noexcept {
        if (v.minActiveSamples > 0)
            v.minActiveSamples = std::max(0, v.minActiveSamples - numSamples);
        if (v.keyHeld || v.sustained) {
            v.quietSamples = 0;
            return;
        }
        if (!isPrimary && !v.active) return;
        if (isPrimary && !v.releasing) return;

        const bool boardBusy = romLoaded
            && (v.board.hasPendingMidiIn() || v.board.isGateActive() || !v.board.isVcaSilent());
        if (v.minActiveSamples > 0 || boardBusy || blockPeak >= kSleepThreshold) {
            v.quietSamples = 0;
            return;
        }

        v.quietSamples += numSamples;
        if (v.quietSamples >= quietHoldSamples_) {
            v.releasing = false;
            v.note = -1;
            v.quietSamples = 0;
            if (!isPrimary)
                v.active = false;
        }
    }

    void resetPerformanceState() noexcept {
        pitchBend14_ = 8192;
        modWheel_ = 0;
        channelPressure_ = 0;
        breathCc_ = 0;
        controlXVal_ = 0;
        controlXSeen_ = false;
        sustainDown_ = false;
    }

    void resetAllVoiceMetadata() {
        board0ArpNotes_.fill(false);
        for (int b = 0; b < kRackBoards; ++b) {
            auto& v = *voices_[static_cast<size_t>(b)];
            v.active = (b == 0);
            v.keyHeld = false;
            v.sustained = false;
            v.releasing = false;
            v.note = -1;
            v.channel = 0;
            v.noteOrder = 0;
            v.releaseOrder = 0;
            v.minActiveSamples = 0;
            v.quietSamples = 0;
            v.syncedRomGen = 0;
            v.syncedPatchRev = 0;
            v.everCloned = false;
            v.lastPitchBend14 = 8192;
            v.lastModWheel = 0;
            v.lastPressure = 0;
            v.lastBreath = 0;
            v.lastCtrlX = 0;
            v.lastSustainDown = false;
            v.engine.reset();
        }
    }

    std::array<std::unique_ptr<VoiceSlot>, kRackBoards> voices_{};
    std::unique_ptr<PulseBoard> bootTemplate_;
    std::unique_ptr<PulseBoard> patchTemplate_;

    double sampleRate_ = 48000.0;
    int tailHoldSamples_ = 5760;
    int quietHoldSamples_ = 4800;

    uint64_t romGen_ = 0;
    uint64_t patchRevision_ = 1;
    uint64_t patchTemplateRomGen_ = 0;
    uint64_t patchTemplateSyncedRev_ = 0;
    uint8_t lastHwProgram_ = 40;
    bool hwProgramSyncPending_ = false;

    uint64_t eventSeq_ = 0;
    uint64_t secondaryRenderCalls_ = 0;
    std::array<bool, 128> board0ArpNotes_{};

    uint16_t pitchBend14_ = 8192;
    uint8_t modWheel_ = 0;
    uint8_t channelPressure_ = 0;
    uint8_t breathCc_ = 0;
    uint8_t controlXVal_ = 0;
    bool controlXSeen_ = false;
    bool sustainDown_ = false;

    std::array<float, kScopeSize> scopeL_{};
    std::array<float, kScopeSize> scopeR_{};
    int scopeWritePos_ = 0;
};

} // namespace pulse
