#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pulseparams {

enum class ParamId : uint8_t {
    // OSC 1 (4)
    Osc1Semi = 0,
    Osc1Tune,
    Osc1Shape,
    Osc1Pw,
    // OSC 2 (6)
    Osc2Semi,
    Osc2Tune,
    Osc2Shape,
    Osc2Pw,
    Osc2Sync,
    Osc2Keytrack,
    // OSC 3 (3)
    Osc3Semi,
    Osc3Tune,
    Osc3Shape,
    // MIXER (5)
    Osc1Level,
    Osc2Level,
    Osc3Level,
    NoiseLevel,
    ExtInLevel,
    // VCF (7)
    Cutoff,
    Resonance,
    VcfKeytrack,
    VcfEnv1Sens,
    VcfVeloSens,
    VcfModAmt,
    VcfModSrc,
    // VCA (3)
    Volume,
    VcaVeloSens,
    Panning,
    // ENV 1 (6)
    Env1Attack,
    Env1Decay,
    Env1Sustain,
    Env1Release,
    Env1Keytrack,
    Env1Trigger,
    // ENV 2 (6)
    Env2Attack,
    Env2Decay,
    Env2Sustain,
    Env2Release,
    Env2Keytrack,
    Env2Trigger,
    // LFO 1 & 2 (4)
    Lfo1Speed,
    Lfo1Shape,
    Lfo2Speed,
    Lfo2Delay,
    // PITCH / GLIDE (5)
    PitchModAmt,
    PitchModSrc,
    GlideTime,
    GlideMode,
    PitchbendScale,
    // ARPEGGIATOR (5)
    ArpActive,
    ArpRange,
    ArpClock,
    ArpTempo,
    ArpMode,
    // GLOBAL (4)
    GlobalMasterTune,
    GlobalControlX,
    GlobalMidiChannel,
    GlobalDeviceId,
    // MOD MATRIX SLOTS 1..4 + PULSE+ CV 2 (14)
    Mod1Source,
    Mod1Amount,
    Mod1Dest,
    Mod2Source,
    Mod2Amount,
    Mod2Dest,
    Mod3Source,
    Mod3Amount,
    Mod3Dest,
    Mod4Source,
    Mod4Amount,
    Mod4Dest,
    Cv2Source,
    Cv2Amount,

    Count
};

inline constexpr size_t kParamCount = static_cast<size_t>(ParamId::Count);
inline constexpr uint8_t kNoCc = 0xFF;
inline constexpr uint8_t kNoRam = 0xFF;

enum class ControlKind : uint8_t {
    Knob,
    RedKnob,
    Toggle,
    Segmented,
    Menu
};

enum class ParamFormat : uint8_t {
    Unipolar127,
    Bipolar64,
    Tune32,
    Semi48,
    PanLR,
    Osc13Shape,
    Osc2Shape,
    OnOff,
    Lfo1Shape,
    EnvTrig,
    GlideTime,
    GlideMode,
    PitchbendSt,
    ModSrc,
    ModDest,
    ArpActive,
    ArpRange,
    ArpClock,
    ArpTempo,
    ArpMode,
    GlobalTuneHz,
    GlobalCtrlX,
    GlobalMidiCh,
    GlobalDevId
};

struct ParamSpec {
    ParamId id;
    const char* apvtsId;
    const char* fullName;
    const char* shortLabel;
    uint8_t cc;
    uint8_t ramOffset;
    int minVal;
    int maxVal;
    int defaultVal;
    bool bipolar;
    bool pulsePlusOnly;
    ControlKind kind;
    ParamFormat fmt;
};

struct GlobalState {
    uint8_t startupProgram = 40; // 0..99 (P41 default)
    uint8_t masterTune = 64;     // 54..74 -> 430..450 Hz (64 = 440 Hz)
    uint8_t controlX = 4;        // 0..127 MIDI CC (4 = Foot Ctrl)
    uint8_t midiChannel = 0;     // 0=Omni, 1..16=Ch1..16, 17=A.Omni, 18..33=A.1..16
    uint8_t deviceId = 0;        // 0..126 SysEx Device ID
};

inline constexpr const char* kModSourceShort[16] = {
    "OFF", "LFO1", "L1*MW", "L1*AT", "LFO2", "L2*E1", "ENV1", "ENV2",
    "VELO", "KEY", "PFOL", "BEND", "MODW", "AFTT", "BRTH", "CTLX"
};

inline constexpr const char* kModSourceLong[16] = {
    "0: Off", "1: LFO 1", "2: LFO 1 * ModWheel", "3: LFO 1 * Aftertouch",
    "4: LFO 2", "5: LFO 2 * Env 1", "6: Envelope 1", "7: Envelope 2",
    "8: Velocity", "9: Keytrack", "10: Pitch Follow", "11: Pitchbend",
    "12: Modwheel", "13: Aftertouch", "14: Breath Ctrl", "15: Control X"
};

inline constexpr const char* kModDestShort[16] = {
    "PITCH", "O1 P", "O2 P", "O3 P", "PW 1", "PW 2", "O1 LV", "O2 LV",
    "O3 LV", "NOISE", "CUT", "RESO", "VOL", "PAN", "L1 SP", "M1 AM"
};

inline constexpr const char* kModDestLong[16] = {
    "0: Pitch", "1: Osc 1 Pitch", "2: Osc 2 Pitch", "3: Osc 3 Pitch",
    "4: Pulsewidth 1", "5: Pulsewidth 2", "6: Osc 1 Level", "7: Osc 2 Level",
    "8: Osc 3 Level", "9: Noise Level", "10: Filter Cutoff", "11: Resonance",
    "12: Volume", "13: Panning", "14: LFO 1 Speed", "15: Mod 1 Amount"
};

inline constexpr const char* kLfo1ShapeShort[8] = {
    "SIN", "TRI", "SAW", "PLS", "S&H", "TRI C", "SAW C", "PLS C"
};

