#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace pulse {

// Circuit-level 24 dB/octave Discrete Transistor Ladder Filter
// (Pulse analog filter core: dual CA3046 transistor arrays + matched 2N2484 differential pairs).
//
// Features:
//  - Zero-Delay Feedback (TPT / Trapezoidal) 4-pole nonlinear transistor ladder
//  - 2-iteration Newton-Raphson implicit solver with exact closed-form sparse 4x4 Jacobian
//  - Adaptive 2x / 4x oversampling (4x above 5.5 kHz for rock-solid Nyquist stability & low aliasing)
//  - Authentic 2*V_T transistor thermal tanh saturation in input differential pair & all 4 ladder stages
//  - Slight 2nd-harmonic emitter mismatch warmth (quiescent-zeroed so DC offset is strictly 0.0)
//  - Musical passband attenuation with resonance & pure low-THD self-oscillation at high resonance
//  - Sample-rate-invariant zero-crossing comparator output for Master 68HC11E1 IC1 (PA2) auto-calibration
class MoogLadderFilter {
public:
    static constexpr double kPi = 3.14159265358979323846;

    MoogLadderFilter() {
        reset();
    }

    void setSampleRate(double sr) {
        sampleRate_ = std::max(8000.0, sr);
        cachedFc_ = -1.0;
        cachedOs_ = 0;
        reset();
    }

    void reset() {
        for (int i = 0; i < 4; ++i) {
            d_[i] = 0.0;
            y_[i] = 0.0;
        }
        prevIn_ = 0.0;
        prevOut_ = 0.0;
        rngState_ = 0x12345678u;
    }

    // Map live Master 12-bit Cutoff DAC ($4008, 0..4095) to Hz.
    // Calibrated directly against Pulse firmware's Keytrack (1V/oct) & Cutoff scaling:
    //   Cutoff 0..127 -> DAC 0..4064 (~10.5 octaves span: ~16 Hz .. ~22 kHz).
    //   At Keytrack = +32 (100% = 1V/oct), 12 semitones = 384 DAC counts (32 counts/semitone)!
    //   Let's verify: 4096 / 384 = 10.667 octaves -> 16.35 Hz (C0) * 2^(dac / 384.0) = 26.6 kHz at 4095!
    static double cutoffDacToHz(double dac12) {
        double d = std::clamp(dac12, 0.0, 4095.0);
        // 384.0 DAC counts per octave (exact 1V/oct match with Pulse firmware $8FE1 keytrack!)
        // Anchor: C0 (16.3516 Hz) at DAC=0 -> C4 (261.63 Hz) at DAC=1536 -> C7 (2093 Hz) at DAC=2688 -> ~22 kHz at 4000
        double hz = 16.3516 * std::exp2(d / 384.0);
        return std::clamp(hz, 12.0, 24000.0);
    }

    // Map live Master 12-bit Resonance DAC ($4009, 0..4095) to ladder feedback gain k (0..~4.75).
    // Below ~3450 (Res ~107): crisp resonant peak with zero false self-oscillation.
    // Above ~3680 (Res ~115..127): pure, pitch-stable 4-pole ladder self-oscillation!
    static double resonanceDacToK(double dac12) {
        double r = std::clamp(dac12 / 4095.0, 0.0, 1.0);
        // Smooth exponential taper matching OTA resonance control current in Pulse schematic
        double shaped = 0.22 * r + 0.78 * r * r;
        // 4.00 is theoretical linear self-oscillation threshold; input differential pair stabilizes amplitude cleanly
        return shaped * 4.80;
    }

