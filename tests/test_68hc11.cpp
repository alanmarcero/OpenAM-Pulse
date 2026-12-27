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

static void testHprioPriorityPromotion() {
    auto setupCpu = [](std::array<uint8_t, 65536>& mem, Cpu68hc11& cpu) {
        mem.fill(0);
        // Place distinct ISR entry addresses at each maskable vector $FFD6..$FFF2 (indices 0..14)
        for (int v = 0; v <= 14; ++v) {
            uint16_t isr = uint16_t(0x9000 + v * 0x10);
            uint16_t vecAddr = uint16_t(0xFFD6 + v * 2);
            mem[vecAddr] = uint8_t(isr >> 8);
            mem[vecAddr + 1] = uint8_t(isr & 0xFF);
            mem[isr] = 0x20;
            mem[isr + 1] = 0xFE; // BRA $
        }
        mem[0x8000] = 0x01; // NOP
        mem[0xFFFE] = 0x80;
        mem[0xFFFF] = 0x00;

        Cpu68hc11::BusCallbacks cb{};
        cb.extRead = [&](uint16_t a) { return mem[a]; };
        cb.extWrite = [&](uint16_t a, uint8_t v) { mem[a] = v; };
        cpu.setCallbacks(cb);
        cpu.reset(false);
        cpu.setCCR(uint8_t(cpu.ccr() & ~Cpu68hc11::CCR_I)); // CLI
    };

    // Exact NXP M68HC11RM/AD HPRIO ($103C) PSEL[3:0] -> vector index mapping
    static constexpr int kExpectedVec[16] = {
         4,  3,  2,  1,  0, 14, 14, 13,
        12, 11, 10,  9,  8,  7,  6,  5
    };

    auto triggerSource = [](Cpu68hc11& cpu, int vec) {
        uint8_t miso = 0;
        switch (vec) {
            case 0: // SCI (TDRE=1 on reset)
                cpu.write8(0x102D, 0x80); // SCCR2.TIE = 1
                break;
            case 1: // SPI
                cpu.write8(0x1028, 0xC0); // SPCR.SPIE|SPE
                cpu.spiSlaveExchange(0xA5, miso);
                break;
            case 4: // TOI (TOF)
                cpu.write8(0x1024, 0x80); // TMSK2.TOI = 1
                cpu.advancePeripherals(65536);
                break;
            case 5: // OC5
                cpu.write16(0x101E, uint16_t(cpu.tcnt() + 10));
                cpu.write8(0x1022, 0x08);
                cpu.advancePeripherals(10);
                break;
            case 6: // OC4
                cpu.write16(0x101C, uint16_t(cpu.tcnt() + 10));
                cpu.write8(0x1022, 0x10);
                cpu.advancePeripherals(10);
                break;
            case 7: // OC3
                cpu.write16(0x101A, uint16_t(cpu.tcnt() + 10));
                cpu.write8(0x1022, 0x20);
                cpu.advancePeripherals(10);
                break;
            case 8: // OC2
                cpu.write16(0x1018, uint16_t(cpu.tcnt() + 10));
                cpu.write8(0x1022, 0x40);
                cpu.advancePeripherals(10);
                break;
            case 9: // OC1
                cpu.write16(0x1016, uint16_t(cpu.tcnt() + 10));
                cpu.write8(0x1022, 0x80);
                cpu.advancePeripherals(10);
                break;
            case 10: // IC3
                cpu.write8(0x1021, 0x01); // rising edge
                cpu.write8(0x1022, 0x01);
                cpu.triggerInputCapture(3, true);
                break;
            case 11: // IC2
                cpu.write8(0x1021, 0x04); // rising edge
                cpu.write8(0x1022, 0x02);
                cpu.triggerInputCapture(2, true);
                break;
            case 12: // IC1
                cpu.write8(0x1021, 0x10); // rising edge
                cpu.write8(0x1022, 0x04);
                cpu.triggerInputCapture(1, true);
                break;
            case 13: // RTI
                cpu.write8(0x1024, 0x40); // TMSK2.RTII = 1
                cpu.advancePeripherals(8192);
                break;
            case 14: // IRQ
                cpu.setExternalIrq(true);
                break;
            default:
                break;
        }
    };

    // 1. Verify every reachable PSEL[3:0] promotes its datasheet vector above IRQ (14) and RTI (13)
    for (int psel = 0; psel < 16; ++psel) {
        const int vec = kExpectedVec[psel];
        std::array<uint8_t, 65536> mem{};
        Cpu68hc11 cpu;
        setupCpu(mem, cpu);
        cpu.write8(0x103C, uint8_t(0x20 | psel));

        if (vec == 2 || vec == 3) {
            // PAOV/PAI flags are not raised by Cpu68hc11; ensure PSEL=1/2 fall back to normal order (TOI > SCI).
            triggerSource(cpu, 4);
            triggerSource(cpu, 0);
            cpu.step();
            CHECK(cpu.pc() == uint16_t(0x9000 + 4 * 0x10), "HPRIO PSEL=1/2 leaves TOI ahead of SCI");
            continue;
        }

        // Compete against IRQ (14) for every non-IRQ source, and against RTI (13) when testing IRQ itself.
        triggerSource(cpu, (vec == 14) ? 13 : 14);
        triggerSource(cpu, vec);
        cpu.step();
        CHECK(cpu.pc() == uint16_t(0x9000 + vec * 0x10), "HPRIO PSEL promotes datasheet vector to highest priority");
    }

    // 2. Master firmware case: HPRIO=$24 (PSEL=4) promotes MIDI SCI (vec 0) over IC1 (12), IC3 (10), and TOI (4)
    {
        std::array<uint8_t, 65536> mem{};
        Cpu68hc11 cpu;
        setupCpu(mem, cpu);
        cpu.write8(0x103C, 0x24);
        triggerSource(cpu, 12);
        triggerSource(cpu, 10);
        triggerSource(cpu, 4);
        cpu.write8(0x102D, 0x24); // SCCR2: RIE | RE
        cpu.sciReceiveByte(0x90);
        cpu.step();
        CHECK(cpu.pc() == 0x9000, "HPRIO=$24 promotes MIDI SCI (vec 0) ahead of IC1, IC3, and TOI");
    }
}

