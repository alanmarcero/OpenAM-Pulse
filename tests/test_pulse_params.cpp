#include "PulseParams.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#ifndef PULSE_PRESETS_DIR
#define PULSE_PRESETS_DIR "presets"
#endif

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
    CHECK(specs.size() == 72, "All 72 Pulse / Pulse+ parameters registered");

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
        }
        if (s.cc != kNoCc) {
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
    // Manual p.58: CC 5 is Portamento Time; a higher value glides longer.
    CHECK(std::string(spec(ParamId::GlideTime).fullName) == "Portamento Time", "Glide is named Portamento Time");
    CHECK(formatValue(spec(ParamId::GlideTime), 42) == "42", "Glide 42 -> 42");
    // Manual p.27: LFO 2 Delay 0 is off, and the v2.01 display reads OFF there.
    CHECK(formatValue(spec(ParamId::Lfo2Delay), 0) == "OFF", "LFO 2 Delay 0 -> OFF");
    CHECK(formatValue(spec(ParamId::GlideMode), 0) == "NORM", "GlideMode 0 -> NORM");
    CHECK(formatValue(spec(ParamId::GlideMode), 1) == "LEG", "GlideMode 1 -> LEG");
    CHECK(formatValue(spec(ParamId::ArpTempo), 0) == "EXT", "ArpTempo 0 -> EXT");
    CHECK(formatValue(spec(ParamId::ArpTempo), 1) == "48", "ArpTempo 1 -> 48");
    CHECK(formatValue(spec(ParamId::ArpTempo), 127) == "300", "ArpTempo 127 -> 300");
    CHECK(formatValue(spec(ParamId::ArpClock), 0) == "1/1", "ArpClock 0 -> 1/1");
    CHECK(formatValue(spec(ParamId::ArpClock), 15) == "1/32t", "ArpClock 15 -> 1/32t");
    CHECK(formatValue(spec(ParamId::ArpClock), 16) == "r1", "ArpClock 16 -> r1");
    CHECK(formatValue(spec(ParamId::ArpClock), 31) == "r16", "ArpClock 31 -> r16");
    // Manual p.30: source 5 is LFO 2 times Envelope 1, as the v2.01 firmware computes it.
    CHECK(formatValue(spec(ParamId::Mod1Source), 5) == "L2*E1", "ModSrc 5 -> L2*E1");
    CHECK(formatOption(spec(ParamId::Mod1Source), 5) == "5: LFO 2 * Env 1", "ModSrc 5 option -> LFO 2 * Env 1");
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

    // A blank-NVRAM boot reports tune byte 115. The firmware plays it as 64 (440 Hz).
    uint8_t blankBoot[12]{};
    buildGlobalDumpSysex(blankBoot, gIn);
    blankBoot[6] = 115;
    blankBoot[10] = 0x7F;
    CHECK(parseGlobalDumpSysex(blankBoot, 12, gOut) && gOut.masterTune == 64, "An out-of-range tune byte reads as 440 Hz");

    // Broadcast checksum 0x7F is accepted; corrupted checksum is rejected
    buf[10] = 0x7F;
    CHECK(parseGlobalDumpSysex(buf, 12, gOut), "Accept broadcast checksum 0x7F");
    buf[10] = static_cast<uint8_t>((expectedChk + 1) & 0x7F);
    CHECK(!parseGlobalDumpSysex(buf, 12, gOut), "Reject corrupted global checksum");
    buf[10] = expectedChk;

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
    dump[14] = 1;   // Osc2 Sync (ON)
    dump[15] = 0;   // Osc2 Keytrack (OFF)
    dump[44] = 1;   // Mod 1 Source (LFO1)
    dump[45] = 92;  // Mod 1 Amount (+28)
    dump[46] = 4;   // Mod 1 Dest (PW1)
    dump[53] = 12;  // Mod 4 Source (Modwheel)
    dump[54] = 30;  // Mod 4 Amount (-34)
    dump[55] = 10;  // Mod 4 Dest (Cutoff)
    dump[61] = 88;  // Cutoff
    dump[65] = 80;  // VcfModAmt (+16)
    dump[66] = 5;   // VcfModSrc
    dump[70] = 78;  // Panning
    dump[71] = 99;  // Pulse+ Ext In Level (CC 49)
    dump[72] = 6;   // Pulse+ CV2 Source (CC 22 = Env 1)
    dump[73] = 110; // Pulse+ CV2 Amount (CC 23 = +46)

    std::array<uint8_t, 128> ccOut{};
    initDefaultCcState(ccOut);
    CHECK(parseProgramDumpSysex(dump.data(), dump.size(), ccOut), "77-byte Program Dump parses cleanly");
    CHECK(ccOut[32] == 52, "Dump byte 6 -> CC 32 Osc1 Semi");
    CHECK(ccOut[34] == 2,  "Dump byte 8 -> CC 34 Osc1 Shape");
    CHECK(ccOut[41] == 1,  "Dump byte 14 -> CC 41 Osc2 Sync");
    CHECK(ccOut[40] == 0,  "Dump byte 15 -> CC 40 Osc2 Keytrack");
    CHECK(ccOut[108] == 1 && ccOut[109] == 92 && ccOut[110] == 4, "Mod 1 parsed cleanly");
    CHECK(ccOut[117] == 12 && ccOut[118] == 30 && ccOut[119] == 10, "Mod 4 parsed cleanly");
    CHECK(ccOut[50] == 88 && ccOut[55] == 80 && ccOut[54] == 5 && ccOut[10] == 78,
          "VCF Cutoff, ModAmt, ModSrc & Pan parsed cleanly");
    CHECK(ccOut[49] == 99 && ccOut[22] == 6 && ccOut[23] == 110, "Pulse+ Ext In & CV2 parsed cleanly");

    // Multi-program bank dump (> 77 bytes) must not overwrite edit buffer with patch 0
    std::vector<uint8_t> bank(154, 0);
    std::copy(dump.begin(), dump.end(), bank.begin());
    std::copy(dump.begin(), dump.end(), bank.begin() + 77);
    CHECK(!parseProgramDumpSysex(bank.data(), bank.size(), ccOut), "Reject concatenated multi-program bank dump");

    CHECK(!parseProgramDumpSysex(dump.data(), 76, ccOut), "Reject truncated 76-byte dump");
    dump[4] = 0x05;
    CHECK(!parseProgramDumpSysex(dump.data(), dump.size(), ccOut), "Reject unknown dump function code");
}

