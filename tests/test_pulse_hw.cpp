#include "dsp/PulseAnalogEngine.h"
#include "emu/PulseBoard.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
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
    auto sendCcsSpaced = [&](const uint8_t* msgs, size_t len) {
        for (size_t i = 0; i + 2 < len; i += 3) {
            board.queueMidiMessage(msgs + i, 3);
            pumpAudioMs(12);
        }
    };
    const uint8_t pc40[2] = { 0xC0, 40 };
    board.queueMidiMessage(pc40, 2); pumpAudioMs(100);
    const uint8_t setupPanL[] = {
        0xB0, 32, 64, 0xB0, 33, 64, 0xB0, 34, 64, 0xB0, 45, 120,
        0xB0, 50, 120, 0xB0, 56, 0, 0xB0, 18, 0, 0xB0, 20, 127,
        0xB0, 57, 127, 0xB0, 10, 0, // Hard LEFT!
        0x90, 57, 127
    };
    sendCcsSpaced(setupPanL, sizeof(setupPanL));
    pumpAudioMs(40); // Let S&H DAC settle
    auto pkL = pumpAudioMs(140);
    const uint8_t panR[] = { 0xB0, 10, 127 }; // Hard RIGHT!
    board.queueMidiMessage(panR, sizeof(panR));
    pumpAudioMs(60); // Let MIDI byte + S&H DAC settle
    auto pkR = pumpAudioMs(140);
    const uint8_t noteOff[3] = { 0x80, 57, 0 };
    board.queueMidiMessage(noteOff, 3);
    pumpAudioMs(100);
    std::printf("  Stereo Panning: Hard-L=(%.4f, %.4f)  Hard-R=(%.4f, %.4f)\n",
                pkL.first, pkL.second, pkR.first, pkR.second);
    // Note: Check which channel Master outputs on $400A vs $400B!
    bool panSeparates = (pkL.first > pkL.second * 3.0f && pkR.second > pkR.first * 3.0f) ||
                        (pkL.second > pkL.first * 3.0f && pkR.first > pkR.second * 3.0f);
    CHECK(panSeparates, "Stereo OTA VCA panner separates Left and Right channels");
    const float hardRBleedDb = 20.0f * std::log10(std::max(1.0e-7f, pkR.first / std::max(1.0e-6f, pkR.second)));
    std::printf("  Hard-R Left bleed: %.2f dB  Hard-L Right peak: %.5f\n", hardRBleedDb, pkL.second);
    CHECK(pkL.second < 0.001f, "Hard-Left keeps Right channel silent");
    CHECK(hardRBleedDb < -35.0f, "Hard-Right Left bleed matches cancelled +$1600 pedestal (~-38 dB)");

    // 3b. Quiet decaying VCA tail through DAC12=352 pedestal (no jump to ~7.2% linear gain)
    {
        const uint8_t tailSetup[] = {
            0xB0, 10, 64, 0xB0, 21, 30, 0x90, 57, 127
        };
        sendCcsSpaced(tailSetup, sizeof(tailSetup));
        pumpAudioMs(80);
        const uint8_t tailOff[3] = { 0x80, 57, 0 };
        board.queueMidiMessage(tailOff, 3);
        float maxNearPedestal = 0.0f;
        int pedestalHits = 0;
        for (int b = 0; b < 48000; ++b) {
            float sL = 0.0f, sR = 0.0f;
            engine.renderBlock(board, &sL, &sR, 1);
            const uint16_t vcaDac = board.dac12()[PulseBoard::DacVcaLeft];
            if (vcaDac > 352 && vcaDac <= 420) {
                ++pedestalHits;
                maxNearPedestal = std::max(maxNearPedestal, std::fabs(sL));
            }
            if (vcaDac == 0 && b > 2000) break;
        }
        std::printf("  Quiet VCA tail near DAC 353..420: %d smp, peak=%.4f\n", pedestalHits, maxNearPedestal);
        CHECK(pedestalHits > 0 && maxNearPedestal < 0.02f,
              "Decaying VCA tail crosses DAC12=352 cleanly without pedestal jump");
        pumpAudioMs(80);

        // Verify smooth 10 ms RMS release tail across both medium (CC21=42) and fast (CC21=0) release
        const uint8_t relRates[2] = { 42, 0 };
        int ri = 0;
        while (ri < 2) {
            const uint8_t relSetup[] = {
                0xB0, 10, 64, 0xB0, 18, 0, 0xB0, 20, 127, 0xB0, 21, relRates[ri], 0x90, 57, 127
            };
            sendCcsSpaced(relSetup, sizeof(relSetup));
            pumpAudioMs(100);
            board.queueMidiMessage(tailOff, 3);

            std::vector<float> winL(480), winR(480);
            double firstRms = 0.0;
            double lastRms = 0.0;
            double prevRms = -1.0;
            double maxDropDb = 0.0;
            int quietTailWindows = 0;
            bool abruptCliff = false;
            int w = 0;
            while (w < 80) {
                engine.renderBlock(board, winL.data(), winR.data(), 480);
                double sq = 0.0;
                int s = 0;
                while (s < 480) {
                    sq += 0.5 * (double(winL[size_t(s)]) * winL[size_t(s)] + double(winR[size_t(s)]) * winR[size_t(s)]);
                    ++s;
                }
                const double rms = std::sqrt(sq / 480.0);
                if (w == 0) firstRms = rms;
                lastRms = rms;
                if (rms > 1.5e-6 && rms < 5.0e-4) ++quietTailWindows;
                if (prevRms > 0.0126 && rms < 1.5e-5) abruptCliff = true;
                if (prevRms > 0.0 && rms > 1.5e-5) {
                    const double dropDb = 20.0 * std::log10(prevRms / rms);
                    maxDropDb = std::max(maxDropDb, dropDb);
                }
                prevRms = rms;
                ++w;
            }
            std::printf("  Release tail (CC21=%u): first=%.4f last=%.7f maxDrop=%.2f dB quietWins=%d\n",
                        relRates[ri], firstRms, lastRms, maxDropDb, quietTailWindows);
            CHECK(firstRms > 0.02 && !abruptCliff && maxDropDb < 14.0 && quietTailWindows >= 2 && lastRms < 1.0e-6,
                  "Pulse VCA release fades smoothly through <-66 dB tail to silence without abrupt cutoff");
            ++ri;
        }
    }

    // 3c. OSC 2 Hard Sync OC1M=$E0 timing and free-running pitch integrity
    {
        const uint8_t syncSetup[] = {
            0xB0, 32, 64, 0xB0, 33, 64,
            0xB0, 36, 79, 0xB0, 37, 64, 0xB0, 38, 1, // OSC 2 Saw +15 st above note (non-integer ratio vs OSC 3)
            0xB0, 40, 1,  0xB0, 41, 1,               // Keytrack ON, Hard Sync ON
            0xB0, 42, 52, 0xB0, 43, 64, 0xB0, 44, 1, // OSC 3 Saw -12 st below note
            0xB0, 45, 0,  0xB0, 46, 127, 0xB0, 47, 0, 0xB0, 48, 0, // OSC 2 solo
            0xB0, 50, 127, 0xB0, 51, 64, 0xB0, 52, 64, 0xB0, 56, 0,
            0xB0, 18, 0,  0xB0, 20, 127, 0xB0, 21, 0,
            0xB0, 57, 127, 0xB0, 10, 64,
            0x90, 48, 120
        };
        sendCcsSpaced(syncSetup, sizeof(syncSetup));
        pumpAudioMs(40);
        CHECK(board.getState().patchRam[0x08] == 1, "Hard Sync CC41=1 reached Master patch RAM");

        constexpr int kCap = 2400; // 50 ms @ 48 kHz
        std::vector<float> capL(kCap, 0.0f);
        std::vector<int> oc1SyncSamples;
        int oc1mSyncEvents = 0;
        for (int s = 0; s < kCap; ++s) {
            float dummyR = 0.0f;
            engine.renderBlock(board, &capL[size_t(s)], &dummyR, 1);
            for (const auto& ev : board.timerEvents()) {
                if (!ev.forced && ((ev.firedMask & 0x80u) != 0u) && ((ev.oc1m & 0x60u) != 0u)) {
                    ++oc1mSyncEvents;
                    oc1SyncSamples.push_back(s);
                }
            }
        }
        int checkedSyncEvents = 0;
        int earlyResets = 0;
        for (int idx : oc1SyncSamples) {
            if (idx + 3 >= kCap) continue;
            ++checkedSyncEvents;
            // TOC3 = TOC1 + 200 E-cycles fires ~3.2 samples after OC1M=$E0; with the fix,
            // the sawtooth has already plunged before sample idx + 3 (vs still rising without it).
            if (capL[size_t(idx + 2)] - capL[size_t(idx)] < -0.05f) ++earlyResets;
        }
        std::printf("  Hard Sync OC1M=$E0 events=%d  earlyResets(by +2 smp)=%d/%d\n",
                    oc1mSyncEvents, earlyResets, checkedSyncEvents);
        CHECK(checkedSyncEvents >= 2, "Slave emits non-forced OC1M=$E0 hard-sync timer events");
        CHECK(earlyResets == checkedSyncEvents, "OSC 2 sawtooth resets at OC1M=$E0 edge, before +200-cycle TOC3");

        // Verify free-running OSC 2 pitch is accurate after disabling Hard Sync
        auto measureFreqHz = [&](int numSamples) {
            std::vector<float> l(static_cast<size_t>(numSamples)), r(static_cast<size_t>(numSamples));
            engine.renderBlock(board, l.data(), r.data(), numSamples);
            int zc = 0;
            double first = -1.0, last = -1.0;
            for (int i = 1; i < numSamples; ++i) {
                if (l[size_t(i - 1)] <= 0.0f && l[size_t(i)] > 0.0f) {
                    double frac = double(-l[size_t(i - 1)]) / double(l[size_t(i)] - l[size_t(i - 1)]);
                    double t = double(i - 1) + frac;
                    if (first < 0.0) first = t;
                    last = t;
                    ++zc;
                }
            }
            return (zc > 2 && last > first) ? 48000.0 * double(zc - 1) / (last - first) : 0.0;
        };
        const uint8_t syncOff[] = { 0xB0, 41, 0 };
        board.queueMidiMessage(syncOff, sizeof(syncOff));
        pumpAudioMs(60);
        const double freeHz = measureFreqHz(4800);
        const double expectedHz = 440.0 * std::pow(2.0, (63.0 - 69.0) / 12.0); // MIDI 48 + 15 st = D#4 (311.13 Hz)
        const double cents = (freeHz > 0.0) ? (1200.0 * std::log2(freeHz / expectedHz)) : 9999.0;
        std::printf("  OSC 2 free-running after sync off: %.2f Hz (expected %.2f Hz, err %+.1f cents)\n",
                    freeHz, expectedHz, cents);
        CHECK(std::fabs(cents) < 35.0, "OSC 2 free-running pitch remains accurate after hard sync");

        const uint8_t syncNoteOff[3] = { 0x80, 48, 0 };
        board.queueMidiMessage(syncNoteOff, 3);
        pumpAudioMs(80);
    }

    // 3d. The lowest OSC 1 pitch has a 173 ms period, longer than the 150 ms watchdog
    {
        const uint8_t lowSetup[] = {
            0xB0, 32, 16, 0xB0, 33, 64, 0xB0, 34, 1,             // OSC 1 Saw -48 st
            0xB0, 45, 127, 0xB0, 46, 0, 0xB0, 47, 0, 0xB0, 48, 0, // OSC 1 solo
            0x90, 36, 120
        };
        sendCcsSpaced(lowSetup, sizeof(lowSetup));
        pumpAudioMs(500);
        std::vector<float> l(96000), r(96000);
        engine.renderBlock(board, l.data(), r.data(), 96000);
        int stepEdges = 0;
        int lastStep = -96000;
        for (int i = 1; i < 96000; ++i) {
            if (std::fabs(l[size_t(i)] - l[size_t(i - 1)]) <= 0.01f) continue;
            if (i - lastStep > 480) ++stepEdges;
            lastStep = i;
        }
        std::printf("  OSC 1 at -48 st on C2: %d step edges in 2 s\n", stepEdges);
        CHECK(stepEdges <= 12, "OSC 1 at its lowest pitch steps only at the saw reset");

        const uint8_t lowNoteOff[3] = { 0x80, 36, 0 };
        board.queueMidiMessage(lowNoteOff, 3);
        pumpAudioMs(80);
    }

    // 3e. Cross Mod is the XOR of the OSC 2 and OSC 3 squares, so the OSC 3 shape does not change it
    {
        const uint8_t xorSetup[] = {
            0xB0, 36, 64, 0xB0, 38, 3, 0xB0, 42, 71, 0xB0, 44, 0,    // OSC 2 Cross Mod, OSC 3 Pulse at +7 st
            0xB0, 45, 0, 0xB0, 46, 127, 0xB0, 47, 0, 0xB0, 48, 0,    // OSC 2 solo
            0xB0, 50, 127, 0xB0, 56, 0, 0xB0, 52, 64, 0xB0, 55, 64,  // open filter, no filter modulation
            0xB0, 18, 0, 0xB0, 20, 127,                              // Env 2 full sustain
            0x90, 57, 120
        };
        sendCcsSpaced(xorSetup, sizeof(xorSetup));
        pumpAudioMs(300);
        auto renderRms = [&] {
            std::vector<float> l(48000), r(48000);
            engine.renderBlock(board, l.data(), r.data(), 48000);
            double sum = 0.0;
            for (float v : l) sum += double(v) * double(v);
            return std::sqrt(sum / 48000.0);
        };
        const double rmsPulse = renderRms();
        const uint8_t osc3Saw[3] = { 0xB0, 44, 1 };
        sendCcsSpaced(osc3Saw, sizeof(osc3Saw));
        pumpAudioMs(100);
        const double rmsSaw = renderRms();
        std::printf("  Cross Mod RMS with OSC 3 Pulse %.4f, Saw %.4f\n", rmsPulse, rmsSaw);
        CHECK(rmsPulse > 0.01 && std::fabs(rmsSaw / rmsPulse - 1.0) < 0.1, "Cross Mod does not change with the OSC 3 shape");

        const uint8_t xorNoteOff[3] = { 0x80, 57, 0 };
        board.queueMidiMessage(xorNoteOff, 3);
        pumpAudioMs(80);
    }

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
            if (m <= 0.01f) {
                auto pkSlow = pumpAudioMs(1400);
                totalAudioSamples += int(std::round(1400 * 48.0 / 512.0)) * 512;
                m = std::max(m, std::max(pkSlow.first, pkSlow.second));
            }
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
        CHECK(activeCount == 100, "All 100 factory/user patches produce audio cleanly");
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
    auto resolveRom = [](std::initializer_list<const char*> candidates) -> const char* {
        for (const char* p : candidates) {
            std::ifstream f(p, std::ios::binary);
            if (f.good()) return p;
        }
        return *candidates.begin();
    };
    testRomFullAudioAndFeatures(resolveRom({ "roms/pulse_v201.bin", "roms/pulse.bin" }), "Pulse v2.01", true);
    testRomFullAudioAndFeatures(resolveRom({ "roms/pulse_plus_v201.bin", "roms/pulse_plus.bin" }), "Pulse+ v2.01", true);
    if (gFails == 0) {
        std::printf("\nALL END-TO-END DUAL-68HC11E1 + ANALOG AUDIO HARDWARE TESTS PASSED!\n");
        return 0;
    }
    std::printf("\n%d HARDWARE AUDIO TEST(S) FAILED!\n", gFails);
    return 1;
}