int main() {
    testAluAndBranches();
    testTflg1BclrWrite1ToClear();
    testInternalEepromProgramming();
    testMicrowire93C66();
    testHprioPriorityPromotion();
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
    {
        // Verify setFastRam direct external SRAM range alongside setFastRom, setFastDac, and internal RAM priority
        std::array<uint8_t, 0x8000> rom{};
        std::array<uint8_t, 0x2000> extSram{};
        std::array<uint16_t, 16> dac{};
        int cbHits = 0;
        rom[0x7FFE] = 0x80; rom[0x7FFF] = 0x00;
        rom[0] = 0x86; rom[1] = 0x5C;             // LDAA #$5C
        rom[2] = 0xB7; rom[3] = 0x20; rom[4] = 0x10; // STAA $2010 (external SRAM)
        rom[5] = 0x97; rom[6] = 0x20;             // STAA $0020 (internal 512B RAM)
        rom[7] = 0xB6; rom[8] = 0x20; rom[9] = 0x10; // LDAA $2010
        rom[10] = 0xB7; rom[11] = 0x40; rom[12] = 0x32; // STAA $4032 (DAC ch 2, low nib 3)
        pulse::Cpu68hc11 cpu;
        pulse::Cpu68hc11::BusCallbacks cb{};
        cb.extRead = [&](uint16_t) -> uint8_t { ++cbHits; return 0xEE; };
        cb.extWrite = [&](uint16_t, uint8_t) { ++cbHits; };
        cpu.setCallbacks(cb);
        cpu.setFastRom(rom.data());
        cpu.setFastDac(dac.data());
        cpu.setFastRam(extSram.data(), 0x2000u, static_cast<uint32_t>(extSram.size()));
        cpu.reset(false);
        int s = 0;
        while (s < 5) {
            cpu.step();
            ++s;
        }
        CHECK(cbHits == 0 && extSram[0x0010] == 0x5C && cpu.ram()[0x20] == 0x5C && dac[2] == 0x05C3u,
              "setFastRam direct external SRAM bypasses std::function while preserving internal RAM & DAC");
    }
    if (gFails == 0) {
        std::printf("ALL MC68HC11E1 & 93C66 UNIT TESTS PASSED!\n");
        return 0;
    }
    std::printf("%d TEST(S) FAILED!\n", gFails);
    return 1;
}
