#pragma once

#include "MoogLadderFilter.h"
#include "emu/PulseBoard.h"

#include <array>
#include <cstdint>
#include <vector>

namespace pulse {

// Circuit-level Pulse / Pulse+ Analog Voice Board DSP.
// Driven 100% by the live Dual-MC68HC11E1 digital board:
//  - Slave 68HC11E1 OC1..OC5 cycle-exact hardware timer edges (3.000 MHz E-clock precision!)
//  - Slave 68HC11E1 PORTB[5:0] analog waveshaper mux switches
//  - Master 68HC11E1 12-bit Sample-and-Hold DAC ($4000..$400F)
//
// Signal chain:
//   [OSC 1 (OC5/OC4)]  \
//   [OSC 2 (OC3/OC2)]  --> 4-ch Analog Mixer + Drive ($4000..$4003, + $4007 ExtIn on Pulse+)
//   [OSC 3 (OC1)]      /      |
//   [Avalanche Noise]  /      v
//                     24 dB/oct Discrete Transistor Ladder VCF ($4008 Cutoff, $4009 Res)
//                             |  (zero-crossing comparator -> Master IC1/PA2 for CAL!)
//                             v
//                     Dual LM13700 Stereo OTA VCA & Panner ($400A Left, $400B Right)
class PulseAnalogEngine {
public:
    static constexpr int kScopeSize = 1024;

    PulseAnalogEngine();

    void setSampleRate(double sampleRate);
    double sampleRate() const { return sampleRate_; }
    void reset();

    // Render `numSamples` stereo samples by stepping the real Dual-MC68HC11E1 `board` in lockstep
    // with the analog voice circuitry. Optional `extInL`/`extInR` feeds Pulse+ External Audio In ($4007).
    void renderBlock(PulseBoard& board,
                     float* outL,
                     float* outR,
                     int numSamples,
                     const float* extInL = nullptr,
                     const float* extInR = nullptr);

    // Live stereo scope ring buffer for UI visualization
    void copyScope(float outL[kScopeSize], float outR[kScopeSize]) const;

    // Live telemetry for UI meters
    float peakLevelL() const { return meterL_; }
    float peakLevelR() const { return meterR_; }
    double currentCutoffHz() const { return lastCutoffHz_; }
    double currentResonanceK() const { return lastResK_; }

private:
    // 4th-order cubic B-spline PolyBLEP step residual (for sharp sawtooth/pulse/sync edges)
    static inline double polyBlep2(double t, double dt) {
        if (dt <= 1.0e-7) return 0.0;
        if (t < dt) {
            double x = t / dt;
            return x + x - x * x - 1.0;
        }
        if (t > 1.0 - dt) {
            double x = (t - 1.0) / dt;
            return x * x + x + x + 1.0;
        }
        return 0.0;
    }

    // 2nd-order PolyBLAMP residual for a UNIT (+1) slope discontinuity (triangle peaks multiply by +/-8)
    static inline double polyBlamp2(double t, double dt) {
        if (dt <= 1.0e-7) return 0.0;
        if (t < dt) {
            double x = t / dt - 1.0;
            return -(x * x * x) * (dt / 6.0);
        }
        if (t > 1.0 - dt) {
            double x = (t - 1.0) / dt + 1.0;
            return (x * x * x) * (dt / 6.0);
        }
        return 0.0;
    }

    // Hardware-timer-tracked analog DCO core (OSC 1, OSC 2, OSC 3)
    struct HardwareOsc {
        uint64_t lastResetCycle = 0;   // Exact 3 MHz cycle of last main period reset (OC5 / OC3 / OC1-rise)
        uint64_t periodCycles = 6818;  // Measured period in 3 MHz cycles (default ~440 Hz)
        double phase = 0.0;            // 0..1 continuous ramp phase
        double phaseInc = 0.0;         // Cycles per sample
        double pulseState = -1.0;      // Live hardware XOR pulse output (+1 / -1)
        double crossModState = -1.0;   // OSC 2 Cross Mod: OSC 2 pulse XOR OSC 3 square (+1 / -1)
        double pulseDuty = 0.5;        // Tracked duty cycle from OC4/OC2
        uint64_t lastPwEdgeCycle = 0;
        double blepAccum = 0.0;        // Deferred PolyBLEP residual for next sample
        double dcPrevX = 0.0;          // AC-coupling highpass (~12 Hz)
        double dcPrevY = 0.0;
        bool active = false;
        uint64_t silentCycles = 0;

        void reset() {
            lastResetCycle = 0;
            periodCycles = 6818;
            phase = 0.0;
            phaseInc = 0.0;
            pulseState = -1.0;
            crossModState = -1.0;
            pulseDuty = 0.5;
            lastPwEdgeCycle = 0;
            blepAccum = 0.0;
            dcPrevX = 0.0;
            dcPrevY = 0.0;
            active = false;
            silentCycles = 0;
        }
    };

    // 2-pole S&H RC de-zipper filter (eliminates 523.3 Hz DAC stairstepping while preserving <2 ms snap)
    struct ShFilter {
        double y1 = 0.0;
        double y2 = 0.0;
        void reset(double v = 0.0) { y1 = v; y2 = v; }
        inline double step(double target, double alpha) {
            y1 += alpha * (target - y1);
            y2 += alpha * (y1 - y2);
            if (y1 > -1e-24 && y1 < 1e-24) y1 = 0.0;
            if (y2 > -1e-24 && y2 < 1e-24) y2 = 0.0;
            return y2;
        }
    };

    double sampleRate_ = 48000.0;
    double cyclesPerSample_ = PulseBoard::kEClockHz / 48000.0;
    double cycleFracAccum_ = 0.0;
    double shAlpha_ = 0.02;
    double shFastAlpha_ = 0.06;
    double vcaRelAlpha_ = 0.002;
    double dcAlpha_ = 0.9985;

    HardwareOsc osc_[3];
    std::array<ShFilter, 12> shDac_;
    MoogLadderFilter vcf_;

    // Analog avalanche noise state + SR-invariant lowpass/gain
    uint32_t noiseState_ = 0x9E3779B9u;
    double noiseLp_ = 0.0;
    double noiseAlpha_ = 0.79;
    double noiseGain_ = 1.15;
    double cachedCutDac_ = -1.0;
    double cachedResDac_ = -1.0;

    // Output AC-coupling DC blockers (L/R)
    double outDcX_[2]{ 0.0, 0.0 };
    double outDcY_[2]{ 0.0, 0.0 };

    // Live scope & metering
    std::array<float, kScopeSize> scopeL_{};
    std::array<float, kScopeSize> scopeR_{};
    int scopeWritePos_ = 0;
    float meterL_ = 0.0f;
    float meterR_ = 0.0f;
    double lastCutoffHz_ = 1000.0;
    double lastResK_ = 0.0;

    // Process hardware timer event into oscillator state & compute exact sub-sample PolyBLEP residual
    void ingestTimerEvent(const OscTimerEvent& ev, uint64_t sampleStartCycle, double invCps,
                          double& blep1Now, double& blep1Next,
                          double& blep2Now, double& blep2Next,
                          double& blep3Now, double& blep3Next,
                          double& crossModBlepNow, double& crossModBlepNext,
                          bool& osc1Reset, bool& osc2Reset, bool& osc3Reset,
                          double& osc1ResetFrac, double& osc2ResetFrac, double& osc3ResetFrac);

    double synthesizeOsc(int idx, uint8_t waveCode, double prevPulseState, double blepNow, double blepNext,
                         bool didReset, double resetFrac);
};

} // namespace pulse
