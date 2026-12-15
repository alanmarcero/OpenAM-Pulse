#include "PulseParams.h"

#include <array>
#include <cstdio>
#include <set>
#include <string>

using namespace pulseparams;

static int gFails = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::printf("FAIL: %s (line %d)\n", msg, __LINE__); \
        ++gFails; \
    } \
} while (0)

static void testSpecCatalogIntegrity() {
    const auto& specs = allParams();
    CHECK(specs.size() == 72, "All 72 Waldorf Pulse / Pulse+ parameters registered");

    std::set<std::string> seenIds;
    std::set<uint8_t> seenCcs;
    int globalCount = 0;
    int pulsePlusCount = 0;

    for (size_t i = 0; i < specs.size(); ++i) {
        const auto& s = specs[i];
        CHECK(static_cast<size_t>(s.id) == i, "ParamId enum matches table index");
        CHECK(s.apvtsId != nullptr && s.apvtsId[0] != '\0', "Non-empty APVTS ID");
        CHECK(s.fullName != nullptr && s.fullName[0] != '\0', "Non-empty fullName");
        CHECK(s.shortLabel != nullptr && s.shortLabel[0] != '\0', "Non-empty shortLabel");
        CHECK(seenIds.insert(s.apvtsId).second, "Unique APVTS ID");
        CHECK(s.minVal <= s.defaultVal && s.defaultVal <= s.maxVal, "Default within [min, max]");
        CHECK(s.minVal < s.maxVal, "Non-degenerate parameter range");

        if (s.cc == kNoCc) {
            ++globalCount;
        } else {
            CHECK(s.cc <= 127, "Valid 7-bit MIDI CC");
            CHECK(seenCcs.insert(s.cc).second, "Unique MIDI CC per sound parameter");
            CHECK(indexForCc(s.cc) == static_cast<int>(i), "indexForCc round-trips");
        }
        if (s.pulsePlusOnly) ++pulsePlusCount;

        // Verify clamping and normalization at boundaries and out-of-range inputs
        CHECK(clampParam(s, s.minVal - 50) == s.minVal, "Lower clamp works");
        CHECK(clampParam(s, s.maxVal + 50) == s.maxVal, "Upper clamp works");
        CHECK(normToParam(s, 0.0f) == s.minVal, "normToParam(0) == min");
        CHECK(normToParam(s, 1.0f) == s.maxVal, "normToParam(1) == max");
        CHECK(normToParam(s, paramToNorm(s, s.defaultVal)) == s.defaultVal, "norm round-trip at default");

        // Verify formatting produces non-empty strings across boundary values
        CHECK(!formatValue(s, s.minVal).empty(), "formatValue(min) non-empty");
        CHECK(!formatValue(s, s.defaultVal).empty(), "formatValue(default) non-empty");
        CHECK(!formatValue(s, s.maxVal).empty(), "formatValue(max) non-empty");
        CHECK(!formatOption(s, s.minVal).empty(), "formatOption(min) non-empty");
        CHECK(!formatOption(s, s.maxVal).empty(), "formatOption(max) non-empty");
    }

    CHECK(globalCount == 4, "Exactly 4 Global SysEx parameters");
    CHECK(seenCcs.size() == 68, "Exactly 68 unique sound parameter CCs");
    CHECK(pulsePlusCount == 3, "Exactly 3 Pulse+ exclusive parameters (Ext In, CV2 Src, CV2 Amt)");
    CHECK(indexForCc(kNoCc) == -1, "indexForCc(kNoCc) == -1");
    CHECK(indexForCc(127) == -1, "indexForCc(unused CC) == -1");
}