inline constexpr const char* kLfo1ShapeLong[8] = {
    "Sine", "Triangle", "Sawtooth", "Pulse",
    "Sample & Hold", "Triangle (Clock)", "Sawtooth (Clock)", "Pulse (Clock)"
};

inline constexpr const char* kEnvTrigShort[4] = {
    "SGL1", "SGL2", "RET1", "RET2"
};

inline constexpr const char* kEnvTrigLong[4] = {
    "Single Trigger 1", "Single Trigger 2", "Retrigger 1", "Retrigger 2"
};

inline constexpr const char* kArpModeShort[7] = {
    "UP", "DOWN", "ALT", "RND", "A.UP", "A.DN", "A.ALT"
};

inline constexpr const char* kArpModeLong[7] = {
    "Up", "Down", "Alternating", "Random",
    "Assign Up", "Assign Down", "Assign Alt"
};

inline constexpr const char* kArpClockNames[32] = {
    "1/1", "1/2.", "1/2", "1/2t", "1/4.", "1/4", "1/4t", "1/8.",
    "1/8", "1/8t", "1/16.", "1/16", "1/16t", "1/32.", "1/32", "1/32t",
    "r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8",
    "r9", "r10", "r11", "r12", "r13", "r14", "r15", "r16"
};

inline const std::array<ParamSpec, kParamCount>& allParams() {
    static constexpr std::array<ParamSpec, kParamCount> kSpecs = {{
        // OSC 1
        { ParamId::Osc1Semi,   "osc1_semi",  "OSC 1 Semitone",    "SEMI",  32, 0x00, 16, 112,  64, true,  false, ControlKind::Knob,      ParamFormat::Semi48 },
        { ParamId::Osc1Tune,   "osc1_tune",  "OSC 1 Tune",        "TUNE",  33, 0x01,  0, 127,  64, true,  false, ControlKind::Knob,      ParamFormat::Tune32 },
        { ParamId::Osc1Shape,  "osc1_shape", "OSC 1 Shape",       "SHAPE", 34, 0x02,  0,   2,   1, false, false, ControlKind::Segmented, ParamFormat::Osc13Shape },
        { ParamId::Osc1Pw,     "osc1_pw",    "OSC 1 Pulse Width", "PW",    35, 0x03,  0, 127,  64, false, false, ControlKind::Knob,      ParamFormat::Unipolar127 },
        // OSC 2
        { ParamId::Osc2Semi,     "osc2_semi",  "OSC 2 Semitone",    "SEMI",   36, 0x04, 16, 112,  64, true,  false, ControlKind::Knob,      ParamFormat::Semi48 },
        { ParamId::Osc2Tune,     "osc2_tune",  "OSC 2 Tune",        "TUNE",   37, 0x05,  0, 127,  64, true,  false, ControlKind::Knob,      ParamFormat::Tune32 },
        { ParamId::Osc2Shape,    "osc2_shape", "OSC 2 Shape",       "SHAPE",  38, 0x06,  0,   3,   0, false, false, ControlKind::Segmented, ParamFormat::Osc2Shape },
        { ParamId::Osc2Pw,       "osc2_pw",    "OSC 2 Pulse Width", "PW",     39, 0x07,  0, 127,  64, false, false, ControlKind::Knob,      ParamFormat::Unipolar127 },
        { ParamId::Osc2Sync,     "osc2_sync",  "OSC 2 Hard Sync",   "SYNC",   41, 0x08,  0,   1,   0, false, false, ControlKind::Toggle,    ParamFormat::OnOff },
        { ParamId::Osc2Keytrack, "osc2_key",   "OSC 2 Keytrack",    "KEYTRK", 40, 0x09,  0,   1,   1, false, false, ControlKind::Toggle,    ParamFormat::OnOff },
        // OSC 3
        { ParamId::Osc3Semi,   "osc3_semi",  "OSC 3 Semitone",    "SEMI",  42, 0x0A, 16, 112,  64, true,  false, ControlKind::Knob,      ParamFormat::Semi48 },
        { ParamId::Osc3Tune,   "osc3_tune",  "OSC 3 Tune",        "TUNE",  43, 0x0B,  0, 127,  64, true,  false, ControlKind::Knob,      ParamFormat::Tune32 },
        { ParamId::Osc3Shape,  "osc3_shape", "OSC 3 Shape",       "SHAPE", 44, 0x0C,  0,   2,   1, false, false, ControlKind::Segmented, ParamFormat::Osc13Shape },
        // MIXER
        { ParamId::Osc1Level,  "osc1_lvl",   "OSC 1 Level",       "OSC 1",  45, 0x0D,  0, 127, 110, false, false, ControlKind::Knob, ParamFormat::Unipolar127 },
        { ParamId::Osc2Level,  "osc2_lvl",   "OSC 2 Level",       "OSC 2",  46, 0x0E,  0, 127,  90, false, false, ControlKind::Knob, ParamFormat::Unipolar127 },
        { ParamId::Osc3Level,  "osc3_lvl",   "OSC 3 Level",       "OSC 3",  47, 0x0F,  0, 127,  75, false, false, ControlKind::Knob, ParamFormat::Unipolar127 },
        { ParamId::NoiseLevel, "noise_lvl",  "Noise Level",       "NOISE",  48, 0x10,  0, 127,   0, false, false, ControlKind::Knob, ParamFormat::Unipolar127 },
        { ParamId::ExtInLevel, "ext_in_lvl", "External In Level", "EXT IN", 49, kNoRam, 0, 127,  0, false, true,  ControlKind::Knob, ParamFormat::Unipolar127 },
        // VCF
        { ParamId::Cutoff,      "cutoff",      "Filter Cutoff",        "CUTOFF",  50, 0x40, 0, 127, 96, false, false, ControlKind::RedKnob, ParamFormat::Unipolar127 },
        { ParamId::Resonance,   "resonance",   "Filter Resonance",     "RESO",    56, 0x47, 0, 127, 32, false, false, ControlKind::Knob,    ParamFormat::Unipolar127 },
        { ParamId::VcfKeytrack, "vcf_key",     "Cutoff Keytrack",      "KEYTRK",  51, 0x41, 0, 127, 64, true,  false, ControlKind::Knob,    ParamFormat::Bipolar64 },
        { ParamId::VcfEnv1Sens, "env1_amt",    "Cutoff Env 1 Amt",     "ENV 1",   52, 0x42, 0, 127, 80, true,  false, ControlKind::Knob,    ParamFormat::Bipolar64 },
        { ParamId::VcfVeloSens, "vcf_velo",    "Cutoff Velo Sens",     "VELO",    53, 0x43, 0, 127, 64, true,  false, ControlKind::Knob,    ParamFormat::Bipolar64 },
        { ParamId::VcfModAmt,   "vcf_mod_amt", "Cutoff Mod Amount",    "MOD AMT", 55, 0x44, 0, 127, 64, true,  false, ControlKind::Knob,    ParamFormat::Bipolar64 },
        // $45:$46 holds the resolved 16-bit mod-source pointer ($BE33 when Off), not the 0..15 index.
        { ParamId::VcfModSrc,   "vcf_mod_src", "Cutoff Mod Source",    "MOD SRC", 54, kNoRam, 0,  15,  0, false, false, ControlKind::Menu,    ParamFormat::ModSrc },
        // VCA
        { ParamId::Volume,      "volume",   "Amp Volume",         "VOLUME", 57, 0x48, 0, 127, 115, false, false, ControlKind::Knob, ParamFormat::Unipolar127 },
        { ParamId::VcaVeloSens, "vca_velo", "Amp Velo Sens",      "VELO",   58, 0x49, 0, 127,  64, true,  false, ControlKind::Knob, ParamFormat::Bipolar64 },
        { ParamId::Panning,     "pan",      "Stereo Panning",     "PAN",    10, 0x4A, 0, 127,  64, true,  false, ControlKind::Knob, ParamFormat::PanLR },
        // ENV 1
        { ParamId::Env1Attack,   "env1_a",    "Env 1 Attack",   "ATK",  14, 0x15, 0, 127,  0, false, false, ControlKind::Knob,      ParamFormat::Unipolar127 },
        { ParamId::Env1Decay,    "env1_d",    "Env 1 Decay",    "DEC",  15, 0x16, 0, 127, 52, false, false, ControlKind::Knob,      ParamFormat::Unipolar127 },
        { ParamId::Env1Sustain,  "env1_s",    "Env 1 Sustain",  "SUS",  16, 0x17, 0, 127, 24, false, false, ControlKind::Knob,      ParamFormat::Unipolar127 },
        { ParamId::Env1Release,  "env1_r",    "Env 1 Release",  "REL",  17, 0x18, 0, 127, 44, false, false, ControlKind::Knob,      ParamFormat::Unipolar127 },
        { ParamId::Env1Keytrack, "env1_key",  "Env 1 Keytrack", "KEY",  28, 0x19, 0, 127, 64, true,  false, ControlKind::Knob,      ParamFormat::Bipolar64 },
        { ParamId::Env1Trigger,  "env1_trig", "Env 1 Trigger",  "TRIG", 29, 0x1A, 0,   3,  0, false, false, ControlKind::Segmented, ParamFormat::EnvTrig },
        // ENV 2
        { ParamId::Env2Attack,   "env2_a",    "Env 2 Attack",   "ATK",  18, 0x1B, 0, 127,   0, false, false, ControlKind::Knob,      ParamFormat::Unipolar127 },
        { ParamId::Env2Decay,    "env2_d",    "Env 2 Decay",    "DEC",  19, 0x1C, 0, 127,  64, false, false, ControlKind::Knob,      ParamFormat::Unipolar127 },
        { ParamId::Env2Sustain,  "env2_s",    "Env 2 Sustain",  "SUS",  20, 0x1D, 0, 127, 100, false, false, ControlKind::Knob,      ParamFormat::Unipolar127 },
        { ParamId::Env2Release,  "env2_r",    "Env 2 Release",  "REL",  21, 0x1E, 0, 127,  40, false, false, ControlKind::Knob,      ParamFormat::Unipolar127 },
        { ParamId::Env2Keytrack, "env2_key",  "Env 2 Keytrack", "KEY",  30, 0x1F, 0, 127,  64, true,  false, ControlKind::Knob,      ParamFormat::Bipolar64 },
        { ParamId::Env2Trigger,  "env2_trig", "Env 2 Trigger",  "TRIG", 31, 0x20, 0,   3,   0, false, false, ControlKind::Segmented, ParamFormat::EnvTrig },
        // LFO 1 & 2
        { ParamId::Lfo1Speed, "lfo1_spd", "LFO 1 Speed", "L1 SPD", 24, 0x11, 0, 127, 48, false, false, ControlKind::Knob, ParamFormat::Unipolar127 },
        { ParamId::Lfo1Shape, "lfo1_shp", "LFO 1 Shape", "L1 SHP", 25, 0x12, 0,   7,  0, false, false, ControlKind::Menu, ParamFormat::Lfo1Shape },
        { ParamId::Lfo2Speed, "lfo2_spd", "LFO 2 Speed", "L2 SPD", 26, 0x13, 0, 127, 48, false, false, ControlKind::Knob, ParamFormat::Unipolar127 },
        // Same text as Portamento Time: the v2.01 display reads OFF at 0 (manual p.27).
        { ParamId::Lfo2Delay, "lfo2_dly", "LFO 2 Delay", "L2 DLY", 27, 0x14, 0, 127,  0, false, false, ControlKind::Knob, ParamFormat::GlideTime },
        // PITCH / GLIDE
        { ParamId::PitchModAmt,    "pitch_mod_amt", "Pitch Mod Amount", "P MOD", 61, 0x21, 0, 127, 64, true,  false, ControlKind::Knob,   ParamFormat::Bipolar64 },
        // $22:$23 holds a resolved 16-bit mod-source pointer (same layout as VcfModSrc $45:$46).
        { ParamId::PitchModSrc,    "pitch_mod_src", "Pitch Mod Source", "P SRC", 60, kNoRam, 0,  15,  0, false, false, ControlKind::Menu,   ParamFormat::ModSrc },
        { ParamId::GlideTime,      "glide",         "Portamento Time",  "GLIDE",  5, 0x24, 0, 127,  0, false, false, ControlKind::Knob,   ParamFormat::GlideTime },
        { ParamId::GlideMode,      "glide_mode",    "Portamento Mode",  "MODE",  62, 0x25, 0,   1,  0, false, false, ControlKind::Toggle, ParamFormat::GlideMode },
        { ParamId::PitchbendScale, "pb_scale",      "Pitchbend Scale",  "PBEND", 63, 0x26, 0,  24,  2, false, false, ControlKind::Knob,   ParamFormat::PitchbendSt },
        // ARPEGGIATOR
        { ParamId::ArpActive, "arp_active", "Arpeggiator Active", "ACTIVE", 102, 0x3B, 0,   2,  0, false, false, ControlKind::Segmented, ParamFormat::ArpActive },
        { ParamId::ArpRange,  "arp_range",  "Arpeggiator Range",  "RANGE",  103, 0x3C, 0,   9,  0, false, false, ControlKind::Knob,      ParamFormat::ArpRange },
        { ParamId::ArpClock,  "arp_clock",  "Arpeggiator Clock",  "CLOCK",  104, 0x3D, 0,  31, 11, false, false, ControlKind::Menu,      ParamFormat::ArpClock },
        { ParamId::ArpTempo,  "arp_tempo",  "Arpeggiator Tempo",  "TEMPO",  105, 0x3E, 0, 127, 36, false, false, ControlKind::Knob,      ParamFormat::ArpTempo },
        { ParamId::ArpMode,   "arp_mode",   "Arpeggiator Mode",   "MODE",   106, 0x3F, 0,   6,  0, false, false, ControlKind::Menu,      ParamFormat::ArpMode },
        // GLOBAL (SysEx)
        { ParamId::GlobalMasterTune,  "glb_tune",    "Global Master Tune",  "TUNE",    kNoCc, kNoRam, 54,  74, 64, true,  false, ControlKind::Knob, ParamFormat::GlobalTuneHz },
        { ParamId::GlobalControlX,    "glb_ctrl_x",  "Global Control X CC", "CTRL X",  kNoCc, kNoRam,  0, 127,  4, false, false, ControlKind::Knob, ParamFormat::GlobalCtrlX },
        { ParamId::GlobalMidiChannel, "glb_midi_ch", "Global MIDI Channel", "MIDI CH", kNoCc, kNoRam,  0,  33,  0, false, false, ControlKind::Menu, ParamFormat::GlobalMidiCh },
        { ParamId::GlobalDeviceId,    "glb_dev_id",  "Global Device ID",    "DEV ID",  kNoCc, kNoRam,  0, 126,  0, false, false, ControlKind::Knob, ParamFormat::GlobalDevId },
        // MOD MATRIX SLOTS 1..4 + PULSE+ CV 2
        { ParamId::Mod1Source, "mod1_src",  "Mod 1 Source",      "SRC",  108, kNoRam, 0,  15,  0, false, false, ControlKind::Menu, ParamFormat::ModSrc },
        { ParamId::Mod1Amount, "mod1_amt",  "Mod 1 Amount",      "AMT",  109, kNoRam, 0, 127, 64, true,  false, ControlKind::Knob, ParamFormat::Bipolar64 },
        { ParamId::Mod1Dest,   "mod1_dest", "Mod 1 Destination", "DEST", 110, kNoRam, 0,  15,  0, false, false, ControlKind::Menu, ParamFormat::ModDest },
        { ParamId::Mod2Source, "mod2_src",  "Mod 2 Source",      "SRC",  111, kNoRam, 0,  15,  0, false, false, ControlKind::Menu, ParamFormat::ModSrc },
        { ParamId::Mod2Amount, "mod2_amt",  "Mod 2 Amount",      "AMT",  112, kNoRam, 0, 127, 64, true,  false, ControlKind::Knob, ParamFormat::Bipolar64 },
        { ParamId::Mod2Dest,   "mod2_dest", "Mod 2 Destination", "DEST", 113, kNoRam, 0,  15,  0, false, false, ControlKind::Menu, ParamFormat::ModDest },
        { ParamId::Mod3Source, "mod3_src",  "Mod 3 Source",      "SRC",  114, kNoRam, 0,  15,  0, false, false, ControlKind::Menu, ParamFormat::ModSrc },
        { ParamId::Mod3Amount, "mod3_amt",  "Mod 3 Amount",      "AMT",  115, kNoRam, 0, 127, 64, true,  false, ControlKind::Knob, ParamFormat::Bipolar64 },
        { ParamId::Mod3Dest,   "mod3_dest", "Mod 3 Destination", "DEST", 116, kNoRam, 0,  15,  0, false, false, ControlKind::Menu, ParamFormat::ModDest },
        { ParamId::Mod4Source, "mod4_src",  "Mod 4 Source",      "SRC",  117, kNoRam, 0,  15,  0, false, false, ControlKind::Menu, ParamFormat::ModSrc },
        { ParamId::Mod4Amount, "mod4_amt",  "Mod 4 Amount",      "AMT",  118, kNoRam, 0, 127, 64, true,  false, ControlKind::Knob, ParamFormat::Bipolar64 },
        { ParamId::Mod4Dest,   "mod4_dest", "Mod 4 Destination", "DEST", 119, kNoRam, 0,  15,  0, false, false, ControlKind::Menu, ParamFormat::ModDest },
        { ParamId::Cv2Source,  "cv2_src",   "CV 2 Out Source",   "SRC",   22, kNoRam, 0,  15,  0, false, true,  ControlKind::Menu, ParamFormat::ModSrc },
        { ParamId::Cv2Amount,  "cv2_amt",   "CV 2 Out Amount",   "AMT",   23, kNoRam, 0, 127, 64, true,  true,  ControlKind::Knob, ParamFormat::Bipolar64 }
    }};
    return kSpecs;
}