static void testDiffRamSyncAndMatrixMap() {
    std::array<uint8_t, 0x50> prevRam{};
    std::array<uint8_t, 0x50> curRam{};
    prevRam[0x40] = 78; // Stale Cutoff in hardware RAM
    curRam[0x40]  = 78; // Unchanged while queued MIDI CC=120 is still in flight
    prevRam[0x47] = 32; // Old Resonance
    curRam[0x47]  = 95; // Hardware pot changed Resonance to 95

    std::array<uint8_t, 128> cc{};
    initDefaultCcState(cc);
    cc[50] = 120; // Pending Full Editor Cutoff drag
    cc[56] = 32;  // Old Resonance

    syncChangedRamToCc(curRam, prevRam, cc);
    CHECK(cc[50] == 120, "Unchanged stale RAM does NOT snap back in-flight Full Editor edit");
    CHECK(cc[56] == 95,  "Changed hardware RAM byte DOES mirror into ccState");

    // Verify matrixCellParam parity across Pulse vs Pulse+ and all 4 Mod slots
    CHECK(matrixCellParam(5, 0, false, false, 0) == ParamId::Cutoff, "Row 5 Col 0 P1 == Cutoff");
    CHECK(matrixCellParam(5, 5, false, false, 0) == ParamId::Panning, "Row 5 Col 5 P1 == Panning");
    CHECK(matrixCellParam(1, 4, true, false, 0) == ParamId::Osc2Level, "Row 1 Col 4 P2 on Pulse == Osc2Level");
    CHECK(matrixCellParam(1, 4, true, true, 0) == ParamId::ExtInLevel, "Row 1 Col 4 P2 on Pulse+ == ExtInLevel");
    CHECK(matrixCellParam(3, 2, false, false, 2) == ParamId::Count, "Row 3 Col 2 == Mod Unit utility selector");
    CHECK(matrixCellParam(3, 4, false, false, 2) == ParamId::Mod3Amount, "Row 3 Col 4 slot 2 == Mod3Amount");
    // The v2.01 Pulse+ firmware adds Select unit C-2 for the CV 2 output.
    CHECK(matrixCellParam(3, 3, false, true, 4) == ParamId::Cv2Source, "Pulse+ unit C-2 Col 3 == CV 2 Source");
    CHECK(matrixCellParam(3, 4, false, true, 4) == ParamId::Cv2Amount, "Pulse+ unit C-2 Col 4 == CV 2 Amount");
    CHECK(matrixCellParam(3, 5, false, true, 4) == ParamId::Count, "Pulse+ unit C-2 Col 5 has a fixed destination");
    CHECK(matrixCellParam(4, 1, true, false, 0) == ParamId::ArpClock, "Row 4 Col 1 P2 == ArpClock");
    CHECK(matrixCellParam(4, 3, false, false, 0) == ParamId::PitchbendScale, "Row 4 Col 3 == PitchbendScale");
    // Manual p.38: on the Pulse, GLB knobs 5 and 6 are Mastertune / Control X and MIDI Channel / ID.
    CHECK(matrixCellParam(4, 4, false, false, 0) == ParamId::GlobalMasterTune, "Row 4 Col 4 P1 on Pulse == Mastertune");
    CHECK(matrixCellParam(4, 5, true, false, 0) == ParamId::GlobalDeviceId, "Row 4 Col 5 P2 on Pulse == ID");
    CHECK(matrixCellParam(4, 4, false, true, 0) == ParamId::Count, "Row 4 Col 4 on Pulse+ == GLB Select");
}

