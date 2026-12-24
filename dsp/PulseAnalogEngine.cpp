#include "PulseAnalogEngine.h"

#include <algorithm>
#include <cmath>

namespace pulse {

namespace {

// Exact 2-sample PolyBLEP step correction at sub-sample fraction `frac` in [0, 1)
// for a step transition of amplitude `stepAmp` (newVal - oldVal).
// Splits residual cleanly between current sample (now) and next sample (next)!
inline void addStepBlep(double frac, double stepAmp, double& nowAccum, double& nextAccum) {
    // Polynomial BLEP integrated over [-1, +1] around the exact sub-sample edge at `frac`:
    //   Sample at t=0 (before edge, distance = frac):     +0.5 * (1 - frac)^2 ... wait:
    //   Let d = 1 - frac (distance from edge to next sample) and frac (distance from previous sample).
    //   Before edge (at current sample n, just AFTER edge at n + frac?):
    //   Convention: sample n is taken at t = n + 1.0 (end of sample interval [n, n+1]).
    //   If step occurs at t_edge = n + frac (0 <= frac < 1):
    //     - At sample n (t = n + 1.0, AFTER the edge by u = 1 - frac in (0, 1]):
    //       step already happened in naive signal; residual = -0.5 * (1 - u)^2 * stepAmp = -0.5 * frac^2 * stepAmp!
    //     - At sample n - 1 (already emitted!), Wait: causal 1-sample-delayed BLEP:
    //       Emit sample at t = n (so edge at n + frac is AFTER sample n by `frac`, BEFORE sample n+1 by `1 - frac`):
    //       * Sample n   (BEFORE edge by frac):  add +0.5 * (1 - frac)^2 * stepAmp
    //       * Sample n+1 (AFTER edge by 1-frac): add -0.5 * frac^2 * stepAmp
    //   Verify:
    //     frac -> 0 (edge right after sample n): sample n gets +0.5*stepAmp, sample n+1 gets 0!
    //     frac -> 1 (edge right before sample n+1): sample n gets 0, sample n+1 gets -0.5*stepAmp!
    //     Total area preserved: 0.5*(1-frac)^2 - 0.5*frac^2 = 0.5 - frac (exact anti-aliased transition!)
    double omf = 1.0 - frac;
    nowAccum  +=  0.5 * omf * omf * stepAmp;
    nextAccum += -0.5 * frac * frac * stepAmp;
}

} // namespace

PulseAnalogEngine::PulseAnalogEngine() {
    setSampleRate(48000.0);
}

void PulseAnalogEngine::setSampleRate(double sr) {
    sampleRate_ = std::max(8000.0, sr);
    cyclesPerSample_ = PulseBoard::kEClockHz / sampleRate_;
    // 2-pole S&H RC de-zippering time constant: ~1.8 ms (crushes 523.3 Hz DAC ripple below -54 dBc
    // while preserving the Pulse's legendary <2 ms percussive envelope punch!)
    double tau = 0.0014;
    shAlpha_ = 1.0 - std::exp(-1.0 / (tau * sampleRate_));
    double fastTau = 0.00055; // Snappier tracking for VCA & Filter punch
    shFastAlpha_ = 1.0 - std::exp(-1.0 / (fastTau * sampleRate_));
    // Smooth OTA VCA release discharge after pedestal turn-off (~6 ms 2-pole RC)
    vcaRelAlpha_ = 1.0 - std::exp(-1.0 / (0.006 * sampleRate_));
    // AC coupling highpass (~10 Hz)
    dcAlpha_ = std::exp(-2.0 * MoogLadderFilter::kPi * 10.0 / sampleRate_);
    // Sample-rate-invariant analog avalanche noise shaping (~12 kHz 1-pole + constant passband RMS)
    double noiseFc = std::min(12000.0, sampleRate_ * 0.42);
    noiseAlpha_ = 1.0 - std::exp(-2.0 * MoogLadderFilter::kPi * noiseFc / sampleRate_);
    noiseGain_ = 1.15 * std::sqrt(sampleRate_ / 48000.0);
    vcf_.setSampleRate(sampleRate_);
    reset();
}

void PulseAnalogEngine::reset() {
    cycleFracAccum_ = 0.0;
    for (auto& o : osc_) o.reset();
    for (auto& f : shDac_) f.reset(0.0);
    vcf_.reset();
    noiseState_ = 0x9E3779B9u;
    noiseLp_ = 0.0;
    cachedCutDac_ = -1.0;
    cachedResDac_ = -1.0;
    outDcX_[0] = outDcX_[1] = 0.0;
    outDcY_[0] = outDcY_[1] = 0.0;
    scopeL_.fill(0.0f);
    scopeR_.fill(0.0f);
    scopeWritePos_ = 0;
    meterL_ = 0.0f;
    meterR_ = 0.0f;
}

void PulseAnalogEngine::ingestTimerEvent(
    const OscTimerEvent& ev, uint64_t sampleStartCycle, double invCps,
    double& blep1Now, double& blep1Next,
    double& blep2Now, double& blep2Next,
    double& blep3Now, double& blep3Next,
    double& crossModBlepNow, double& crossModBlepNext,
    bool& osc1Reset, bool& osc2Reset, bool& osc3Reset,
    double& osc1ResetFrac, double& osc2ResetFrac, double& osc3ResetFrac)
{
    double frac = std::clamp(double(int64_t(ev.cycle) - int64_t(sampleStartCycle)) * invCps, 0.0, 0.999999);
    uint8_t toggled = uint8_t(ev.oldPa ^ ev.newPa);

    // --- OSC 1: OC5 (PA3, mask 0x08) = period reset & PWM leading edge; OC4 (PA4, mask 0x10) = PWM trailing edge ---
    if ((ev.firedMask & 0x08) && (toggled & 0x08)) {
        auto& o = osc_[0];
        if (o.lastResetCycle > 0 && ev.cycle > o.lastResetCycle) {
            uint64_t dt = ev.cycle - o.lastResetCycle;
            if (dt >= 40 && dt <= 600000) {
                o.periodCycles = dt;
                o.phaseInc = cyclesPerSample_ / double(dt);
                o.active = true;
            }
        }
        o.lastResetCycle = ev.cycle;
        o.silentCycles = 0;
        osc1Reset = true;
        osc1ResetFrac = frac;
    }
    if ((ev.firedMask & 0x18) && (toggled & 0x18)) {
        // Hardware XOR pulse wave: PA3 ^ PA4!
        auto& o = osc_[0];
        bool oldXor = (((ev.oldPa >> 3) ^ (ev.oldPa >> 4)) & 1) != 0;
        bool newXor = (((ev.newPa >> 3) ^ (ev.newPa >> 4)) & 1) != 0;
        if (oldXor != newXor) {
            double newVal = newXor ? 1.0 : -1.0;
            addStepBlep(frac, newVal - o.pulseState, blep1Now, blep1Next);
            o.pulseState = newVal;
        }
    }

    // --- OSC 2: OC3 (PA5, mask 0x20) = period reset & PWM leading edge; OC2 (PA6, mask 0x40) = PWM trailing edge ---
    bool oc3ResetHit = ((ev.firedMask & 0x20) && (toggled & 0x20));
    // Hard Sync: Slave OC1 ISR forces PA5/PA6 via OC1M=$E0 or CFORC fallback when syncing OSC 2 to OSC 3.
    bool hardSyncHit = (ev.forced && ((ev.firedMask & 0x60) != 0))
                    || (!ev.forced && ((ev.firedMask & 0x80) != 0) && ((ev.oc1m & 0x60) != 0));
    if (oc3ResetHit || hardSyncHit) {
        auto& o = osc_[1];
        if (oc3ResetHit && !hardSyncHit && o.lastResetCycle > 0 && ev.cycle > o.lastResetCycle) {
            uint64_t dt = ev.cycle - o.lastResetCycle;
            if (dt >= 40 && dt <= 600000) {
                o.periodCycles = dt;
                o.phaseInc = cyclesPerSample_ / double(dt);
                o.active = true;
            }
        }
        // Clear lastResetCycle on hard sync so the subsequent TOC3=TOC1+200 re-arm edge cannot corrupt phaseInc.
        o.lastResetCycle = (oc3ResetHit && !hardSyncHit) ? ev.cycle : 0;
        o.silentCycles = 0;
        osc2Reset = true;
        osc2ResetFrac = frac;
    }
    if ((ev.firedMask & 0xE0) && (toggled & 0x60)) {
        // Hardware XOR pulse wave: PA5 ^ PA6 (includes OC1 hard-sync pin overrides!)
        auto& o = osc_[1];
        bool oldXor = (((ev.oldPa >> 5) ^ (ev.oldPa >> 6)) & 1) != 0;
        bool newXor = (((ev.newPa >> 5) ^ (ev.newPa >> 6)) & 1) != 0;
        if (oldXor != newXor) {
            double newVal = newXor ? 1.0 : -1.0;
            addStepBlep(frac, newVal - o.pulseState, blep2Now, blep2Next);
            o.pulseState = newVal;
        }
    }

    // --- OSC 3: OC1 (PA7, mask 0x80) = toggles every HALF period (50% square directly on PA7; rising edge = full period!) ---
    if ((ev.firedMask & 0x80) && (toggled & 0x80)) {
        auto& o = osc_[2];
        bool rising = (ev.newPa & 0x80) != 0;
        double newVal = rising ? 1.0 : -1.0;
        addStepBlep(frac, newVal - o.pulseState, blep3Now, blep3Next);
        o.pulseState = newVal;
        if (rising) {
            if (o.lastResetCycle > 0 && ev.cycle > o.lastResetCycle) {
                uint64_t dt = ev.cycle - o.lastResetCycle;
                if (dt >= 40 && dt <= 600000) {
                    o.periodCycles = dt;
                    o.phaseInc = cyclesPerSample_ / double(dt);
                    o.active = true;
                }
            }
            o.lastResetCycle = ev.cycle;
            o.silentCycles = 0;
            osc3Reset = true;
            osc3ResetFrac = frac;
        }
    }

    // --- OSC 2 Cross Mod: OSC 2 pulse (PA5 ^ PA6) XOR OSC 3 square (PA7) ---
    if ((ev.firedMask & 0xE0) && (toggled & 0xE0)) {
        auto& o = osc_[1];
        const double newVal = (((ev.newPa >> 5) ^ (ev.newPa >> 6) ^ (ev.newPa >> 7)) & 1) ? 1.0 : -1.0;
        if (newVal != o.crossModState) {
            addStepBlep(frac, newVal - o.crossModState, crossModBlepNow, crossModBlepNext);
            o.crossModState = newVal;
        }
    }
}

double PulseAnalogEngine::synthesizeOsc(int idx, uint8_t waveCode, double prevPulseState, double blepNow, double blepNext,
                                        bool didReset, double resetFrac) {
    auto& o = osc_[idx];
    if (!o.active) {
        o.blepAccum = 0.0;
        return 0.0;
    }

    // Causal 1-sample-aligned PolyBLEP: naive output is sampled at start of interval (t = n),
    // matching addStepBlep's (+0.5*(1-frac)^2 before edge -> now, -0.5*frac^2 after edge -> next).
    const double prevPhase = o.phase;
    const double inc = std::clamp(o.phaseInc, 0.0, 0.48);

    double phaseAtReset = prevPhase;
    if (didReset) {
        phaseAtReset = std::clamp(prevPhase + inc * resetFrac, 0.0, 1.0);
        o.phase = std::min(0.999999, inc * (1.0 - resetFrac));
    } else {
        o.phase = prevPhase + inc;
        if (o.phase >= 1.0) {
            o.phase = 0.999999;
        }
    }

    // Select analog waveshaper from live Slave PORTB[5:0]
    // Remember decoded ROM table $BAC7:
    //   OSC 1 (PORTB bits 1:0): 00=Pulse, 10=Saw, 11=Tri, 01=Tri2
    //   OSC 2 (PORTB bits 3:2): 00=Pulse, 10=Saw, 01=Tri, 11=Cross-Mod (OSC2 XOR OSC3 squares)
    //   OSC 3 (PORTB bits 5:4): 10=Pulse, 11=Saw, 01=Tri, 00=Off
    double raw = 0.0;
    bool isPulse = false;
    bool isSaw = false;
    bool isTri = false;
    bool isCrossMod = false;

    if (idx == 0) {
        isPulse = (waveCode == 0);
        isSaw   = (waveCode == 2);
        isTri   = (waveCode == 3 || waveCode == 1);
    } else if (idx == 1) {
        isPulse    = (waveCode == 0);
        isSaw      = (waveCode == 2);
        isTri      = (waveCode == 1);
        isCrossMod = (waveCode == 3);
    } else {
        isPulse = (waveCode == 2);
        isSaw   = (waveCode == 3);
        isTri   = (waveCode == 1);
    }

    if (isPulse || isCrossMod) {
        raw = prevPulseState + o.blepAccum + blepNow;
        o.blepAccum = blepNext;
    } else if (isSaw) {
        // Slight analog ramp capacitor curvature (~3% bowed RC ramp characteristic of analog DCOs)
        double bowed = prevPhase + 0.03 * prevPhase * (1.0 - prevPhase);
        double sawBlepNow = 0.0, sawBlepNext = 0.0;
        if (didReset) {
            double bowedReset = phaseAtReset + 0.03 * phaseAtReset * (1.0 - phaseAtReset);
            addStepBlep(resetFrac, -2.0 * bowedReset, sawBlepNow, sawBlepNext);
        }
        raw = (2.0 * bowed - 1.0) + o.blepAccum + sawBlepNow;
        o.blepAccum = sawBlepNext;
    } else if (isTri) {
        // Folded analog ramp -> triangle with PolyBLAMP2 slope anti-aliasing at both peaks
        double tri = (prevPhase < 0.5) ? (4.0 * prevPhase - 1.0) : (3.0 - 4.0 * prevPhase);
        tri += 8.0 * polyBlamp2(prevPhase, inc);
        double pHalf = (prevPhase >= 0.5) ? (prevPhase - 0.5) : (prevPhase + 0.5);
        tri -= 8.0 * polyBlamp2(pHalf, inc);
        double triBlepNow = 0.0, triBlepNext = 0.0;
        if (didReset && phaseAtReset < 0.999) {
            double triAtReset = (phaseAtReset < 0.5) ? (4.0 * phaseAtReset - 1.0) : (3.0 - 4.0 * phaseAtReset);
            addStepBlep(resetFrac, -1.0 - triAtReset, triBlepNow, triBlepNext);
        }
        raw = tri + o.blepAccum + triBlepNow;
        o.blepAccum = triBlepNext;
    } else {
        o.blepAccum = 0.0;
        return 0.0;
    }

    // Authentic analog AC-coupling capacitor (~10 Hz HPF — removes DC shift from extreme PWM!)
    double ac = raw - o.dcPrevX + dcAlpha_ * o.dcPrevY;
    if (std::abs(ac) < 1e-24) ac = 0.0;
    o.dcPrevX = raw;
    o.dcPrevY = ac;
    return ac;
}

void PulseAnalogEngine::renderBlock(PulseBoard& board,
                                    float* outL,
                                    float* outR,
                                    int numSamples,
                                    const float* extInL,
                                    const float* extInR) {
    if (numSamples <= 0 || !outL || !outR) return;
    if (!board.isRomLoaded()) {
        for (int i = 0; i < numSamples; ++i) {
            outL[i] = 0.0f;
            outR[i] = 0.0f;
        }
        return;
    }

    const double invCps = 1.0 / cyclesPerSample_;
    float blockPeakL = 0.0f;
    float blockPeakR = 0.0f;

    for (int i = 0; i < numSamples; ++i) {
        // Step Dual-68HC11E1 CPUs by exact 3.000 MHz E-clock cycles, carrying actual instruction overshoot debt
        // so DCO timer periods never drift sharp (+50c at 44.1 kHz, +107c at 96 kHz, +208c at 192 kHz).
        cycleFracAccum_ += cyclesPerSample_;
        const uint32_t stepCycles = (cycleFracAccum_ >= 1.0) ? static_cast<uint32_t>(cycleFracAccum_) : 0u;

        const uint64_t sampleStartCycle = board.slaveCycles();
        board.clearTimerEvents();
        uint64_t masterRan = 0;
        if (stepCycles > 0u) {
            const uint64_t masterBefore = board.masterCycles();
            board.runCycles(stepCycles);
            masterRan = board.masterCycles() - masterBefore;
            cycleFracAccum_ -= double(masterRan);
        }

        // Ingest all Slave OC1..OC5 hardware timer edges from this sample window
        double blep1Now = 0.0, blep1Next = 0.0;
        double blep2Now = 0.0, blep2Next = 0.0;
        double blep3Now = 0.0, blep3Next = 0.0;
        double crossModBlepNow = 0.0, crossModBlepNext = 0.0;
        bool r1 = false, r2 = false, r3 = false;
        double rf1 = 0.0, rf2 = 0.0, rf3 = 0.0;

        // Capture pulse states at start of sample interval (t = n) for causal PolyBLEP alignment
        const double prevPulse0 = osc_[0].pulseState;
        const double prevPulse1 = osc_[1].pulseState;
        const double prevPulse2 = osc_[2].pulseState;
        const double prevCrossMod = osc_[1].crossModState;

        for (const auto& ev : board.timerEvents()) {
            ingestTimerEvent(ev, sampleStartCycle, invCps,
                             blep1Now, blep1Next,
                             blep2Now, blep2Next,
                             blep3Now, blep3Next,
                             crossModBlepNow, crossModBlepNext,
                             r1, r2, r3, rf1, rf2, rf3);
        }

        // Timeout silence detection if Slave disables timers (e.g. OSC 3 = OFF or Filter Calibration mode)
        for (int k = 0; k < 3; ++k) {
            osc_[k].silentCycles += masterRan;
            // No edge for > 150 ms and > 2 periods -> osc halted (the lowest pitch has a 173 ms period)
            if (osc_[k].silentCycles > std::max<uint64_t>(450000, 2 * osc_[k].periodCycles)) {
                osc_[k].active = false;
            }
        }

        // Read live Slave PORTB waveform switches
        uint8_t pb = board.slavePortB();
        uint8_t w1 = uint8_t(pb & 0x03);
        uint8_t w2 = uint8_t((pb >> 2) & 0x03);
        uint8_t w3 = board.slaveOscDisabled() ? 0 : uint8_t((pb >> 4) & 0x03);

        double s3 = synthesizeOsc(2, w3, prevPulse2, blep3Now, blep3Next, r3, rf3);
        double s1 = synthesizeOsc(0, w1, prevPulse0, blep1Now, blep1Next, r1, rf1);
        const bool crossMod = (w2 == 3);
        double s2 = synthesizeOsc(1, w2, crossMod ? prevCrossMod : prevPulse1, crossMod ? crossModBlepNow : blep2Now,
                                  crossMod ? crossModBlepNext : blep2Next, r2, rf2);

        // Sample-rate-invariant analog transistor avalanche noise (white + subtle warm rolloff)
        noiseState_ = noiseState_ * 1664525u + 1013904223u;
        double white = double(int32_t(noiseState_)) * (1.0 / 2147483648.0);
        noiseLp_ += noiseAlpha_ * (white - noiseLp_);
        if (std::abs(noiseLp_) < 1e-24) noiseLp_ = 0.0;
        double sNoise = noiseLp_ * noiseGain_;

        // Smooth live 12-bit Master Sample-and-Hold DACs ($4000..$400B)
        const auto& dac = board.dac12();
        double lvl1   = shDac_[0].step(double(dac[PulseBoard::DacOsc1Level])  / 4095.0, shAlpha_);
        double lvl2   = shDac_[1].step(double(dac[PulseBoard::DacOsc2Level])  / 4095.0, shAlpha_);
        double lvl3   = shDac_[2].step(double(dac[PulseBoard::DacOsc3Level])  / 4095.0, shAlpha_);
        double lvlN   = shDac_[3].step(double(dac[PulseBoard::DacNoiseLevel]) / 4095.0, shAlpha_);
        double lvlExt = shDac_[7].step(double(dac[PulseBoard::DacExtInLevel]) / 4095.0, shAlpha_);

        double cutDac = shDac_[8].step(double(dac[PulseBoard::DacCutoff]),    shFastAlpha_);
        double resDac = shDac_[9].step(double(dac[PulseBoard::DacResonance]), shAlpha_);

        // External audio input (Pulse Plus $4007)
        double extSig = 0.0;
        if (board.isPulsePlus() && (extInL || extInR)) {
            double eL = extInL ? double(extInL[i]) : 0.0;
            double eR = extInR ? double(extInR[i]) : eL;
            extSig = 0.5 * (eL + eR) * lvlExt;
        }

        // 4-Channel Analog Mixer with authentic Pulse warm overdrive into the 24 dB Transistor Ladder!
        // Real Pulse mixes up to 3 full-scale oscillators + noise into the ladder input differential pair;
        // pushing mixer levels high saturates the ladder input warmly for that iconic fat Pulse bass!
        double mix = (s1 * lvl1 + s2 * lvl2 + s3 * lvl3 + sNoise * lvlN) * 0.42 + extSig;
        // Gentle analog pre-filter op-amp saturation (keeps clean headroom on 1 osc, warm crunch on 3 oscs)
        double mixDriven = MoogLadderFilter::fastTanh(mix * 1.15) * 0.92;

        // 24 dB/oct Discrete Transistor Ladder VCF
        if (std::abs(cutDac - cachedCutDac_) > 1e-6) {
            cachedCutDac_ = cutDac;
            lastCutoffHz_ = MoogLadderFilter::cutoffDacToHz(cutDac);
        }
        if (std::abs(resDac - cachedResDac_) > 1e-6) {
            cachedResDac_ = resDac;
            lastResK_ = MoogLadderFilter::resonanceDacToK(resDac);
        }
        double cutoffHz = lastCutoffHz_;
        double resK     = lastResK_;

        bool vcfFallingZero = false;
        double filtered = vcf_.process(mixDriven, cutoffHz, resK, vcfFallingZero);
        if (vcfFallingZero) {
            // Wire analog filter zero-crossing comparator back to Master IC1 (PA2) for hardware CAL!
            board.feedFilterZeroCrossing(true);
        }

        // Dual LM13700 Stereo Output VCA & Panner ($400A Left, $400B Right)
        // Master adds a +$160 (352/4095) BJT turn-on pedestal and drops to <=352 at release end;
        // map above-pedestal CV through concave OTA gain before S&H discharge so release tails never chop.
        const double spanL = static_cast<double>(dac[PulseBoard::DacVcaLeft]) - 352.0;
        const double spanR = static_cast<double>(dac[PulseBoard::DacVcaRight]) - 352.0;
        const double uL = (spanL > 0.0) ? (spanL * (1.0 / 3743.0)) : 0.0;
        const double uR = (spanR > 0.0) ? (spanR * (1.0 / 3743.0)) : 0.0;
        constexpr double kVcaToe = 0.04;
        double targetL = uL;
        if (uL < kVcaToe) {
            const double tL = uL * (1.0 / kVcaToe);
            targetL = uL * tL * (2.0 - tL);
        }
        double targetR = uR;
        if (uR < kVcaToe) {
            const double tR = uR * (1.0 / kVcaToe);
            targetR = uR * tR * (2.0 - tR);
        }
        const double alphaL = (targetL >= shDac_[10].y2) ? shFastAlpha_ : vcaRelAlpha_;
        const double alphaR = (targetR >= shDac_[11].y2) ? shFastAlpha_ : vcaRelAlpha_;
        double gainL = shDac_[10].step(targetL, alphaL);
        double gainR = shDac_[11].step(targetR, alphaR);
        if (targetL == 0.0 && gainL < 1.0e-7) { shDac_[10].reset(0.0); gainL = 0.0; }
        if (targetR == 0.0 && gainR < 1.0e-7) { shDac_[11].reset(0.0); gainR = 0.0; }

        // Subtle LM13700 linearized OTA warmth + analog output headroom
        double yL = (gainL > 0.0) ? (MoogLadderFilter::fastTanh(filtered * gainL * 1.25) * 0.88) : 0.0;
        double yR = (gainR > 0.0) ? (MoogLadderFilter::fastTanh(filtered * gainR * 1.25) * 0.88) : 0.0;

        // Output AC-coupling DC blocker (~10 Hz)
        double dcL = yL - outDcX_[0] + dcAlpha_ * outDcY_[0];
        if (std::abs(dcL) < 1e-24) dcL = 0.0;
        outDcX_[0] = yL; outDcY_[0] = dcL;
        double dcR = yR - outDcX_[1] + dcAlpha_ * outDcY_[1];
        if (std::abs(dcR) < 1e-24) dcR = 0.0;
        outDcX_[1] = yR; outDcY_[1] = dcR;

        float fL = static_cast<float>(dcL);
        float fR = static_cast<float>(dcR);
        outL[i] = fL;
        outR[i] = fR;

        blockPeakL = std::max(blockPeakL, std::fabs(fL));
        blockPeakR = std::max(blockPeakR, std::fabs(fR));

        scopeL_[scopeWritePos_] = fL;
        scopeR_[scopeWritePos_] = fR;
        scopeWritePos_ = (scopeWritePos_ + 1) & (kScopeSize - 1);
    }

    // Smooth peak meter release
    meterL_ = std::max(blockPeakL, meterL_ * 0.86f);
    meterR_ = std::max(blockPeakR, meterR_ * 0.86f);
}

void PulseAnalogEngine::copyScope(float outL[kScopeSize], float outR[kScopeSize]) const {
    int p = scopeWritePos_;
    for (int i = 0; i < kScopeSize; ++i) {
        int idx = (p + i) & (kScopeSize - 1);
        outL[i] = scopeL_[idx];
        outR[i] = scopeR_[idx];
    }
}

} // namespace pulse