inline const ParamSpec& spec(ParamId id) {
    return allParams()[static_cast<size_t>(id)];
}

inline bool isGlobalParam(ParamId id) {
    return spec(id).cc == kNoCc;
}

inline int indexForCc(uint8_t cc) {
    if (cc == kNoCc) return -1;
    const auto& specs = allParams();
    for (size_t i = 0; i < specs.size(); ++i) {
        if (specs[i].cc == cc) return static_cast<int>(i);
    }
    return -1;
}

inline int clampParam(const ParamSpec& s, int value) {
    return std::clamp(value, s.minVal, s.maxVal);
}

inline float paramToNorm(const ParamSpec& s, int value) {
    const int span = s.maxVal - s.minVal;
    if (span <= 0) return 0.0f;
    const int clamped = clampParam(s, value);
    return static_cast<float>(clamped - s.minVal) / static_cast<float>(span);
}

inline int normToParam(const ParamSpec& s, float norm01) {
    const float clamped = std::clamp(norm01, 0.0f, 1.0f);
    const int span = s.maxVal - s.minVal;
    return clampParam(s, s.minVal + static_cast<int>(std::lround(clamped * static_cast<float>(span))));
}

inline std::string formatValue(const ParamSpec& s, int rawVal) {
    const int v = clampParam(s, rawVal);
    switch (s.fmt) {
        case ParamFormat::Unipolar127:
        case ParamFormat::GlobalDevId:
            return std::to_string(v);
        case ParamFormat::Bipolar64: {
            const int d = v - 64;
            return d > 0 ? ("+" + std::to_string(d)) : std::to_string(d);
        }
        case ParamFormat::Tune32: {
            const int d = (v >> 1) - 32;
            return d > 0 ? ("+" + std::to_string(d)) : std::to_string(d);
        }
        case ParamFormat::Semi48: {
            const int d = v - 64;
            return d > 0 ? ("+" + std::to_string(d)) : std::to_string(d);
        }
        case ParamFormat::PanLR: {
            const int d = v - 64;
            if (d == 0) return "C";
            if (d < 0) return "L" + std::to_string(-d);
            return "R" + std::to_string(d);
        }
        case ParamFormat::Osc13Shape: {
            static constexpr const char* kS[3] = { "PLS", "SAW", "TRI" };
            return kS[std::clamp(v, 0, 2)];
        }
        case ParamFormat::Osc2Shape: {
            static constexpr const char* kS[4] = { "PLS", "SAW", "TRI", "CRS" };
            return kS[std::clamp(v, 0, 3)];
        }
        case ParamFormat::OnOff:
            return v != 0 ? "ON" : "OFF";
        case ParamFormat::Lfo1Shape:
            return kLfo1ShapeShort[std::clamp(v, 0, 7)];
        case ParamFormat::EnvTrig:
            return kEnvTrigShort[std::clamp(v, 0, 3)];
        case ParamFormat::GlideTime:
            return v == 0 ? "OFF" : std::to_string(v);
        case ParamFormat::GlideMode:
            return v != 0 ? "LEG" : "NORM";
        case ParamFormat::PitchbendSt:
            return std::to_string(v) + " ST";
        case ParamFormat::ModSrc:
            return kModSourceShort[std::clamp(v, 0, 15)];
        case ParamFormat::ModDest:
            return kModDestShort[std::clamp(v, 0, 15)];
        case ParamFormat::ArpActive: {
            static constexpr const char* kA[3] = { "OFF", "ON", "HOLD" };
            return kA[std::clamp(v, 0, 2)];
        }
        case ParamFormat::ArpRange:
            return std::to_string(v + 1) + " OCT";
        case ParamFormat::ArpClock:
            return kArpClockNames[std::clamp(v, 0, 31)];
        case ParamFormat::ArpTempo:
            return v == 0 ? "EXT" : std::to_string(48 + (v - 1) * 2);
        case ParamFormat::ArpMode:
            return kArpModeShort[std::clamp(v, 0, 6)];
        case ParamFormat::GlobalTuneHz:
            return std::to_string(376 + v) + " Hz";
        case ParamFormat::GlobalCtrlX:
            return "CC " + std::to_string(v);
        case ParamFormat::GlobalMidiCh: {
            if (v == 0) return "OMNI";
            if (v <= 16) return "CH " + std::to_string(v);
            if (v == 17) return "A.OMNI";
            return "A." + std::to_string(v - 17);
        }
    }
    return std::to_string(v);
}