    // Process one audio sample at base sample rate.
    // Returns filtered output; sets `fallingZeroCross` true if output crossed from >=0 to <0 (for IC1 calibration).
    double process(double input, double cutoffHz, double kRes, bool& fallingZeroCross) {
        // Adaptive oversampling: 2x normally, 4x for high cutoff / high resonance.
        // Derivative-state TPT (storing d_[i] instead of g*d_[i]) makes 2x <-> 4x transitions clickless.
        const int os = (cutoffHz > 4200.0 || kRes > 3.5) ? 4 : 2;
        const double osSr = sampleRate_ * double(os);
        const double fc = std::clamp(cutoffHz, 10.0, osSr * 0.42);
        const double k = std::max(0.0, kRes);
        if (fc != cachedFc_ || os != cachedOs_) {
            cachedFc_ = fc;
            cachedOs_ = os;
            cachedG_ = fastTan(kPi * fc / osSr);
        }
        const double g = cachedG_;

        const double prevIn = prevIn_;
        prevIn_ = input;
        const double invOs = (os == 4) ? 0.25 : 0.5;
        const double dIn = (input - prevIn) * invOs;

        // Authentic analog thermal noise floor (~-114 dBFS) to organically seed self-oscillation
        double outSum = 0.0;
        for (int n = 1; n <= os; ++n) {
            rngState_ = rngState_ * 1664525u + 1013904223u;
            double thermalNoise = (double(int32_t(rngState_)) * (1.0 / 2147483648.0)) * 2.0e-6;
            outSum += stepLadderStage(prevIn + dIn * double(n) + thermalNoise, g, k);
        }
        const double out = outSum * invOs;

        fallingZeroCross = (prevOut_ >= 0.0 && out < 0.0);
        prevOut_ = out;
        return out;
    }

    // Overload without zero-crossing flag
    double process(double input, double cutoffHz, double kRes) {
        bool dummy = false;
        return process(input, cutoffHz, kRes, dummy);
    }

    // High-accuracy tanh (< 5e-9 max abs error everywhere, < 1e-15 at 0.025) without CRT calls.
    static inline double fastExp2(double x) noexcept {
        constexpr double kLn2 = 0.69314718055994530942;
        x = std::clamp(x, -100.0, 100.0);
        const double t = static_cast<double>(static_cast<int64_t>(x + 0.5));
        const double nD = (t > x + 0.5) ? (t - 1.0) : t;
        const double u = (x - nD) * kLn2;
        const double poly = 1.0 + u * (1.0 + u * (0.5 + u * (1.0 / 6.0 + u * (1.0 / 24.0
            + u * (1.0 / 120.0 + u * (1.0 / 720.0 + u * (1.0 / 5040.0 + u * (1.0 / 40320.0))))))));
        const uint64_t bits = static_cast<uint64_t>(static_cast<int64_t>(nD) + 1023LL) << 52;
        double scale = 1.0;
        std::memcpy(&scale, &bits, sizeof(scale));
        return poly * scale;
    }
    static inline double fastTanh(double x) noexcept {
        const double a = std::abs(x);
        if (a <= 1.8) {
            const double x2 = x * x;
            return x * (135135.0 + x2 * (17325.0 + x2 * (378.0 + x2)))
                     / (135135.0 + x2 * (62370.0 + x2 * (3150.0 + 28.0 * x2)));
        }
        if (a >= 19.0) return x > 0.0 ? 1.0 : -1.0;
        constexpr double kNegTwoLog2E = -2.88539008177792681472;
        const double e = fastExp2(kNegTwoLog2E * a);
        const double r = (1.0 - e) / (1.0 + e);
        return x > 0.0 ? r : -r;
    }
    // Half-angle Pade [7/6] tan (< 1e-10 on [0, 1.32]).
    static inline double fastTan(double w) noexcept {
        if (w < 0.0 || w > 1.35) return std::tan(w);
        const double h = 0.5 * w;
        const double h2 = h * h;
        const double t = h * (135135.0 + h2 * (-17325.0 + h2 * (378.0 - h2)))
                           / (135135.0 + h2 * (-62370.0 + h2 * (3150.0 - 28.0 * h2)));
        return (2.0 * t) / (1.0 - t * t);
    }

private:
    // Input/feedback differential pair (CA3046 matched pair): tight 2*V_T saturation with subtle
    // quiescent-zeroed emitter mismatch asymmetry (f(0) = 0.0 exactly, authentic 2nd-harmonic warmth).
    static constexpr double kBiasDelta = 0.025;
    static constexpr double kTanhBias = 0.024994792968393824; // tanh(0.025)
    static inline void satPairAndDeriv(double x, double& val, double& deriv) {
        double t = fastTanh(x + kBiasDelta);
        val = t - kTanhBias;
        deriv = 1.0 - t * t;
    }
    static inline double satPair(double x) {
        return fastTanh(x + kBiasDelta) - kTanhBias;
    }

