#pragma once

#include <array>
#include <cstdint>
#include <functional>

namespace pulse {

// Cycle-accurate Motorola MC68HC11E1 microcontroller emulator (3.000 MHz E-clock / 12 MHz XTAL).
// Supports both Normal Expanded Mode (Master IC1007, 32 KB EPROM @ $8000..$FFFF)
// and Special Bootstrap Mode (Slave IC1011, SCI bootstrap loader + RAM pseudo-vectors @ $00C4..$00FF).
class Cpu68hc11 {
public:
    static constexpr uint8_t CCR_C = 0x01;
    static constexpr uint8_t CCR_V = 0x02;
    static constexpr uint8_t CCR_Z = 0x04;
    static constexpr uint8_t CCR_N = 0x08;
    static constexpr uint8_t CCR_I = 0x10;
    static constexpr uint8_t CCR_H = 0x20;
    static constexpr uint8_t CCR_X = 0x40;
    static constexpr uint8_t CCR_S = 0x80;

    enum class Mode : uint8_t {
        NormalExpanded = 0, // Master CPU: vectors @ $FFD6..$FFFE, external bus active
        SpecialBootstrap = 1 // Slave CPU: SCI bootstrap into RAM, pseudo-vectors @ $00C4..$00FF
    };

    // Callbacks wired by the board
    struct BusCallbacks {
        std::function<uint8_t(uint16_t addr)> extRead;
        std::function<void(uint16_t addr, uint8_t val)> extWrite;

        // Port callbacks
        std::function<uint8_t()> readPortA;
        std::function<void(uint8_t oldVal, uint8_t newVal)> writePortA;
        std::function<void(uint8_t oldVal, uint8_t newVal)> writePortB;
        std::function<uint8_t()> readPortC;
        std::function<void(uint8_t oldVal, uint8_t newVal)> writePortC;
        std::function<uint8_t()> readPortD;
        std::function<void(uint8_t oldVal, uint8_t newVal)> writePortD;
        std::function<uint8_t()> readPortE;

        // Analog ADC channel reader (ch 0..7 -> 0..255)
        std::function<uint8_t(uint8_t channel)> readAdc;

        // SPI master transmission (Master writes SPDR -> transfer byte; returns received MISO byte)
        std::function<uint8_t(uint8_t mosiByte)> spiMasterTransfer;

        // SCI TX byte completed / sent out
        std::function<void(uint8_t txByte)> sciTxByte;

        // Timer Output Compare edge event on PA7..PA3 (OC1..OC5)
        // firedMask uses TFLG1 bit positions: bit7=OC1, bit6=OC2, bit5=OC3, bit4=OC4, bit3=OC5
        std::function<void(uint64_t cycle, uint8_t oldPa, uint8_t newPa, uint8_t firedMask, bool forced, uint8_t oc1m)> onTimerPinEvent;
    };

    Cpu68hc11();

    void setMode(Mode m) { mode_ = m; }
    Mode mode() const { return mode_; }
    void setCallbacks(BusCallbacks cb) { cb_ = std::move(cb); }
    void setFastRom(const uint8_t* rom32k) noexcept { fastRom_ = rom32k; }
    void setFastDac(uint16_t* dac16) noexcept { fastDac_ = dac16; }
    void setFastRam(uint8_t* ram, uint16_t base, uint32_t size) noexcept {
        fastRam_ = ram;
        fastRamBase_ = base;
        fastRamSize_ = (ram != nullptr) ? size : 0u;
    }
    void copyStateFrom(const Cpu68hc11& src) noexcept;

    void reset(bool preserveEeprom = true);

    // Execute one instruction (or process bootstrap state if in SpecialBootstrap boot phase).
    // Returns number of E-clock cycles consumed.
    uint32_t step();
    static void catchUpIdle(Cpu68hc11& slave, uint64_t targetCycles);
    static void runLockstep(Cpu68hc11& master, Cpu68hc11& slave, uint64_t targetMaster);

    // Advance only on-chip timers / SCI / peripherals by `cycles` E-clock ticks
    void advancePeripherals(uint32_t cycles);

    // External signal injections
    void sciReceiveByte(uint8_t byte); // Deliver a byte into SCI RX (or Bootstrap loader)
    void spiSlaveExchange(uint8_t mosiByte, uint8_t& misoOut); // Master clocks Slave SPI
    void triggerInputCapture(uint8_t icNum, bool risingEdge); // icNum = 1, 2, or 3 (PA2, PA1, PA0)
    void setExternalIrq(bool activeLow) { irqLine_ = activeLow; }
    void setExternalXirq(bool activeLow) { xirqLine_ = activeLow; }

