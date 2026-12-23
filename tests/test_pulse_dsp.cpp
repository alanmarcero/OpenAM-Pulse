#include <algorithm>
#include "dsp/MoogLadderFilter.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace pulse;

static int gFails = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::printf("FAIL: %s (line %d)\n", msg, __LINE__); \
        ++gFails; \
    } \
} while (0)

static double measureSineGainDb(double sr, double fc, double testHz) {
    MoogLadderFilter f;
    f.setSampleRate(sr);
    double amp = 0.08; // Small-signal linear regime
    int total = int(sr * 0.25);
    int settle = total / 2;
    int count = total - settle;
    std::vector<double> ys;
    ys.reserve(size_t(count));
    double mean = 0.0;
    for (int i = 0; i < total; ++i) {
        double x = amp * std::sin(2.0 * MoogLadderFilter::kPi * testHz * double(i) / sr);
        double y = f.process(x, fc, 0.0);
        if (i >= settle) {
            ys.push_back(y);
            mean += y;
        }
    }
    mean /= double(count);
    double sumSq = 0.0;
    for (double y : ys) {
        double ac = y - mean;
        sumSq += ac * ac;
    }
    double rmsOut = std::sqrt(sumSq / double(count));
    double rmsIn = amp / std::sqrt(2.0);
    return 20.0 * std::log10(std::max(1.0e-12, rmsOut / rmsIn));
}

static void testLadderSlopeAndResponse() {
    std::printf("=== 24 dB/oct Transistor Ladder Filter Frequency Response ===\n");
    double gPass = measureSineGainDb(48000.0, 1000.0, 100.0);
    double gCut  = measureSineGainDb(48000.0, 1000.0, 1000.0);
    double g2x   = measureSineGainDb(48000.0, 1000.0, 2000.0);
    double g4x   = measureSineGainDb(48000.0, 1000.0, 4000.0);
    double g8x   = measureSineGainDb(48000.0, 1000.0, 8000.0);
    double slope = g4x - g8x; // Asymptotic stopband slope (4*fc -> 8*fc): theoretical 4-pole = 23.27 dB/oct!
    std::printf("  @100Hz=%.2f dB  @fc(1kHz)=%.2f dB  @2kHz=%.2f dB  @4kHz=%.2f dB  @8kHz=%.2f dB  slope(4x->8x)=%.2f dB/oct\n",
                gPass, gCut, g2x, g4x, g8x, slope);

    CHECK(std::abs(gPass) < 0.3, "Passband unity gain (<0.3 dB)");
    CHECK(std::abs(gCut + 12.04) < 0.5, "4-pole cutoff gain is -12.04 dB at fc");
    CHECK(std::abs(g2x + 27.96) < 0.5, "4-pole response at 2*fc matches analytical -27.96 dB");
    CHECK(slope > 22.0 && slope < 25.0, "24 dB/octave stopband slope");
}

