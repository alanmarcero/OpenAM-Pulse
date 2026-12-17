#include "emu/Cpu68hc11.h"
#include "emu/Eeprom93C66.h"

#include <array>
#include <cstdio>
#include <cstdlib>

using namespace pulse;

static int gFails = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::printf("FAIL: %s (line %d)\n", msg, __LINE__); \
        ++gFails; \
    } \
} while (0)

static void testAluAndBranches() {
    Cpu68hc11 cpu;
    std::array<uint8_t, 65536> mem{};
    Cpu68hc11::BusCallbacks cb;
    cb.extRead = [&](uint16_t a) { return mem[a]; };
    cb.extWrite = [&](uint16_t a, uint8_t v) { mem[a] = v; };
    cpu.setCallbacks(cb);

    // Vectors -> $8000
    mem[0xFFFE] = 0x80;
    mem[0xFFFF] = 0x00;

    // Program: test LDAA, ADDA, MUL, IDIV, FDIV, ASLD, LSRD, BSET/BCLR/BRSET/BRCLR, Y-indexed
    uint8_t prog[] = {
        0x86, 0x10,             // LDAA #$10
        0xC6, 0x05,             // LDAB #$05
        0x3D,                   // MUL -> D = $0050 (80)
        0xCE, 0x00, 0x0A,       // LDX #$000A (10)
        0x02,                   // IDIV -> X = 8, D = 0
        0xDD, 0x20,             // STD $20 (rem=0)
        0xDF, 0x22,             // STX $22 (quot=8)
        0xCC, 0x00, 0x01,       // LDD #$0001
        0xCE, 0x00, 0x04,       // LDX #$0004
        0x03,                   // FDIV -> X = $4000 (0.25), D = 0
        0xDF, 0x24,             // STX $24
        0x14, 0x26, 0x55,       // BSET $26 #$55
        0x15, 0x26, 0x11,       // BCLR $26 #$11 -> $44
        0x12, 0x26, 0x44, 0x02, // BRSET $26 #$44 +2 (skip next 2 bytes)
        0x86, 0xFF,             // skipped
        0x18, 0xCE, 0x00, 0x20, // LDY #$0020
        0x18, 0xA6, 0x06,       // LDAA $06,Y -> loads $26 ($44)
        0x97, 0x27,             // STAA $27
        0x20, 0xFE              // BRA $ (halt loop)
    };
    for (size_t i = 0; i < sizeof(prog); ++i) mem[0x8000 + i] = prog[i];

    cpu.reset(false);
    for (int i = 0; i < 30; ++i) cpu.step();

    CHECK(cpu.ram()[0x20] == 0x00 && cpu.ram()[0x21] == 0x00, "IDIV remainder == 0");
    CHECK(cpu.ram()[0x22] == 0x00 && cpu.ram()[0x23] == 0x08, "IDIV quotient == 8");
    CHECK(cpu.ram()[0x24] == 0x40 && cpu.ram()[0x25] == 0x00, "FDIV 1/4 == $4000");
    CHECK(cpu.ram()[0x26] == 0x44, "BSET/BCLR direct == $44");
    CHECK(cpu.ram()[0x27] == 0x44, "BRSET + LDY/LDAA indY == $44");
}

static void testTflg1BclrWrite1ToClear() {
    Cpu68hc11 cpu;
    std::array<uint8_t, 65536> mem{};
    Cpu68hc11::BusCallbacks cb;
    cb.extRead = [&](uint16_t a) { return mem[a]; };
    cb.extWrite = [&](uint16_t a, uint8_t v) { mem[a] = v; };
    cpu.setCallbacks(cb);
    mem[0xFFFE] = 0x80; mem[0xFFFF] = 0x00;

    // Remap regs to $0000 via INIT=0, set TOC1=$0020, TOC3=$0020, wait for both flags,
    // then run BCLR $23 #$7F -> MUST clear ONLY bit 7 (OC1F=$80) and KEEP bit 5 (OC3F=$20)!
    uint8_t prog[] = {
        0x7F, 0x10, 0x3D,       // CLR $103D (INIT=0 -> regs @ $0000..$003F)
        0xCC, 0x00, 0x30,       // LDD #$0030
        0xDD, 0x16,             // STD TOC1 ($16)
        0xDD, 0x1A,             // STD TOC3 ($1A)
        0x01, 0x01, 0x01, 0x01, // NOPs while TCNT passes $0030
        0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01,
        0x15, 0x23, 0x7F,       // BCLR $23 #$7F (clears OC1F, preserves OC3F!)
        0x96, 0x23,             // LDAA $23 (TFLG1)
        0x97, 0x40,             // STAA $40 (RAM)
        0x20, 0xFE
    };
    for (size_t i = 0; i < sizeof(prog); ++i) mem[0x8000 + i] = prog[i];

    cpu.reset(false);
    for (int i = 0; i < 40; ++i) cpu.step();

    CHECK((cpu.ram()[0x40] & 0x80) == 0x00, "BCLR $23 #$7F clears OC1F (write-1-to-clear)");
    CHECK((cpu.ram()[0x40] & 0x20) == 0x20, "BCLR $23 #$7F preserves OC3F (write-1-to-clear)");
}