    // Memory accessors (respecting INIT, internal RAM, internal EEPROM, and external bus)
    uint8_t read8(uint16_t addr);
    void write8(uint16_t addr, uint8_t val);
    uint16_t read16(uint16_t addr);
    void write16(uint16_t addr, uint16_t val);

    // Debug/inspection
    uint8_t peek8(uint16_t addr) const;
    uint16_t pc() const { return pc_; }
    uint16_t sp() const { return sp_; }
    uint16_t ix() const { return ix_; }
    uint16_t iy() const { return iy_; }
    uint8_t a() const { return a_; }
    uint8_t b() const { return b_; }
    uint16_t d() const { return static_cast<uint16_t>((uint16_t(a_) << 8) | b_); }
    uint8_t ccr() const { return ccr_; }
    uint64_t totalCycles() const { return totalCycles_; }
    bool isBootstrapped() const { return mode_ != Mode::SpecialBootstrap || bootPhase_ == BootPhase::Done; }

    // Direct access to 512B internal RAM & 512B internal EEPROM
    std::array<uint8_t, 512>& ram() { return ram_; }
    const std::array<uint8_t, 512>& ram() const { return ram_; }
    std::array<uint8_t, 512>& eeprom() { return eeprom_; }
    const std::array<uint8_t, 512>& eeprom() const { return eeprom_; }

    // Register inspection helpers
    uint8_t portA() const { return portA_; }
    uint8_t portB() const { return portB_; }
    uint8_t portC() const { return portC_; }
    uint8_t portD() const { return portD_; }
    uint8_t tctl1() const { return tctl1_; }
    uint8_t tmsk1() const { return tmsk1_; }
    uint8_t tflg1() const { return tflg1_; }
    uint8_t oc1m() const { return oc1m_; }
    uint8_t oc1d() const { return oc1d_; }
    uint16_t tcnt() const { return tcnt_; }
    uint16_t toc(int idx) const { return toc_[idx]; } // 0=OC1 .. 4=OC5
    uint8_t spiDataReg() const { return spdrOut_; }
    uint8_t baud() const { return baud_; }
    bool sciTxReady() const { return (scsr_ & 0x80) != 0; }

    // For unit tests
    void setPC(uint16_t v) { pc_ = v; }
    void setSP(uint16_t v) { sp_ = v; }
    void setA(uint8_t v) { a_ = v; }
    void setB(uint8_t v) { b_ = v; }
    void setD(uint16_t v) { a_ = uint8_t(v >> 8); b_ = uint8_t(v & 0xFF); }
    void setX(uint16_t v) { ix_ = v; }
    void setY(uint16_t v) { iy_ = v; }
    void setCCR(uint8_t v) { ccr_ = v; }

private:
    enum class BootPhase : uint8_t {
        WaitSync = 0, // Waiting for 0xFF baud-detect byte
        ReceiveRam = 1, // Receiving 512 bytes into $0000..$01FF
        Done = 2 // Executing normally
    };

    // CPU core registers
    uint8_t a_ = 0;
    uint8_t b_ = 0;
    uint16_t ix_ = 0;
    uint16_t iy_ = 0;
    uint16_t sp_ = 0x00FF;
    uint16_t pc_ = 0;
    uint8_t ccr_ = 0xD0;
    bool stopped_ = false;
    bool waiting_ = false;

    Mode mode_ = Mode::NormalExpanded;
    BootPhase bootPhase_ = BootPhase::Done;
    uint16_t bootCount_ = 0;

    uint64_t totalCycles_ = 0;
    bool irqLine_ = false;
    bool xirqLine_ = false;

    const uint8_t* fastRom_ = nullptr;
    uint16_t* fastDac_ = nullptr;
    uint8_t* fastRam_ = nullptr;
    uint32_t fastRamBase_ = 0;
    uint32_t fastRamSize_ = 0;

    // On-chip peripheral registers (64 bytes, mapped via INIT)
    uint8_t initReg_ = 0x01; // RAM at $0000, Regs at $1000
    uint16_t regBase_ = 0x1000;
    uint16_t ramBase_ = 0x0000;
    bool standardMap_ = true;

    uint8_t portA_ = 0;
    uint8_t pioc_ = 0;
    uint8_t portC_ = 0;
    uint8_t portB_ = 0;
    uint8_t portCL_ = 0;
    uint8_t ddrC_ = 0;
    uint8_t portD_ = 0;
    uint8_t ddrD_ = 0;

