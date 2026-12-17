#include "dsp/PulseAnalogEngine.h"
#include "emu/PulseBoard.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace pulse;

static int gFails = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::printf("FAIL: %s (line %d)\n", msg, __LINE__); \
        ++gFails; \
    } \
} while (0)

static void testRomFullAudioAndFeatures(const std::string& romPath, const char* label, bool sweepAll100) {
    std::printf("\n=== Full Hardware + Analog Audio Test: %s ===\n", label);
    PulseBoard board;
    PulseAnalogEngine engine;
    engine.setSampleRate(48000.0);

    bool loaded = board.loadRomFile(romPath);
    CHECK(loaded, "ROM file loaded");
    if (!loaded) return;

    auto t0 = std::chrono::steady_clock::now();
    board.reset(false);
    bool booted = board.bootToReady(150000000);
    auto t1 = std::chrono::steady_clock::now();
    double bootMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

    auto st = board.getState();
    std::printf("  Cold boot: %d in %.1f ms wall (%.1fM E-cyc) | Disp='%s' Prog=%u Row=%u EEPROM=$%02X%02X\n",
                booted, bootMs, double(board.masterCycles()) / 1e6,
                st.displayText.c_str(), st.program, st.activeRow,
                board.masterCpu().eeprom()[0], board.masterCpu().eeprom()[1]);
    CHECK(booted, "Dual-68HC11E1 cold boot succeeded");

    std::vector<float> bufL(512), bufR(512);
    auto pumpAudioMs = [&](int ms) {
        int blocks = std::max(1, int(std::round(ms * 48.0 / 512.0)));
        float peakL = 0.0f, peakR = 0.0f;
        for (int b = 0; b < blocks; ++b) {
            engine.renderBlock(board, bufL.data(), bufR.data(), 512);
            for (int i = 0; i < 512; ++i) {
                CHECK(std::isfinite(bufL[i]) && std::isfinite(bufR[i]), "No NaN/Inf in audio output");
                peakL = std::max(peakL, std::fabs(bufL[i]));
                peakR = std::max(peakR, std::fabs(bufR[i]));
            }
        }
        return std::pair<float, float>{ peakL, peakR };
    };

    // 1. Hardware buttons (UP, DOWN, MODE, SHIFT)
    uint8_t p0 = st.program;
    board.setButton(PulseBoard::BtnUp, true);   pumpAudioMs(200);
    board.setButton(PulseBoard::BtnUp, false);  pumpAudioMs(200);
    CHECK(board.getState().program == (p0 + 1) % 100, "UP button increments patch");

    board.setButton(PulseBoard::BtnDown, true);  pumpAudioMs(200);
    board.setButton(PulseBoard::BtnDown, false); pumpAudioMs(200);
    CHECK(board.getState().program == p0, "DOWN button decrements patch back");

    uint8_t r0 = board.getState().activeRow;
    board.setButton(PulseBoard::BtnMode, true);  pumpAudioMs(200);
    board.setButton(PulseBoard::BtnMode, false); pumpAudioMs(200);
    CHECK(board.getState().activeRow == (r0 + 1) % 6, "MODE button advances matrix row");

    board.setButton(PulseBoard::BtnShift, true);  pumpAudioMs(200);
    board.setButton(PulseBoard::BtnShift, false); pumpAudioMs(200);
    CHECK(board.getState().shiftPage2, "SHIFT button toggles Page 2");
    board.setButton(PulseBoard::BtnShift, true);  pumpAudioMs(200);
    board.setButton(PulseBoard::BtnShift, false); pumpAudioMs(200);
    CHECK(!board.getState().shiftPage2, "SHIFT button toggles back to Page 1");

    // 2. Front-panel ADC potentiometer (select Row 5 = Filter/Amp, twist Knob 0 = Cutoff)
    while (board.getState().activeRow != 5) {
        board.setButton(PulseBoard::BtnMode, true);  pumpAudioMs(180);
        board.setButton(PulseBoard::BtnMode, false); pumpAudioMs(180);
    }
    board.setPot(0, 20);  pumpAudioMs(180);
    uint8_t cutLow = board.getState().patchRam[0x40];
    board.setPot(0, 235); pumpAudioMs(180);
    uint8_t cutHigh = board.getState().patchRam[0x40];
    std::printf("  Pot 0 (Cutoff on Row 5): low=%u -> high=%u (Disp='%s')\n",
                cutLow, cutHigh, board.getState().displayText.c_str());
    CHECK(cutHigh > cutLow + 60, "Physical Pot 0 via Master ADC controls live Cutoff parameter");

    // 3. Stereo Panning verification (Hard Left CC10=0 vs Hard Right CC10=127)
    const uint8_t pc40[2] = { 0xC0, 40 };
    board.queueMidiMessage(pc40, 2); pumpAudioMs(100);
    const uint8_t setupPanL[] = {
        0xB0, 32, 64, 0xB0, 33, 64, 0xB0, 34, 64, 0xB0, 45, 120,
        0xB0, 50, 120, 0xB0, 56, 0, 0xB0, 18, 0, 0xB0, 20, 127,
        0xB0, 57, 120, 0xB0, 10, 0, // Hard LEFT!
        0x90, 57, 110
    };
    board.queueMidiMessage(setupPanL, sizeof(setupPanL));
    pumpAudioMs(35); // Let MIDI bytes + S&H DAC settle
    auto pkL = pumpAudioMs(140);
    const uint8_t panR[] = { 0xB0, 10, 127 }; // Hard RIGHT!
    board.queueMidiMessage(panR, sizeof(panR));
    pumpAudioMs(35); // Let MIDI bytes + S&H DAC settle
    auto pkR = pumpAudioMs(140);
    const uint8_t noteOff[3] = { 0x80, 57, 0 };
    board.queueMidiMessage(noteOff, 3);
    pumpAudioMs(100);
    std::printf("  Stereo Panning: Hard-L=(%.3f, %.3f)  Hard-R=(%.3f, %.3f)\n",
                pkL.first, pkL.second, pkR.first, pkR.second);
    // Note: Check which channel Master outputs on $400A vs $400B!
    bool panSeparates = (pkL.first > pkL.second * 3.0f && pkR.second > pkR.first * 3.0f) ||
                        (pkL.second > pkL.first * 3.0f && pkR.first > pkR.second * 3.0f);
    CHECK(panSeparates, "Stereo OTA VCA panner separates Left and Right channels");

    // 4. Sweep ALL 100 patches (00..99: 40 User RAM + 59 Factory ROM + Prn Random) + Realtime CPU benchmark!
    if (sweepAll100) {
        int activeCount = 0;
        float maxPeak = 0.0f;
        auto b0 = std::chrono::steady_clock::now();
        int totalAudioSamples = 0;
        for (int p = 0; p < 100; ++p) {
            const uint8_t pc[2] = { 0xC0, uint8_t(p) };
            board.queueMidiMessage(pc, 2);
            pumpAudioMs(55);
            totalAudioSamples += int(std::round(55 * 48.0 / 512.0)) * 512;

            const uint8_t on[3] = { 0x90, 48, 115 }; // C3
            board.queueMidiMessage(on, 3);
            auto pk = pumpAudioMs(110);
            totalAudioSamples += int(std::round(110 * 48.0 / 512.0)) * 512;
            float m = std::max(pk.first, pk.second);
            if (m > 0.01f) ++activeCount;
            maxPeak = std::max(maxPeak, m);

            const uint8_t off[3] = { 0x80, 48, 0 };
            board.queueMidiMessage(off, 3);
            pumpAudioMs(30);
            totalAudioSamples += int(std::round(30 * 48.0 / 512.0)) * 512;
        }
        auto b1 = std::chrono::steady_clock::now();
        double wallSec = std::chrono::duration<double>(b1 - b0).count();
        double audioSec = double(totalAudioSamples) / 48000.0;
        double xRealtime = audioSec / std::max(1.0e-6, wallSec);
        std::printf("  All 100 patches sweep: %d/100 audible, maxPeak=%.3f, speed=%.1fx realtime (%.1f%% single-core CPU @ 48kHz)\n",
                    activeCount, maxPeak, xRealtime, 100.0 / xRealtime);
        CHECK(activeCount >= 95, "Nearly all 100 factory/user patches produce audio cleanly");
        CHECK(maxPeak > 0.25f && maxPeak <= 1.05f, "Healthy analog headroom across all 100 patches");
        CHECK(xRealtime > 4.0, "Emulator + analog DSP runs comfortably faster than realtime");
    }

    // 5. NVRAM persistence + fast warm reboot verification
    uint8_t nvram[PulseBoard::kNvramSize];
    board.saveNvram(nvram);
    PulseBoard board2;
    board2.loadRomFile(romPath);
    board2.loadNvram(nvram);
    board2.reset(true);
    auto w0 = std::chrono::steady_clock::now();
    bool warmOk = board2.bootToReady(150000000);
    auto w1 = std::chrono::steady_clock::now();
    double warmMs = std::chrono::duration<double, std::milli>(w1 - w0).count();
    std::printf("  Warm reboot with saved NVRAM: %d in %.1f ms wall (%.1fM E-cyc)\n",
                warmOk, warmMs, double(board2.masterCycles()) / 1e6);
    CHECK(warmOk, "Warm reboot with saved NVRAM succeeds");

    // 6. Regression: exact 3.000 MHz E-clock rate across 44.1 / 48 / 96 kHz (no per-sample overshoot drift)
    for (double sr : { 44100.0, 48000.0, 96000.0 }) {
        engine.setSampleRate(sr);
        const int nFrames = int(sr * 0.25);
        const size_t nf = static_cast<size_t>(nFrames);
        std::vector<float> l(nf), r(nf);
        const uint64_t c0 = board.masterCycles();
        for (int off = 0; off < nFrames; off += 128)
            engine.renderBlock(board, l.data() + off, r.data() + off, std::min(128, nFrames - off));
        const double ran = double(board.masterCycles() - c0);
        const double expected = PulseBoard::kEClockHz * double(nFrames) / sr;
        const double centsErr = 1200.0 * std::log2(ran / expected);
        CHECK(std::fabs(centsErr) < 0.25, "PulseAnalogEngine E-clock matches sample rate within 0.25 cents");
    }
}

int main() {
    testRomFullAudioAndFeatures("roms/Waldorf Pulse v201.bin", "Waldorf Pulse v2.01", true);
    testRomFullAudioAndFeatures("roms/Waldorf Pulse Plus v201.bin", "Waldorf Pulse+ v2.01", false);
    if (gFails == 0) {
        std::printf("\nALL END-TO-END DUAL-68HC11E1 + ANALOG AUDIO HARDWARE TESTS PASSED!\n");
        return 0;
    }
    std::printf("\n%d HARDWARE AUDIO TEST(S) FAILED!\n", gFails);
    return 1;
}