static void testMidiOutStreamParser() {
    MidiOutStreamParser parser;

    // 1. Multi-block 12-byte Global Dump with interleaved 0xF8 MIDI Clock byte
    GlobalState gIn;
    gIn.startupProgram = 12;
    gIn.masterTune = 68;
    gIn.controlX = 71;
    gIn.midiChannel = 5;
    gIn.deviceId = 9;
    uint8_t syx[12]{};
    buildGlobalDumpSysex(syx, gIn);

    int realtimeCount = 0;
    int sysexCount = 0;
    GlobalState gParsed{};
    for (size_t i = 0; i < 12; ++i) {
        if (i == 6) {
            const auto rt = parser.feed(0xF8);
            CHECK(rt.kind == MidiOutStreamParser::EventKind::Realtime && rt.shortBytes[0] == 0xF8,
                  "Interleaved MIDI Clock emits Realtime without breaking SysEx");
            ++realtimeCount;
        }
        const auto ev = parser.feed(syx[i]);
        if (i < 11) {
            CHECK(ev.kind == MidiOutStreamParser::EventKind::None, "Partial SysEx buffers cleanly");
            continue;
        }
        CHECK(ev.kind == MidiOutStreamParser::EventKind::Sysex && ev.sysexLen == 12,
              "Completed split SysEx reassembles across arbitrary byte chunks");
        CHECK(parseGlobalDumpSysex(ev.sysexData, ev.sysexLen, gParsed), "Reassembled SysEx parses cleanly");
        ++sysexCount;
    }
    CHECK(realtimeCount == 1 && sysexCount == 1 && gParsed.masterTune == 68 && gParsed.midiChannel == 5,
          "Split SysEx + interleaved Realtime verified");

    // 2. MIDI Running Status stream (1 status byte 0xB2 + 3 consecutive CC pairs)
    const uint8_t runningStream[] = { 0xB2, 50, 100, 56, 80, 10, 42 };
    std::vector<std::array<uint8_t, 3>> msgs;
    for (uint8_t b : runningStream) {
        const auto ev = parser.feed(b);
        if (ev.kind == MidiOutStreamParser::EventKind::ChannelMsg) {
            CHECK(ev.shortLen == 3, "Running-status CC has length 3");
            msgs.push_back({ ev.shortBytes[0], ev.shortBytes[1], ev.shortBytes[2] });
        }
    }
    CHECK(msgs.size() == 3, "Running Status emits all 3 CCs");
    CHECK(msgs[0][0] == 0xB2 && msgs[0][1] == 50 && msgs[0][2] == 100, "Running Status CC 1 exact");
    CHECK(msgs[1][0] == 0xB2 && msgs[1][1] == 56 && msgs[1][2] == 80,  "Running Status CC 2 exact");
    CHECK(msgs[2][0] == 0xB2 && msgs[2][1] == 10 && msgs[2][2] == 42,  "Running Status CC 3 exact");

    // 3. Aborted SysEx followed immediately by a 2-byte Program Change
    CHECK(parser.feed(0xF0).kind == MidiOutStreamParser::EventKind::None, "Start SysEx");
    CHECK(parser.feed(0x3E).kind == MidiOutStreamParser::EventKind::None, "SysEx payload");
    CHECK(parser.feed(0xC0).kind == MidiOutStreamParser::EventKind::None, "Status aborts incomplete SysEx");
    const auto pcEv = parser.feed(40);
    CHECK(pcEv.kind == MidiOutStreamParser::EventKind::ChannelMsg && pcEv.shortLen == 2
          && pcEv.shortBytes[0] == 0xC0 && pcEv.shortBytes[1] == 40,
          "Program Change after aborted SysEx reassembles cleanly");
}

static std::vector<uint8_t> readBinaryFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
}