static void testInternalEepromProgramming() {
    Cpu68hc11 cpu;
    std::array<uint8_t, 65536> mem{};
    Cpu68hc11::BusCallbacks cb;
    cb.extRead = [&](uint16_t a) { return mem[a]; };
    cb.extWrite = [&](uint16_t a, uint8_t v) { mem[a] = v; };
    cpu.setCallbacks(cb);
    mem[0xFFFE] = 0x80; mem[0xFFFF] = 0x00;

    // Exact Master $CE14 EEPROM erase+program sequence on $B600 with value $4A
    uint8_t prog[] = {
        0xCE, 0xB6, 0x00,       // LDX #$B600
        0xC6, 0x16,             // LDAB #$16 (BYTE|ERASE|EELAT)
        0xF7, 0x10, 0x3B,       // STAB PPROG
        0xE7, 0x00,             // STAB $00,X
        0x7C, 0x10, 0x3B,       // INC PPROG ($17 -> EEPGM=1)
        0x7F, 0x10, 0x3B,       // CLR PPROG
        0xC6, 0x02,             // LDAB #$02 (EELAT)
        0xF7, 0x10, 0x3B,       // STAB PPROG
        0x86, 0x4A,             // LDAA #$4A
        0xA7, 0x00,             // STAA $00,X
        0x7C, 0x10, 0x3B,       // INC PPROG ($03 -> EEPGM=1)
        0x7F, 0x10, 0x3B,       // CLR PPROG
        0xB6, 0xB6, 0x00,       // LDAA $B600
        0x97, 0x40,             // STAA $40
        0x20, 0xFE
    };
    for (size_t i = 0; i < sizeof(prog); ++i) mem[0x8000 + i] = prog[i];

    cpu.reset(false);
    for (int i = 0; i < 30; ++i) cpu.step();

    CHECK(cpu.eeprom()[0] == 0x4A, "Internal EEPROM $B600 programmed to $4A");
    CHECK(cpu.ram()[0x40] == 0x4A, "Read back $B600 == $4A");
}

static void testMicrowire93C66() {
    Eeprom93C66 ee;
    auto sendBits = [&](uint8_t byte, int nbits) {
        for (int i = 0; i < nbits; ++i) {
            bool di = (byte & 0x80) != 0;
            byte <<= 1;
            ee.updatePins(true, false, di);
            ee.updatePins(true, true, di);
            ee.updatePins(true, false, false);
        }
    };

    // EWEN: $40 (4 bits) + $F0 (8 bits) + $F0 (8 bits)
    ee.updatePins(false, false, false);
    sendBits(0x40, 4);
    sendBits(0xF0, 8);
    sendBits(0xF0, 8);
    ee.updatePins(false, false, false);

    // WRITE addr $25 with $BEEF: $50 (4 bits) + $25 (8 bits) + $BE (8 bits) + $EF (8 bits)
    sendBits(0x50, 4);
    sendBits(0x25, 8);
    sendBits(0xBE, 8);
    sendBits(0xEF, 8);
    ee.updatePins(false, false, false);
    CHECK(ee.words()[0x25] == 0xBEEF, "93C66 WRITE $25 == $BEEF");

    // READ addr $25: $60 (4 bits) + $25 (8 bits) + 16 clocks reading DO
    sendBits(0x60, 4);
    sendBits(0x25, 8);
    uint16_t got = 0;
    for (int i = 0; i < 16; ++i) {
        bool b = ee.updatePins(true, true, false);
        got = uint16_t((got << 1) | (b ? 1 : 0));
        ee.updatePins(true, false, false);
    }
    ee.updatePins(false, false, false);
    CHECK(got == 0xBEEF, "93C66 READ $25 == $BEEF");
}

int main() {
    testAluAndBranches();
    testTflg1BclrWrite1ToClear();
    testInternalEepromProgramming();
    testMicrowire93C66();
    {
        // Regression: FDIV overflow (X <= D, ((D<<16)/X)&0xFFFF == 0) must not divide by overwritten X=0
        std::array<uint8_t, 65536> mem{};
        mem[0xFFFE] = 0x80; mem[0xFFFF] = 0x00;
        mem[0x8000] = 0xCC; mem[0x8001] = 0x00; mem[0x8002] = 0x05; // LDD #$0005
        mem[0x8003] = 0xCE; mem[0x8004] = 0x00; mem[0x8005] = 0x01; // LDX #$0001
        mem[0x8006] = 0x03; // FDIV
        pulse::Cpu68hc11 cpu;
        pulse::Cpu68hc11::BusCallbacks cb{};
        cb.extRead = [&](uint16_t a) { return mem[a]; };
        cb.extWrite = [&](uint16_t a, uint8_t v) { mem[a] = v; };
        cpu.setCallbacks(cb);
        cpu.reset(false);
        cpu.step(); cpu.step(); cpu.step();
        CHECK((cpu.ccr() & pulse::Cpu68hc11::CCR_V) != 0 && (cpu.ccr() & pulse::Cpu68hc11::CCR_C) == 0,
              "FDIV overflow with X=1 sets V=1, C=0 without divide-by-zero");
    }
    if (gFails == 0) {
        std::printf("ALL MC68HC11E1 & 93C66 UNIT TESTS PASSED!\n");
        return 0;
    }
    std::printf("%d TEST(S) FAILED!\n", gFails);
    return 1;
}