inline std::string formatOption(const ParamSpec& s, int optionVal) {
    const int v = clampParam(s, optionVal);
    switch (s.fmt) {
        case ParamFormat::ModSrc:       return kModSourceLong[std::clamp(v, 0, 15)];
        case ParamFormat::ModDest:      return kModDestLong[std::clamp(v, 0, 15)];
        case ParamFormat::Lfo1Shape:    return kLfo1ShapeLong[std::clamp(v, 0, 7)];
        case ParamFormat::EnvTrig:      return kEnvTrigLong[std::clamp(v, 0, 3)];
        case ParamFormat::ArpMode:      return kArpModeLong[std::clamp(v, 0, 6)];
        case ParamFormat::GlideMode:    return v != 0 ? "Legato (Fingered)" : "Normal";
        case ParamFormat::Osc13Shape: {
            static constexpr const char* kS[3] = { "Pulse (PWM)", "Sawtooth", "Triangle" };
            return kS[std::clamp(v, 0, 2)];
        }
        case ParamFormat::Osc2Shape: {
            static constexpr const char* kS[4] = { "Pulse (PWM)", "Sawtooth", "Triangle", "Cross-Mod (O2xO3)" };
            return kS[std::clamp(v, 0, 3)];
        }
        case ParamFormat::GlobalMidiCh: {
            if (v == 0) return "Omni (All Ch)";
            if (v <= 16) return "Channel " + std::to_string(v);
            if (v == 17) return "Arp Out + Omni";
            return "Arp Out + Ch " + std::to_string(v - 17);
        }
        default:
            return formatValue(s, v);
    }
}