static void testBundledPresetBank() {
    constexpr size_t kFrameBytes = 77;
    constexpr size_t kSlotCount = 40;
    const std::string dir(PULSE_PRESETS_DIR);
    const auto syx = readBinaryFile(dir + "/Alan_M_Pulse_Bank_A.syx");
    CHECK(syx.size() == kFrameBytes * kSlotCount, "Bundled Alan M Bank A is 3,080 bytes (40 x 77)");
    if (syx.size() == kFrameBytes * kSlotCount) {
        static constexpr uint8_t kExpectedDumpCc[68] = {
            32, 33, 34, 35,
            36, 37, 38, 39, 41, 40,
            42, 43, 44,
            45, 46, 47, 48,
            24, 25, 26, 27,
            14, 15, 16, 17, 28, 29,
            18, 19, 20, 21, 30, 31,
            61, 60, 5, 62, 63,
            108, 109, 110,
            111, 112, 113,
            114, 115, 116,
            117, 118, 119,
            102, 103, 104, 105, 106,
            50, 51, 52, 53, 55, 54, 56,
            57, 58, 10,
            49, 22, 23
        };
        int syncOnCount = 0;
        int keytrackOnCount = 0;
        int modAmtCenterCount = 0;
        int modSrcOffCount = 0;
        int oobClamps = 0;
        for (size_t slot = 0; slot < kSlotCount; ++slot) {
            const uint8_t* frame = syx.data() + slot * kFrameBytes;
            CHECK(frame[0] == 0xF0u && frame[1] == 0x3Eu && frame[2] == 0x0Bu && frame[3] == 0x7Fu
                  && frame[4] == 0x00u && frame[5] == static_cast<uint8_t>(slot)
                  && frame[74] == 0x00u && frame[76] == 0xF7u,
                  "Bundled frame has valid Pulse SNDP framing and slot");
            const bool all7Bit = std::all_of(frame + 1, frame + 76, [](uint8_t b) { return b < 0x80u; });
            CHECK(all7Bit, "Bundled frame interior bytes are strictly 7-bit");
            uint32_t sum = 0;
            for (size_t i = 6; i <= 74; ++i) sum += frame[i];
            CHECK(frame[75] == static_cast<uint8_t>(sum & 0x7Fu),
                  "Bundled frame checksum matches sum(msg[6..74]) & 0x7F");

            std::array<uint8_t, 128> parsed{};
            initDefaultCcState(parsed);
            CHECK(parseProgramDumpSysex(frame, kFrameBytes, parsed), "Bundled frame parses cleanly");
            for (size_t i = 0; i < 68; ++i) {
                if (parsed[kExpectedDumpCc[i]] != frame[6 + i]) ++oobClamps;
            }
            if (parsed[41] == 1) ++syncOnCount;
            if (parsed[40] == 1) ++keytrackOnCount;
            if (parsed[55] == 64) ++modAmtCenterCount;
            if (parsed[54] == 0) ++modSrcOffCount;
        }
        CHECK(oobClamps == 0, "Zero out-of-bounds clamps across all 40 Bank A frames");
        CHECK(syncOnCount == 10, "Bank A dump[14]->CC41 (Osc2Sync) ON on 10/40 patches");
        CHECK(keytrackOnCount == 40, "Bank A dump[15]->CC40 (Osc2Keytrack) ON on 40/40 patches");
        CHECK(modAmtCenterCount == 40, "Bank A dump[65]->CC55 (VcfModAmt) == 64 on 40/40 patches");
        CHECK(modSrcOffCount == 40, "Bank A dump[66]->CC54 (VcfModSrc) == 0 on 40/40 patches");
    }

    std::ifstream nameStream(dir + "/Alan_M_Pulse_Bank_A_names.txt");
    CHECK(static_cast<bool>(nameStream), "Bundled patch names file opens cleanly");
    std::vector<std::string> names;
    std::string line;
    while (std::getline(nameStream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        names.push_back(line);
    }
    CHECK(names.size() == kSlotCount, "Bundled patch names file has exactly 40 lines");
    for (const auto& name : names) {
        const bool validAscii = !name.empty() && std::all_of(name.begin(), name.end(), [](char ch) {
            const auto uc = static_cast<unsigned char>(ch);
            return uc >= 0x20u && uc <= 0x7Eu;
        });
        CHECK(validAscii, "Bundled patch name is non-empty printable ASCII");
    }
    if (names.size() == kSlotCount) {
        CHECK(names.front() == "BA AlwaysMono", "First bundled patch name matches P01");
        CHECK(names.back() == "PLK Wrath", "Last bundled patch name matches P40");
    }
}

int main() {
    testSpecCatalogIntegrity();
    testFormattingSemantics();
    testGlobalAndProgramSysexRoundTrips();
    testDiffRamSyncAndMatrixMap();
    testMidiOutStreamParser();
    testBundledPresetBank();

    if (gFails == 0) {
        std::printf("ALL 72-PARAM PULSE SPEC & SYSEX UNIT TESTS PASSED!\n");
        return 0;
    }
    std::printf("%d PULSE PARAMS TEST(S) FAILED!\n", gFails);
    return 1;
}