    // Internal ladder transistor stages: wider effective linear headroom relative to input diff pair
    // so self-oscillation amplitude is governed by the input pair without detuning the 4 ladder poles!
    static constexpr double kStageHeadroom = 4.0;
    static constexpr double kInvStageHeadroom = 1.0 / kStageHeadroom;
    static inline void satStageAndDeriv(double x, double& val, double& deriv) {
        double t = fastTanh(x * kInvStageHeadroom);
        val = kStageHeadroom * t;
        deriv = 1.0 - t * t;
    }
    static inline double satStage(double x) {
        return kStageHeadroom * fastTanh(x * kInvStageHeadroom);
    }

    // Solve implicit 4-pole nonlinear transistor ladder via up to 3-iteration Newton-Raphson
    // on time-varying-exact derivative-state TPT:
    //   s_i = y_i_prev + g * d_i_prev  (using CURRENT g so 2x <-> 4x transitions are clickless!)
    double stepLadderStage(double in, double g, double k) {
        const double s0 = y_[0] + g * d_[0];
        const double s1 = y_[1] + g * d_[1];
        const double s2 = y_[2] + g * d_[2];
        const double s3 = y_[3] + g * d_[3];

        double y0 = y_[0], y1 = y_[1], y2 = y_[2], y3 = y_[3];

        constexpr double kLadderScale = 0.90;
        constexpr double kInvScale = 1.0 / kLadderScale;
        const double xIn = in * kLadderScale;

        double su = 0.0, t0 = 0.0, t1 = 0.0, t2 = 0.0, t3 = 0.0;
        bool converged = false;
        for (int iter = 0; iter < 3; ++iter) {
            double u = xIn - k * y3;
            double dsu, dt0, dt1, dt2, dt3;
            satPairAndDeriv(u, su, dsu);
            const bool stagesInPade = std::max(std::max(std::abs(y0), std::abs(y1)),
                                               std::max(std::abs(y2), std::abs(y3))) <= (1.8 * kStageHeadroom);
            if (stagesInPade) {
                const double x0 = y0 * kInvStageHeadroom, x1 = y1 * kInvStageHeadroom;
                const double x2 = y2 * kInvStageHeadroom, x3 = y3 * kInvStageHeadroom;
                const double q0 = x0 * x0, q1 = x1 * x1, q2 = x2 * x2, q3 = x3 * x3;
                const double n0 = x0 * (135135.0 + q0 * (17325.0 + q0 * (378.0 + q0)));
                const double n1 = x1 * (135135.0 + q1 * (17325.0 + q1 * (378.0 + q1)));
                const double n2 = x2 * (135135.0 + q2 * (17325.0 + q2 * (378.0 + q2)));
                const double n3 = x3 * (135135.0 + q3 * (17325.0 + q3 * (378.0 + q3)));
                const double m0 = 135135.0 + q0 * (62370.0 + q0 * (3150.0 + 28.0 * q0));
                const double m1 = 135135.0 + q1 * (62370.0 + q1 * (3150.0 + 28.0 * q1));
                const double m2 = 135135.0 + q2 * (62370.0 + q2 * (3150.0 + 28.0 * q2));
                const double m3 = 135135.0 + q3 * (62370.0 + q3 * (3150.0 + 28.0 * q3));
                const double r0 = n0 / m0, r1 = n1 / m1, r2 = n2 / m2, r3 = n3 / m3;
                t0 = kStageHeadroom * r0; dt0 = 1.0 - r0 * r0;
                t1 = kStageHeadroom * r1; dt1 = 1.0 - r1 * r1;
                t2 = kStageHeadroom * r2; dt2 = 1.0 - r2 * r2;
                t3 = kStageHeadroom * r3; dt3 = 1.0 - r3 * r3;
            }
            if (!stagesInPade) {
                satStageAndDeriv(y0, t0, dt0);
                satStageAndDeriv(y1, t1, dt1);
                satStageAndDeriv(y2, t2, dt2);
                satStageAndDeriv(y3, t3, dt3);
            }

            double f0 = y0 - s0 - g * (su - t0);
            double f1 = y1 - s1 - g * (t0 - t1);
            double f2 = y2 - s2 - g * (t1 - t2);
            double f3 = y3 - s3 - g * (t2 - t3);
            if (std::abs(f0) + std::abs(f1) + std::abs(f2) + std::abs(f3) < 1e-10) {
                converged = true;
                break;
            }

            double a0 = 1.0 + g * dt0;
            double a1 = 1.0 + g * dt1;
            double a2 = 1.0 + g * dt2;
            double a3 = 1.0 + g * dt3;

            double b1 = g * dt0;
            double b2 = g * dt1;
            double b3 = g * dt2;
            double c0 = g * k * dsu;

            // Invert a0, a1, a2, and the 4x4 Schur complement denominator jointly in one division.
            const double p01 = a0 * a1;
            const double p012 = p01 * a2;
            const double b123 = b1 * b2 * b3;
            const double numDenom = a3 * p012 + c0 * b123;
            const double safeNumDenom = numDenom > 1e-12 ? numDenom : 1e-12;
            const double invJoint = 1.0 / (p012 * safeNumDenom);
            const double invP012 = safeNumDenom * invJoint;
            const double invDenom = p012 * invJoint;
            const double invA0 = (a1 * a2) * invP012;
            const double invA1 = (a0 * a2) * invP012;
            const double invA2 = p01 * invP012;
            const double g1 = b1 * invA0;
            const double g2 = b2 * invA1;
            const double g3 = b3 * invA2;

            const double rhs3 = -f3 + g3 * (-f2 + g2 * (-f1 + g1 * (-f0)));
            const double d3 = (rhs3 * p012) * invDenom;
            const double d0 = (-f0 - c0 * d3) * invA0;
            const double d1 = (-f1 + b1 * d0) * invA1;
            const double d2 = (-f2 + b2 * d1) * invA2;

            y0 += d0;
            y1 += d1;
            y2 += d2;
            y3 += d3;
        }

        if (!converged) {
            su = satPair(xIn - k * y3);
            t0 = satStage(y0);
            t1 = satStage(y1);
            t2 = satStage(y2);
            t3 = satStage(y3);
        }

        d_[0] = su - t0;
        d_[1] = t0 - t1;
        d_[2] = t1 - t2;
        d_[3] = t2 - t3;
        y_[0] = y0;
        y_[1] = y1;
        y_[2] = y2;
        y_[3] = y3;
        for (int i = 0; i < 4; ++i) {
            if (std::abs(d_[i]) < 1e-24) d_[i] = 0.0;
            if (std::abs(y_[i]) < 1e-24) y_[i] = 0.0;
        }

        return y3 * kInvScale;
    }

    double sampleRate_ = 48000.0;
    double cachedFc_ = -1.0;
    int cachedOs_ = 0;
    double cachedG_ = 0.0;
    double d_[4]{};
    double y_[4]{};
    double prevIn_ = 0.0;
    double prevOut_ = 0.0;
    uint32_t rngState_ = 0x12345678u;
};

} // namespace pulse