inline uint8_t activeChannelZeroBased(uint8_t globalMidiCh) {
    if (globalMidiCh == 0 || globalMidiCh == 17) return 0;
    if (globalMidiCh >= 1 && globalMidiCh <= 16) return static_cast<uint8_t>(globalMidiCh - 1);
    if (globalMidiCh >= 18 && globalMidiCh <= 33) return static_cast<uint8_t>(globalMidiCh - 18);
    return 0;
}

inline void initDefaultCcState(std::array<uint8_t, 128>& ccOut) {
    ccOut.fill(0);
    for (const auto& s : allParams()) {
        if (s.cc != kNoCc) {
            ccOut[s.cc] = static_cast<uint8_t>(s.defaultVal);
        }
    }
}

inline void syncKnownRamToCc(const std::array<uint8_t, 0x50>& patchRam, std::array<uint8_t, 128>& ccOut) {
    for (const auto& s : allParams()) {
        if (s.cc != kNoCc && s.ramOffset < patchRam.size()) {
            ccOut[s.cc] = static_cast<uint8_t>(clampParam(s, int(patchRam[s.ramOffset])));
        }
    }
}

// Mirrors only RAM offsets that changed since the prior audio block so queued MIDI CC
// edits are never overwritten by stale pre-arrival 68HC11 RAM.
inline void syncChangedRamToCc(const std::array<uint8_t, 0x50>& patchRam,
                               const std::array<uint8_t, 0x50>& prevPatchRam,
                               std::array<uint8_t, 128>& ccOut) {
    for (const auto& s : allParams()) {
        if (s.cc != kNoCc && s.ramOffset < patchRam.size()
            && patchRam[s.ramOffset] != prevPatchRam[s.ramOffset]) {
            ccOut[s.cc] = static_cast<uint8_t>(clampParam(s, int(patchRam[s.ramOffset])));
        }
    }
}