    // Timer subsystem
    uint16_t tcnt_ = 0;
    uint32_t tcntPrescaleAccum_ = 0;
    uint16_t tic_[3]{}; // TIC1..TIC3
    uint16_t toc_[5]{}; // TOC1..TOC5
    uint8_t oc1m_ = 0;
    uint8_t oc1d_ = 0;
    uint8_t tctl1_ = 0;
    uint8_t tctl2_ = 0;
    uint8_t tmsk1_ = 0;
    uint8_t tflg1_ = 0;
    uint8_t tmsk2_ = 0;
    uint8_t tflg2_ = 0;
    uint8_t pactl_ = 0;
    uint8_t pacnt_ = 0;
    uint32_t rtiAccum_ = 0;
    uint32_t rtiPeriod_ = 8192;
    uint32_t ticksUntilTimer_ = 0;

    // SPI subsystem
    uint8_t spcr_ = 0;
    uint8_t spsr_ = 0;
    uint8_t spdrIn_ = 0;
    uint8_t spdrOut_ = 0;
    bool spsrReadWhileSpif_ = false;

    // SCI UART subsystem
    uint8_t baud_ = 0;
    uint8_t sccr1_ = 0;
    uint8_t sccr2_ = 0;
    uint8_t scsr_ = 0xC0; // TDRE=1, TC=1
    uint8_t scdrRx_ = 0;
    uint8_t scdrTxPending_ = 0;
    bool scdrTxActive_ = false;
    int32_t sciTxCountdown_ = 0;
    bool scsrReadWhileRdrf_ = false;
    bool scsrReadWhileTdre_ = false;
    bool sciIrqPending_ = false;
    void refreshSciIrq() noexcept;
    void recomputeTimerHorizon() noexcept;

    // ADC subsystem
    uint8_t adctl_ = 0;
    uint8_t adr_[4]{};

    // EEPROM PPROG latch
    uint8_t bprot_ = 0x1F;
    uint8_t option_ = 0x10;
    uint8_t pprog_ = 0;
    uint16_t eeLatchAddr_ = 0;
    uint8_t eeLatchData_ = 0;
    bool eeLatched_ = false;
    uint8_t hprio_ = 0x05;
    uint8_t config_ = 0x0F;

    std::array<uint8_t, 512> ram_{};
    std::array<uint8_t, 512> eeprom_{};
    BusCallbacks cb_;

    // Internal register read/write
    uint8_t readReg(uint8_t offset);
    void writeReg(uint8_t offset, uint8_t val);
    void applyCforc(uint8_t mask);
    void applyOutputComparePin(uint8_t firedMask, uint64_t eventCycle, bool forced);
    uint32_t sciBitCycles() const;
    uint32_t timerPrescaler() const;

    // Interrupt handling
    bool servicePendingInterrupt();
    void enterInterrupt(uint8_t vecIndex); // 0=SCI .. 20=RESET
    uint16_t fetchVector(uint8_t vecIndex);

    // Instruction fetch & stack helpers
    uint8_t fetch8();
    uint16_t fetch16();
    void push8(uint8_t v);
    uint8_t pull8();
    void push16(uint16_t v);
    uint16_t pull16();

    // ALU helpers
    uint8_t aluAdd8(uint8_t a, uint8_t b, uint8_t carryIn);
    uint8_t aluSub8(uint8_t a, uint8_t b, uint8_t borrowIn);
    uint16_t aluAdd16(uint16_t a, uint16_t b);
    uint16_t aluSub16(uint16_t a, uint16_t b);
    void setNZ8(uint8_t v);
    void setNZ16(uint16_t v);
    void setNZV0_8(uint8_t v);
    void setNZV0_16(uint16_t v);
    void setFlag(uint8_t mask, bool cond);
    bool getFlag(uint8_t mask) const { return (ccr_ & mask) != 0; }

    // Execution helpers
    uint32_t execBase(uint8_t op);
    uint32_t execPage18(uint8_t op);
    uint32_t execPage1A(uint8_t op);
    uint32_t execPageCD(uint8_t op);
    uint32_t execIndexedOp(uint8_t op, uint16_t idxReg, bool isY);
    void branchIf(bool cond);
    void execBset(uint16_t addr, uint8_t mask);
    void execBclr(uint16_t addr, uint8_t mask);
    void execBrset(uint16_t addr, uint8_t mask, int8_t rel);
    void execBrclr(uint16_t addr, uint8_t mask, int8_t rel);
    uint8_t aluShiftMem(uint8_t opLow, uint8_t v);
};

} // namespace pulse