static void testFormattingSemantics() {
    CHECK(formatValue(spec(ParamId::Osc1Semi), 64) == "0", "Semitone 64 -> 0");
    CHECK(formatValue(spec(ParamId::Osc1Semi), 16) == "-48", "Semitone 16 -> -48");
    CHECK(formatValue(spec(ParamId::Osc1Semi), 112) == "+48", "Semitone 112 -> +48");
    CHECK(formatValue(spec(ParamId::Osc1Tune), 0) == "-32", "Tune 0 -> -32");
    CHECK(formatValue(spec(ParamId::Osc1Tune), 64) == "0", "Tune 64 -> 0");
    CHECK(formatValue(spec(ParamId::Osc1Tune), 127) == "+31", "Tune 127 -> +31");
    CHECK(formatValue(spec(ParamId::Panning), 64) == "C", "Pan 64 -> C");
    CHECK(formatValue(spec(ParamId::Panning), 0) == "L64", "Pan 0 -> L64");
    CHECK(formatValue(spec(ParamId::Panning), 127) == "R63", "Pan 127 -> R63");
    CHECK(formatValue(spec(ParamId::GlideTime), 0) == "OFF", "Glide 0 -> OFF");
    CHECK(formatValue(spec(ParamId::GlideTime), 42) == "42", "Glide 42 -> 42");
    CHECK(formatValue(spec(ParamId::GlideMode), 0) == "NORM", "GlideMode 0 -> NORM");
    CHECK(formatValue(spec(ParamId::GlideMode), 1) == "LEG", "GlideMode 1 -> LEG");
    CHECK(formatValue(spec(ParamId::ArpTempo), 0) == "EXT", "ArpTempo 0 -> EXT");
    CHECK(formatValue(spec(ParamId::ArpTempo), 1) == "48", "ArpTempo 1 -> 48");
    CHECK(formatValue(spec(ParamId::ArpTempo), 127) == "300", "ArpTempo 127 -> 300");
    CHECK(formatValue(spec(ParamId::ArpClock), 0) == "1/1", "ArpClock 0 -> 1/1");
    CHECK(formatValue(spec(ParamId::ArpClock), 15) == "1/32t", "ArpClock 15 -> 1/32t");
    CHECK(formatValue(spec(ParamId::ArpClock), 16) == "r1", "ArpClock 16 -> r1");
    CHECK(formatValue(spec(ParamId::ArpClock), 31) == "r16", "ArpClock 31 -> r16");
    CHECK(formatValue(spec(ParamId::GlobalMasterTune), 54) == "430 Hz", "MasterTune 54 -> 430 Hz");
    CHECK(formatValue(spec(ParamId::GlobalMasterTune), 64) == "440 Hz", "MasterTune 64 -> 440 Hz");
    CHECK(formatValue(spec(ParamId::GlobalMasterTune), 74) == "450 Hz", "MasterTune 74 -> 450 Hz");
    CHECK(formatValue(spec(ParamId::GlobalMidiChannel), 0) == "OMNI", "MidiCh 0 -> OMNI");
    CHECK(formatValue(spec(ParamId::GlobalMidiChannel), 16) == "CH 16", "MidiCh 16 -> CH 16");
    CHECK(formatValue(spec(ParamId::GlobalMidiChannel), 17) == "A.OMNI", "MidiCh 17 -> A.OMNI");
    CHECK(formatValue(spec(ParamId::GlobalMidiChannel), 33) == "A.16", "MidiCh 33 -> A.16");

    // Verify active channel extraction across all 34 MIDI channel modes
    CHECK(activeChannelZeroBased(0) == 0, "Omni -> ch 0");
    CHECK(activeChannelZeroBased(1) == 0, "Ch 1 -> ch 0");
    CHECK(activeChannelZeroBased(16) == 15, "Ch 16 -> ch 15");
    CHECK(activeChannelZeroBased(17) == 0, "A.Omni -> ch 0");
    CHECK(activeChannelZeroBased(18) == 0, "A.1 -> ch 0");
    CHECK(activeChannelZeroBased(33) == 15, "A.16 -> ch 15");
    CHECK(activeChannelZeroBased(99) == 0, "Out-of-range -> ch 0 fallback");
}