inline void clampAllKnownCcs(std::array<uint8_t, 128>& ccOut) {
    for (const auto& s : allParams()) {
        if (s.cc != kNoCc) {
            ccOut[s.cc] = static_cast<uint8_t>(clampParam(s, int(ccOut[s.cc])));
        }
    }
}

// Single source of truth mapping the 1995 Pulse 6x6 front-panel matrix to ParamId.
// Returns ParamId::Count for matrix utility selectors (Mod Unit Select, GLB Select/Value).
inline ParamId matrixCellParam(int row, int col, bool page2, bool usingPulsePlus, int modSlot) {
    if (row < 0 || row > 5 || col < 0 || col > 5) return ParamId::Count;
    static constexpr ParamId kP1[6][6] = {
        { ParamId::Osc1Semi,    ParamId::Osc1Shape,   ParamId::Osc2Semi,     ParamId::Osc2Shape,   ParamId::Osc3Semi,      ParamId::Osc3Shape },
        { ParamId::Lfo1Speed,   ParamId::Lfo2Speed,   ParamId::Osc2Sync,     ParamId::Osc1Level,   ParamId::Osc2Level,     ParamId::Osc3Level },
        { ParamId::Env1Attack,  ParamId::Env1Decay,   ParamId::Env1Sustain,  ParamId::Env1Release, ParamId::Env1Keytrack,  ParamId::Env1Trigger },
        { ParamId::PitchModAmt, ParamId::GlideTime,   ParamId::Count,        ParamId::Mod1Source,  ParamId::Mod1Amount,    ParamId::Mod1Dest },
        { ParamId::ArpActive,   ParamId::ArpTempo,    ParamId::ArpMode,      ParamId::PitchbendScale, ParamId::GlobalMasterTune, ParamId::GlobalMidiChannel },
        { ParamId::Cutoff,      ParamId::VcfEnv1Sens, ParamId::VcfModAmt,    ParamId::Resonance,   ParamId::Volume,        ParamId::Panning }
    };
    static constexpr ParamId kP2[6][6] = {
        { ParamId::Osc1Tune,    ParamId::Osc1Pw,      ParamId::Osc2Tune,     ParamId::Osc2Pw,      ParamId::Osc3Tune,      ParamId::Osc3Shape },
        { ParamId::Lfo1Shape,   ParamId::Lfo2Delay,   ParamId::Osc2Keytrack, ParamId::Osc1Level,   ParamId::ExtInLevel,    ParamId::NoiseLevel },
        { ParamId::Env2Attack,  ParamId::Env2Decay,   ParamId::Env2Sustain,  ParamId::Env2Release, ParamId::Env2Keytrack,  ParamId::Env2Trigger },
        { ParamId::PitchModSrc, ParamId::GlideMode,   ParamId::Count,        ParamId::Mod1Source,  ParamId::Mod1Amount,    ParamId::Mod1Dest },
        { ParamId::ArpRange,    ParamId::ArpClock,    ParamId::ArpMode,      ParamId::PitchbendScale, ParamId::GlobalControlX,   ParamId::GlobalDeviceId },
        { ParamId::VcfKeytrack, ParamId::VcfVeloSens, ParamId::VcfModSrc,    ParamId::Resonance,   ParamId::VcaVeloSens,   ParamId::Panning }
    };

    // On the Pulse+ these two knobs select a global and set its value (manual p.48).
    if (row == 4 && col >= 4 && usingPulsePlus) return ParamId::Count;
    if (row == 1 && col == 4 && page2 && !usingPulsePlus) {
        return ParamId::Osc2Level;
    }
    if (row == 3 && col >= 3 && col <= 5) {
        // The fifth Pulse+ Select unit (C-2) sets the CV 2 output. Its destination is fixed.
        if (usingPulsePlus && modSlot == 4) {
            static constexpr ParamId kCv2[3] = { ParamId::Cv2Source, ParamId::Cv2Amount, ParamId::Count };
            return kCv2[col - 3];
        }
        const int slot = modSlot & 3;
        static constexpr ParamId kMod[4][3] = {
            { ParamId::Mod1Source, ParamId::Mod1Amount, ParamId::Mod1Dest },
            { ParamId::Mod2Source, ParamId::Mod2Amount, ParamId::Mod2Dest },
            { ParamId::Mod3Source, ParamId::Mod3Amount, ParamId::Mod3Dest },
            { ParamId::Mod4Source, ParamId::Mod4Amount, ParamId::Mod4Dest }
        };
        return kMod[slot][col - 3];
    }
    return page2 ? kP2[row][col] : kP1[row][col];
}

