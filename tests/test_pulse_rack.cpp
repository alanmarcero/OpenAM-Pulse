#include "PulseRack.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>

using namespace pulse;

static int gFails = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::printf("FAIL: %s (line %d)\n", msg, __LINE__); \
        ++gFails; \
    } \
} while (0)

static void pumpSilentBlocks(PulseRack& rack, int blocks, int blockSize = 512) {
    std::vector<float> outL(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> outR(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> tmpL(static_cast<size_t>(blockSize), 0.0f);
    std::vector<float> tmpR(static_cast<size_t>(blockSize), 0.0f);
    for (int b = 0; b < blocks; ++b)
        rack.renderBlock(outL.data(), outR.data(), tmpL.data(), tmpR.data(), blockSize);
}

static void testMonoPrefersBoardZeroAndSleepsSecondary() {
    PulseRack rack;
    rack.setSampleRate(48000.0);
    std::array<uint8_t, 128> cc{};
    pulseparams::initDefaultCcState(cc);
    pulseparams::GlobalState glb{};

    const int b1 = rack.noteOn(0x90, 60, 100, cc, glb);
    CHECK(b1 == 0, "First mono Note On prefers board 0");
    CHECK(rack.activeSecondaryCount() == 0, "Secondary boards stay asleep during mono playback");
    pumpSilentBlocks(rack, 5);
    CHECK(rack.secondaryRenderCalls() == 0, "Sleeping secondary boards incur zero render calls");

    rack.noteOff(0x80, 60, 0);
    // 30 blocks @ 512 / 48 kHz = 320 ms (> 120 ms tail-hold + 100 ms quiet-hold).
    pumpSilentBlocks(rack, 30);
    CHECK(!rack.voice(0).releasing && !rack.voice(0).keyHeld, "Board 0 returns to idle after quiet tail");

    const int b2 = rack.noteOn(0x90, 64, 100, cc, glb);
    CHECK(b2 == 0, "Subsequent mono Note On reuses idle board 0");
    CHECK(rack.secondaryRenderCalls() == 0, "Mono line never wakes boards 1..23");
    rack.noteOff(0x80, 64, 0);
    pumpSilentBlocks(rack, 30);
}

static void testPolyphonicAllocationNoteOffAndStealing() {
    PulseRack rack;
    rack.setSampleRate(48000.0);
    std::array<uint8_t, 128> cc{};
    pulseparams::initDefaultCcState(cc);
    pulseparams::GlobalState glb{};

    for (int i = 0; i < PulseRack::kRackBoards; ++i) {
        const int assigned = rack.noteOn(0x90, 36 + i, 100, cc, glb);
        CHECK(assigned == i, "24 simultaneous notes allocate boards 0..23 in order");
    }
    CHECK(rack.activeVoiceCount() == PulseRack::kRackBoards, "All 24 voices report active");
    CHECK(rack.activeSecondaryCount() == PulseRack::kRackBoards - 1, "All 23 secondary boards awake");

    // Note Off hits exact board owning note 41 (board 5).
    rack.noteOff(0x80, 41, 0);
    CHECK(!rack.voice(5).keyHeld && rack.voice(5).releasing, "Note Off releases exact owning board 5");
    CHECK(rack.voice(4).keyHeld && rack.voice(4).note == 40, "Neighbor board 4 remains held");
    CHECK(rack.voice(6).keyHeld && rack.voice(6).note == 42, "Neighbor board 6 remains held");

    pumpSilentBlocks(rack, 30);
    CHECK(!rack.voice(5).active, "Released board 5 sleeps after quiet tail");
    CHECK(rack.activeSecondaryCount() == PulseRack::kRackBoards - 2, "Only 22 secondary boards remain awake");

    // Next note chooses idle board 5 first.
    CHECK(rack.noteOn(0x90, 72, 100, cc, glb) == 5, "New Note On picks sleeping idle board 5");

    // Release board 10 (note 46), then board 3 (note 39); both stay in release tail.
    rack.noteOff(0x80, 46, 0);
    rack.noteOff(0x80, 39, 0);
    pumpSilentBlocks(rack, 2);
    CHECK(rack.voice(10).active && rack.voice(10).releasing, "Board 10 stays in release tail during tail-hold");
    CHECK(rack.voice(3).active && rack.voice(3).releasing, "Board 3 stays in release tail during tail-hold");

    // Stealing picks oldest releasing first (10, then 3), then oldest held (0, then 1).
    CHECK(rack.noteOn(0x90, 80, 100, cc, glb) == 10, "Steals oldest releasing board 10 first");
    CHECK(rack.noteOn(0x90, 81, 100, cc, glb) == 3, "Steals next oldest releasing board 3");
    CHECK(rack.noteOn(0x90, 82, 100, cc, glb) == 0, "When all 24 held, steals oldest held board 0");
    CHECK(rack.noteOn(0x90, 83, 100, cc, glb) == 1, "Steals next oldest held board 1");
}

static void testSustainAndLazyPatchSync() {
    PulseRack rack;
    rack.setSampleRate(48000.0);
    std::array<uint8_t, 128> cc{};
    pulseparams::initDefaultCcState(cc);
    pulseparams::GlobalState glb{};

    rack.setSustain(0xB0, true);
    CHECK(rack.noteOn(0x90, 60, 100, cc, glb) == 0, "Chord note 1 on board 0");
    CHECK(rack.noteOn(0x90, 64, 100, cc, glb) == 1, "Chord note 2 on board 1");
    CHECK(rack.noteOn(0x90, 67, 100, cc, glb) == 2, "Chord note 3 on board 2");

    rack.noteOff(0x80, 60, 0);
    rack.noteOff(0x80, 64, 0);
    rack.noteOff(0x80, 67, 0);
    pumpSilentBlocks(rack, 40);
    CHECK(rack.voice(0).sustained && rack.voice(1).sustained && rack.voice(2).sustained,
          "Sustain pedal keeps released boards held across blocks");
    CHECK(rack.activeSecondaryCount() == 2, "Sustained secondary boards stay awake");

    rack.setSustain(0xB0, false);
    pumpSilentBlocks(rack, 30);
    CHECK(rack.activeSecondaryCount() == 0, "Releasing sustain allows secondary boards to sleep cleanly");

    // Edit patch while boards 1..23 are asleep: no stepping, lazy sync on next wake.
    const uint64_t callsBefore = rack.secondaryRenderCalls();
    const uint64_t revBefore = rack.patchRevision();
    const uint8_t ccCutoff[3] = { 0xB0, 50, 118 };
    cc[50] = 118;
    rack.broadcastPatchMessage(ccCutoff, 3);
    CHECK(rack.patchRevision() == revBefore + 1, "Patch edit increments patchRevision");
    pumpSilentBlocks(rack, 5);
    CHECK(rack.secondaryRenderCalls() == callsBefore, "Sleeping boards are not stepped on patch edits");
    CHECK(rack.voice(1).syncedPatchRev < rack.patchRevision(), "Sleeping board stays dirty until next wake");

    CHECK(rack.noteOn(0x90, 60, 100, cc, glb) == 0, "Chord root on board 0");
    CHECK(rack.noteOn(0x90, 64, 100, cc, glb) == 1, "Chord third wakes board 1");
    CHECK(rack.voice(1).syncedPatchRev == rack.patchRevision(), "Waking board lazily syncs to latest patch revision");

    rack.allSoundOff(0);
    CHECK(rack.activeSecondaryCount() == 0 && rack.voice(1).syncedPatchRev == 0,
          "allSoundOff puts secondary boards back to sleep and invalidates cached state");
}

static void testRapidConstructPrepareProcessDestruct() {
    std::array<uint8_t, 128> cc{};
    pulseparams::initDefaultCcState(cc);
    pulseparams::GlobalState glb{};

    const auto t0 = std::chrono::steady_clock::now();
    for (int iter = 0; iter < 20; ++iter) {
        PulseRack rack;
        rack.setSampleRate(48000.0);
        rack.noteOn(0x90, 60, 100, cc, glb);
        pumpSilentBlocks(rack, 4, 256);
        rack.noteOff(0x80, 60, 0);
        pumpSilentBlocks(rack, 4, 256);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  20x PulseRack lifecycle (construct/prepare/process/destruct): %.1f ms\n", ms);
    CHECK(ms < 1000.0, "Rapid rack lifecycle stays fast for host plugin validation");
}

static void testHardwareRomPolyphonyIfPresent() {
    std::string romPath;
    for (const char* p : { "roms/pulse_v201.bin", "roms/pulse.bin" }) {
        std::ifstream f(p, std::ios::binary);
        if (f.good()) {
            romPath = p;
            break;
        }
    }
    if (romPath.empty()) {
        std::printf("Hardware ROM rack audio check skipped (no roms/pulse_v201.bin).\n");
        return;
    }

    PulseRack rack;
    rack.setSampleRate(48000.0);
    CHECK(rack.primaryBoard().loadRomFile(romPath), "Rack primary loads ROM");
    rack.primaryBoard().reset(false);
    CHECK(rack.primaryBoard().bootToReady(150000000), "Rack primary boots Dual-68HC11E1");
    const auto st0 = rack.primaryBoard().getState();
    rack.onPrimaryBooted(st0.program);

    std::array<uint8_t, 128> cc{};
    pulseparams::initDefaultCcState(cc);
    pulseparams::syncKnownRamToCc(st0.patchRam, cc);
    pulseparams::GlobalState glb{};

    // Configure an open bright patch with snappy release so single-voice parity and sleep are exact.
    const std::pair<uint8_t, uint8_t> initCcs[] = {
        { 32, 64 }, { 34, 1 }, { 45, 120 }, { 46, 0 }, { 47, 0 }, { 48, 0 },
        { 50, 115 }, { 56, 0 }, { 57, 120 }, { 10, 64 },
        { 18, 0 }, { 20, 127 }, { 21, 12 }, { 102, 0 }
    };
    for (const auto& [num, val] : initCcs) {
        cc[num] = val;
        const uint8_t msg[3] = { 0xB0, num, val };
        rack.broadcastPatchMessage(msg, 3);
    }

    auto renderPeak = [&](int blocks) {
        std::vector<float> oL(512), oR(512), sL(512), sR(512);
        float pk = 0.0f;
        for (int b = 0; b < blocks; ++b) {
            rack.renderBlock(oL.data(), oR.data(), sL.data(), sR.data(), 512);
            for (int i = 0; i < 512; ++i) {
                CHECK(std::isfinite(oL[size_t(i)]) && std::isfinite(oR[size_t(i)]), "Rack output stays finite");
                pk = std::max(pk, std::max(std::fabs(oL[size_t(i)]), std::fabs(oR[size_t(i)])));
            }
        }
        return pk;
    };

    renderPeak(12); // Let initial CCs settle on board 0.

    // Single-voice playback uses only board 0 at full 1-board amplitude (no divide-by-24 drop).
    CHECK(rack.noteOn(0x90, 57, 120, cc, glb) == 0, "ROM mono note uses board 0");
    const float monoPeak = renderPeak(15);
    CHECK(monoPeak > 0.25f, "Single-voice rack loudness matches full 1-board output");
    CHECK(rack.activeSecondaryCount() == 0, "Secondary boards remain asleep during ROM mono playback");
    rack.noteOff(0x80, 57, 0);
    renderPeak(50);

    // 4-note chord wakes boards 0..3 with synced Cutoff=115, then sleeps boards 1..3 after release.
    CHECK(rack.noteOn(0x90, 48, 120, cc, glb) == 0, "Chord C3 -> board 0");
    CHECK(rack.noteOn(0x90, 52, 120, cc, glb) == 1, "Chord E3 -> board 1");
    CHECK(rack.noteOn(0x90, 55, 120, cc, glb) == 2, "Chord G3 -> board 2");
    CHECK(rack.noteOn(0x90, 60, 120, cc, glb) == 3, "Chord C4 -> board 3");
    const float chordPeak = renderPeak(15);
    CHECK(rack.activeSecondaryCount() == 3, "4-note chord wakes exactly 3 secondary boards");
    CHECK(rack.voice(1).board.getState().patchRam[0x40] == 115, "Waking board 1 lazily synced Cutoff=115");
    CHECK(chordPeak > monoPeak * 1.4f, "4-note chord sums polyphonically above single-voice peak");

    for (int n : { 48, 52, 55, 60 }) rack.noteOff(0x80, n, 0);
    renderPeak(80);
    CHECK(rack.activeSecondaryCount() == 0, "All secondary ROM boards return to sleep after chord release");
}

int main() {
    testMonoPrefersBoardZeroAndSleepsSecondary();
    testPolyphonicAllocationNoteOffAndStealing();
    testSustainAndLazyPatchSync();
    testRapidConstructPrepareProcessDestruct();
    testHardwareRomPolyphonyIfPresent();

    if (gFails == 0) {
        std::printf("ALL 24-VOICE PULSE RACK UNIT TESTS PASSED!\n");
        return 0;
    }
    std::printf("%d PULSE RACK TEST(S) FAILED!\n", gFails);
    return 1;
}