static void testGlobalAndProgramSysexRoundTrips() {
    // 1. Global Dump build & parse
    GlobalState gIn;
    gIn.startupProgram = 43;
    gIn.masterTune = 66; // 442 Hz
    gIn.controlX = 74;
    gIn.midiChannel = 21; // A.4
    gIn.deviceId = 12;

    uint8_t buf[12]{};
    const size_t len = buildGlobalDumpSysex(buf, gIn);
    CHECK(len == 12, "Global dump is 12 bytes");
    CHECK(buf[0] == 0xF0 && buf[1] == 0x3E && buf[2] == 0x0B && buf[3] == 0x7F && buf[4] == 0x08 && buf[11] == 0xF7,
          "Global dump header/trailer exact");
    const uint8_t expectedChk = static_cast<uint8_t>((43 + 66 + 74 + 21 + 12) & 0x7F);
    CHECK(buf[10] == expectedChk, "Global dump 7-bit checksum exact");

    GlobalState gOut{};
    CHECK(parseGlobalDumpSysex(buf, 12, gOut), "Global dump parses cleanly");
    CHECK(gOut.startupProgram == 43 && gOut.masterTune == 66 && gOut.controlX == 74
          && gOut.midiChannel == 21 && gOut.deviceId == 12,
          "Global dump fields round-trip verbatim");

    // Reject malformed Global dumps
    CHECK(!parseGlobalDumpSysex(nullptr, 12, gOut), "Reject null pointer");
    CHECK(!parseGlobalDumpSysex(buf, 11, gOut), "Reject truncated global dump");
    buf[2] = 0x0C;
    CHECK(!parseGlobalDumpSysex(buf, 12, gOut), "Reject wrong model ID");

    // 2. Program Dump (77 bytes) covering ALL 68 sound parameters
    std::array<uint8_t, 77> dump{};
    dump[0] = 0xF0;
    dump[1] = 0x3E;
    dump[2] = 0x0B;
    dump[3] = 0x00;
    dump[4] = 0x00; // Single Program Dump
    dump[5] = 40;   // P41
    dump[76] = 0xF7;

    // Set distinctive in-range payload values at key spots including Mod 1..4, Ext In, CV 2
    dump[6]  = 52;  // Osc1 Semi (-12)
    dump[8]  = 2;   // Osc1 Shape (TRI)
    dump[14] = 1;   // Osc2 Keytrack (ON)
    dump[15] = 1;   // Osc2 Sync (ON)
    dump[44] = 1;   // Mod 1 Source (LFO1)
    dump[45] = 92;  // Mod 1 Amount (+28)
    dump[46] = 4;   // Mod 1 Dest (PW1)
    dump[53] = 12;  // Mod 4 Source (Modwheel)
    dump[54] = 30;  // Mod 4 Amount (-34)
    dump[55] = 10;  // Mod 4 Dest (Cutoff)
    dump[61] = 88;  // Cutoff
    dump[70] = 78;  // Panning
    dump[71] = 99;  // Pulse+ Ext In Level (CC 49)
    dump[72] = 6;   // Pulse+ CV2 Source (CC 22 = Env 1)
    dump[73] = 110; // Pulse+ CV2 Amount (CC 23 = +46)

    std::array<uint8_t, 128> ccOut{};
    initDefaultCcState(ccOut);
    CHECK(parseProgramDumpSysex(dump.data(), dump.size(), ccOut), "77-byte Program Dump parses cleanly");
    CHECK(ccOut[32] == 52, "Dump byte 6 -> CC 32 Osc1 Semi");
    CHECK(ccOut[34] == 2,  "Dump byte 8 -> CC 34 Osc1 Shape");
    CHECK(ccOut[40] == 1,  "Dump byte 14 -> CC 40 Osc2 Keytrack");
    CHECK(ccOut[41] == 1,  "Dump byte 15 -> CC 41 Osc2 Sync");
    CHECK(ccOut[108] == 1 && ccOut[109] == 92 && ccOut[110] == 4, "Mod 1 parsed cleanly");
    CHECK(ccOut[117] == 12 && ccOut[118] == 30 && ccOut[119] == 10, "Mod 4 parsed cleanly");
    CHECK(ccOut[50] == 88 && ccOut[10] == 78, "VCF Cutoff & Pan parsed cleanly");
    CHECK(ccOut[49] == 99 && ccOut[22] == 6 && ccOut[23] == 110, "Pulse+ Ext In & CV2 parsed cleanly");

    CHECK(!parseProgramDumpSysex(dump.data(), 76, ccOut), "Reject truncated 76-byte dump");
    dump[4] = 0x05;
    CHECK(!parseProgramDumpSysex(dump.data(), dump.size(), ccOut), "Reject unknown dump function code");
}

int main() {
    testSpecCatalogIntegrity();
    testFormattingSemantics();
    testGlobalAndProgramSysexRoundTrips();

    if (gFails == 0) {
        std::printf("ALL 72-PARAM PULSE SPEC & SYSEX UNIT TESTS PASSED!\n");
        return 0;
    }
    std::printf("%d PULSE PARAMS TEST(S) FAILED!\n", gFails);
    return 1;
}