inline int readGlobalParam(const GlobalState& g, ParamId id) {
    switch (id) {
        case ParamId::GlobalMasterTune:  return g.masterTune;
        case ParamId::GlobalControlX:    return g.controlX;
        case ParamId::GlobalMidiChannel: return g.midiChannel;
        case ParamId::GlobalDeviceId:    return g.deviceId;
        default:                         return 0;
    }
}

inline void writeGlobalParam(GlobalState& g, ParamId id, int val) {
    const int clamped = clampParam(spec(id), val);
    switch (id) {
        case ParamId::GlobalMasterTune:  g.masterTune = static_cast<uint8_t>(clamped); break;
        case ParamId::GlobalControlX:    g.controlX = static_cast<uint8_t>(clamped); break;
        case ParamId::GlobalMidiChannel: g.midiChannel = static_cast<uint8_t>(clamped); break;
        case ParamId::GlobalDeviceId:    g.deviceId = static_cast<uint8_t>(clamped); break;
        default: break;
    }
}

// Pulse Global Parameter Dump (Manual Appendix C, p. 66): 12 bytes
inline size_t buildGlobalDumpSysex(uint8_t out[12], const GlobalState& g) {
    const uint8_t b5 = static_cast<uint8_t>(std::clamp<int>(g.startupProgram, 0, 99));
    const uint8_t b6 = static_cast<uint8_t>(std::clamp<int>(g.masterTune, 54, 74));
    const uint8_t b7 = static_cast<uint8_t>(g.controlX & 0x7F);
    const uint8_t b8 = static_cast<uint8_t>(std::clamp<int>(g.midiChannel, 0, 33));
    const uint8_t b9 = static_cast<uint8_t>(std::clamp<int>(g.deviceId, 0, 126));
    const uint8_t chk = static_cast<uint8_t>((int(b5) + int(b6) + int(b7) + int(b8) + int(b9)) & 0x7F);

    out[0] = 0xF0;
    out[1] = 0x3E;
    out[2] = 0x0B;
    out[3] = 0x7F; // Broadcast device ID (always accepted)
    out[4] = 0x08; // Global Parameter Dump
    out[5] = b5;
    out[6] = b6;
    out[7] = b7;
    out[8] = b8;
    out[9] = b9;
    out[10] = chk;
    out[11] = 0xF7;
    return 12;
}

inline bool parseGlobalDumpSysex(const uint8_t* data, size_t len, GlobalState& out) {
    if (data == nullptr || len != 12) return false;
    if (data[0] != 0xF0 || data[1] != 0x3E || data[2] != 0x0B || data[4] != 0x08 || data[11] != 0xF7) {
        return false;
    }
    const uint8_t expectedChk = static_cast<uint8_t>(
        (int(data[5]) + int(data[6]) + int(data[7]) + int(data[8]) + int(data[9])) & 0x7F);
    if (data[10] != 0x7F && data[10] != expectedChk) {
        return false;
    }
    out.startupProgram = static_cast<uint8_t>(std::clamp<int>(data[5], 0, 99));
    // The firmware plays 440 Hz (64) for a stored tune byte outside 54..74.
    out.masterTune     = static_cast<uint8_t>((data[6] >= 54 && data[6] <= 74) ? data[6] : 64);
    out.controlX       = static_cast<uint8_t>(data[7] & 0x7F);
    out.midiChannel    = static_cast<uint8_t>(std::clamp<int>(data[8], 0, 33));
    out.deviceId       = static_cast<uint8_t>(std::clamp<int>(data[9], 0, 126));
    return true;
}

// Exact CC mapping for Pulse Program Dump payload bytes 6..73 (68 parameters)
inline constexpr uint8_t kProgramDumpByteToCc[68] = {
    32, 33, 34, 35,           // 6..9:   Osc1 Semi, Tune, Shape, PW
    36, 37, 38, 39, 41, 40,   // 10..15: Osc2 Semi, Tune, Shape, PW, Sync, Keytrack
    42, 43, 44,               // 16..18: Osc3 Semi, Tune, Shape
    45, 46, 47, 48,           // 19..22: Osc1/2/3 Level, Noise Level
    24, 25, 26, 27,           // 23..26: LFO1 Speed, Shape, LFO2 Speed, Delay
    14, 15, 16, 17, 28, 29,   // 27..32: Env1 A, D, S, R, Key, Trig
    18, 19, 20, 21, 30, 31,   // 33..38: Env2 A, D, S, R, Key, Trig
    61, 60, 5, 62, 63,        // 39..43: Pitch Mod Amt, Src, Porta Time, Mode, PB Scale
    108, 109, 110,            // 44..46: Mod 1 Src, Amt, Dest
    111, 112, 113,            // 47..49: Mod 2 Src, Amt, Dest
    114, 115, 116,            // 50..52: Mod 3 Src, Amt, Dest
    117, 118, 119,            // 53..55: Mod 4 Src, Amt, Dest
    102, 103, 104, 105, 106,  // 56..60: Arp Active, Range, Clock, Tempo, Mode
    50, 51, 52, 53, 55, 54, 56, // 61..67: Cutoff, Key, Env1, Velo, ModAmt, ModSrc, Reso
    57, 58, 10,               // 68..70: Volume, Velo, Panning
    49, 22, 23                // 71..73: Pulse+ External Level, CV2 Src, CV2 Amt
};