static void testSelfOscillationAndTracking() {
    std::printf("=== 24 dB/oct Transistor Ladder Self-Oscillation & 1V/oct Tracking (44.1 / 48 / 96 kHz) ===\n");
    const double srs[3] = { 44100.0, 48000.0, 96000.0 };
    const double notesHz[4] = { 130.8128, 261.6256, 523.2511, 1046.5023 }; // C3..C6

    for (double sr : srs) {
        double maxCentsErr = 0.0;
        for (double targetHz : notesHz) {
            MoogLadderFilter f;
            f.setSampleRate(sr);
            double kOsc = MoogLadderFilter::resonanceDacToK(4095.0);
            int settle = int(sr * 0.65);
            int meas = int(sr * 0.30);
            int zcCount = 0;
            double firstZc = -1.0, lastZc = -1.0;
            double prevY = 0.0;
            double peak = 0.0;
            double dcSum = 0.0;

            for (int i = 0; i < settle + meas; ++i) {
                bool fallZc = false;
                double y = f.process(0.0, targetHz, kOsc, fallZc);
                if (i >= settle) {
                    peak = std::max(peak, std::abs(y));
                    dcSum += y;
                    if (fallZc && prevY > y) {
                        double frac = prevY / (prevY - y);
                        double tZc = double(i - 1) + frac;
                        if (firstZc < 0.0) firstZc = tZc;
                        lastZc = tZc;
                        ++zcCount;
                    }
                }
                prevY = y;
            }
            double measHz = (zcCount > 2 && lastZc > firstZc)
                ? sr * double(zcCount - 1) / (lastZc - firstZc)
                : 0.0;
            double cents = (measHz > 0.0) ? (1200.0 * std::log2(measHz / targetHz)) : 9999.0;
            maxCentsErr = std::max(maxCentsErr, std::abs(cents));
            double dc = dcSum / double(meas);
            if (sr == 48000.0) {
                std::printf("  48kHz target=%7.2f Hz  meas=%7.2f Hz  err=%+.2f cents  peak=%.3f  dc=%.5f\n",
                            targetHz, measHz, cents, peak, dc);
            }
            CHECK(peak > 0.15 && peak < 1.2, "Clean bounded self-oscillation amplitude");
            CHECK(std::abs(dc) < 0.02, "Near-zero DC offset during self-oscillation");
        }
        std::printf("  SR=%.0f Hz max tracking error across C3..C6: %.2f cents\n", sr, maxCentsErr);
        CHECK(maxCentsErr < 15.0, "Self-oscillation tracks target frequency accurately across sample rates");
    }

    // Verify sub-oscillation stability (k < 4.0 -> zero spontaneous oscillation!)
    MoogLadderFilter fQuiet;
    fQuiet.setSampleRate(48000.0);
    double kSub = MoogLadderFilter::resonanceDacToK(3000.0); // ~73% res -> k < 3.0
    double quietPeak = 0.0;
    for (int i = 0; i < 24000; ++i) {
        double y = fQuiet.process(0.0, 500.0, kSub);
        if (i > 4800) quietPeak = std::max(quietPeak, std::abs(y));
    }
    double quietDb = 20.0 * std::log10(std::max(1.0e-12, quietPeak));
    std::printf("  Sub-oscillation noise floor (DAC=3000, k=%.2f): %.1f dBFS\n", kSub, quietDb);
    CHECK(quietDb < -85.0, "Zero false self-oscillation below resonance threshold");

    // Clickless 2x <-> 4x oversampling crossover at 4200 Hz (derivative-state TPT)
    MoogLadderFilter fStay, fCross;
    fStay.setSampleRate(48000.0);
    fCross.setSampleRate(48000.0);
    for (int i = 0; i < 500; ++i) {
        double x = 0.8 * std::sin(0.5 * i);
        (void)fStay.process(x, 4199.0, 3.4);
        (void)fCross.process(x, 4199.0, 3.4);
    }
    double maxDiff = 0.0;
    for (int i = 500; i < 516; ++i) {
        double x = 0.8 * std::sin(0.5 * i);
        double ys = fStay.process(x, 4199.0, 3.4);
        double yc = fCross.process(x, 4201.0, 3.4);
        maxDiff = std::max(maxDiff, std::abs(yc - ys));
    }
    std::printf("  2x->4x crossing 4199->4201 Hz (k=3.4) max |yCross-yStay| over 16 smp = %.4f\n", maxDiff);
    CHECK(maxDiff < 0.025, "24 dB ladder 2x->4x transition at 4200 Hz stays tightly continuous vs 2x");

    // Extreme overdrive & negative resonance guard
    MoogLadderFilter fExt;
    fExt.setSampleRate(48000.0);
    bool extOk = true;
    for (int i = 0; i < 2000; ++i) {
        double y = fExt.process((i & 1) ? 100.0 : -100.0, 18000.0, (i < 100) ? -2.0 : 5.0);
        if (!std::isfinite(y) || std::abs(y) > 20.0) extOk = false;
    }
    CHECK(extOk, "24 dB ladder stays finite and bounded under extreme overdrive and negative k");

    // fastTanh & fastTan accuracy regressions
    double maxTanhErr = 0.0;
    for (int i = -2500; i <= 2500; ++i) {
        double x = double(i) * 0.01;
        maxTanhErr = std::max(maxTanhErr, std::abs(MoogLadderFilter::fastTanh(x) - std::tanh(x)));
    }
    double maxTanErr = 0.0;
    for (int i = 0; i <= 1320; ++i) {
        double w = double(i) * 0.001;
        maxTanErr = std::max(maxTanErr, std::abs(MoogLadderFilter::fastTan(w) - std::tan(w)));
    }
    std::printf("  fastTanh maxErr=%.3e  fastTan maxErr=%.3e\n", maxTanhErr, maxTanErr);
    CHECK(maxTanhErr < 5e-9 && maxTanErr < 1e-9, "fastTanh/fastTan match std::tanh/std::tan within tolerance");
}

int main() {
    testLadderSlopeAndResponse();
    testSelfOscillationAndTracking();
    if (gFails == 0) {
        std::printf("\nALL ANALOG CIRCUIT DSP TESTS PASSED!\n");
        return 0;
    }
    std::printf("\n%d ANALOG CIRCUIT TEST(S) FAILED!\n", gFails);
    return 1;
}