// Build a valid 77-byte Pulse Single Program Dump ($00) in wire order
inline size_t buildProgramDumpSysex(uint8_t out[77], uint8_t prog, const std::array<uint8_t, 128>& ccIn) {
    out[0] = 0xF0;
    out[1] = 0x3E;
    out[2] = 0x0B;
    out[3] = 0x00;
    out[4] = 0x00;
    out[5] = static_cast<uint8_t>(std::clamp<int>(prog, 0, 99));
    int sum = 0;
    for (size_t i = 0; i < 68; ++i) {
        const uint8_t cc = kProgramDumpByteToCc[i];
        const int idx = indexForCc(cc);
        const uint8_t v = (idx >= 0)
            ? static_cast<uint8_t>(clampParam(allParams()[size_t(idx)], int(ccIn[cc])) & 0x7F)
            : 0u;
        out[6 + i] = v;
        sum += v;
    }
    out[74] = 0x00;
    out[75] = static_cast<uint8_t>(sum & 0x7F);
    out[76] = 0xF7;
    return 77;
}

// Pulse Single Program Dump ($00) / Bulk Dump ($01) parser (Manual Appendix C, bytes 6..73)
inline bool parseProgramDumpSysex(const uint8_t* data, size_t len, std::array<uint8_t, 128>& ccOut) {
    if (data == nullptr || len != 77) return false;
    if (data[0] != 0xF0 || data[1] != 0x3E || data[2] != 0x0B) return false;
    if (data[4] != 0x00 && data[4] != 0x01) return false;
    if (data[76] != 0xF7) return false;

    for (size_t i = 0; i < 68; ++i) {
        const uint8_t cc = kProgramDumpByteToCc[i];
        const int idx = indexForCc(cc);
        if (idx >= 0) {
            const auto& s = allParams()[size_t(idx)];
            ccOut[cc] = static_cast<uint8_t>(clampParam(s, int(data[6 + i])));
        }
    }
    return true;
}

// Stateful MIDI 1.0 byte-stream reassembler for hardware SCI TX output.
// Properly handles multi-block SysEx packets, split 2/3-byte channel messages,
// Running Status, and interleaved 1-byte Realtime messages with zero audio-thread allocs.
class MidiOutStreamParser {
public:
    static constexpr size_t kMaxSysexBytes = 4096;

    enum class EventKind : uint8_t {
        None,
        Realtime,
        ChannelMsg,
        Sysex
    };

    struct Event {
        EventKind kind = EventKind::None;
        uint8_t shortBytes[3]{ 0, 0, 0 };
        size_t shortLen = 0;
        const uint8_t* sysexData = nullptr;
        size_t sysexLen = 0;
    };

    MidiOutStreamParser() { sysex_.reserve(kMaxSysexBytes); }

    void reset() {
        inSysex_ = false;
        sysexOverflow_ = false;
        sysex_.clear();
        runningStatus_ = 0;
        dataCount_ = 0;
    }

    Event feed(uint8_t b) {
        Event ev;
        // MIDI 1.0 Realtime (0xF8..0xFF) can appear anywhere without disturbing SysEx or Running Status
        if (b >= 0xF8) {
            ev.kind = EventKind::Realtime;
            ev.shortBytes[0] = b;
            ev.shortLen = 1;
            return ev;
        }
        if (b == 0xF0) {
            inSysex_ = true;
            sysexOverflow_ = false;
            sysex_.clear();
            sysex_.push_back(0xF0);
            runningStatus_ = 0;
            dataCount_ = 0;
            return ev;
        }
        if (inSysex_) {
            if (b == 0xF7) {
                const bool overflow = sysexOverflow_;
                inSysex_ = false;
                sysexOverflow_ = false;
                if (overflow) {
                    sysex_.clear();
                    return ev;
                }
                sysex_.push_back(0xF7);
                ev.kind = EventKind::Sysex;
                ev.sysexData = sysex_.data();
                ev.sysexLen = sysex_.size();
                return ev;
            }
            if (b < 0x80) {
                if (sysex_.size() >= kMaxSysexBytes - 1) {
                    sysexOverflow_ = true;
                    return ev;
                }
                sysex_.push_back(b);
                return ev;
            }
            // Non-realtime status aborts incomplete SysEx per MIDI 1.0
            inSysex_ = false;
            sysexOverflow_ = false;
            sysex_.clear();
        }
        if (b >= 0xF0) {
            // System Common (0xF1..0xF7) clears Running Status
            runningStatus_ = 0;
            dataCount_ = 0;
            return ev;
        }
        if (b >= 0x80) {
            runningStatus_ = b;
            dataCount_ = 0;
            return ev;
        }
        const int need = channelDataLen(runningStatus_);
        if (need <= 0) return ev;

        data_[dataCount_++] = b;
        if (dataCount_ < need) return ev;

        ev.kind = EventKind::ChannelMsg;
        ev.shortBytes[0] = runningStatus_;
        ev.shortBytes[1] = data_[0];
        ev.shortBytes[2] = (need == 2) ? data_[1] : 0;
        ev.shortLen = static_cast<size_t>(1 + need);
        dataCount_ = 0;
        return ev;
    }

private:
    static int channelDataLen(uint8_t status) {
        const uint8_t hi = status & 0xF0;
        if (hi == 0xC0 || hi == 0xD0) return 1;
        if (hi >= 0x80 && hi <= 0xE0) return 2;
        return 0;
    }

    bool inSysex_ = false;
    bool sysexOverflow_ = false;
    std::vector<uint8_t> sysex_;
    uint8_t runningStatus_ = 0;
    uint8_t data_[2]{ 0, 0 };
    int dataCount_ = 0;
};

} // namespace pulseparams
